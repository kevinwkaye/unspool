// Offline engine test, no JUCE: levels, clicks, wobble in cents, each trick, loops, the synth, the
// endless reverb, stability and CPU. Writes test-results.md. A failed check fails the build.
#define _USE_MATH_DEFINES
#include "UnspoolEngine.h"
#include "../Source/Presets.h"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <memory>
#include <sstream>
#include <string>

using namespace un;
using Buf = std::vector<float>;
static int failures = 0;
static std::ostringstream md;
static const double sr = 48000;

static void check (const char* what, bool ok, const char* fmt, double a = 0, double b = 0, double c = 0)
{
    char t[256]; std::snprintf (t, sizeof t, fmt, a, b, c);
    std::printf ("%s  %-46s %s\n", ok ? "ok  " : "FAIL", what, t);
    md << "| " << what << " | " << t << " | " << (ok ? "pass" : "**FAIL**") << " |\n";
    if (! ok) ++failures;
}
static size_t S (double s) { return (size_t) (s * sr); }
static double db (double v) { return 20.0 * std::log10 (std::max (v, 1e-12)); }
static double rms (const Buf& x, double a, double b) { double s = 0; size_t i = S (a), e = std::min (x.size(), S (b)); const size_t n = e - i; for (; i < e; ++i) s += (double) x[i] * x[i]; return std::sqrt (s / (double) n); }
static double peak (const Buf& x) { double p = 0; for (float v : x) p = std::max (p, (double) std::abs (v)); return p; }
static bool finite (const Buf& x) { for (float v : x) if (! std::isfinite (v)) return false; return true; }
static double tone (const Buf& x, double at, double len, double f)
{
    double re = 0, im = 0, w = 0; const size_t a = S (at), n = S (len);
    for (size_t i = 0; i < n; ++i) { const double h = 0.5 - 0.5 * std::cos (2 * M_PI * (double) i / (double) n), p = 2 * M_PI * f * (double) i / sr; re += h * x[a + i] * std::cos (p); im += h * x[a + i] * std::sin (p); w += h; }
    return 2 * std::sqrt (re * re + im * im) / w;
}
// the pitch of a steady tone over time, from its phase, in cents against f
static void pitch (const Buf& x, double a, double b, double f, double& worst, double& mean)
{
    const size_t hop = 480, n = 1920; double last = 0; bool have = false; worst = 0; double sum = 0; int k = 0;
    for (size_t i = S (a); i + n < S (b); i += hop)
    {
        double re = 0, im = 0; for (size_t j = 0; j < n; ++j) { const double h = 0.5 - 0.5 * std::cos (2 * M_PI * (double) j / n), p = 2 * M_PI * f * (double) (i + j) / sr; re += h * x[i + j] * std::cos (p); im -= h * x[i + j] * std::sin (p); }
        const double ph = std::atan2 (im, re);
        if (have) { double d = ph - last; d -= 2 * M_PI * std::round (d / (2 * M_PI)); const double c = 1200 * std::log2 (1 + d * sr / (hop * 2 * M_PI * f)); worst = std::max (worst, std::abs (c)); sum += c; ++k; }
        last = ph; have = true;
    }
    mean = k ? sum / k : 0;
}
static double corner (const Buf& x, double a, double b) { double m = 0; for (size_t i = S (a) + 2; i < std::min (x.size(), S (b)); ++i) m = std::max (m, (double) std::abs (x[i] - 2 * x[i - 1] + x[i - 2])); return m; }

static Buf guitar (double secs, double level, double rate = sr)
{
    static const double chords[4][3] = { { 110, 164.8, 220 }, { 130.8, 196, 261.6 }, { 98, 146.8, 196 }, { 146.8, 220, 293.7 } };
    Buf x ((size_t) (secs * rate));
    for (size_t i = 0; i < x.size(); ++i)
    {
        const double t = (double) i / rate, tt = std::fmod (t, 0.75); const int k = (int) (t / 0.75) % 4; double v = 0;
        for (double f : chords[k]) for (int h = 1; h < 9; ++h) v += std::sin (2 * M_PI * f * h * tt) / h * std::exp (-tt * (0.8 + 0.5 * h));
        x[i] = (float) (level * v * std::min (1.0, tt * 500) * std::min (1.0, (0.75 - tt) * 200));
    }
    return x;
}
static Buf sine (double secs, double f, double level) { Buf x (S (secs)); for (size_t i = 0; i < x.size(); ++i) x[i] = (float) (level * std::sin (2 * M_PI * f * (double) i / sr) * std::min (1.0, (double) i / 2400)); return x; }

