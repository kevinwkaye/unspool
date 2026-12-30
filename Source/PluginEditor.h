#pragma once

#include "PluginProcessor.h"
#include <juce_audio_utils/juce_audio_utils.h>

// Flip Fella palette: the dark family look, plus tape brown and a colour for each group of knobs
namespace ff
{
inline const juce::Colour bg { 0xff050505 }, face { 0xff0d0d0d }, housing { 0xff060606 },
                          card { 0xff1b1b1b }, cardHi { 0xff252525 }, cardLow { 0xff141414 }, cardInk { 0xfff3f0e8 },
                          ink { 0xfff3f0e8 }, dim { 0xffa29e95 }, faint { 0xff5a5852 }, line { 0xff3a3a3a }, ring { 0xff1a1a1a },
                          pin { 0xff3c3c3c }, red { 0xffe8392f }, teal { 0xff3fd6c8 }, coral { 0xffff7a59 }, green { 0xff4fcf6a },
                          blob { 0xff4d5bff }, blobShade { 0xff2329a8 }, eye { 0xffffffff }, faceInk { 0xff0b0b12 },
                          wow { 0xffffb648 }, worn { 0xffe88a5a }, trick { 0xffb79cff }, tape { 0xff8a4b2c }, tapeDark { 0xff5f301a };
juce::Font font (float height, float kerning = 0.04f);
void label (juce::Graphics&, const juce::String& text, juce::Rectangle<int> r,
            juce::Justification j = juce::Justification::centredLeft, juce::Colour c = dim, float size = 13.0f);
} // namespace ff

namespace ui
{
void pill (juce::Graphics&, juce::Rectangle<float> b, const juce::String& text, bool on, float size);

// A split-flap card that flips like the Karlsson clock when its value changes
class FlipCard : public juce::Component
{
public:
    void setValue (const juce::String& v);
    void setNow (const juce::String& v) { if (v != current) { current = previous = v; progress = 1.0f; repaint(); } }   // for a number that's always moving
    void setTextHeight (float h) { textHeight = h; }
    void advance (double dt);
    void paint (juce::Graphics&) override;

private:
    void drawHalf (juce::Graphics&, juce::Rectangle<float> card, const juce::String& text, bool top, float scale, bool shade);
    juce::String current, previous;
    float progress = 1.0f, textHeight = 34.0f;
};

class Pills : public juce::Component
{
public:
    Pills (juce::AudioProcessorValueTreeState&, const juce::String& paramId, juce::StringArray labels, float textSize = 13.0f);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    juce::Rectangle<float> cell (int i) const;
    juce::StringArray labels;
    int selected = 0;
    float textSize;
    std::unique_ptr<juce::ParameterAttachment> attachment;
};

class ActionChip : public juce::Component
{
public:
    ActionChip (const juce::String& t, std::function<void()> fn, float textSize = 12.0f)
        : text (t), action (std::move (fn)), size (textSize) { setMouseCursor (juce::MouseCursor::PointingHandCursor); }
    void paint (juce::Graphics& g) override { pill (g, getLocalBounds().toFloat().reduced (1.0f), text, lit, size); }
    void mouseDown (const juce::MouseEvent&) override { if (action) action(); }
    void setLit (bool l) { if (l != lit) { lit = l; repaint(); } }
    void setText (const juce::String& t) { if (t != text) { text = t; repaint(); } }

private:
    juce::String text;
    std::function<void()> action;
    float size;
    bool lit = false;
};

class FlipLookAndFeel : public juce::LookAndFeel_V4
{
public:
    void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float pos, float, float, juce::Slider::SliderStyle, juce::Slider&) override;
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float start, float end, juce::Slider&) override;
};

// A knob drawn as a small clock face, its name above and value below, with a coloured hand
class Dial : public juce::Component
{
public:
    Dial (juce::AudioProcessorValueTreeState&, const juce::String& paramId, const juce::String& caption, juce::Colour hand = ff::ink, int knobSize = 54);
    void paint (juce::Graphics&) override;
    void resized() override;
    std::function<juce::String()> shown;   // when what a knob means depends on something else

private:
    juce::Slider slider;
    juce::RangedAudioParameter* param = nullptr;
    juce::String caption;
    int knobSize;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
};

// An on or off chip tied to a parameter
class ParamChip : public juce::Component
{
public:
    ParamChip (juce::AudioProcessorValueTreeState&, const juce::String& paramId, const juce::String& text);
    void paint (juce::Graphics& g) override { pill (g, getLocalBounds().toFloat().reduced (1.0f), text, lit, 12.0f); }
    void mouseDown (const juce::MouseEvent&) override { attachment->setValueAsCompleteGesture (lit ? 0.0f : 1.0f); }

private:
    juce::String text;
    bool lit = false;
    std::unique_ptr<juce::ParameterAttachment> attachment;
};

// The preset's name, with a step either side and the whole list on a click
class PresetPicker : public juce::Component
{
public:
    explicit PresetPicker (UnspoolProcessor& p) : proc (p) { setMouseCursor (juce::MouseCursor::PointingHandCursor); }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    UnspoolProcessor& proc;
};

// The hero dial: a reel of tape that turns at the speed the machine is really running, with Wear round
// the outside. Drag it, or use the expression pedal. The ribbon underneath shows what's happening to the tape
class ReelDial : public juce::Component
{
public:
    explicit ReelDial (UnspoolProcessor& p) : proc (p) { setMouseCursor (juce::MouseCursor::UpDownResizeCursor); }
    void update (double dt);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;

private:
    UnspoolProcessor& proc;
    float start = 0, turn = 0, off = 0;
};

