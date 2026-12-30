#pragma once

// Unspool's engine: a tape machine you can age, seven tricks, a reverb, a four-track looper and a
// small sine synth. The knobs set how ruined the tape gets, and Wear decides how much of it has happened.
//
//   input + synth + loops > (reverb) > squeeze or saturate > reel > damage > filters > trick > (reverb) > mix
//
// Plain C++17 with no JUCE, so it builds for Windows x64 and Linux ARM64 and runs in the offline
// render test. Everything here runs on the audio thread, with no allocation after prepare.

#include "Looper.h"
#include "Reverb.h"
#include "Smear.h"
#include "Synth.h"
#include <atomic>

namespace un
{
enum Trick { Halo = 0, Stop, Fault, Stutter, Crush, Erode, SmearTrick, kTricks };
constexpr float kLpOpen = 19000.0f, kHpOpen = 21.0f;

struct EngineParams
{
    float wear = 1;
    float mix = 1, lpHz = 9000, hpHz = 30, squeeze = 0.45f;
    int saturate = 1;                                     // 0 squeeze, 1 saturate
    float wow = 0.36f, wowSpeed = 0.3f, flutter = 0.28f, flutterSpeed = 0.35f;
    float dropout = 0.35f, chance = 0.3f, crinkle = 0.15f, noise = 0.25f;
    float place = 0.66f, decay = 0.45f;                   // place: under half is before the tape, over half after
    float resonance = 0, gainDb = 0, outputDb = 0;
    int trick = Stop;
    bool engaged = false, capture = false;                // capture: Halo and Erode are recording their loop
    std::array<std::array<float, 2>, kTricks> knob { { { 0.6f, 0.62f }, { 0.4f, 0.35f }, { 0.55f, 0.45f }, { 0.45f, 1.0f }, { 0.5f, 0.6f }, { 0.2f, 0.9f }, { 0.4f, 0.55f } } };
    bool smearHifi = false, stutterFollows = false;
    int track = 0;
    bool record = false;
    int loopSync = 0;                                     // 0 free, 1 beat, 2 bar
    std::array<TrackSettings, 4> tracks;
    float attack = 0.02f, release = 0.4f, synthLevel = 0.6f;
    double bpm = 120;
    bool bypass = false;
    int expSmooth = 1;
};

struct EngineUi
{
    std::atomic<float> wear { 1 }, output { 0 }, speed { 1 }, tape { 1 }, wobble { 0 };
    std::atomic<int> trickState { 0 };   // 0 ready, 1 recording its loop, 2 engaged
};

inline float haloRate (int chord, int head)
{
    static const float c[6][4] = { { 1, 1.004f, 0.996f, 1 }, { 0.5f, 1, 0.501f, 1.002f }, { 0.5f, 1, 2, 1.002f }, { 1, 1.5f, 2, 3 }, { 0.5f, 0.75f, 1, 1.5f }, { 0.25f, 0.5f, 0.75f, 2 } };
    return c[chord][head];
}
inline int haloChord (float k) { return std::min (5, (int) (k * 6.0f)); }
inline float stopSeconds (float k) { return 0.1f * std::pow (100.0f, k); }
inline int stutterStep (float k) { return k > 0.85f ? 4 : std::min (3, (int) (k / 0.85f * 4.0f)); }   // 1, 1/2, 1/4, 1/8 beat, random
inline float crushHz (float k) { return 48000.0f * std::pow (100.0f / 48000.0f, k); }
inline float crushBits (float k) { return 32.0f - 28.0f * k; }
inline float erodeSpeed (float k) { return (k < 0.5f ? -1.0f : 1.0f) * (std::abs (k - 0.5f) < 0.25f ? 0.5f : 1.0f); }

class Engine
{
public:
    static constexpr int kStep = 32, kMaxEvents = 64;
    EngineUi ui;
    Looper looper;
    Synth synth;

    void prepare (double sampleRate)
    {
        const bool fresh = sampleRate != sr;
        sr = sampleRate;
        looper.prepare (sr); synth.prepare (sr); reverb.prepare (sr); smear.prepare (sr);
        if (fresh) { reel.prepare ((int) (6.2 * sr)); past.prepare ((int) (2.6 * sr)); cap.prepare ((int) (20.0 * sr)); preL.assign ((size_t) (0.012 * sr), 0.0f); preR = preL; }
        for (auto& d : dryLate) d.prepare (32);
        for (auto& d : compLate) d.prepare (32);
        align = (int) std::lround (4.0 + 2.0 * sr / 48000.0);
        reset();
    }

