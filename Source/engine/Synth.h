#pragma once

// Four sine voices played over MIDI. They go in with your input, so the tape, the tricks and the looper all get them.

#include "Dsp.h"

namespace un
{
class Synth
{
public:
    void prepare (double sampleRate) { sr = sampleRate; reset(); }
    void reset() { for (auto& v : voice) v = {}; bend = bendNow = 0; sustain = false; }
    void noteOn (int note, float velocity)
    {
        // a voice already on this note, else a silent one, else the oldest
        Voice* pick = nullptr;
        for (auto& v : voice) if (v.note == note && v.level > 0) pick = &v;
        if (! pick) for (auto& v : voice) if (v.level <= 0 && ! v.down) { pick = &v; break; }
        if (! pick) { pick = &voice[0]; for (auto& v : voice) if ((v.down ? 1 : 0) < (pick->down ? 1 : 0) || (v.down == pick->down && v.age < pick->age)) pick = &v; }
        pick->note = note; pick->down = pick->key = true; pick->vel = 0.25f + 0.75f * velocity; pick->age = ++clock;
        pick->want = 440.0 * std::exp2 ((note - 69) / 12.0);
        if (pick->level <= 0) { pick->hz = pick->want; pick->amp = pick->vel; }
    }
    void noteOff (int note) { for (auto& v : voice) if (v.note == note && v.key) { v.key = false; if (! sustain) v.down = false; } }
    void setSustain (bool on) { sustain = on; if (! on) for (auto& v : voice) if (! v.key) v.down = false; }
    void allOff() { for (auto& v : voice) v.down = v.key = false; }
    void setBend (float semis) { bend = semis; }
    void control (float attack, float release, float level, float dt)
    {
        up = 1.0f / (float) (std::max (0.003f, attack) * sr); down = 1.0f / (float) (std::max (0.005f, release) * sr);
        gain += (level * level * 0.5f - gain) * perStep (dt, 0.02);
        bendNow += (bend - bendNow) * perStep (dt, 0.008);
        const double b = std::exp2 (bendNow / 12.0f);
        busy = false;
        for (auto& v : voice) { v.hz += (v.want - v.hz) * perStep (dt, 0.004); v.step = v.hz * b / sr; busy = busy || v.level > 0 || v.down; }
    }
    inline float process()
    {
        if (! busy) return 0;
        float y = 0;
        for (auto& v : voice)
        {
            if (v.level <= 0 && ! v.down) continue;
            v.level = v.down ? std::min (1.0f, v.level + up) : std::max (0.0f, v.level - down);
            v.amp += (v.vel - v.amp) * 0.002f;
            v.phase += v.step; if (v.phase >= 1) v.phase -= 1;
            const float e = v.down ? Fade::shape (v.level) : v.level * v.level * (v.level * (3.0f - 2.0f * v.level));
            // the two shapes meet when a note is let go before it's fully up: glide between them
            v.env += (e - v.env) * 0.02f;
            y += (float) std::sin (2.0 * 3.14159265358979 * v.phase) * v.env * v.amp;
        }
        return y * gain;
    }
private:
    struct Voice { int note = -1; bool down = false, key = false; float level = 0, vel = 0, amp = 0, env = 0; double hz = 440, want = 440, phase = 0, step = 0; unsigned age = 0; };
    std::array<Voice, 4> voice;
    double sr = 48000;
    float up = 0.001f, down = 0.0001f, gain = 0, bend = 0, bendNow = 0;
    bool sustain = false, busy = false;
    unsigned clock = 0;
};
} // namespace un
