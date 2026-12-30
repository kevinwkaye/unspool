#pragma once

#include "engine/UnspoolEngine.h"
#include "Presets.h"
#include <juce_audio_processors/juce_audio_processors.h>

// Every control, footswitch action and Keeper action is a parameter in this one list,
// so a remote controller (the Pi rig's phone page) can read and set all of it.
namespace ParamIDs
{
inline constexpr const char *wear = "wear", *mix = "mix", *lp = "lp", *hp = "hp", *squeeze = "squeeze", *saturate = "saturate",
                            *wow = "wow", *wowSpeed = "wowspeed", *flutter = "flutter", *flutterSpeed = "flutterspeed",
                            *dropout = "dropout", *chance = "chance", *crinkle = "crinkle", *noise = "noise",
                            *place = "place", *decay = "decay", *resonance = "resonance", *gain = "gain", *output = "output",
                            *trick = "trick", *engage = "engage", *capture = "capture", *smearHifi = "smearhifi", *stutterFollows = "stutterfollows",
                            *track = "track", *record = "record", *clear = "clear", *clearAll = "clearall", *loopSync = "loopsync",
                            *attack = "attack", *release = "release", *synth = "synth",
                            *preset = "preset", *bypass = "bypass", *keeper = "keeper";
inline constexpr const char* trickKnob[un::kTricks][2] = { { "haloa", "halob" }, { "stopa", "stopb" }, { "faulta", "faultb" }, { "stuttera", "stutterb" }, { "crusha", "crushb" }, { "erodea", "erodeb" }, { "smeara", "smearb" } };
inline constexpr const char *speed[4] = { "speed1", "speed2", "speed3", "speed4" }, *scale[4] = { "scale1", "scale2", "scale3", "scale4" },
                            *back[4] = { "back1", "back2", "back3", "back4" }, *level[4] = { "level1", "level2", "level3", "level4" };
} // namespace ParamIDs

inline const juce::StringArray& trickNames() { static const juce::StringArray n { "Halo", "Stop", "Fault", "Stutter", "Crush", "Erode", "Smear" }; return n; }