    // Tails and wobble start again. The looper keeps its loops
    void reset()
    {
        reel.clear(); past.clear(); reverb.reset(); smear.reset(); cap.n = 0;
        for (auto& o : os) o.reset();
        for (auto& c : clip) c.reset();
        for (auto& d : dryLate) d.clear();
        for (auto& d : compLate) d.clear();
        for (auto& c : lp) for (auto& b : c) b.reset();
        for (auto& c : hp) for (auto& b : c) b.reset();
        wearG.snap (1); wearS = 1; lastWear = -1; nEvents = 0; now = 0; lastEvent = -1000000; count = 0;
        ref = 0.08f; env = 0; heard = false; heardFor = quietFor = 0; comp = 1; dcY = {};
        lag = oldLag = 0; speed = 1; xf = 0; phase = Run; faultTo = 1; nextFault = 0;
        active = -1; wasEngaged = restart = false; capCount = 0; capturing = false;
        for (auto& s : side) s = {};
        side[1].rng.s = 0x51ed270bu; wowA = wowB = wowC = 0; wowD = 0; wowT = 0; flPh = 0; flPh2 = 0;
        te.snap (0); onG.snap (1); started = false; first = true; peakOut = 0; clickAmp = {}; hissLp = {}; crushPos = 1; crushL = crushR = 0; fast = slow = 0; sinceHit = 0;
        baseNow = 0; g = {}; step = {};
    }

    void wearCc (float v01, int offset) { if (nEvents < kMaxEvents) events[(size_t) nEvents++] = { v01, offset }; }
    float wearNow() const { return wearS; }

    void process (const float* inL, const float* inR, float* outL, float* outR, int n, const EngineParams& p)
    {
        if (p.wear != lastWear)
        {
            // the pedal moves Wear here first and the parameter follows, so that echo is ignored for a moment
            if (lastWear < 0) { wearG.snap (snapEnds (p.wear)); wearS = wearG.value; }
            else if (now - lastEvent > (long long) (0.15 * sr)) wearG.to (snapEnds (p.wear), (int) (0.012 * sr));
            lastWear = p.wear;
        }
        int done = 0, e = 0;
        while (done < n)
        {
            while (e < nEvents && events[(size_t) e].offset <= done) applyEvent (events[(size_t) e++]);
            const int next = e < nEvents ? std::min (n, std::max (done + 1, events[(size_t) e].offset)) : n;
            run (inL + done, inR + done, outL + done, outR + done, next - done, p);
            now += next - done; done = next;
        }
        while (e < nEvents) applyEvent (events[(size_t) e++]);
        nEvents = 0;
        ui.wear.store (wearS); ui.output.store (peakOut); ui.speed.store (phase == Run && active != Fault ? 1.0f : speed);
        ui.tape.store (std::min (side[0].gain, side[1].gain)); ui.wobble.store (wowNow);
        ui.trickState.store (capturing ? 1 : (active >= 0 ? 2 : 0));
        peakOut *= 0.6f;
    }

private:
    struct Event { float v; int offset; };
    enum Phase { Run, Slowing, Stopped, Starting };
    struct Gains { float mix = 1, before = 0, after = 0, dryB = 1, dryA = 1, sat = 1, drive = 1, back = 1, squeeze = 1, hiss = 0, click = 0, out = 1, lpOn = 0, hpOn = 0; };
    // each side of the tape fails on its own
    struct Side { Rng rng; float gain = 1, to = 1, dull = 0, dullTo = 0, z = 0; float left = 0, crumple = 0; int crumples = 0; };

    static float snapEnds (float v) { return v < 0.02f ? 0.0f : (v > 0.98f ? 1.0f : (v - 0.02f) / 0.96f); }
    void applyEvent (const Event& ev)
    {
        const long long gap = now - lastEvent;
        lastEvent = now;
        wearG.to (snapEnds (ev.v), (int) std::max<long long> ((long long) (0.002 * sr), std::min<long long> (gap, (long long) (0.03 * sr))));
    }

    // Your playing level, quick to find and then slow, so hiss and drive sit the same under a hot or a quiet signal
    void learn (float dt)
    {
        const float level = std::sqrt (env);
        if (level > ref * 0.07f && level > 0.0004f)
        {
            quietFor = 0;
            if (! heard) { ref += (level - ref) * perStep (dt, 0.03); if (level > ref * 0.7f) heardFor += dt; if (heardFor > 0.15f) heard = true; }
            else if (level > ref) ref += (level - ref) * perStep (dt, 0.5);
            else if (level > ref * 0.3f) ref += (level - ref) * perStep (dt, 4.0);
        }
        else if (level > 0.0004f) { quietFor += dt; if (quietFor > 5.0f) ref += (level - ref) * perStep (dt, 2.0); }
        ref = std::max (0.01f, std::min (0.35f, ref));
    }

