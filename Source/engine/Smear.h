#pragma once

// Smear: sound broken into its frequencies and put back badly. Data lost drops and roughens parts of the
// spectrum like a bad stream. Blur holds each frequency longer, up to a full freeze.
// Lo-fi works in shorter frames and rougher steps. Hi-fi uses frames twice as long, so it arrives later.

#include "Loop.h"
#include <complex>

namespace un
{
class Smear
{
public:
    static constexpr int kMax = 4096;
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        for (int i = 0; i < kMax / 2; ++i) tw[(size_t) i] = std::polar (1.0f, -2.0f * kPi * (float) i / (float) kMax);
        reset();
    }
    void reset()
    {
        for (auto& c : ch) { c.in.fill (0); }
        w = 0; begin();
    }
    void set (float lost, float blur, bool hifi)
    {
        a = lost; b = blur;
        const int n = hifi ? 4096 : 2048;
        if (n != N) { N = n; begin(); }
    }
    // while it's off it only listens, so it starts from real sound rather than a hard edge
    inline void feed (float l, float r) { ch[0].in[(size_t) w] = l; ch[1].in[(size_t) w] = r; w = (w + 1) & (kMax - 1); }
    void begin()
    {
        for (auto& c : ch) { c.out.fill (0); c.mag.fill (0); c.ph.fill (0); c.last.fill (0); c.freq.fill (0); }
        keep.fill (1); since = 0; frames = 0; hold = 0;
    }
    bool ready() const { return frames >= 4; }

    inline void process (float l, float r, float& ol, float& or_)
    {
        ch[0].in[(size_t) w] = l; ch[1].in[(size_t) w] = r;
        ol = ch[0].out[(size_t) w]; or_ = ch[1].out[(size_t) w];
        ch[0].out[(size_t) w] = ch[1].out[(size_t) w] = 0;
        w = (w + 1) & (kMax - 1);
        if (++since >= N / 4) { since = 0; frame(); }
    }
private:
    using C = std::complex<float>;
    struct Channel { std::array<float, kMax> in, out; std::array<float, kMax / 2 + 1> mag, ph, last, freq; };

    void fft (std::array<C, kMax>& x, bool inverse)
    {
        for (int i = 1, j = 0; i < N; ++i) { int bit = N >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit; if (i < j) std::swap (x[(size_t) i], x[(size_t) j]); }
        for (int len = 2; len <= N; len <<= 1)
        {
            const int h = len / 2, s = kMax / len;
            for (int i = 0; i < N; i += len)
                for (int k = 0; k < h; ++k)
                {
                    const C t = tw[(size_t) (k * s)], q = x[(size_t) (i + k + h)];
                    const float ti = inverse ? -t.imag() : t.imag();
                    const C v (q.real() * t.real() - q.imag() * ti, q.real() * ti + q.imag() * t.real());
                    const C u0 = x[(size_t) (i + k)];
                    x[(size_t) (i + k)] = u0 + v; x[(size_t) (i + k + h)] = u0 - v;
                }
        }
    }
    static float wrapPi (float p) { return p - 2.0f * kPi * std::round (p / (2.0f * kPi)); }