struct Out { Buf l, r; double cpu = 0; };
using Move = std::function<void (double, EngineParams&, Engine&)>;
static Out render (const Buf& in, EngineParams p, const Move& move = {}, int block = 128, double rate = sr)
{
    auto e = std::make_unique<Engine>(); e->prepare (rate);
    Out o { in, in, 0 };
    const auto t0 = std::chrono::steady_clock::now();
    for (size_t i = 0; i < in.size(); i += (size_t) block)
    {
        const int n = (int) std::min ((size_t) block, in.size() - i);
        if (move) move ((double) i / rate, p, *e);
        e->process (&o.l[i], &o.r[i], &o.l[i], &o.r[i], n, p);
    }
    o.cpu = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count() / ((double) in.size() / rate) * 100;
    return o;
}
// a machine with nothing wrong with it
static EngineParams clean() { EngineParams p; p.lpHz = 20000; p.hpHz = 20; p.squeeze = 0; p.saturate = 0; p.wow = p.flutter = p.dropout = p.chance = p.crinkle = p.noise = 0; p.place = 0.5f; return p; }
static EngineParams with (int trick, float a, float b) { auto p = clean(); p.trick = trick; p.knob[(size_t) trick] = { a, b }; return p; }
static Move engage (double from, double to, double captureUntil = 0) { return [=] (double t, EngineParams& p, Engine&) { p.engaged = t >= from && t < to; p.capture = p.engaged && t < captureUntil; }; }

static EngineParams preset (const presets::Preset& ps)
{
    EngineParams p; std::array<float, 2>* k = p.knob.data();
    for (auto& s : ps.sets)
    {
        auto is = [&] (const char* id) { return ! std::strcmp (s.id, id); };
        const std::pair<const char*, float*> f[] = { { "mix", &p.mix }, { "lp", &p.lpHz }, { "hp", &p.hpHz }, { "squeeze", &p.squeeze }, { "wow", &p.wow }, { "wowspeed", &p.wowSpeed }, { "flutter", &p.flutter }, { "flutterspeed", &p.flutterSpeed },
            { "dropout", &p.dropout }, { "chance", &p.chance }, { "crinkle", &p.crinkle }, { "noise", &p.noise }, { "place", &p.place }, { "decay", &p.decay }, { "resonance", &p.resonance }, { "gain", &p.gainDb }, { "output", &p.outputDb },
            { "haloa", &k[0][0] }, { "halob", &k[0][1] }, { "stopa", &k[1][0] }, { "stopb", &k[1][1] }, { "faulta", &k[2][0] }, { "faultb", &k[2][1] }, { "stuttera", &k[3][0] }, { "stutterb", &k[3][1] }, { "crusha", &k[4][0] }, { "crushb", &k[4][1] }, { "erodea", &k[5][0] }, { "erodeb", &k[5][1] }, { "smeara", &k[6][0] }, { "smearb", &k[6][1] } };
        bool found = false;
        for (auto& q : f) if (is (q.first)) { *q.second = s.v; found = true; }
        if (is ("saturate")) { p.saturate = (int) s.v; found = true; }
        if (is ("trick")) { p.trick = (int) s.v; found = true; }
        if (! found) { std::printf ("unknown preset id %s\n", s.id); ++failures; }
    }
    return p;
}