    double beat (const EngineParams& p) const { return 60.0 / std::max (30.0, std::min (300.0, p.bpm)) * sr; }

    void beginTrick (const EngineParams& p)
    {
        active = p.trick;
        te.to (1, (int) (0.006 * sr));
        capturing = false;
        if (active == Stop) phase = Slowing;
        else if (active == Fault) { nextFault = 0; faultTo = 1; }
        else if (active == Stutter) grabStutter (p);
        else if (active == Halo || active == Erode)
        {
            if (p.capture)
            {
                capturing = true; capCount = 0; te.snap (0);
                auto& h = active == Halo ? past : reel;
                const int f = (int) preL.size();
                for (int i = 0; i < f; ++i) { const size_t q = (size_t) ((h.w - f + 1 + i) & h.mask); preL[(size_t) i] = h.l[q]; preR[(size_t) i] = h.r[q]; }
            }
            // no loop recorded (automation, or the panel's button): take what you just played
            else { if (active == Halo) cap.grab (past, (int) (0.7 * sr), (int) (0.02 * sr)); else cap.grab (reel, (int) std::min (5.0 * sr, beat (p) * 4), (int) (0.012 * sr)); startHeads(); }
        }
        else if (active == SmearTrick) { smear.begin(); te.snap (0); }
    }
    void startHeads() { for (int i = 0; i < 4; ++i) head[(size_t) i] = 0.25 * i * cap.n; erodeSp = 1; }
    void finishCapture()
    {
        capturing = false;
        if (capCount < (int) (0.12 * sr)) { cap.n = 0; return; }
        cap.close (capCount, preL.data(), preR.data(), (int) preL.size());
        startHeads();
        te.to (1, (int) (0.02 * sr));
    }
    void grabStutter (const EngineParams& p)
    {
        int s = stutterStep (p.knob[Stutter][0]);
        if (s == 4) s = (int) (rng.uni() * 4.0f) & 3;
        cap.grab (past, (int) std::min (2.4 * sr, beat (p) / (1 << s)), (int) (0.003 * sr));
    }

