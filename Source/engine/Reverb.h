#pragma once

// A sixteen-line reverb, from short and boxy to one that never ends. The same core as Whiteout's.

#include "Dsp.h"

namespace un
{
inline float reverbSeconds (float d) { return 0.3f * std::pow (80.0f, d); }
constexpr float kEndless = 0.985f;

class Reverb
{
public:
    static constexpr int N = 16;
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        static const int base[N] = { 1103, 1319, 1523, 1747, 1949, 2161, 2389, 2609, 2843, 3067, 3301, 3541, 3793, 4027, 4283, 4561 };
        for (size_t i = 0; i < N; ++i) { len[i] = (float) (base[i] * sr / 48000.0); tank[i].prepare ((int) len[i] + 64); lfo[i] = (float) i * 0.618f - std::floor ((float) i * 0.618f); }
        static const int ap[4] = { 142, 379, 107, 277 };
        for (size_t i = 0; i < 4; ++i) for (size_t c = 0; c < 2; ++c) { apLen[i][c] = (int) ((ap[i] + (int) c * 23) * sr / 48000.0); diff[i][c].prepare (apLen[i][c] + 4); }
        reset();
    }
    void reset() { for (auto& t : tank) t.clear(); for (auto& s : diff) for (auto& l : s) l.clear(); damp.fill (0); mod.fill (6.0f); modStep.fill (0); hp = {}; env = 0; }
    void control (float decay, int step)
    {
        const float dt = (float) step / (float) sr, per = 1.0f / (float) step;
        const bool endless = decay >= kEndless;
        const float secs = reverbSeconds (decay);
        dampStep = ((endless ? 1.0f : onePole (sr, 5200.0)) - dampK) * perStep (dt, 0.05) * per;
        for (size_t i = 0; i < N; ++i)
        {
            const float g = endless ? 0.99985f : std::pow (10.0f, -3.0f * len[i] / (float) sr / secs);
            loopStep[i] = (g - loop[i]) * perStep (dt, 0.03) * per;
            lfo[i] += dt * (0.13f + 0.047f * (float) i); lfo[i] -= std::floor (lfo[i]);
            modStep[i] = (10.0f + (endless ? 1.5f : 8.0f) * std::sin (2.0f * kPi * lfo[i]) - mod[i]) * per;
        }
        // an endless tail takes in less the fuller it gets, so it never runs away
        const float full = env / 0.09f;
        putStep = ((endless ? 0.5f / (1.0f + full * full) : 1.0f) - put) * perStep (dt, 0.02) * per;
        inK = onePole (sr, 90.0);
        envK = perStep (1.0 / sr, 0.2);
    }
    inline void process (float l, float r, float& outL, float& outR)
    {
        dampK += dampStep; put += putStep;
        hp[0] += (l - hp[0]) * inK; hp[1] += (r - hp[1]) * inK;
        l -= hp[0]; r -= hp[1];
        for (size_t i = 0; i < 4; ++i) { l = allpass (diff[i][0], apLen[i][0], l); r = allpass (diff[i][1], apLen[i][1], r); }
        std::array<float, N> v;
        for (size_t i = 0; i < N; ++i)
        {
            mod[i] += modStep[i]; loop[i] += loopStep[i];
            const float t = tank[i].read (len[i] + mod[i]);
            damp[i] += (t - damp[i]) * dampK;
            v[i] = damp[i] * loop[i];
        }
        float wl = 0, wr = 0;
        for (size_t i = 0; i < N; i += 2) { const float s = (i & 2) ? -1.0f : 1.0f; wl += s * v[i]; wr += s * v[i + 1]; }
        for (size_t s = 1; s < N; s <<= 1)
            for (size_t i = 0; i < N; i += s << 1)
                for (size_t k = i; k < i + s; ++k) { const float a = v[k], b = v[k + s]; v[k] = a + b; v[k + s] = a - b; }
        for (size_t i = 0; i < N; ++i) tank[i].write (softCeiling (v[i] * 0.25f + ((i & 1) ? r : l) * put * ((i & 4) ? -0.36f : 0.36f)));
        outL = 0.62f * wl; outR = 0.62f * wr;
        env += (outL * outL + outR * outR - env) * envK;
        // env is a power, about the size of the square of the level
    }
private:
    static inline float allpass (Line& d, int n, float x) { const float y = d.at (n - 1) - 0.62f * x; d.write (x + 0.62f * y); return y; }
    double sr = 48000;
    std::array<Line, N> tank;
    std::array<float, N> len {}, damp {}, loop {}, loopStep {}, lfo {}, mod {}, modStep {};
    std::array<std::array<Line, 2>, 4> diff;
    std::array<std::array<int, 2>, 4> apLen {};
    std::array<float, 2> hp {};
    float dampK = 0.3f, dampStep = 0, put = 1, putStep = 0, inK = 0.01f, env = 0, envK = 0.001f;
};
} // namespace un