int main()
{
    md << "# Unspool engine results\n\n| Check | Measured | Result |\n| --- | --- | --- |\n";
    const Buf in = guitar (9, 0.1);
    const double inRms = rms (in, 3, 9);
    double w, m;

    // ---- a machine in good order ----
    { auto o = render (in, clean()); double d = 0; for (size_t i = 6; i < in.size(); ++i) d = std::max (d, (double) std::abs (o.l[i] - in[i - 6])); check ("Nothing wrong with it: your sound untouched", d < 1e-3, "biggest difference %.1f dBFS", db (d)); }
    { EngineParams p; p.bypass = true; auto o = render (in, p); double d = 0; for (size_t i = 6; i < in.size(); ++i) d = std::max (d, (double) std::abs (o.l[i] - in[i - 6])); check ("Off: your sound untouched", d < 1e-5, "biggest difference %.1f dBFS", db (d)); }
    { Buf none (S (4)); auto o = render (none, clean()); check ("Silence in, silence out", peak (o.l) < 1e-6, "%.0f dBFS", db (peak (o.l))); }
    { auto p = clean(); p.mix = 0.5f; auto o = render (sine (3, 3000, 0.1), p); check ("Half mix on still tape doesn't cancel", std::abs (db (rms (o.l, 1, 3) / (0.1 / std::sqrt (2)))) < 0.3, "%.2f dB at 3 kHz", db (rms (o.l, 1, 3) / (0.1 / std::sqrt (2)))); }
    for (int s = 0; s < 2; ++s)
    {
        double lo = 99, hi = -99, l2 = 99, h2 = -99;
        for (float q : { 0.0f, 0.3f, 0.6f, 1.0f }) { auto p = clean(); p.saturate = s; p.squeeze = q; auto o = render (in, p); const double v = db (rms (o.l, 3, 9) / inRms); lo = std::min (lo, v); hi = std::max (hi, v); auto o2 = render (guitar (9, 0.025), p); const double v2 = db (rms (o2.l, 3, 9) / rms (guitar (9, 0.025), 3, 9)); l2 = std::min (l2, v2); h2 = std::max (h2, v2); }
        check (s ? "Saturate keeps its level" : "Squeeze keeps its level", lo > -3 && hi < 4 && l2 > -3 && h2 < 4, "%.1f to %.1f dB, quiet guitar up to %.1f", lo, hi, h2);
    }
    { auto p = clean(); p.saturate = 1; p.squeeze = 1; auto o = render (sine (3, 5000, 0.2), p); double al = 0; for (double f : { 2000.0, 3000.0, 7000.0, 8000.0, 13000.0, 1000.0 }) al = std::max (al, tone (o.l, 1, 2, f)); check ("Saturation aliasing", db (al / tone (o.l, 1, 2, 5000)) < -60, "%.0f dB under a 5 kHz tone", db (al / tone (o.l, 1, 2, 5000))); }

    // ---- wobble ----
    { auto p = clean(); pitch (render (sine (12, 440, 0.1), p).l, 1, 12, 440, w, m); check ("No wobble when it's off", w < 0.1, "%.3f cents", w); }
    { double c[3]; int k = 0; for (float d : { 0.3f, 0.6f, 1.0f }) { auto p = clean(); p.wow = d; p.wowSpeed = 0.4f; pitch (render (sine (25, 440, 0.1), p).l, 1, 25, 440, c[k++], m); } check ("Wow grows with its knob", c[0] > 3 && c[1] > c[0] * 1.5 && c[2] > c[1] * 1.3 && c[2] < 260, "worst %.0f, %.0f, %.0f cents", c[0], c[1], c[2]); }
    { double c[2]; int k = 0; for (float d : { 0.4f, 1.0f }) { auto p = clean(); p.flutter = d; pitch (render (sine (12, 440, 0.1), p).l, 1, 12, 440, c[k++], m); } check ("Flutter grows with its knob", c[0] > 2 && c[1] > c[0] * 1.8 && c[1] < 140, "worst %.0f and %.0f cents", c[0], c[1]); }
    { EngineParams p = clean(); p.wow = p.flutter = 1; p.wear = 0; pitch (render (sine (8, 440, 0.1), p).l, 1, 8, 440, w, m); check ("Wear at the heel takes the wobble away", w < 0.2, "%.2f cents", w); }

    // ---- damage ----
    {
        auto p = clean(); p.dropout = 1; p.chance = 0.6f; auto o = render (sine (20, 300, 0.1), p); int low = 0, apart = 0, n = 0;
        for (double t = 1; t < 19.9; t += 0.02) { const double a = rms (o.l, t, t + 0.02), b = rms (o.r, t, t + 0.02); ++n; if (a < 0.035) ++low; if (std::abs (db (a / b)) > 6) ++apart; }
        check ("Dropouts come and go, each side by itself", low > n / 50 && low < n * 6 / 10 && apart > n / 40, "down %.0f%% of the time, sides differ %.0f%%", 100.0 * low / n, 100.0 * apart / n);
        check ("Dropouts don't click", corner (o.l, 1, 20) < 0.1 * std::pow (2 * M_PI * 300 / sr, 2) * 4, "%.1f times the tone's own curve", corner (o.l, 1, 20) / (0.1 * std::pow (2 * M_PI * 300 / sr, 2)));
        p = clean(); p.crinkle = 1; auto c = render (sine (20, 300, 0.1), p); int dips = 0; bool dn = false; for (double t = 1; t < 19.9; t += 0.004) { const bool q = rms (c.l, t, t + 0.004) < 0.03; if (q && ! dn) ++dips; dn = q; }
        check ("Crinkle nicks the sound", dips > 20, "%.0f nicks in 19 s", dips);
        Buf none (S (6)); p = clean(); double h[3]; int k = 0; for (float q : { 0.15f, 0.4f, 1.0f }) { p.noise = q; h[k++] = db (rms (render (none, p).l, 1, 6)); }
        check ("Noise: hiss first, then clicks", h[0] > -75 && h[1] > h[0] && h[2] > -75 && h[1] < -38, "%.0f, %.0f, %.0f dBFS", h[0], h[1], h[2]);
    }

    // ---- the tricks ----
    const char* names[kTricks] = { "Halo", "Stop", "Fault", "Stutter", "Crush", "Erode", "Smear" };
    {
        auto p = with (Stop, 0.5f, 0.5f); const Buf x = sine (8, 440, 0.1); auto o = render (x, p, engage (2, 5));
        check ("Stop reaches silence and comes back", db (rms (o.l, 3.2, 4.8)) < -100 && std::abs (db (rms (o.l, 6.5, 8) / (0.1 / std::sqrt (2)))) < 0.3, "%.0f dBFS stopped, %.1f dB after", db (rms (o.l, 3.2, 4.8)), db (rms (o.l, 6.5, 8) / (0.1 / std::sqrt (2))));
        pitch (o.l, 2.35, 2.6, 330, w, m); check ("The pitch falls on the way down", tone (o.l, 2.45, 0.1, 220) > tone (o.l, 2.45, 0.1, 440), "%.0f dB at half speed against %.0f at full", db (tone (o.l, 2.45, 0.1, 220)), db (tone (o.l, 2.45, 0.1, 440)));
        pitch (o.l, 6.5, 8, 440, w, m); check ("Back in tune afterwards", w < 0.5, "%.2f cents", w);
        auto big = render (sine (24, 440, 0.1), with (Stop, 1, 1), engage (1, 12)); check ("Ten second stop and start", finite (big.l) && db (rms (big.l, 23, 24) / (0.1 / std::sqrt (2))) > -0.5, "%.1f dB at the end", db (rms (big.l, 23, 24) / (0.1 / std::sqrt (2))));
    }
    {
        const Buf x = sine (10, 440, 0.1); auto o = render (x, with (Fault, 0.8f, 0.7f), engage (1, 8)); pitch (o.l, 1.2, 7.8, 440, w, m);
        check ("Fault lurches, then lets go", w > 100 && std::abs (db (rms (o.l, 9, 10) / rms (x, 9, 10))) < 0.3, "worst %.0f cents", w);
    }
    {
        // one 0.5 s beat, held while the input moves to another note
        Buf x (S (6)); for (size_t i = 0; i < x.size(); ++i) x[i] = (float) (0.1 * std::sin (2 * M_PI * ((double) i / sr < 2 ? 440 : 660) * (double) i / sr));
        auto o = render (x, with (Stutter, 0, 1), engage (2, 4)); check ("Stutter holds the moment before", tone (o.l, 2.5, 1, 440) > 0.08 && tone (o.l, 2.5, 1, 660) < 0.01 && tone (o.l, 4.5, 1, 660) > 0.08, "%.0f dB held, %.0f dB new", db (tone (o.l, 2.5, 1, 440)), db (tone (o.l, 2.5, 1, 660)));
        const double q = 0.1 * std::pow (2 * M_PI * 660 / sr, 2); check ("Its seams don't click", corner (o.l, 2.05, 3.95) < q * 3, "%.1f times the tone's own curve", corner (o.l, 2.05, 3.95) / q);
    }
    {
        auto o = render (sine (4, 440, 0.2), with (Crush, 1, 1), engage (1, 4)); int same = 0; for (size_t i = S (2); i < S (3); ++i) if (std::abs (o.l[i] - o.l[i - 1]) < 1e-6f) ++same;
        check ("Crush all the way is 100 samples a second", same > (int) (0.99 * sr), "%.0f steps", sr - same);
        const Buf x = sine (4, 440, 0.2); auto z = render (x, with (Crush, 0, 0), engage (1, 4)); double d = 0; for (size_t i = S (2); i < S (3); ++i) d = std::max (d, (double) std::abs (z.l[i] - x[i - 6])); check ("Crush at nothing is clean", d < 0.002, "%.0f dBFS different", db (d));
    }
    {
        Buf x = sine (10, 220, 0.1); for (size_t i = S (3); i < x.size(); ++i) x[i] *= (float) std::max (0.0, 1 - ((double) (i - S (3)) / 480));
        auto o = render (x, with (Halo, 0.45f, 0.6f), engage (1, 8, 2.5)); const double lo = tone (o.l, 5, 2, 110), hi = tone (o.l, 5, 2, 440), un = tone (o.l, 5, 2, 220);
        check ("Halo holds a chord", lo > 0.01 && hi > 0.01 && un > 0.01, "%.0f, %.0f, %.0f dB for low octave, note, high octave", db (lo), db (un), db (hi));
        check ("Halo lets go", db (rms (o.l, 9, 10)) < -80, "%.0f dBFS", db (rms (o.l, 9, 10)));
        auto grab = render (x, with (Halo, 0.1f, 0.6f), engage (2, 8)); check ("Halo without a recording takes what you just played", rms (grab.l, 5, 7) > 0.02, "%.0f dBFS", db (rms (grab.l, 5, 7)));
    }
    {
        Buf x = guitar (40, 0.12); for (size_t i = S (3); i < x.size(); ++i) x[i] = 0;
        auto p = with (Erode, 0, 1); auto o = render (x, p, engage (0.75, 39, 3.0)); const double e0 = db (rms (o.l, 6, 10.5)), e1 = db (rms (o.l, 30, 34.5));
        check ("Erode on a good machine holds", std::abs (e0 - e1) < 2 && e0 > -40, "%.1f dB, then %.1f after ten passes", e0, e1);
        p = with (Erode, 0.4f, 1); auto f = render (x, p, engage (0.75, 39, 3.0)); check ("Fade wears it away", db (rms (f.l, 30, 34.5)) < e0 - 12, "%.0f dB, from %.0f", db (rms (f.l, 30, 34.5)), e0);
        p = EngineParams(); p.trick = Erode; p.knob[Erode] = { 0, 1 }; p.wow = 0.6f; p.chance = 0.6f; p.dropout = 0.7f; p.lpHz = 5000; p.noise = 0; p.place = 0.5f; auto d = render (x, p, engage (0.75, 39, 3.0));
        auto top = [&] (double a) { double hi = 0; float z = 0; const size_t n = S (4.5); for (size_t i = 0; i < n; ++i) { const float v = d.l[S (a) + i]; hi += std::pow (v - z, 2); z = v; } return std::sqrt (hi / (double) n) / rms (d.l, a, a + 4.5); };
        check ("Worn tape gets duller every pass", top (30) < top (4) * 0.82 && finite (d.l), "brightness %.3f, then %.3f", top (4), top (30));
        p.place = 0.1f; p.decay = 1; p.squeeze = 1; auto r = render (x, p, engage (0.75, 39, 3.0)); check ("Erode into an endless reverb can't run away", finite (r.l) && peak (r.l) < 0.9, "peak %.2f", peak (r.l));
        for (float s : { 0.0f, 0.3f, 0.7f }) { auto q = render (x, with (Erode, 0, s), engage (0.75, 39, 3.0)); if (! finite (q.l) || rms (q.l, 30, 34) < 0.003) check ("Erode backwards and slow", false, "speed knob %.1f went quiet", s); }
    }
    {
        const Buf x = sine (6, 220, 0.1); auto z = render (x, with (SmearTrick, 0, 0), engage (1, 6)); check ("Smear at nothing keeps the level", std::abs (db (rms (z.l, 2, 6) / rms (x, 2, 6))) < 0.5, "%.2f dB", db (rms (z.l, 2, 6) / rms (x, 2, 6)));
        for (bool hifi : { false, true })
        {
            Buf y = x; for (size_t i = S (3); i < y.size(); ++i) y[i] = 0; auto p = with (SmearTrick, 0, 1); p.smearHifi = hifi;
            auto o = render (y, p, [] (double t, EngineParams& q, Engine&) { q.engaged = t > 1; q.knob[SmearTrick][1] = t > 2.5 ? 1.0f : 0.5f; });
            double pw, pm; pitch (o.l, 4, 5.9, 220, pw, pm); const double pure = db (tone (o.l, 4, 1.9, 220) / std::sqrt (2) / std::max (1e-9, std::sqrt (std::max (1e-18, std::pow (rms (o.l, 4, 5.9), 2) - std::pow (tone (o.l, 4, 1.9, 220), 2) / 2))));
            check (hifi ? "Smear freezes a note in tune, hi-fi" : "Smear freezes a note in tune, lo-fi", std::abs (pm) < 3 && rms (o.l, 4, 5.9) > 0.03 && pure > 15, "%.1f cents out, %.0f dB pure, %.0f dBFS", pm, pure, db (rms (o.l, 4, 5.9)));
        }
        auto lost = render (in, with (SmearTrick, 1, 0), engage (1, 9)); check ("Smear loses data", rms (lost.l, 3, 9) < inRms && rms (lost.l, 3, 9) > inRms * 0.1, "%.1f dB", db (rms (lost.l, 3, 9) / inRms));
    }
    for (int t = 0; t < kTricks; ++t)
    {
        auto p = clean(); p.trick = t; if (t == SmearTrick) p.knob[SmearTrick] = { 0, 0.5f }; auto o = render (sine (6, 300, 0.1), p, [] (double s, EngineParams& q, Engine&) { q.engaged = std::fmod (s, 1.0) > 0.5; });
        if (t == Crush) continue;   // steps are the point
        const double q = 0.1 * std::pow (2 * M_PI * 300 / sr, 2), c = corner (o.l, 0.6, 6);
        char nm[64]; std::snprintf (nm, 64, "%s goes in and out without a click", names[t]); check (nm, finite (o.l) && c < q * (t == Halo ? 24 : 7), "%.1f times the tone's own curve", c / q);
    }

    // ---- the looper ----
    {
        // 2 s of a tone that fits, then silence: it must repeat exactly
        Buf x = sine (12, 220, 0.1); for (size_t i = S (3); i < x.size(); ++i) x[i] *= (float) std::max (0.0, 1 - (double) (i - S (3)) / 480);
        auto rec = [] (double a, double b) { return [=] (double t, EngineParams& p, Engine&) { p.record = t >= a && t < b; }; };
        auto o = render (x, clean(), rec (1, 3)); check ("A loop comes back at the level it went in", std::abs (db (rms (o.l, 5, 9) / (0.1 / std::sqrt (2)))) < 0.3, "%.2f dB", db (rms (o.l, 5, 9) / (0.1 / std::sqrt (2))));
        const double q = 0.1 * std::pow (2 * M_PI * 220 / sr, 2); check ("The join doesn't click", corner (o.l, 4, 12) < q * 2, "%.1f times the tone's own curve", corner (o.l, 4, 12) / q);
        struct Case { const char* n; float s; int sc; bool back; double f; };
        for (auto& c : { Case { "Octave down", -1, 4, false, 110 }, { "Octave up", 1, 4, false, 440 }, { "Up a fifth", 0.5f, 3, false, 329.63 }, { "Backwards", 0, 1, true, 220 } })
        {
            auto p = clean(); p.tracks[0] = { c.s, c.sc, c.back, 0.8f }; auto v = render (x, p, rec (1, 3)); check (c.n, tone (v.l, 6, 0.9, c.f) > 0.07, "%.1f dB at %.0f Hz", db (tone (v.l, 6, 0.9, c.f)), c.f);
        }
        Buf hi = sine (12, 15000, 0.1); for (size_t i = S (3); i < hi.size(); ++i) hi[i] = 0; auto p = clean(); p.tracks[0].speed = 1; auto v = render (hi, p, rec (1, 3)); check ("Double speed doesn't alias", db (rms (v.l, 6, 10) / 0.0707) < -50, "%.0f dB", db (rms (v.l, 6, 10) / 0.0707));
        p = clean(); p.loopSync = 1; int len = 0; render (x, p, [&] (double t, EngineParams& e, Engine& g) { e.record = t >= 1 && t < 2.93; len = g.looper.track (0).n; }); check ("Beat sync tidies the length", len == (int) S (2), "%.4f s from a 1.93 s press at 120", len / sr);
        auto dub = render (x, clean(), [] (double t, EngineParams& e, Engine&) { e.record = (t >= 1 && t < 2) || (t >= 2.2 && t < 2.9); }); check ("Overdub adds", rms (dub.l, 5, 9) > rms (o.l, 5, 9) * 1.1, "%.1f dB over one layer", db (rms (dub.l, 5, 9) / rms (o.l, 5, 9)));
        auto slip = render (x, clean(), rec (1, 1.1)); check ("A slip of the foot leaves nothing", rms (slip.l, 5, 9) < 1e-6, "%.0f dBFS", db (rms (slip.l, 5, 9)));
        auto cl = render (x, clean(), [] (double t, EngineParams& e, Engine& g) { e.record = t >= 1 && t < 3; if (t > 6 && t < 6.01) g.looper.clear (0); }); check ("Clear clears, quietly", rms (cl.l, 7, 9) < 1e-6 && corner (cl.l, 5.9, 6.3) < q * 3, "%.0f dBFS", db (rms (cl.l, 7, 9)));
        auto four = render (in, clean(), [] (double t, EngineParams& e, Engine&) { e.track = std::min (3, (int) (t / 1.5)); e.record = t < 6 && std::fmod (t, 1.5) < 1.1; e.tracks[1].speed = 1; e.tracks[2].back = true; e.tracks[3].speed = -1; }); check ("Four tracks at once", finite (four.l) && peak (four.l) < 0.95, "peak %.2f", peak (four.l));
    }

    // ---- synth and reverb ----
    {
        Buf none (S (6)); auto o = render (none, clean(), [] (double t, EngineParams&, Engine& e) { if (t >= 1 && t < 1.002) { e.synth.noteOn (57, 0.8f); } if (t >= 3 && t < 3.002) e.synth.noteOff (57); });
        pitch (o.l, 1.5, 2.9, 220, w, m); check ("The synth is in tune and lets go", w < 0.5 && rms (o.l, 1.5, 2.9) > 0.02 && rms (o.l, 5, 6) < 1e-6, "%.2f cents, %.0f dBFS", w, db (rms (o.l, 1.5, 2.9)));
        const double q = std::sqrt (2) * rms (o.l, 1.5, 2.9) * std::pow (2 * M_PI * 220 / sr, 2); check ("Synth notes don't click", corner (o.l, 0.9, 5) < q * 3, "%.1f times the tone's own curve", corner (o.l, 0.9, 5) / q);
        auto t60 = [&] (float d) { auto p = clean(); p.place = 1; p.decay = d; Buf x (S (14)); for (size_t i = 0; i < S (0.4); ++i) x[i] = (float) (0.3 * std::sin (2 * M_PI * 440 * (double) i / sr) * std::sin (M_PI * (double) i / S (0.4))); auto z = render (x, p); const double a = db (rms (z.l, 1, 1.4)), b = db (rms (z.l, 2, 2.4)); return -60 / (b - a); };
        const double r = t60 (0.5f); check ("Decay is what the knob says", std::abs (r / reverbSeconds (0.5f) - 1) < 0.25, "%.1f s, knob says %.1f", r, reverbSeconds (0.5f));
        for (float pl : { 0.0f, 1.0f }) { auto p = clean(); p.place = pl; p.decay = 1; Buf x = guitar (60, 0.3); for (size_t i = S (40); i < x.size(); ++i) x[i] = 0; auto z = render (x, p); const double a = db (rms (z.l, 42, 44)), b = db (rms (z.l, 58, 60)); check (pl > 0.5f ? "Endless reverb after: rings on, never runs away" : "Endless reverb before: rings on, never runs away", peak (z.l) < 0.9 && std::abs (a - b) < 5 && a > -40, "%.1f dB, %.1f dB 16 s later", a, b); }
        { float prev = -1, jump = 0; int cc = -1; auto p = clean(); p.wear = 0; render (in, p, [&] (double t, EngineParams&, Engine& e) { const int v = std::min (127, (int) (t * 32) * 4); if (v != cc) { cc = v; e.wearCc ((float) v / 127.0f, 0); } if (t > 0.1 && t < 0.95) { if (prev >= 0) jump = std::max (jump, std::abs (e.wearNow() - prev)); prev = e.wearNow(); } }, 32); check ("Expression has no staircase", jump < 0.006f, "biggest step %.4f", jump); }
    }

    md << "\n| Preset | Heel | Toe | Trick in | Peak |\n| --- | --- | --- | --- | --- |\n";
    bool ok = true;
    for (auto& ps : presets::all())
    {
        double v[3], pk = 0;
        for (int c = 0; c < 3; ++c) { auto p = preset (ps); p.wear = c ? 1.0f : 0.0f; auto o = c == 2 ? render (in, p, engage (1.5, 9, 2.9)) : render (in, p); if (! finite (o.l) || ! finite (o.r)) ok = false; pk = std::max ({ pk, peak (o.l), peak (o.r) }); v[c] = db (std::sqrt ((std::pow (rms (o.l, 3, 9), 2) + std::pow (rms (o.r, 3, 9), 2)) / 2) / inRms); }
        char t[160]; std::snprintf (t, 160, "| %s | %+.1f dB | %+.1f dB | %+.1f dB | %.2f |\n", ps.name, v[0], v[1], v[2], pk); md << t; std::printf ("      %s", t);
        if (pk > 0.9 || v[0] < -5 || v[0] > 5 || v[1] < -9 || v[1] > 5) ok = false;
    }
    md << "\n| Check | Measured | Result |\n| --- | --- | --- |\n";
    check ("Presets: sane levels, no overs", ok, "%.0f presets", (double) presets::all().size());
    for (double r : { 44100.0, 96000.0 }) { auto o = render (guitar (6, 0.1, r), EngineParams(), engage (3, 5), 128, r); double p = 0; for (float x : o.l) p = std::max (p, (double) std::abs (x)); check (r < 48000 ? "Runs at 44.1 kHz" : "Runs at 96 kHz", finite (o.l) && p > 0.1 && p < 0.95, "peak %.2f", p); }

    {
        md << "\n| CPU, percent of one core at 48 kHz | 64 samples | 128 samples |\n| --- | --- | --- |\n"; double worst = 0;
        for (int row = 0; row < 4; ++row)
        {
            static const char* nm[4] = { "Tape and reverb", "With Halo", "With Smear, hi-fi", "Four loops off speed, and Halo" };
            EngineParams p; p.trick = row == 2 ? SmearTrick : Halo; p.smearHifi = row == 2; if (row == 3) for (int i = 0; i < 4; ++i) p.tracks[(size_t) i].speed = 0.3f + 0.2f * (float) i;
            double c[2]; int k = 0;
            for (int b : { 64, 128 }) { double best = 1e9; for (int t = 0; t < 3; ++t) best = std::min (best, render (in, p, [&] (double s, EngineParams& e, Engine&) { e.engaged = row > 0 && s > 1.6; if (row == 3) { e.track = std::min (3, (int) (s / 0.4)); e.record = s < 1.6 && std::fmod (s, 0.4) < 0.35; } }, b).cpu); c[k++] = best; worst = std::max (worst, best); }
            char t[160]; std::snprintf (t, 160, "| %s | %.2f%% | %.2f%% |\n", nm[row], c[0], c[1]); md << t; std::printf ("      CPU %s", t);
        }
        md << "\n| Check | Measured | Result |\n| --- | --- | --- |\n"; check ("CPU", worst < 20, "worst %.1f%% of a core", worst);
    }
    std::ofstream ("test-results.md") << md.str();
    std::printf ("%s\n", failures ? "FAILED" : "All passed");
    return failures ? 1 : 0;
}