    void control (const EngineParams& p)
    {
        const float dt = (float) kStep / (float) sr, per = 1.0f / (float) kStep;
        learn (dt);
        static const float smooth[3] = { 0.0015f, 0.008f, 0.04f };
        wearS += (wearG.value - wearS) * perStep (dt, smooth[std::max (0, std::min (2, p.expSmooth))]);
        if (std::abs (wearS - wearG.value) < 1.0e-4f) wearS = wearG.value;
        const float w = wearS;

        looper.setRecording (p.track, p.record && ! p.bypass, p.loopSync == 0 ? 0 : beat (p) * (p.loopSync == 2 ? 4 : 1));
        looper.control (p.tracks, dt);
        synth.control (p.attack, p.release, p.synthLevel, dt);
        reverb.control (p.decay, kStep);

        // ---- the trick: one at a time, and never cut off ----
        const bool want = p.engaged;
        if (want && ! wasEngaged)
        {
            // back in before the last one has finished leaving: the reel carries on from where it is, the rest dip first
            if (active < 0 || (active == p.trick && (active == Stop || active == Fault))) beginTrick (p);
            else { restart = true; te.to (0, (int) (0.004 * sr)); }
        }
        if (capturing && (! p.capture || capCount >= cap.room())) finishCapture();
        if (active >= 0 && (! want || p.trick != active || restart))
        {
            if (te.g.target > 0)
            {
                const bool pad = active == Halo || active == Erode || active == SmearTrick;
                te.to (0, (int) ((pad ? 0.18 : 0.006) * sr));
                if (active == Stop && phase != Run) { if (phase == Stopped) lag = 0; phase = Starting; }
                if (active == Fault) { oldLag = lag; lag = 0; xf = 1; speed = 1; }
                capturing = false;
            }
            if (te.g.value <= 0) { active = -1; restart = false; if (want) beginTrick (p); }
        }
        wasEngaged = want;
        if (active == SmearTrick) { smear.set (p.knob[SmearTrick][0], p.knob[SmearTrick][1], p.smearHifi); if (smear.ready() && want && te.g.target < 1) te.to (1, (int) (0.05 * sr)); }
        if (active == Stop) stopStep = 1.0f / (stopSeconds (p.knob[Stop][0]) * (float) sr);
        startStep = 1.0f / (stopSeconds (p.knob[Stop][1]) * (float) sr);
        if (active == Halo) { const float d = p.knob[Halo][1] - 0.5f; haloGain += ((1.0f - 1.45f * std::abs (d)) - haloGain) * perStep (dt, 0.02); haloDir = d < 0 ? -1.0f : 1.0f; const int c = haloChord (p.knob[Halo][0]);
            for (int i = 0; i < 4; ++i) { const float t = haloRate (c, i) * haloDir; rate[(size_t) i] += (t - rate[(size_t) i]) * perStep (dt, 0.03); rateLv[(size_t) i] = SincTable::level (rate[(size_t) i]); } }
        if (active == Erode) { const float t = erodeSpeed (p.knob[Erode][1]); erodeSp += (t - erodeSp) * perStep (dt, 0.05); if (std::abs (t - erodeSp) < 0.0005f) erodeSp = t; }
        if (active == Fault)
        {
            nextFault -= dt;
            if (nextFault <= 0)
            {
                const float depth = p.knob[Fault][0], chaos = p.knob[Fault][1];
                nextFault = (0.35f + 1.3f * rng.uni()) / (0.7f + 11.0f * chaos * chaos);
                const float r = rng.uni();
                // mostly near true, sometimes a lurch, and now and then the reel nearly stops
                faultTo = r < 0.3f ? 1.0f : (r < 0.3f + 0.12f * chaos ? 1.0f - depth * 0.95f : 1.0f + depth * (rng.uni() * 0.9f - 0.6f));
                if (lag > 0.5 * sr) faultTo = 1.0f + 0.5f * depth * rng.uni() + 0.03f;   // catch up
                if (lag < 0.01 * sr) faultTo = std::min (faultTo, 1.0f);
            }
        }

        // ---- wobble ----
        wowT += dt * (0.2f + 2.4f * p.wowSpeed) * (0.7f + 0.6f * wowJit);
        if (wowT >= 1) { wowT -= 1; wowA = wowB; wowB = wowC; wowC = wowD; wowD = rng.bi(); wowJit = rng.uni(); }
        {
            const float t = wowT, c1 = 0.5f * (wowC - wowA), c2 = wowA - 2.5f * wowB + 2.0f * wowC - 0.5f * wowD, c3 = 0.5f * (wowD - wowA) + 1.5f * (wowB - wowC);
            wowNow = ((c3 * t + c2) * t + c1) * t + wowB;
        }
        const float wowHz = 0.2f + 2.4f * p.wowSpeed;
        const float reach = std::min (0.016f, 0.1f / (2.0f * kPi * wowHz * 0.6f)) * std::pow (p.wow * w, 1.4f) * (float) sr;
        flPh += dt * (5.0f + 13.0f * p.flutterSpeed) * (1.0f + p.flutterSpeed * 0.5f * wowNow); flPh -= std::floor (flPh);
        flPh2 += dt * 1.7f; flPh2 -= std::floor (flPh2);
        flRand += (rng.bi() - flRand) * perStep (dt, 0.012);
        const float flReach = 0.00042f * std::pow (p.flutter * w, 1.3f) * (float) sr;
        const float fl = flReach * (std::sin (2.0f * kPi * flPh) * (0.75f + 0.25f * std::sin (2.0f * kPi * flPh2)) * (1.0f - 0.4f * p.flutterSpeed) + 2.2f * p.flutterSpeed * flRand);
        // the tape sits no further back than the wobble needs, so still tape has no delay
        baseNow += ((1.3f * reach + 2.2f * flReach) - baseNow) * perStep (dt, 0.15);
        const float d0 = std::max (0.0f, baseNow + reach * wowNow + fl), d1 = std::max (0.0f, baseNow + reach * (0.93f * wowNow) + fl * 0.9f);
        if (first) { delay[0] = d0; delay[1] = d1; }
        delayStep[0] = (d0 - delay[0]) * per; delayStep[1] = (d1 - delay[1]) * per;

        // ---- damage ----
        const float ch = p.chance * w * std::sqrt (w), cr = p.crinkle * w;
        for (auto& s : side)
        {
            s.left -= dt;
            if (s.left <= 0) { s.to = 1; s.dullTo = 0; if (p.dropout > 0.005f && s.rng.uni() < dt * (0.02f + 5.0f * ch * ch) * (ch > 0.005f ? 1.0f : 0.0f)) { const float deep = p.dropout * w * (0.35f + 0.65f * s.rng.uni()); s.to = dbToGain (-42.0f * deep * std::sqrt (deep)); s.dullTo = deep; s.left = 0.04f + 0.4f * s.rng.uni() * s.rng.uni() + 0.15f * ch; } }
            s.gain += (s.to - s.gain) * perStep (dt, 0.014); s.dull += (s.dullTo - s.dull) * perStep (dt, 0.014);
            // crinkles come in little runs, like a crease going past the head
            if (s.crumples <= 0 && cr > 0.005f && s.rng.uni() < dt * 3.2f * cr) s.crumples = 1 + (int) (s.rng.uni() * (2.0f + 7.0f * cr));
            if (s.crumples > 0 && s.rng.uni() < dt * 38.0f) { --s.crumples; s.crumple = std::max (s.crumple, (0.4f + 0.6f * s.rng.uni()) * std::min (1.0f, 0.45f + cr)); }
            s.crumple *= 1.0f - perStep (dt, 0.007);
        }

        // ---- gains, glided over the step ----
        Gains t;
        const float a = p.place - 0.5f, amt = clamp01 ((std::abs (a) - 0.03f) / 0.47f);
        t.mix = p.mix;
        // long tails pile up, so they sit a little further back
        const float wet = std::sin (amt * kPi * 0.5f) * (1.1f - 0.6f * p.decay);
        t.before = a < 0 ? wet : 0; t.after = a > 0 ? wet : 0;
        t.dryB = a < 0 ? 1.0f - ramp (0.5f, 1.0f, amt) : 1; t.dryA = a > 0 ? 1.0f - ramp (0.5f, 1.0f, amt) : 1;
        const float sq = p.squeeze * (0.25f + 0.75f * w);
        t.sat = p.saturate ? 1.0f : 0.0f;
        // drive against your playing level, and come back to it: louder harmonics, not a louder plugin
        const float push = 0.12f * std::pow (30.0f, sq);
        t.drive = push / ref; t.back = ref / push * std::sqrt (1.0f + push * push * 0.9f);
        const float level = std::max (std::sqrt (env), ref * 0.13f);
        const float wantComp = std::min (5.0f, std::pow (level / ref, -0.85f * sq)) * (1.0f - 0.12f * sq);
        comp += (wantComp - comp) * perStep (dt, wantComp < comp ? 0.006 : 0.14);
        t.squeeze = comp;
        const float nz = p.noise * w;
        t.hiss = ref * 0.16f * nz * clamp01 ((1.0f - p.noise) / 0.55f) * (p.noise < 0.02f ? 0.0f : 1.0f);
        t.click = p.noise > 0.35f ? w * (p.noise - 0.35f) / 0.65f : 0.0f;
        t.out = dbToGain (p.outputDb);
        const double open = 20000.0;
        const float lpf = (float) (open * std::pow (std::max (100.0, (double) p.lpHz) / open, (double) (0.25f + 0.75f * w)));
        const float hpf = 20.0f * std::pow (std::max (20.0f, p.hpHz) / 20.0f, 0.25f + 0.75f * w);
        t.lpOn = ramp (kLpOpen, 16500.0f, lpf) > 0 || lpf < kLpOpen ? clamp01 ((kLpOpen - lpf) / 2000.0f) : 0; t.hpOn = clamp01 ((hpf - kHpOpen) / 6.0f);
        lpNow = first ? lpf : lpNow * std::pow (lpf / lpNow, perStep (dt, 0.02)); hpNow = first ? hpf : hpNow * std::pow (hpf / hpNow, perStep (dt, 0.02));
        const double qa = 0.54 + 0.1 * p.resonance, qb = 1.31 + 4.2 * p.resonance * p.resonance;
        Biquad x;
        x.lowPass (sr, lpNow, qa); for (auto& c : lp) c[0].copyCoeffs (x);
        x.lowPass (sr, lpNow, qb); for (auto& c : lp) c[1].copyCoeffs (x);
        x.highPass (sr, hpNow, qa); for (auto& c : hp) c[0].copyCoeffs (x);
        x.highPass (sr, hpNow, qb); for (auto& c : hp) c[1].copyCoeffs (x);
        tapeGain += (dbToGain (p.gainDb) - tapeGain) * perStep (dt, 0.02);

        if (! started) { started = true; onG.snap (p.bypass ? 0.0f : 1.0f); }
        if (onG.g.target != (p.bypass ? 0.0f : 1.0f)) onG.to (p.bypass ? 0.0f : 1.0f, (int) (0.015 * sr));
        if (first) { g = t; first = false; }
        const float* tp = &t.mix; float *gp = &g.mix, *sp = &step.mix;
        for (size_t i = 0; i < sizeof (Gains) / sizeof (float); ++i) sp[i] = (tp[i] - gp[i]) * per;

        envK = perStep (1.0 / sr, 0.03); dcK = perStep (1.0 / sr, 0.02); hissK = onePole (sr, 5500); hissH = onePole (sr, 700);
        clickRate = t.click * 14.0f / (float) sr; xfStep = 1.0f / (float) (0.05 * sr);
        crushStep = (float) std::min (1.0, crushHz (p.knob[Crush][0]) / sr);
        if (p.knob[Crush][0] < 0.005f) crushStep = 1;
        crushQ = std::exp2 (std::min (20.0f, crushBits (p.knob[Crush][1])) - 1.0f);
        fadeKeep = 1.0f - 0.55f * p.knob[Erode][0];
        // worn tape sheds a little more treble every time round. Good tape doesn't
        const float worn = w * std::max (p.crinkle, std::sqrt (p.dropout * p.chance));
        shedK = worn < 0.02f ? 1.0f : onePole (sr, 19000.0 * std::pow (0.3, worn));
    }