// The seven tricks, on two rows
class TrickPills : public juce::Component
{
public:
    explicit TrickPills (UnspoolProcessor&);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    juce::Rectangle<float> cell (int i) const;
    int selected = 0;
    std::unique_ptr<juce::ParameterAttachment> attachment;
};

// One loop track: pick it, see it, set its speed, scale, direction and level
class TrackRow : public juce::Component
{
public:
    TrackRow (UnspoolProcessor&, int k);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void tick();

private:
    UnspoolProcessor& proc;
    int k, lastLength = -1, wait = 0;
    std::array<float, 60> shape {};
    ActionChip pick, scaleChip, direction;
    juce::Slider speed, level;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> speedAttach, levelAttach;
};

// The big A to D buttons along the strip: they act exactly like the footswitches
class FootButton : public juce::Component
{
public:
    FootButton (UnspoolProcessor& p, int s) : proc (p), sw (s) { setMouseCursor (juce::MouseCursor::PointingHandCursor); }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override { proc.footDown (sw); }
    void mouseUp (const juce::MouseEvent&) override { proc.footUp (sw); }
    void setJob (const juce::String& a, const juce::String& b, bool lit, juce::Colour glow = ff::ink);

private:
    UnspoolProcessor& proc;
    int sw;
    juce::String job1, job2;
    bool lit = false;
    juce::Colour glow = ff::ink;
};

class BigButton : public juce::Component
{
public:
    std::function<void()> onDown, onRightClick;
    void set (const juce::String& main, const juce::String& small, juce::Colour border);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override { pressed = false; repaint(); }

private:
    juce::String mainText, smallText;
    juce::Colour borderColour = ff::line;
    bool pressed = false;
};

// One footswitch on the Pedal page: its job, what it listens for, Learn
class FootswitchCard : public juce::Component
{
public:
    FootswitchCard (UnspoolProcessor&, int sw);
    void paint (juce::Graphics&) override;
    void resized() override;
    void tick();

private:
    UnspoolProcessor& proc;
    int sw;
    FlipCard letter;
    ActionChip learn, reset;
    juce::String sends;
};

class ExpressionMeter : public juce::Component
{
public:
    explicit ExpressionMeter (UnspoolProcessor& p) : proc (p) { setMouseCursor (juce::MouseCursor::PointingHandCursor); }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    UnspoolProcessor& proc;
};

class FootInputLabel : public juce::Component
{
public:
    explicit FootInputLabel (UnspoolProcessor& p) : proc (p) { setMouseCursor (juce::MouseCursor::PointingHandCursor); }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    UnspoolProcessor& proc;
};

// Pebble, who gets more tangled in tape the more worn it is. He sways with the wobble and squints at the tricks
class Pebble : public juce::Component
{
public:
    explicit Pebble (UnspoolProcessor& p) : proc (p) {}
    void nod() { nodT = 1.0f; }
    void update (double now, double dt, float wear);
    void paint (juce::Graphics&) override;

private:
    UnspoolProcessor& proc;
    float wear = 0, loud = 0, jump = 0, nodT = 0, sway = 0;
    int lastPulse = 0;
    bool blinking = false, asleep = false, busy = false;
    double nextBlink = 2.0, blinkUntil = 0, now = 0;
};
} // namespace ui

class UnspoolEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit UnspoolEditor (UnspoolProcessor&);
    ~UnspoolEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    enum class View { Tape, Looper, Deep, Pedal };
    void setView (View);

private:
    void timerCallback() override;
    void keeperMenu();
    void closeNote (bool save);
    void showTrick();
    float raw (const char* id) const { return proc.apvts.getRawParameterValue (id)->load(); }
    int idx (const char* id) const { return juce::roundToInt (raw (id)); }

    UnspoolProcessor& proc;
    ui::FlipLookAndFeel lnf;
    double lastTick = 0;
    View view = View::Tape;
    float shownWear = 0;

    // header
    ui::ActionChip viewTape, viewLooper, viewDeep, viewPedal;
    ui::PresetPicker presetPicker;

    // wear
    ui::FlipCard wordCard, wearCard, trickCard;
    ui::ReelDial reel;
    juce::Slider wearSlider;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> wearAttach;

    // tape
    ui::Pills saturate;
    ui::Dial mix, lp, hp, squeeze, wow, wowSpeed, flutter, flutterSpeed, dropout, chance, crinkle, noise;

    // looper
    std::array<std::unique_ptr<ui::TrackRow>, 4> rows;
    ui::ActionChip recordButton, clearButton, clearAllButton;

    // tricks and reverb
    ui::TrickPills tricks;
    ui::ActionChip trickButton;
    std::array<std::array<std::unique_ptr<ui::Dial>, 2>, un::kTricks> trickDials;
    ui::Dial place, decay;

    // deep page
    ui::Dial resonance, gain, output, attack, release, synth;
    ui::Pills loopSync, stutterFollows, smearHifi;

    // pedal page
    std::array<std::unique_ptr<ui::FootswitchCard>, 4> footCards;
    ui::ExpressionMeter expression;
    ui::FootInputLabel footInput;

    // strip
    ui::Pebble pebble;
    std::array<std::unique_ptr<ui::FootButton>, 4> foot;
    ui::BigButton keepButton, bypassButton;
    juce::TextEditor noteEditor;
    int noteNumber = 0, lastKeepPulse = 0, lastTrick = -1;
    double noteUntil = 0.0;
    juce::String mood, moodSub;

    std::vector<juce::Component*> panel, tapeOnly, looperOnly, deepOnly, pedalOnly;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (UnspoolEditor)
};