    void frame()
    {
        const int half = N / 2, hop = N / 4;
        // both sides at once: left as the real part, right as the imaginary
        for (int i = 0; i < N; ++i)
        {
            const float win = 0.5f - 0.5f * std::cos (2.0f * kPi * (float) i / (float) N);
            const size_t k = (size_t) ((w - N + i) & (kMax - 1));
            buf[(size_t) i] = C (ch[0].in[k] * win, ch[1].in[k] * win);
        }
        fft (buf, false);

        // which parts of the spectrum the stream loses, held for a few frames at a time
        if (--hold <= 0)
        {
            hold = 1 + (int) (rng.uni() * (N == 4096 ? 3.0f : 5.0f));
            const float lose = a * a * 0.85f;
            for (int k = 0; k <= half;) { const int width = 1 + (int) ((float) k * 0.12f * (0.5f + rng.uni())); const float g = rng.uni() < lose ? 0.0f : 1.0f; for (int q = 0; q < width && k <= half; ++q) keep[(size_t) k++] = g; }
        }
        const float top = (N == 4096 ? 20000.0f : 15000.0f) * std::pow (0.16f, a);
        const int cut = a < 0.01f ? half : std::min (half, (int) (top * (float) N / (float) sr));
        const float stay = b >= 0.985f ? 1.0f : std::pow (b, 0.35f);
        const bool blur = b > 0.02f;

        for (int c = 0; c < 2; ++c)
        {
            auto& s = ch[(size_t) c];
            float peak = 1.0e-9f;
            for (int k = 0; k <= half; ++k)
            {
                const C x = buf[(size_t) k], y = std::conj (buf[(size_t) ((N - k) & (N - 1))]);
                const C v = c == 0 ? 0.5f * (x + y) : C (0, -0.5f) * (x - y);
                spec[(size_t) c][(size_t) k] = v;
                now[(size_t) k] = std::abs (v);
                peak = std::max (peak, now[(size_t) k]);
            }
            const float floor = peak * std::pow (10.0f, -(100.0f - 70.0f * a) / 20.0f);
            for (int k = 0; k <= half; ++k)
            {
                float m = now[(size_t) k];
                if (a > 0.01f)
                {
                    if (k > cut || m < floor) m = 0;
                    m *= keep[(size_t) k];
                    if (N < 4096 && m > 0) { const float stepDb = 1.0f + 11.0f * a; m = dbToGain (stepDb * std::round (gainToDb (m) / stepDb)); }
                }
                const float ph = std::arg (spec[(size_t) c][(size_t) k]);
                const float expect = 2.0f * kPi * (float) hop * (float) k / (float) N;
                const float adv = expect + wrapPi (ph - s.last[(size_t) k] - expect);
                s.last[(size_t) k] = ph;
                if (! blur) { s.mag[(size_t) k] = m; s.ph[(size_t) k] = ph; s.freq[(size_t) k] = adv; now[(size_t) k] = m; continue; }
                float& held = s.mag[(size_t) k];
                const bool full = stay >= 1.0f && frames > 8;
                if (now[(size_t) k] > held * 0.5f && ! full) s.freq[(size_t) k] = adv;   // learn the true pitch while it's sounding
                if (! full) held = m > held ? held + (m - held) * (1.0f - 0.7f * stay) : m + (held - m) * stay;
                s.ph[(size_t) k] = wrapPi (s.ph[(size_t) k] + s.freq[(size_t) k]);
                now[(size_t) k] = held;
            }
            if (blur)
            {
                // the bins around each peak move with it, so one note stays one note
                std::array<float, kMax / 2 + 1>& lock = tmp;
                int prev = -1;
                auto isPeak = [&] (int k) { const float m = now[(size_t) k]; for (int d = 1; d <= 2; ++d) if ((k - d >= 0 && now[(size_t) (k - d)] > m) || (k + d <= half && now[(size_t) (k + d)] >= m)) return false; return m > 0; };
                for (int k = 0; k <= half; ++k) lock[(size_t) k] = s.ph[(size_t) k];
                auto spread = [&] (int p, int from, int to) { for (int k = from; k <= to; ++k) if (k != p) lock[(size_t) k] = s.ph[(size_t) p] + (((k - p) & 1) ? kPi : 0.0f); };
                int start = 0;
                for (int k = 0; k <= half; ++k)
                    if (isPeak (k)) { if (prev >= 0) { const int mid = (prev + k) / 2; spread (prev, start, mid); start = mid + 1; } prev = k; }
                if (prev >= 0) spread (prev, start, half);
                for (int k = 0; k <= half; ++k) s.ph[(size_t) k] = wrapPi (lock[(size_t) k]);
            }
            for (int k = 0; k <= half; ++k) spec[(size_t) c][(size_t) k] = blur ? std::polar (now[(size_t) k], s.ph[(size_t) k]) : std::polar (now[(size_t) k], s.last[(size_t) k]);
            spec[(size_t) c][0] = spec[(size_t) c][0].real(); spec[(size_t) c][(size_t) half] = spec[(size_t) c][(size_t) half].real();
        }
        for (int k = 0; k <= half; ++k)
        {
            const C L = spec[0][(size_t) k], R = spec[1][(size_t) k];
            buf[(size_t) k] = L + C (0, 1) * R;
            if (k > 0 && k < half) buf[(size_t) (N - k)] = std::conj (L) + C (0, 1) * std::conj (R);
        }
        fft (buf, true);
        const float g = 1.0f / (1.5f * (float) N);   // two Hann windows, four frames deep
        for (int i = 0; i < N; ++i)
        {
            const float win = (0.5f - 0.5f * std::cos (2.0f * kPi * (float) i / (float) N)) * g;
            const size_t k = (size_t) ((w + i) & (kMax - 1));
            ch[0].out[k] += buf[(size_t) i].real() * win; ch[1].out[k] += buf[(size_t) i].imag() * win;
        }
        if (frames < 1000000) ++frames;
    }

    double sr = 48000;
    int N = 2048, w = 0, since = 0, frames = 0, hold = 0;
    float a = 0, b = 0;
    Rng rng;
    std::array<C, kMax / 2> tw;
    std::array<C, kMax> buf;
    std::array<std::array<C, kMax / 2 + 1>, 2> spec;
    std::array<float, kMax / 2 + 1> now {}, tmp {}, keep {};
    std::array<Channel, 2> ch;
};
} // namespace un