    // mu-law steps: fine near silence, coarse when loud, like an old phone line
    float crushOne (float x) const
    {
        const float a = std::min (1.0f, std::abs (x)), c = std::round (std::log1p (255.0f * a) * 0.18033688f * crushQ) / crushQ;
        const float y = (std::exp (c * 5.5451774f) - 1.0f) / 255.0f;
        return x < 0 ? -y : y;
    }

    void run (const float* inL, const float* inR, float* outL, float* outR, int n, const EngineParams& p)
    {
        for (int i = 0; i < n; ++i)
        {
            if (count == 0) control (p);
            if (++count >= kStep) count = 0;
            wearG.next();
            { const float* sp = &step.mix; float* gp = &g.mix; for (size_t k = 0; k < sizeof (Gains) / sizeof (float); ++k) gp[k] += sp[k]; }

            const float sy = synth.process();
            float l = inL[i] + sy, r = inR[i] + sy, tl = 0, tr = 0;
            looper.process (l, r, tl, tr);
            l += tl; r += tr;
            dryLate[0].write (l); dryLate[1].write (r);
            const float dl = dryLate[0].at (align), dr = dryLate[1].at (align);
            const float trick = te.next(), on = onG.next();

            if (capturing && active == Erode) capturePush (l, r);
            if (active == Erode && ! capturing && cap.n > 0)
            {
                float a, b;
                cap.read (cap.u, 0, a, b);
                l += a * trick; r += b * trick;
            }
            // which way the reverb goes. There's one, so it's before or after, never both
            float wl = 0, wr = 0;
            const bool before = g.before > 1.0e-5f;
            if (before) { reverb.process (l * on, r * on, wl, wr); l = l * g.dryB + wl * g.before; r = r * g.dryB + wr * g.before; }

            env += (0.5f * (l * l + r * r) - env) * envK;

            // ---- squeeze or saturate ----
            compLate[0].write (l); compLate[1].write (r);
            float ql = compLate[0].at (align) * g.squeeze, qr = compLate[1].at (align) * g.squeeze;
            if (g.sat > 1.0e-4f)
            {
                const float bias = 0.12f;
                float in[2] = { l, r }, out[2];
                for (size_t c = 0; c < 2; ++c)
                {
                    float four[4];
                    os[c].up (in[c] * g.drive + bias, four);
                    for (float& v : four) v = clip[c].process (v);
                    const float y = os[c].down (four) * g.back;
                    dcY[c] += (y - dcY[c]) * dcK * 0.25f;
                    out[c] = y - dcY[c];
                }
                ql += (out[0] - ql) * g.sat; qr += (out[1] - qr) * g.sat;
            }
            reel.push (ql, qr);

            // ---- the reel ----
            delay[0] += delayStep[0]; delay[1] += delayStep[1];
            float motor = 1;
            if (phase == Slowing) { speed = std::max (0.0f, speed - stopStep); lag += 1.0 - speed; if (speed <= 0) { phase = Stopped; lag = 0; } motor = std::min (1.0f, speed * 9.0f); }
            else if (phase == Stopped) motor = 0;
            else if (phase == Starting)
            {
                speed += startStep; lag = std::min (lag + 1.0 - std::min (1.0f, speed), (double) reel.mask - 0.1 * sr);
                motor = std::min (1.0f, speed * 9.0f);
                if (speed >= 1) { speed = 1; phase = Run; oldLag = lag; lag = 0; xf = 1; }
            }
            else if (active == Fault && te.g.target > 0) { speed += (faultTo - speed) * faultK; lag = std::max (0.0, std::min (1.2 * sr, lag + 1.0 - speed)); }
            motor *= motor;
            float a, b, c, d;
            reel.read (delay[0] + lag, a, c); reel.read (delay[1] + lag, d, b);
            if (xf > 0)
            {
                // the reel is back at speed but behind you: slide across to now
                float e, f, h, k; reel.read (delay[0] + oldLag, e, f); reel.read (delay[1] + oldLag, h, k);
                const float m = Fade::shape (xf); a += (e - a) * m; b += (k - b) * m;
                xf = std::max (0.0f, xf - xfStep);
            }
            a *= motor; b *= motor;

            // ---- damage ----
            float* ab[2] = { &a, &b };
            for (size_t k = 0; k < 2; ++k)
            {
                auto& s = side[k];
                s.smooth += (s.gain * (1.0f - 0.96f * std::min (1.0f, s.crumple * 1.9f)) - s.smooth) * 0.012f;
                const float dull = std::min (0.93f, s.dull * 0.9f + s.crumple * 0.7f);
                s.z += (*ab[k] - s.z) * (1.0f - dull);
                *ab[k] = s.z * s.smooth;
            }
            const float n0 = rng.bi(), n1 = rng.bi();
            hissLp[0] += (n0 - hissLp[0]) * hissK; hissLp[1] += (n1 - hissLp[1]) * hissK;
            hissLp[2] += (hissLp[0] - hissLp[2]) * hissH; hissLp[3] += (hissLp[1] - hissLp[3]) * hissH;
            if (rng.uni() < clickRate) { const float v = rng.uni(), s = ref * (0.5f + 5.0f * v * v * v * v); clickAmp[0] = s * (0.4f + 0.6f * rng.uni()) * (rng.uni() < 0.5f ? -1.0f : 1.0f); clickAmp[1] = s * (0.4f + 0.6f * rng.uni()) * (clickAmp[0] < 0 ? -1.0f : 1.0f); }
            clickLp[0] += (clickAmp[0] - clickLp[0]) * 0.35f; clickLp[1] += (clickAmp[1] - clickLp[1]) * 0.35f;
            clickAmp[0] *= 0.86f; clickAmp[1] *= 0.86f;
            a += (hissLp[0] - hissLp[2]) * g.hiss * 3.0f + clickLp[0]; b += (hissLp[1] - hissLp[3]) * g.hiss * 3.0f + clickLp[1];

            // ---- filters. Fully open means out of the way ----
            for (size_t k = 0; k < 2; ++k)
            {
                float& x = *ab[k];
                const float hx = hp[k][1].process (hp[k][0].process (x)); x += (hx - x) * g.hpOn;
                const float lx = lp[k][1].process (lp[k][0].process (x)); x += (lx - x) * g.lpOn;
                x *= tapeGain;
            }

            // Erode writes the worn sound back over the loop it came from
            if (active == Erode && ! capturing && cap.n > 0)
            {
                const double late = align + 0.5 * (delay[0] + delay[1]);
                const double q = cap.u - erodeSp * late;
                if (trick > 0.99f && te.g.target > 0)
                {
                    const float pk = std::max (std::abs (a), std::abs (b));
                    erodePk = std::max (pk, erodePk * 0.99995f);
                    const float k = fadeKeep * std::min (1.0f, 0.7f / std::max (0.001f, erodePk));
                    shed[0] += (a - shed[0]) * shedK; shed[1] += (b - shed[1]) * shedK;
                    cap.write (q, shed[0] * k, shed[1] * k, [] (float& x, float y) { x = softCeiling (y); });
                }
                else cap.lastQ = q;
                cap.u += erodeSp;
            }

            // ---- tricks after the tape ----
            past.push (a, b);
            if (active == Halo && capturing) capturePush (a, b);
            else if (active == Halo && cap.n > 0)
            {
                float hl = 0, hr = 0;
                for (size_t k = 0; k < 4; ++k)
                {
                    float x, y; cap.read (head[k], rateLv[k], x, y); head[k] += rate[k];
                    const float pan = k == 0 || k == 3 ? 0.8f : 0.4f;
                    hl += x * pan; hr += y * (1.2f - pan);
                }
                a += hl * haloGain * trick; b += hr * haloGain * trick;
            }
            else if (active == Stutter && cap.n > 0)
            {
                if (p.stutterFollows)
                {
                    const float m = std::abs (l) + std::abs (r);
                    fast += (m - fast) * 0.01f; slow += (m - slow) * 0.0004f;
                    if (++sinceHit > (int) (0.12 * sr) && fast > slow * 2.2f && fast > ref * 0.6f) { sinceHit = 0; regrab = (int) (0.09 * sr); }
                    if (regrab > 0 && --regrab == 0) grabStutter (p);
                }
                float x, y; cap.read (cap.u, 0, x, y); cap.u += 1;
                const bool wrapped = cap.wrap ((long long) cap.u) == 0;
                if (wrapped && p.knob[Stutter][0] > 0.85f && rng.uni() < 0.5f) grabStutter (p);
                const float m = p.knob[Stutter][1] * trick; a += (x - a) * m; b += (y - b) * m;
            }
            else if (active == Crush)
            {
                crushPos += crushStep;
                if (crushPos >= 1) { crushPos -= std::floor (crushPos); crushL = crushOne (a); crushR = crushOne (b); }
                a += (crushL - a) * trick; b += (crushR - b) * trick;
            }
            else if (active == SmearTrick) { float x, y; smear.process (a, b, x, y); a += (x - a) * trick; b += (y - b) * trick; }

            if (active != SmearTrick) smear.feed (a, b);

            float tailL = 0, tailR = 0;
            if (! before)
            {
                reverb.process (a * on, b * on, wl, wr);
                a *= g.dryA; b *= g.dryA; tailL = wl * g.after; tailR = wr * g.after;
            }
            // Mix, then on or off. The reverb's tail rings on when you switch off
            a = dl + (a - dl) * g.mix; b = dr + (b - dr) * g.mix;
            a = dl + (a - dl) * on + tailL * g.mix; b = dr + (b - dr) * on + tailR * g.mix;
            a *= g.out; b *= g.out;
            // the ceiling only watches the effect: switched off, your sound is never touched
            outL[i] = a + (softCeiling (a) - a) * on; outR[i] = b + (softCeiling (b) - b) * on;
            peakOut = std::max (peakOut, std::abs (outL[i]));
        }
    }
    inline void capturePush (float a, float b) { if (capCount < cap.room()) { cap.l[(size_t) capCount] = a; cap.r[(size_t) capCount] = b; ++capCount; } }

