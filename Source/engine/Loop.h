#pragma once

// A stretch of recorded sound that can be read at any speed in either direction, written over
// while it plays, and closed without a click. The looper, Halo, Stutter and Erode all use it.

#include "Dsp.h"

namespace un
{
struct Rng
{
    unsigned s = 0x9e3779b9u;
    inline float uni() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (float) (s >> 8) * (1.0f / 16777216.0f); }
    inline float bi() { return uni() * 2.0f - 1.0f; }
};

// Windowed-sinc reads. Faster than recorded folds the treble back down unless the read filters it first,
// so there's one set of coefficients for each range of speeds.
struct SincTable
{
    static constexpr int kTaps = 32, kPhases = 256, kLevels = 7;
    std::vector<float> c;
    SincTable()
    {
        c.resize ((size_t) (kLevels * (kPhases + 1) * kTaps));
        for (int v = 0; v < kLevels; ++v)
        {
            const double fc = v == 0 ? 1.0 : 0.94 / speedOf (v);
            for (int p = 0; p <= kPhases; ++p)
            {
                double sum = 0;
                float* t = at (v, p);
                for (int i = 0; i < kTaps; ++i)
                {
                    const double x = (double) (i - (kTaps / 2 - 1)) - (double) p / kPhases;
                    const double s = std::abs (x) < 1e-9 ? fc : std::sin (3.14159265358979 * fc * x) / (3.14159265358979 * x);
                    const double w = x / (kTaps * 0.5), k = w * w >= 1 ? 0 : bessel (8.0 * std::sqrt (1 - w * w)) / bessel (8.0);
                    t[i] = (float) (s * k); sum += s * k;
                }
                for (int i = 0; i < kTaps; ++i) t[i] = (float) (t[i] / sum);
            }
        }
    }
    static double speedOf (int v) { static const double s[kLevels] = { 1.0, 1.2, 1.45, 1.75, 2.1, 2.5, 3.05 }; return s[v]; }
    static int level (double speed) { const double a = std::abs (speed); int v = 0; while (v < kLevels - 1 && a > speedOf (v) + 0.01) ++v; return v; }
    float* at (int v, int p) { return &c[(size_t) ((v * (kPhases + 1) + p) * kTaps)]; }
    const float* at (int v, int p) const { return &c[(size_t) ((v * (kPhases + 1) + p) * kTaps)]; }
private:
    static double bessel (double x) { double s = 1, t = 1; for (int k = 1; k < 30; ++k) { t *= (x / (2 * k)) * (x / (2 * k)); s += t; } return s; }
};
inline const SincTable& sinc() { static const SincTable t; return t; }

// Stereo history of whatever passes through it
struct Ring
{
    std::vector<float> l, r;
    int mask = 0, w = 0;
    void prepare (int size) { int n = 64; while (n < size) n <<= 1; l.assign ((size_t) n, 0.0f); r = l; mask = n - 1; w = 0; }
    void clear() { std::fill (l.begin(), l.end(), 0.0f); std::fill (r.begin(), r.end(), 0.0f); }
    inline void push (float a, float b) { w = (w + 1) & mask; l[(size_t) w] = a; r[(size_t) w] = b; }
    // four-point Hermite, d samples back. Double, because a stopped reel can sit seconds behind
    inline void read (double d, float& a, float& b) const
    {
        const int i = (int) d;
        const float f = (float) (d - i);
        const size_t m = (size_t) ((w - std::max (0, i - 1)) & mask), z = (size_t) ((w - i) & mask), o = (size_t) ((w - i - 1) & mask), t = (size_t) ((w - i - 2) & mask);
        a = herm (l[m], l[z], l[o], l[t], f);
        b = herm (r[m], r[z], r[o], r[t], f);
    }
private:
    static inline float herm (float ym, float y0, float y1, float y2, float f)
    {
        const float c1 = 0.5f * (y1 - ym), c2 = ym - 2.5f * y0 + 2.0f * y1 - 0.5f * y2, c3 = 0.5f * (y2 - ym) + 1.5f * (y0 - y1);
        return ((c3 * f + c2) * f + c1) * f + y0;
    }
};