inline juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    using namespace juce;
    using namespace ParamIDs;
    using Text = std::function<String (float, int)>;
    std::vector<std::unique_ptr<RangedAudioParameter>> p;
    auto choice = [&] (const char* id, const String& name, StringArray c, int def)
    { p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { id, 1 }, name, c, def)); };
    auto flag = [&] (const char* id, const String& name, bool def)
    { p.push_back (std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, name, def)); };
    auto real = [&] (const char* id, const String& name, NormalisableRange<float> r, float def, Text text, std::function<float (const String&)> read = {})
    {
        auto a = AudioParameterFloatAttributes().withStringFromValueFunction (std::move (text));
        if (read) a = a.withValueFromStringFunction (std::move (read));
        p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, r, def, a));
    };
    auto pct = [] (float v, int) { return String (roundToInt (v * 100.0f)) + "%"; };
    auto unpct = [] (const String& s) { return s.getFloatValue() / 100.0f; };
    auto dbs = [] (float v, int) { return std::abs (v) < 0.05f ? String ("0 DB") : (v > 0 ? "+" : "") + String (v, 1) + " DB"; };
    auto secs = [] (float s) { return s < 0.995f ? String (roundToInt (s * 1000.0f)) + " MS" : String (s, 1) + " S"; };
    auto hz = [] (float f) { return f >= 1000.0f ? String (f / 1000.0f, 1) + " KHZ" : String (roundToInt (f)) + " HZ"; };
    auto unhz = [] (const String& s) { return s.getFloatValue() * (s.containsIgnoreCase ("k") ? 1000.0f : 1.0f); };
    auto words = [] (std::initializer_list<std::pair<float, const char*>> w) -> Text
    { std::vector<std::pair<float, const char*>> v (w); return [v] (float x, int) { for (auto& q : v) if (x < q.first) return String (q.second); return String (v.back().second); }; };
    auto skewed = [] (float lo, float hi, float mid) { NormalisableRange<float> r (lo, hi); r.setSkewForCentre (mid); return r; };
    const NormalisableRange<float> unit { 0.0f, 1.0f };

    StringArray names;
    for (auto& s : presets::all()) names.add (s.name);
    choice (preset, "Preset", names, 0);
    real (wear, "Wear", unit, 1.0f, pct, unpct);

    // the tape
    real (mix, "Mix", unit, 1.0f, [] (float v, int) { return v < 0.005f ? String ("DRY") : (v > 0.995f ? String ("ALL TAPE") : String (roundToInt (v * 100.0f)) + "%"); }, unpct);
    real (lp, "Low Pass", skewed (100.0f, 20000.0f, 2500.0f), 9000.0f, [hz] (float v, int) { return v > un::kLpOpen ? String ("OPEN") : hz (v); }, unhz);
    real (hp, "High Pass", skewed (20.0f, 6000.0f, 300.0f), 30.0f, [hz] (float v, int) { return v < un::kHpOpen ? String ("OPEN") : hz (v); }, unhz);
    real (squeeze, "Squeeze or Saturate", unit, 0.45f, pct, unpct);
    choice (saturate, "Compression", { "Squeeze", "Saturate" }, 1);
    real (wow, "Wow", unit, 0.36f, pct, unpct);
    real (wowSpeed, "Wow Speed", unit, 0.3f, words ({ { 0.33f, "SLOW" }, { 0.67f, "DRIFTING" }, { 2.0f, "SEASICK" } }));
    real (flutter, "Flutter", unit, 0.28f, pct, unpct);
    real (flutterSpeed, "Flutter Speed", unit, 0.35f, words ({ { 0.33f, "STEADY" }, { 0.67f, "NERVOUS" }, { 2.0f, "CHAOTIC" } }));
    real (dropout, "Dropout", unit, 0.35f, pct, unpct);
    real (chance, "Dropout Chance", unit, 0.3f, words ({ { 0.01f, "NEVER" }, { 0.4f, "SOMETIMES" }, { 0.75f, "OFTEN" }, { 2.0f, "CONSTANT" } }));
    real (crinkle, "Crinkle", unit, 0.15f, pct, unpct);
    real (noise, "Noise", unit, 0.25f, words ({ { 0.02f, "NONE" }, { 0.4f, "HISS" }, { 0.72f, "BOTH" }, { 2.0f, "CLICKS" } }));

    // the reverb
    real (place, "Reverb Place", unit, 0.66f, [] (float v, int) { const float a = v - 0.5f; const int r = roundToInt (un::clamp01 ((std::abs (a) - 0.03f) / 0.47f) * 100.0f); return r < 1 ? String ("OFF") : String (a < 0 ? "BEFORE " : "AFTER ") + String (r) + "%"; });
    real (decay, "Reverb Decay", unit, 0.45f, [secs] (float v, int) { return v >= un::kEndless ? String ("ENDLESS") : secs (un::reverbSeconds (v)); });

    // the tricks
    choice (trick, "Trick", trickNames(), un::Erode);
    flag (engage, "Trick On", false);
    flag (capture, "Trick Recording", false);
    auto two = [&] (int t, const char* a, float da, Text ta, const char* b, float db, Text tb)
    { real (trickKnob[t][0], trickNames()[t] + " " + a, unit, da, std::move (ta)); real (trickKnob[t][1], trickNames()[t] + " " + b, unit, db, std::move (tb)); };
    two (un::Halo, "Chord", 0.6f, [] (float v, int) { static const char* n[6] = { "UNISON", "OCTAVE DOWN", "OCTAVES", "HIGH FIFTHS", "LOW FIFTHS", "WIDE" }; return String (n[un::haloChord (v)]); },
         "Direction", 0.62f, [] (float v, int) { return String (v < 0.5f ? "BACK " : "FWD ") + String (roundToInt ((1.0f - 1.45f * std::abs (v - 0.5f)) * 100.0f)) + "%"; });
    auto stopText = [secs] (float v, int) { return secs (un::stopSeconds (v)); };
    two (un::Stop, "Stop Time", 0.4f, stopText, "Start Time", 0.35f, stopText);
    two (un::Fault, "Depth", 0.55f, pct, "Chaos", 0.45f, pct);
    two (un::Stutter, "Length", 0.45f, [] (float v, int) { static const char* n[5] = { "1 BEAT", "1/2 BEAT", "1/4 BEAT", "1/8 BEAT", "RANDOM" }; return String (n[un::stutterStep (v)]); }, "Mix", 1.0f, pct);
    two (un::Crush, "Sample Rate", 0.5f, [hz] (float v, int) { return hz (un::crushHz (v)); }, "Bits", 0.6f, [] (float v, int) { return String (roundToInt (un::crushBits (v))) + " BIT"; });
    two (un::Erode, "Fade", 0.2f, [] (float v, int) { return v < 0.005f ? String ("HOLDS") : String (roundToInt (v * 100.0f)) + "%"; }, "Speed", 0.9f, [] (float v, int) { const float s = un::erodeSpeed (v); return String (s < 0 ? "BACK " : "FWD ") + (std::abs (s) < 0.75f ? "HALF" : "FULL"); });
    two (un::SmearTrick, "Data Lost", 0.4f, pct, "Blur", 0.55f, [] (float v, int) { return v >= 0.985f ? String ("FROZEN") : String (roundToInt (v * 100.0f)) + "%"; });
    choice (smearHifi, "Smear Quality", { "Lo-fi", "Hi-fi" }, 0);
    choice (stutterFollows, "Stutter Listens To", { "Your foot", "Your notes" }, 0);

    // the looper
    choice (track, "Loop Track", { "1", "2", "3", "4" }, 0);
    flag (record, "Loop Record", false);
    flag (clear, "Loop Clear Track", false);
    flag (clearAll, "Loop Clear All", false);
    choice (loopSync, "Loop Length", { "Free", "Beats", "Bars" }, 0);
    for (int i = 0; i < 4; ++i)
    {
        const String n = "Track " + String (i + 1) + " ";
        real (speed[i], n + "Speed", { -1.0f, 1.0f }, 0.0f, [] (float v, int) { return (v > 0 ? "+" : "") + String (v, 2); });   // the panel shows semitones for the scale
        choice (scale[i], n + "Scale", { "Free", "Semitones", "Fourths", "Fifths", "Octaves" }, 0);
        flag (back[i], n + "Backwards", false);
        real (level[i], n + "Level", unit, 0.8f, pct, unpct);
    }

    // the synth
    real (attack, "Synth Attack", skewed (0.003f, 5.0f, 0.4f), 0.02f, [secs] (float v, int) { return secs (v); });
    real (release, "Synth Release", skewed (0.01f, 10.0f, 1.0f), 0.4f, [secs] (float v, int) { return secs (v); });
    real (synth, "Synth Level", unit, 0.6f, pct, unpct);

    // the Deep page
    real (resonance, "Resonance", unit, 0.0f, pct, unpct);
    real (gain, "Tape Gain", { -6.0f, 6.0f }, 0.0f, dbs);
    real (output, "Output", { -12.0f, 6.0f }, 0.0f, dbs);

    flag (bypass, "Bypass", false);
    flag (keeper, "Keeper", false);
    return { p.begin(), p.end() };
}