    double sr = 0;
    Rng rng;
    Reverb reverb;
    Smear smear;
    Ring reel, past;
    Loop cap;
    std::vector<float> preL, preR;
    std::array<Line, 2> dryLate, compLate;
    std::array<Oversampler4, 2> os;
    std::array<Clipper, 2> clip;
    std::array<std::array<Biquad, 2>, 2> lp, hp;
    struct SideX : Side { float smooth = 1; };
    std::array<SideX, 2> side;
    std::array<Event, kMaxEvents> events {};
    int nEvents = 0, count = 0, align = 6;
    long long now = 0, lastEvent = -1000000;
    Glide wearG;
    float wearS = 1, lastWear = -1;
    float ref = 0.08f, env = 0, heardFor = 0, quietFor = 0, comp = 1, envK = 0.001f, dcK = 0.001f;
    bool heard = false, started = false, first = true;
    std::array<float, 2> dcY {}, delay {}, delayStep {};
    float wowA = 0, wowB = 0, wowC = 0, wowD = 0, wowT = 0, wowJit = 0.5f, wowNow = 0, flPh = 0, flPh2 = 0, flRand = 0, baseNow = 0;
    Phase phase = Run;
    double lag = 0, oldLag = 0;
    float speed = 1, xf = 0, xfStep = 0.0004f, stopStep = 0.001f, startStep = 0.001f, faultTo = 1, nextFault = 0, faultK = 0.0009f;
    int active = -1, capCount = 0, sinceHit = 0, regrab = 0;
    bool wasEngaged = false, restart = false, capturing = false;
    Fade te, onG;
    std::array<double, 4> head {};
    std::array<float, 4> rate { 1, 1, 1, 1 };
    std::array<int, 4> rateLv {};
    float haloGain = 0.7f, haloDir = 1, erodeSp = 1, erodePk = 0.1f, fadeKeep = 1, shedK = 1;
    std::array<float, 2> shed {};
    float crushPos = 1, crushL = 0, crushR = 0, crushStep = 1, crushQ = 32768, fast = 0, slow = 0;
    std::array<float, 4> hissLp {};
    std::array<float, 2> clickAmp {}, clickLp {};
    float hissK = 0.5f, hissH = 0.1f, clickRate = 0, lpNow = 20000, hpNow = 20, tapeGain = 1, peakOut = 0;
    Gains g, step;
};
} // namespace un