struct Loop
{
    std::vector<float> l, r;
    int n = 0;                 // length, 0 when empty
    double u = 0;              // the play head, counting on past the end rather than wrapping
    double lastQ = 0;
    float lastL = 0, lastR = 0;

    void prepare (int size) { l.assign ((size_t) size, 0.0f); r = l; n = 0; u = 0; }
    int room() const { return (int) l.size(); }
    inline int wrap (long long i) const { const long long m = i % n; return (int) (m < 0 ? m + n : m); }
    float progress() const { return n > 0 ? (float) wrap ((long long) std::floor (u)) / (float) n : 0.0f; }

    // Blend the end into the sound that led up to the start, so the wrap carries straight on
    void close (int length, const float* preL, const float* preR, int fade)
    {
        n = length; u = 0; lastQ = 0;
        fade = std::min (fade, n / 3);
        for (int i = 0; i < fade; ++i)
        {
            const float w = Fade::shape ((float) (i + 1) / (float) (fade + 1));
            const size_t k = (size_t) (n - fade + i);
            l[k] += (preL[i] - l[k]) * w; r[k] += (preR[i] - r[k]) * w;
        }
    }

    // take the last stretch of a history
    void grab (const Ring& h, int length, int fade)
    {
        length = std::max (256, std::min ({ length, room(), h.mask - 4096 }));
        for (int i = 0; i < length; ++i) { const size_t k = (size_t) ((h.w - length + 1 + i) & h.mask); l[(size_t) i] = h.l[k]; r[(size_t) i] = h.r[k]; }
        fade = std::min ({ fade, length / 3, 2048 });
        float pl[2048], pr[2048];
        for (int i = 0; i < fade; ++i) { const size_t k = (size_t) ((h.w - length - fade + 1 + i) & h.mask); pl[i] = h.l[k]; pr[i] = h.r[k]; }
        close (length, pl, pr, fade);
    }

    inline void read (double pos, int level, float& a, float& b) const
    {
        a = b = 0;
        if (n < SincTable::kTaps * 2) return;
        const double fl = std::floor (pos);
        const float f = (float) (pos - fl);
        int k = wrap ((long long) fl);
        if (f < 1.0e-6f && level == 0) { a = l[(size_t) k]; b = r[(size_t) k]; return; }
        const float ph = f * SincTable::kPhases;
        const int p = std::min (SincTable::kPhases - 1, (int) ph);
        const float g = ph - (float) p;
        const float *c0 = sinc().at (level, p), *c1 = sinc().at (level, p + 1);
        k -= SincTable::kTaps / 2 - 1;
        if (k >= 0 && k + SincTable::kTaps <= n)
        {
            const float *x = &l[(size_t) k], *y = &r[(size_t) k];
            for (int i = 0; i < SincTable::kTaps; ++i) { const float c = c0[i] + (c1[i] - c0[i]) * g; a += c * x[i]; b += c * y[i]; }
        }
        else
            for (int i = 0; i < SincTable::kTaps; ++i)
            {
                const float c = c0[i] + (c1[i] - c0[i]) * g;
                int q = k + i; if (q < 0) q += n; else if (q >= n) q -= n;
                a += c * l[(size_t) q]; b += c * r[(size_t) q];
            }
    }

    // Lay sound down along the path a head has moved since the last call. put (sample, new) decides how they mix
    template <class Put> inline void write (double q, float a, float b, Put put)
    {
        const double p = lastQ, d = q - p;
        if (std::abs (d) < 6.0 && d != 0.0)
        {
            const long long from = d > 0 ? (long long) std::floor (p) + 1 : (long long) std::ceil (p) - 1;
            const long long to = d > 0 ? (long long) std::floor (q) : (long long) std::ceil (q);
            for (long long i = from; d > 0 ? i <= to : i >= to; i += d > 0 ? 1 : -1)
            {
                const float t = (float) (((double) i - p) / d);
                const size_t k = (size_t) wrap (i);
                put (l[k], lastL + (a - lastL) * t); put (r[k], lastR + (b - lastR) * t);
            }
        }
        lastQ = q; lastL = a; lastR = b;
    }
};
} // namespace un
