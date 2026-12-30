#pragma once

// Four stereo tracks of any length, each with its own speed, direction and level. Endless overdubs.

#include "Loop.h"
#include <atomic>

namespace un
{
struct TrackSettings { float speed = 0; int scale = 0; bool back = false; float level = 0.8f; };

// Speed runs -1 to 1. The scale decides which pitches it lands on: free, semitones, fourths, fifths, octaves
inline float trackSemis (float speed, int scale)
{
    if (scale == 1) return std::round (speed * 12.0f);
    if (scale == 2) return std::round (speed * 2.0f) * 5.0f;
    if (scale == 3) return std::round (speed * 2.0f) * 7.0f;
    if (scale == 4) return std::round (speed) * 12.0f;
    return speed * 12.0f;
}

struct LooperUi
{
    enum State { Empty, Recording, Playing, Overdubbing };
    std::atomic<int> state { 0 }, length { 0 };
    std::atomic<float> at { 0 };
};

class Looper
{
public:
    static constexpr double kSeconds = 40.0, kShortest = 0.25;
    std::array<LooperUi, 4> ui;

    void prepare (double sampleRate)
    {
        if (sampleRate == sr) return;   // the host stopping and starting doesn't lose your loops
        sr = sampleRate;
        for (auto& t : tr) { t.loop.prepare ((int) (kSeconds * sr)); Track f; f.loop = std::move (t.loop); t = std::move (f); }
        fade = (int) (0.012 * sr);
        pre.prepare (fade * 2 + 8);
    }
    void clear (int k) { clearAsk[(size_t) k].store (true); }   // any thread
    // sync: samples the length should be a multiple of, or 0
    void setRecording (int k, bool on, double sync)
    {
        for (int i = 0; i < 4; ++i)
        {
            auto& t = tr[(size_t) i];
            const bool want = on && i == k;
            if (want && ! t.armed)
            {
                t.armed = true; t.wantClear = false;
                if (t.loop.n == 0)
                {
                    t.first = true; t.count = 0; t.goal = 0;
                    t.preL.resize ((size_t) fade); t.preR.resize ((size_t) fade);
                    for (int j = 0; j < fade; ++j) { const size_t q = (size_t) ((pre.w - fade + 1 + j) & pre.mask); t.preL[(size_t) j] = pre.l[q]; t.preR[(size_t) j] = pre.r[q]; }
                }
            }
            else if (! want && t.armed)
            {
                t.armed = false;
                if (! t.first) continue;
                if (t.count < (int) (kShortest * sr)) { t.first = false; t.count = 0; continue; }   // a slip of the foot
                t.goal = t.count;
                if (sync > 1) t.goal = (int) std::lround (std::max (1.0, std::round (t.count / sync)) * sync);
                t.goal = std::min (t.goal, t.loop.room());
                if (t.goal <= t.count) finish (t);
            }
        }
    }
    void control (const std::array<TrackSettings, 4>& s, float dt)
    {
        for (size_t i = 0; i < 4; ++i)
        {
            auto& t = tr[i];
            if (clearAsk[i].exchange (false)) t.wantClear = true;
            const float want = std::exp2 (trackSemis (s[i].speed, s[i].scale) / 12.0f) * (s[i].back ? -1.0f : 1.0f);
            t.speed += (want - t.speed) * perStep (dt, 0.05);
            if (std::abs (want - t.speed) < 0.0004f) t.speed = want;   // settle exactly, so it stays in tune and in time
            t.level += (s[i].level * s[i].level * 1.5625f - t.level) * perStep (dt, 0.015);
            t.lv = SincTable::level (t.speed);
            t.dub.to (t.armed && ! t.first ? 1.0f : 0.0f, (int) (0.006 * sr));
            if (t.wantClear && t.gate.g.target > 0) t.gate.to (0, (int) (0.01 * sr));
            if (t.wantClear && t.gate.g.value <= 0) { t.loop.n = 0; t.first = t.armed = t.wantClear = false; t.count = 0; t.gate.snap (1); }
            ui[i].state.store (t.first ? LooperUi::Recording : t.loop.n == 0 ? LooperUi::Empty : t.armed ? LooperUi::Overdubbing : LooperUi::Playing);
            ui[i].length.store (t.first ? t.count : t.loop.n);
            ui[i].at.store (t.first ? 1.0f : t.loop.progress());
        }
    }
    inline void process (float inL, float inR, float& outL, float& outR)
    {
        pre.push (inL, inR);
        for (auto& t : tr)
        {
            if (t.first)
            {
                t.loop.l[(size_t) t.count] = inL; t.loop.r[(size_t) t.count] = inR;
                if (++t.count >= (t.goal > 0 ? t.goal : t.loop.room())) finish (t);   // full: carry on as an overdub
                continue;
            }
            if (t.loop.n == 0) continue;
            float a, b;
            t.loop.read (t.loop.u, t.lv, a, b);
            const float g = t.level * t.gate.next();
            outL += a * g; outR += b * g;
            const float d = t.dub.next();
            // recorded a hair behind the play head, after it has read, so you never hear yourself twice
            const double q = t.loop.u - (t.speed >= 0 ? 24.0 : -24.0);
            if (d > 0) t.loop.write (q, inL * d, inR * d, [] (float& x, float y) { x = softCeiling (x + y); });
            else t.loop.lastQ = q, t.loop.lastL = t.loop.lastR = 0;
            t.loop.u += t.speed;
        }
    }
    const Loop& track (int k) const { return tr[(size_t) k].loop; }
    bool recording (int k) const { return tr[(size_t) k].armed; }

private:
    struct Track
    {
        Loop loop;
        bool armed = false, first = false, wantClear = false;
        int count = 0, goal = 0, lv = 0;
        float speed = 1, level = 1;
        Fade dub, gate { { 1, 1, 0, 0 }, 1 };
        std::vector<float> preL, preR;
    };
    void finish (Track& t) { t.first = false; t.speed = std::abs (t.speed) < 0.01f ? 1.0f : t.speed; t.loop.close (t.count = std::min (t.count, t.goal > 0 ? t.goal : t.count), t.preL.data(), t.preR.data(), fade); t.gate.snap (1); t.goal = 0; }
    std::array<std::atomic<bool>, 4> clearAsk {};
    double sr = 0;
    int fade = 576;
    Ring pre;
    std::array<Track, 4> tr;
};
} // namespace un
