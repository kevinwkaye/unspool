#include "PluginEditor.h"
#include "BinaryData.h"

using namespace juce;

namespace ff
{
Font font (float height, float kerning)
{
    static Typeface::Ptr typeface = Typeface::createSystemTypefaceFor (BinaryData::RobotoCondensedBold_ttf, BinaryData::RobotoCondensedBold_ttfSize);
    return Font (FontOptions (typeface).withHeight (height).withKerningFactor (kerning));
}

void label (Graphics& g, const String& text, Rectangle<int> r, Justification j, Colour c, float size)
{
    g.setColour (c);
    g.setFont (font (size, 0.08f));
    g.drawText (text, r, j, false);
}
} // namespace ff

namespace ui
{
static double nowSeconds() { return Time::getMillisecondCounterHiRes() * 0.001; }
static float rawOf (UnspoolProcessor& p, const char* id) { return p.apvts.getRawParameterValue (id)->load(); }
static int idxOf (UnspoolProcessor& p, const char* id) { return roundToInt (rawOf (p, id)); }

static void setParam (RangedAudioParameter* p, float plain)
{
    if (p == nullptr) return;
    p->beginChangeGesture();
    p->setValueNotifyingHost (p->convertTo0to1 (plain));
    p->endChangeGesture();
}

void pill (Graphics& g, Rectangle<float> b, const String& text, bool on, float size)
{
    const float r = b.getHeight() * 0.5f;
    if (on) { g.setColour (ff::ink); g.fillRoundedRectangle (b, r); }
    else { g.setColour (ff::line); g.drawRoundedRectangle (b.reduced (1.0f), r, 2.0f); }
    g.setColour (on ? ff::bg : ff::ink);
    g.setFont (ff::font (size, 0.06f));
    g.drawFittedText (text, b.reduced (4.0f, 0.0f).toNearestInt(), Justification::centred, 1, 0.8f);
}

// =====================================================================================
// FlipCard
// =====================================================================================
void FlipCard::setValue (const String& v)
{
    if (v == current) return;
    previous = current;
    current = v;
    progress = previous.isEmpty() ? 1.0f : 0.0f;
    repaint();
}

void FlipCard::advance (double dt)
{
    if (progress < 1.0f) { progress = jmin (1.0f, progress + (float) (dt / 0.26)); repaint(); }
}

void FlipCard::drawHalf (Graphics& g, Rectangle<float> card, const String& text, bool top, float scale, bool shade)
{
    const float hinge = card.getCentreY(), halfH = card.getHeight() * 0.5f;
    if (scale <= 0.001f) return;
    Graphics::ScopedSaveState save (g);
    auto clip = top ? Rectangle<float> (card.getX(), hinge - halfH * scale, card.getWidth(), halfH * scale)
                    : Rectangle<float> (card.getX(), hinge, card.getWidth(), halfH * scale);
    g.reduceClipRegion (clip.getSmallestIntegerContainer());
    g.addTransform (AffineTransform::scale (1.0f, scale, 0.0f, hinge));
    if (top) g.setGradientFill (ColourGradient (ff::cardHi, 0, card.getY(), ff::card, 0, hinge, false));
    else     g.setGradientFill (ColourGradient (ff::card, 0, hinge, ff::cardLow, 0, card.getBottom(), false));
    g.fillRoundedRectangle (card, 7.0f);
    g.setColour (ff::cardInk);
    g.setFont (ff::font (textHeight, 0.02f));
    g.drawFittedText (text, card.reduced (6.0f, 0.0f).toNearestInt(), Justification::centred, 1, 0.6f);
    if (shade) { g.setColour (Colours::black.withAlpha (0.45f * (1.0f - scale))); g.fillRoundedRectangle (card, 7.0f); }
}

void FlipCard::paint (Graphics& g)
{
    auto outer = getLocalBounds().toFloat();
    g.setColour (ff::housing);
    g.fillRoundedRectangle (outer, 10.0f);
    auto card = outer.reduced (6.0f);
    if (progress >= 1.0f) { drawHalf (g, card, current, true, 1.0f, false); drawHalf (g, card, current, false, 1.0f, false); }
    else
    {
        drawHalf (g, card, current, true, 1.0f, false);
        drawHalf (g, card, previous, false, 1.0f, false);
        const float eased = 1.0f - std::pow (1.0f - progress, 2.0f);
        if (eased < 0.5f) drawHalf (g, card, previous, true, 1.0f - eased * 2.0f, true);
        else              drawHalf (g, card, current, false, (eased - 0.5f) * 2.0f, true);
    }
    g.setColour (Colours::black);
    g.fillRect (card.getX(), card.getCentreY() - 1.5f, card.getWidth(), 3.0f);
    g.setColour (ff::pin);
    g.fillRoundedRectangle (outer.getX() + 1.0f, card.getCentreY() - 6.0f, 3.0f, 12.0f, 1.0f);
    g.fillRoundedRectangle (outer.getRight() - 4.0f, card.getCentreY() - 6.0f, 3.0f, 12.0f, 1.0f);
}

// =====================================================================================
// Pills
// =====================================================================================
Pills::Pills (AudioProcessorValueTreeState& s, const String& paramId, StringArray l, float size) : labels (std::move (l)), textSize (size)
{
    setMouseCursor (MouseCursor::PointingHandCursor);
    attachment = std::make_unique<ParameterAttachment> (*s.getParameter (paramId), [this] (float v) { selected = (int) std::lround (v); repaint(); });
    attachment->sendInitialUpdate();
}

Rectangle<float> Pills::cell (int i) const
{
    const int n = labels.size();
    const float gap = 8.0f, w = ((float) getWidth() - gap * (float) (n - 1)) / (float) n;
    return { (float) i * (w + gap), 0.0f, w, (float) getHeight() };
}

void Pills::paint (Graphics& g) { for (int i = 0; i < labels.size(); ++i) pill (g, cell (i).reduced (1.0f), labels[i], i == selected, textSize); }

void Pills::mouseDown (const MouseEvent& e)
{
    for (int i = 0; i < labels.size(); ++i)
        if (cell (i).contains (e.position)) { attachment->setValueAsCompleteGesture ((float) i); return; }
}

// =====================================================================================
// Knobs and sliders
// =====================================================================================
void FlipLookAndFeel::drawLinearSlider (Graphics& g, int x, int y, int w, int h, float pos, float, float, Slider::SliderStyle, Slider& s)
{
    // Wear runs from new tape to ruined. The looper's sliders are plain
    const float cy = (float) y + (float) h * 0.5f, left = (float) x + 7.0f, right = (float) (x + w) - 7.0f;
    ColourGradient track (ff::ink, left, 0, ff::red, right, 0, false);
    track.addColour (0.42, ff::wow); track.addColour (0.78, ff::worn);
    if (s.getProperties()["plain"]) g.setColour (ff::line); else g.setGradientFill (track);
    g.fillRoundedRectangle (left, cy - 4.0f, right - left, 8.0f, 4.0f);
    g.setColour (ff::ink);
    g.fillEllipse (pos - 11.0f, cy - 11.0f, 22.0f, 22.0f);
    g.setColour (ff::face);
    g.drawEllipse (pos - 11.0f, cy - 11.0f, 22.0f, 22.0f, 3.0f);
}

void FlipLookAndFeel::drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos, float start, float end, Slider& s)
{
    const Colour handColour ((uint32) (int64) s.getProperties().getWithDefault ("hand", (int64) ff::ink.getARGB()));
    const float size = (float) jmin (w, h);
    const Point<float> c ((float) x + (float) w * 0.5f, (float) y + (float) h * 0.5f);
    const float r = size * 0.5f - 1.0f;
    g.setColour (ff::ring);
    g.fillEllipse (c.x - r, c.y - r, r * 2, r * 2);
    g.setColour (ff::bg);
    g.fillEllipse (c.x - r * 0.9f, c.y - r * 0.9f, r * 1.8f, r * 1.8f);
    g.setColour (ff::ink);
    for (int i = 0; i <= 10; ++i)
    {
        const float a = start + (end - start) * (float) i / 10.0f;
        g.drawLine ({ { c.x + std::sin (a) * r * 0.80f, c.y - std::cos (a) * r * 0.80f }, { c.x + std::sin (a) * r * 0.92f, c.y - std::cos (a) * r * 0.92f } }, 2.0f);
    }
    Path hand;
    hand.addRoundedRectangle (-3.0f, -r * 0.68f, 6.0f, r * 0.83f, 2.0f);
    g.setColour (handColour);
    g.fillPath (hand, AffineTransform::rotation (start + pos * (end - start)).translated (c));
    g.setColour (ff::ink);
    g.fillEllipse (c.x - 5.0f, c.y - 5.0f, 10.0f, 10.0f);
    g.setColour (ff::bg);
    g.fillEllipse (c.x - 1.8f, c.y - 1.8f, 3.6f, 3.6f);
}

Dial::Dial (AudioProcessorValueTreeState& s, const String& paramId, const String& c, Colour hand, int size) : caption (c), knobSize (size)
{
    slider.getProperties().set ("hand", (int64) hand.getARGB());
    param = s.getParameter (paramId);
    slider.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
    slider.setRotaryParameters (MathConstants<float>::pi * 1.25f, MathConstants<float>::pi * 2.75f, true);
    slider.setMouseCursor (MouseCursor::PointingHandCursor);
    slider.onValueChange = [this] { repaint(); };
    addAndMakeVisible (slider);
    attachment = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (s, paramId, slider);
    slider.setDoubleClickReturnValue (true, (double) param->convertFrom0to1 (param->getDefaultValue()));
}

void Dial::resized() { slider.setBounds (getLocalBounds().withTrimmedTop (18).withTrimmedBottom (22).withSizeKeepingCentre (knobSize, knobSize)); }

void Dial::paint (Graphics& g)
{
    auto r = getLocalBounds();
    ff::label (g, caption.toUpperCase(), r.removeFromTop (16), Justification::centred, ff::dim, 12.0f);
    ff::label (g, (shown ? shown() : param->getCurrentValueAsText()).toUpperCase(), r.removeFromBottom (18), Justification::centred, ff::ink, 14.0f);
}

ParamChip::ParamChip (AudioProcessorValueTreeState& s, const String& paramId, const String& t) : text (t)
{
    setMouseCursor (MouseCursor::PointingHandCursor);
    attachment = std::make_unique<ParameterAttachment> (*s.getParameter (paramId), [this] (float v) { lit = v > 0.5f; repaint(); });
    attachment->sendInitialUpdate();
}

// =====================================================================================
// Presets
// =====================================================================================
void PresetPicker::paint (Graphics& g)
{
    auto b = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (ff::line);
    g.drawRoundedRectangle (b, b.getHeight() * 0.5f, 2.0f);
    ff::label (g, "<", { 0, 0, 30, getHeight() }, Justification::centred, ff::ink, 16.0f);
    ff::label (g, ">", { getWidth() - 30, 0, 30, getHeight() }, Justification::centred, ff::ink, 16.0f);
    ff::label (g, proc.presetName().toUpperCase(), { 30, 0, getWidth() - 60, getHeight() }, Justification::centred, ff::ink, 14.0f);
}

void PresetPicker::mouseDown (const MouseEvent& e)
{
    if (e.x < 34) { proc.nextPreset (-1); return; }
    if (e.x > getWidth() - 34) { proc.nextPreset (1); return; }
    PopupMenu m;
    int i = 0;
    for (const auto& p : presets::all()) { m.addItem (i + 1, p.name, true, i == idxOf (proc, ParamIDs::preset)); ++i; }
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (this), [this] (int r) { if (r > 0) proc.nextPreset (r - 1 - idxOf (proc, ParamIDs::preset)); });
}

// =====================================================================================
// The reel
// =====================================================================================
struct Stage { const char* name; float from, to; Colour colour; };
static const Stage& stageAt (float wear)
{
    static const Stage s[4] = { { "NEW", 0.0f, 0.1f, ff::ink }, { "LOVED", 0.1f, 0.42f, ff::wow }, { "WORN", 0.42f, 0.8f, ff::worn }, { "RUINED", 0.8f, 1.01f, ff::red } };
    return s[wear < 0.1f ? 0 : (wear < 0.42f ? 1 : (wear < 0.8f ? 2 : 3))];
}
static float wearDeg (float v) { return -130.0f + 260.0f * v; }
static Point<float> at (Point<float> c, float deg, float r)
{
    const float a = degreesToRadians (deg);
    return { c.x + std::sin (a) * r, c.y - std::cos (a) * r };
}

void ReelDial::mouseDown (const MouseEvent&) { start = rawOf (proc, ParamIDs::wear); }
void ReelDial::mouseDrag (const MouseEvent& e)
{
    setParam (proc.apvts.getParameter (ParamIDs::wear), jlimit (0.0f, 1.0f, start + (float) (e.getDistanceFromDragStartX() - e.getDistanceFromDragStartY()) / 220.0f));
}

void ReelDial::update (double dt)
{
    auto& u = proc.getEngine().ui;
    const float w = u.wear.load(), speed = rawOf (proc, ParamIDs::bypass) > 0.5f ? 0.0f : u.speed.load();
    turn = std::fmod (turn + (float) dt * speed * 110.0f * (1.0f + 0.3f * w * rawOf (proc, ParamIDs::wow) * u.wobble.load()), 360.0f);
    off += (float) dt * speed * 4.0f;
    repaint();
}

void ReelDial::paint (Graphics& g)
{
    auto& u = proc.getEngine().ui;
    const float v = u.wear.load();
    const Point<float> c (174.0f, 112.0f);
    const float R = 96.0f;
    auto arc = [&] (float a, float b) { Path p; p.addCentredArc (c.x, c.y, R, R, 0.0f, degreesToRadians (a), degreesToRadians (b), true); return p; };
    auto disc = [&] (float r, Colour col) { g.setColour (col); g.fillEllipse (c.x - r, c.y - r, r * 2, r * 2); };
    for (float x : { 0.05f, 0.3f, 0.6f, 0.9f })
    {
        const auto& s = stageAt (x);
        const float a = wearDeg (s.from) + 1.5f, b = wearDeg (jmin (1.0f, s.to)) - 1.5f, m = (a + b) * 0.5f;
        g.setColour (s.colour.withAlpha (0.4f));
        g.strokePath (arc (a, b), PathStrokeType (4.0f));
        const auto p = at (c, m, R + 12);
        ff::label (g, s.name, { (int) p.x - (m < 0 ? 60 : 0), (int) p.y - 8, 60, 16 }, m < 0 ? Justification::centredRight : Justification::centredLeft, s.colour, 13.0f);
    }
    if (v > 0.01f)
    {
        g.setColour (stageAt (v).colour);
        g.strokePath (arc (-130.0f, wearDeg (v)), PathStrokeType (6.0f, PathStrokeType::curved, PathStrokeType::rounded));
    }
    // the tape on the reel, then the hub with its three windows
    disc (84, ff::tape);
    g.setColour (ff::tapeDark);
    for (float r = 62; r < 84; r += 5) g.drawEllipse (c.x - r, c.y - r, r * 2, r * 2, 1.0f);
    disc (58, ff::ink);
    g.setColour (ff::bg);
    for (int i = 0; i < 3; ++i)
    {
        Path w;
        w.addCentredArc (0, 0, 50, 50, 0, -0.43f, 0.43f, true);
        w.addCentredArc (0, 0, 25, 25, 0, 0.5f, -0.5f, false);
        w.closeSubPath();
        g.fillPath (w, AffineTransform::rotation (degreesToRadians (turn + 120.0f * (float) i)).translated (c));
    }
    Path hand;
    hand.addRectangle (-2.0f, -88.0f, 4.0f, 88.0f);
    g.setColour (ff::red);
    g.fillPath (hand, AffineTransform::rotation (degreesToRadians (wearDeg (v))).translated (c));
    disc (11, ff::red);
    disc (4, ff::bg);

    // the ribbon: it sways with wow, shivers with flutter, creases with crinkle and fades in a dropout
    const float wo = rawOf (proc, ParamIDs::wow), fl = rawOf (proc, ParamIDs::flutter), cr = rawOf (proc, ParamIDs::crinkle);
    Path rib;
    for (int x = 0; x <= 348; x += 6)
    {
        const float fx = (float) x;
        const float y = 244.0f + v * (wo * 8.0f * std::sin (fx / 46.0f + off) + fl * 2.6f * std::sin (fx / 7.0f + off * 5.0f)
                                      + cr * 5.0f * std::sin (fx * 1.7f + std::floor (off * 3.0f)) * jmax (0.0f, std::sin (fx / 31.0f + off)));
        if (x == 0) rib.startNewSubPath (fx, y); else rib.lineTo (fx, y);
    }
    g.setColour (ff::tape.withMultipliedAlpha (0.3f + 0.7f * u.tape.load()));
    g.strokePath (rib, PathStrokeType (13.0f));
    g.setColour (ff::worn.withMultipliedAlpha (0.3f + 0.7f * u.tape.load()));
    g.strokePath (rib, PathStrokeType (2.0f));
}

// =====================================================================================
// Tricks
// =====================================================================================
TrickPills::TrickPills (UnspoolProcessor& p)
{
    setMouseCursor (MouseCursor::PointingHandCursor);
    attachment = std::make_unique<ParameterAttachment> (*p.apvts.getParameter (ParamIDs::trick), [this] (float v) { selected = (int) std::lround (v); repaint(); });
    attachment->sendInitialUpdate();
}

Rectangle<float> TrickPills::cell (int i) const
{
    const int n = i < 4 ? 4 : 3, k = i < 4 ? i : i - 4;
    const float w = ((float) getWidth() - 6.0f * (float) (n - 1)) / (float) n;
    return { (float) k * (w + 6.0f), i < 4 ? 0.0f : 38.0f, w, 32.0f };
}

void TrickPills::paint (Graphics& g) { for (int i = 0; i < un::kTricks; ++i) pill (g, cell (i).reduced (1.0f), trickNames()[i].toUpperCase(), i == selected, 12.0f); }
void TrickPills::mouseDown (const MouseEvent& e) { for (int i = 0; i < un::kTricks; ++i) if (cell (i).contains (e.position)) { attachment->setValueAsCompleteGesture ((float) i); return; } }

// =====================================================================================
// Loop tracks
// =====================================================================================
static const char* const scaleNames[5] = { "FREE", "SEMITONES", "FOURTHS", "FIFTHS", "OCTAVES" };

TrackRow::TrackRow (UnspoolProcessor& p, int track)
    : proc (p), k (track), pick (String (track + 1), [this] { proc.pickTrack (k); }, 16.0f),
      scaleChip ("FREE", [this] { setParam (proc.apvts.getParameter (ParamIDs::scale[k]), (float) ((idxOf (proc, ParamIDs::scale[k]) + 1) % 5)); }, 11.0f),
      direction ("FORWARD", [this] { setParam (proc.apvts.getParameter (ParamIDs::back[k]), rawOf (proc, ParamIDs::back[k]) > 0.5f ? 0.0f : 1.0f); }, 11.0f)
{
    for (auto* s : { &speed, &level })
    {
        s->setSliderStyle (Slider::LinearHorizontal);
        s->setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
        s->getProperties().set ("plain", true);
        s->setMouseCursor (MouseCursor::PointingHandCursor);
        addAndMakeVisible (s);
    }
    speedAttach = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (p.apvts, ParamIDs::speed[k], speed);
    levelAttach = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (p.apvts, ParamIDs::level[k], level);
    speed.setDoubleClickReturnValue (true, 0.0);
    level.setDoubleClickReturnValue (true, 0.8);
    for (auto* c : { &pick, &scaleChip, &direction }) addAndMakeVisible (c);
}

void TrackRow::resized()
{
    pick.setBounds (0, 4, 44, 32);
    direction.setBounds (298, 5, 90, 28);
    scaleChip.setBounds (52, 44, 90, 28);
    speed.setBounds (146, 44, 122, 28);
    level.setBounds (298, 44, 90, 28);
}

void TrackRow::mouseDown (const MouseEvent&) { proc.pickTrack (k); }

void TrackRow::tick()
{
    auto& u = proc.getEngine().looper.ui[(size_t) k];
    const int n = u.length.load(), state = u.state.load();
    pick.setLit (idxOf (proc, ParamIDs::track) == k);
    scaleChip.setText (scaleNames[jlimit (0, 4, idxOf (proc, ParamIDs::scale[k]))]);
    direction.setText (rawOf (proc, ParamIDs::back[k]) > 0.5f ? "BACKWARDS" : "FORWARD");
    // the drawing is worked out a few times a second at most, and only while something's changing
    const bool moving = state == un::LooperUi::Recording || state == un::LooperUi::Overdubbing;
    if ((n != lastLength || moving) && --wait <= 0)
    {
        wait = 12;
        lastLength = moving ? -1 : n;
        const auto& loop = proc.getEngine().looper.track (k);
        for (int i = 0; i < 60; ++i)
        {
            float m = 0;
            if (n > 0) { const int from = (int) ((double) i * n / 60.0), step = jmax (1, n / 60 / 40); for (int j = 0; j < 40; ++j) { const int q = from + j * step; if (q < n && q < loop.room()) m = jmax (m, std::abs (loop.l[(size_t) q])); } }
            shape[(size_t) i] = m;
        }
    }
    repaint();
}

void TrackRow::paint (Graphics& g)
{
    auto& u = proc.getEngine().looper.ui[(size_t) k];
    const int state = u.state.load();
    const Rectangle<float> box (52.0f, 2.0f, 238.0f, 36.0f);
    g.setColour (ff::housing);
    g.fillRoundedRectangle (box, 8.0f);
    if (state == un::LooperUi::Empty) ff::label (g, "EMPTY", box.toNearestInt(), Justification::centred, ff::faint, 12.0f);
    else
    {
        g.setColour (state == un::LooperUi::Playing ? ff::worn : ff::red);
        for (int i = 0; i < 60; ++i) { const float h = jmin (32.0f, 1.5f + shape[(size_t) i] * 56.0f); g.fillRoundedRectangle (56.0f + (float) i * 3.9f, 20.0f - h * 0.5f, 2.4f, h, 1.2f); }
        g.setColour (ff::ink);
        g.fillRect (55.0f + 231.0f * u.at.load(), 4.0f, 2.0f, 32.0f);
    }
    const float semis = un::trackSemis (rawOf (proc, ParamIDs::speed[k]), idxOf (proc, ParamIDs::scale[k]));
    ff::label (g, std::abs (semis) < 0.05f ? String ("1X") : (semis > 0 ? "+" : "") + String (semis, idxOf (proc, ParamIDs::scale[k]) == 0 ? 1 : 0), { 262, 44, 36, 28 }, Justification::centred, ff::ink, 12.0f);
}

// =====================================================================================
// Strip controls
// =====================================================================================
void FootButton::setJob (const String& a, const String& b, bool l, Colour c)
{
    if (a != job1 || b != job2 || l != lit || c != glow) { job1 = a; job2 = b; lit = l; glow = c; repaint(); }
}

void FootButton::paint (Graphics& g)
{
    const bool down = (proc.uiFootDown.load() >> sw) & 1;
    auto b = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (down ? ff::ink : ff::bg);
    g.fillRoundedRectangle (b, 14.0f);
    g.setColour (down ? ff::ink : (lit ? glow : ff::line));
    g.drawRoundedRectangle (b, 14.0f, 2.0f);
    const auto text = down ? ff::bg : ff::ink, sub = down ? ff::bg : ff::dim;
    ff::label (g, String::charToString ((juce_wchar) ('A' + sw)), { 12, 6, 40, 28 }, Justification::centredLeft, text, 24.0f);
    ff::label (g, job1, { 12, 36, getWidth() - 16, 18 }, Justification::centredLeft, sub, 12.0f);
    ff::label (g, job2, { 12, 54, getWidth() - 16, 18 }, Justification::centredLeft, sub, 12.0f);
}

void BigButton::set (const String& m, const String& s, Colour c)
{
    if (m == mainText && s == smallText && c == borderColour) return;
    mainText = m; smallText = s; borderColour = c;
    repaint();
}

void BigButton::paint (Graphics& g)
{
    auto b = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (pressed ? ff::ring : ff::bg);
    g.fillRoundedRectangle (b, b.getHeight() * 0.5f);
    g.setColour (borderColour);
    g.drawRoundedRectangle (b, b.getHeight() * 0.5f, 2.0f);
    const float top = b.getCentreY() - 14.0f;
    ff::label (g, mainText, Rectangle<float> (b.getX(), top, b.getWidth(), 16.0f).toNearestInt(), Justification::centred, ff::ink, 16.0f);
    ff::label (g, smallText, Rectangle<float> (b.getX(), top + 18.0f, b.getWidth(), 12.0f).toNearestInt(), Justification::centred, ff::dim, 10.5f);
}

void BigButton::mouseDown (const MouseEvent& e)
{
    if (e.mods.isPopupMenu()) { if (onRightClick) onRightClick(); return; }
    pressed = true; repaint();
    if (onDown) onDown();
}

// =====================================================================================
// Pedal page
// =====================================================================================
FootswitchCard::FootswitchCard (UnspoolProcessor& p, int s)
    : proc (p), sw (s), learn ("LEARN", [this] { proc.learnFootswitch (sw); }), reset ("DEFAULTS", [this] { proc.resetFootswitches(); })
{
    letter.setTextHeight (54.0f);
    letter.setValue (String::charToString ((juce_wchar) ('A' + s)));
    addAndMakeVisible (letter);
    addAndMakeVisible (learn);
    addAndMakeVisible (reset);
}

void FootswitchCard::resized()
{
    letter.setBounds (16, 40, getWidth() - 32, 90);
    learn.setBounds (16, getHeight() - 48, (getWidth() - 40) / 2, 32);
    reset.setBounds (getWidth() / 2 + 4, getHeight() - 48, (getWidth() - 40) / 2, 32);
}

void FootswitchCard::paint (Graphics& g)
{
    g.setColour (ff::face);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 12.0f);
    ff::label (g, "FOOTSWITCH", { 16, 14, 200, 18 });
    static const char* taps[4] = { "ON / OFF", "TRICK IN / OUT", "NEXT TRICK", "RECORD / LOOP" };
    static const char* holds[4] = { "NEXT PRESET", "TRICK WHILE HELD", "NEXT TRACK", "CLEAR TRACK" };
    struct Row { const char* k; String v; };
    const Row rows[3] = { { "TAP", taps[sw] }, { "HOLD", holds[sw] }, { "LISTENS FOR", sends } };
    int y = 142;
    for (const auto& r : rows)
    {
        g.setColour (ff::ring);
        g.fillRect (16, y, getWidth() - 32, 2);
        ff::label (g, r.k, { 16, y + 4, 110, 26 }, Justification::centredLeft, ff::dim, 12.0f);
        ff::label (g, r.v, { 110, y + 4, getWidth() - 126, 26 }, Justification::centredRight, ff::ink, 13.0f);
        y += 32;
    }
    ff::label (g, sw == 1 ? "HALO AND ERODE: HOLD TO RECORD" : (sw < 2 ? "" : "C+D  HOLD 1 S: KEEPER"), { 16, y + 8, getWidth() - 32, 18 }, Justification::centredLeft, ff::dim, 11.0f);
}

void FootswitchCard::tick()
{
    const auto& s = proc.pedals();
    const String t = "CH " + String (s.fsChannel[(size_t) sw]) + String::fromUTF8 (" · CC ") + String (s.fsCC[(size_t) sw]);
    if (t != sends) { sends = t; repaint(); }
    learn.setLit (proc.learningWhat() == sw);
    learn.setText (proc.learningWhat() == sw ? "PRESS IT NOW" : "LEARN");
    letter.setAlpha (((proc.uiFootDown.load() >> sw) & 1) ? 0.6f : 1.0f);
}

void ExpressionMeter::paint (Graphics& g)
{
    const auto& s = proc.pedals();
    String text = String::fromUTF8 ("EXPRESSION · CH ") + String (s.expChannel) + String::fromUTF8 (" · CC ") + String (s.expCC)
                + String::fromUTF8 (" · MOVES WEAR") + "  v";
    if (proc.isCalibrating()) text = "ROCK HEEL TO TOE";
    else if (proc.learningWhat() == UnspoolProcessor::LearnExpression) text = "MOVE THE PEDAL";
    ff::label (g, text, { 0, 0, getWidth(), 18 }, Justification::centredLeft, proc.isCalibrating() ? ff::ink : ff::dim, 12.0f);
    const float v = proc.expressionLevel();
    const float x0 = 10.0f, w = (float) getWidth() - 20.0f, y = 26.0f;
    g.setColour (ff::ring);
    g.fillRoundedRectangle (x0, y, w, 10.0f, 5.0f);
    g.setColour (nowSeconds() - proc.lastExpressionMove() < 1.5 ? ff::ink : ff::dim);
    g.fillRoundedRectangle (x0, y, w * v, 10.0f, 5.0f);
    g.fillEllipse (x0 + w * v - 9.0f, y - 4.0f, 18.0f, 18.0f);
}

void ExpressionMeter::mouseDown (const MouseEvent&)
{
    PopupMenu curves, smooth;
    const char* const curveNames[3] = { "Linear", "Slow start", "Fast start" };
    for (int i = 0; i < 3; ++i) curves.addItem (200 + i, curveNames[i], true, proc.pedals().curve == i);
    const char* const smoothNames[3] = { "Off", "Low", "High" };
    for (int i = 0; i < 3; ++i) smooth.addItem (300 + i, smoothNames[i], true, proc.pedals().expSmooth == i);
    PopupMenu m;
    m.addItem (1, "Calibrate heel and toe");
    m.addItem (2, "Learn expression pedal");
    m.addSubMenu ("Curve", curves);
    m.addSubMenu ("Smoothing", smooth);
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (this), [this] (int r)
    {
        if (r == 1) proc.calibrateExpression();
        else if (r == 2) proc.learnExpression();
        else if (r >= 200 && r < 300) { proc.pedals().curve = r - 200; proc.savePedals(); }
        else if (r >= 300) { proc.pedals().expSmooth = r - 300; proc.savePedals(); }
        repaint();
    });
}

void FootInputLabel::paint (Graphics& g)
{
    g.setColour (proc.pedalsDirect() ? ff::green : ff::ring);
    g.fillEllipse (0.0f, (float) getHeight() * 0.5f - 4.0f, 8.0f, 8.0f);
    ff::label (g, String::fromUTF8 ("FOOTSWITCHES · ") + (proc.pedalsDirect() ? "HEARD DIRECTLY" : "THROUGH ABLETON") + "  v",
               getLocalBounds().withTrimmedLeft (14), Justification::centredLeft, ff::dim, 12.0f);
}

void FootInputLabel::mouseDown (const MouseEvent&)
{
    PopupMenu m;
    m.addSectionHeader ("Footswitch input");
    m.addItem (-1, proc.footInputStatus(), false, false);
    const auto chosen = proc.footDevice();
    m.addItem (10, "Find my footswitch automatically", true, chosen.isEmpty());
    const auto devices = DirectMidiInput::deviceNames();
    for (int i = 0; i < devices.size() && i < 40; ++i) m.addItem (100 + i, "Use " + devices[i], true, chosen == devices[i]);
    m.addItem (11, "Only from a MIDI track in Ableton", true, chosen == "none");
    PopupMenu map;
    map.addItem (300, "Off", true, proc.pedals().pedalMapChannel == 0);
    for (int i = 1; i <= 16; ++i) map.addItem (300 + i, "Channel " + String (i), true, proc.pedals().pedalMapChannel == i);
    m.addSubMenu ("Original pedal MIDI map", map);
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (this), [this, devices] (int r)
    {
        if (r == 10) proc.setFootDevice ({});
        else if (r == 11) proc.setFootDevice ("none");
        else if (r >= 300) { proc.pedals().pedalMapChannel = r - 300; proc.savePedals(); }
        else if (r >= 100 && r - 100 < devices.size()) proc.setFootDevice (devices[r - 100]);
        repaint();
    });
}

// =====================================================================================
// Pebble
// =====================================================================================
void Pebble::update (double t, double dt, float w)
{
    now = t; wear = w;
    asleep = rawOf (proc, ParamIDs::bypass) > 0.5f;
    busy = proc.getEngine().ui.trickState.load() > 0;
    loud += (jmin (1.0f, proc.getEngine().ui.output.load() * 1.4f) - loud) * (float) (1.0 - std::exp (-dt / 0.05));
    const int pulse = proc.uiFootPulse.load();
    if (pulse != lastPulse) { lastPulse = pulse; jump = 0.5f; }
    jump *= (float) std::exp (-dt / 0.1);
    nodT *= (float) std::exp (-dt / 0.5);
    sway = proc.getEngine().ui.wobble.load() * w * rawOf (proc, ParamIDs::wow) * 11.0f;
    auto& r = Random::getSystemRandom();
    if (t > nextBlink) { blinkUntil = t + 0.14; nextBlink = t + 2.2 + r.nextDouble() * 3.0; }
    blinking = t < blinkUntil;
    repaint();
}

void Pebble::paint (Graphics& g)
{
    auto a = getLocalBounds().toFloat();
    const float s = a.getWidth() / 172.0f, u = asleep ? 0.0f : wear;
    const float lift = jump * 14.0f - nodT * 10.0f * (float) std::sin (nodT * 12.0f);
    const auto tf = AffineTransform::rotation (degreesToRadians (asleep ? 0.0f : sway + (float) std::sin (now / 0.9) * 1.5f), 100.0f, 156.0f).translated (-100.0f, -184.0f - lift)
                        .scaled (s).translated (a.getCentreX() + 2.0f, a.getBottom());
    auto fill = [&] (const Path& p, Colour col) { g.setColour (col); g.fillPath (p, tf); };
    auto ell = [&] (float cx, float cy, float rx, float ry, Colour col) { Path p; p.addEllipse (cx - rx, cy - ry, rx * 2, ry * 2); fill (p, col); };
    auto stroke = [&] (const Path& p, float w, Colour col) { g.setColour (col); g.strokePath (p, PathStrokeType (w, PathStrokeType::curved, PathStrokeType::rounded), tf); };

    ell (107, 117, 58, 47, ff::blobShade);
    ell (100, 108, 58, 48, ff::blob);
    if (asleep || blinking)
        for (float ex : { 82.0f, 122.0f }) { Path lid; lid.startNewSubPath (ex - 12, 100); lid.quadraticTo (ex, 108, ex + 12, 100); stroke (lid, 5.0f, ff::faceInk); }
    else
        for (float ex : { 82.0f, 122.0f })
        {
            // a trick makes his eyes go in and out of true
            const float cross = busy ? 4.0f * (float) std::sin (now * 7.0) * (ex < 100 ? 1.0f : -1.0f) : 0.0f;
            ell (ex, 102, 14, 14, ff::eye); ell (ex + 2 + cross, 103, 7, 7, ff::faceInk);
        }
    ell (102, 128, 7.0f, 2.5f + (asleep ? 0.0f : loud * 7.0f + (busy ? 3.0f : 0.0f)), ff::faceInk);

    // the tape, one loop more for every bit of wear
    for (int i = 0; i < 5; ++i)
    {
        const float alpha = jlimit (0.0f, 1.0f, (u - 0.12f - (float) i * 0.16f) * 7.0f);
        if (alpha <= 0) break;
        Path p;
        if (i == 0) { p.startNewSubPath (42, 120); p.quadraticTo (98, 174, 158, 114); }
        else if (i == 1) { p.startNewSubPath (46, 80); p.quadraticTo (104, 34, 156, 88); }
        else if (i == 2) { p.startNewSubPath (40, 104); p.cubicTo (20, 130, 38, 160, 62, 150); p.cubicTo (86, 140, 118, 176, 150, 146); }
        else if (i == 3) { p.startNewSubPath (58, 66); p.cubicTo (78, 26, 96, 74, 118, 48); p.cubicTo (140, 22, 160, 58, 170, 92); }
        else { p.startNewSubPath (44, 140); p.quadraticTo (104, 126, 160, 138); }
        stroke (p, 8.0f, ff::tape.withAlpha (alpha));
        stroke (p, 1.4f, ff::worn.withAlpha (alpha * 0.8f));
    }
}
} // namespace ui

// =====================================================================================
// Editor
// =====================================================================================
using namespace ui;
namespace P = ParamIDs;

UnspoolEditor::UnspoolEditor (UnspoolProcessor& p)
    : AudioProcessorEditor (p), proc (p),
      viewTape ("TAPE", [this] { setView (View::Tape); }, 13.0f), viewLooper ("LOOPER", [this] { setView (View::Looper); }, 13.0f),
      viewDeep ("DEEP", [this] { setView (View::Deep); }, 13.0f), viewPedal ("PEDAL", [this] { setView (View::Pedal); }, 13.0f),
      presetPicker (p), reel (p),
      saturate (p.apvts, P::saturate, { "SQUEEZE", "SATURATE" }, 12.0f),
      mix (p.apvts, P::mix, "Mix"), lp (p.apvts, P::lp, "Low pass"), hp (p.apvts, P::hp, "High pass"), squeeze (p.apvts, P::squeeze, "Amount"),
      wow (p.apvts, P::wow, "Wow", ff::wow), wowSpeed (p.apvts, P::wowSpeed, "Wow speed", ff::wow), flutter (p.apvts, P::flutter, "Flutter", ff::wow), flutterSpeed (p.apvts, P::flutterSpeed, "Flutter speed", ff::wow),
      dropout (p.apvts, P::dropout, "Dropout", ff::worn), chance (p.apvts, P::chance, "Chance", ff::worn), crinkle (p.apvts, P::crinkle, "Crinkle", ff::worn), noise (p.apvts, P::noise, "Noise", ff::worn),
      recordButton ("RECORD TRACK 1", [this] { proc.recordPressed(); }), clearButton ("CLEAR TRACK", [this] { proc.clearTrack (idx (P::track)); }),
      clearAllButton ("CLEAR ALL", [this] { setParam (proc.apvts.getParameter (P::clearAll), 1.0f); }),
      tricks (p), trickButton ("START", [this] { proc.trickPressed(); }),
      place (p.apvts, P::place, "Place", ff::teal), decay (p.apvts, P::decay, "Decay", ff::teal),
      resonance (p.apvts, P::resonance, "Resonance", ff::ink, 66), gain (p.apvts, P::gain, "Tape gain", ff::ink, 66), output (p.apvts, P::output, "Output", ff::ink, 66),
      attack (p.apvts, P::attack, "Attack", ff::red, 66), release (p.apvts, P::release, "Release", ff::red, 66), synth (p.apvts, P::synth, "Level", ff::red, 66),
      loopSync (p.apvts, P::loopSync, { "FREE", "BEATS", "BARS" }, 12.0f), stutterFollows (p.apvts, P::stutterFollows, { "YOUR FOOT", "YOUR NOTES" }, 12.0f), smearHifi (p.apvts, P::smearHifi, { "LO-FI", "HI-FI" }, 12.0f),
      expression (p), footInput (p), pebble (p)
{
    setLookAndFeel (&lnf);
    wordCard.setTextHeight (36.0f); wearCard.setTextHeight (30.0f); trickCard.setTextHeight (32.0f);
    wearSlider.setSliderStyle (Slider::LinearHorizontal);
    wearSlider.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
    wearSlider.setMouseCursor (MouseCursor::PointingHandCursor);
    wearAttach = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (p.apvts, P::wear, wearSlider);

    panel = { &wordCard, &wearCard, &reel, &wearSlider, &trickCard, &tricks, &trickButton, &place, &decay };
    tapeOnly = { &saturate, &mix, &lp, &hp, &squeeze, &wow, &wowSpeed, &flutter, &flutterSpeed, &dropout, &chance, &crinkle, &noise };
    looperOnly = { &recordButton, &clearButton, &clearAllButton };
    deepOnly = { &resonance, &gain, &output, &attack, &release, &synth, &loopSync, &stutterFollows, &smearHifi };
    pedalOnly = { &expression, &footInput };
    for (int i = 0; i < 4; ++i)
    {
        rows[(size_t) i] = std::make_unique<TrackRow> (p, i);
        looperOnly.push_back (rows[(size_t) i].get());
        footCards[(size_t) i] = std::make_unique<FootswitchCard> (p, i);
        pedalOnly.push_back (footCards[(size_t) i].get());
        foot[(size_t) i] = std::make_unique<FootButton> (p, i);
        addAndMakeVisible (*foot[(size_t) i]);
    }
    static const char* const names[un::kTricks][2] = { { "Chord", "Direction" }, { "Stop time", "Start time" }, { "Depth", "Chaos" }, { "Length", "Mix" }, { "Sample rate", "Bits" }, { "Fade", "Speed" }, { "Data lost", "Blur" } };
    for (size_t t = 0; t < un::kTricks; ++t)
        for (size_t k = 0; k < 2; ++k)
        {
            trickDials[t][k] = std::make_unique<Dial> (p.apvts, P::trickKnob[t][k], names[t][k], ff::trick);
            addChildComponent (*trickDials[t][k]);
        }
    for (auto* v : { &panel, &tapeOnly, &looperOnly, &deepOnly, &pedalOnly }) for (auto* c : *v) addChildComponent (c);
    for (auto* c : std::initializer_list<Component*> { &presetPicker, &viewTape, &viewLooper, &viewDeep, &viewPedal, &pebble, &keepButton, &bypassButton }) addAndMakeVisible (c);

    keepButton.onDown = [this] { proc.keepNow(); };
    keepButton.onRightClick = [this] { keeperMenu(); };
    bypassButton.onDown = [this] { setParam (proc.apvts.getParameter (P::bypass), raw (P::bypass) > 0.5f ? 0.0f : 1.0f); };

    noteEditor.setTextToShowWhenEmpty ("Add a note, Enter saves", ff::dim);
    noteEditor.setFont (ff::font (13.0f));
    noteEditor.onReturnKey = [this] { closeNote (true); };
    noteEditor.onEscapeKey = [this] { closeNote (false); };
    addChildComponent (noteEditor);

    setSize (1260, 660);
    setResizable (true, true);
    setResizeLimits (630, 330, 2520, 1320);
    getConstrainer()->setFixedAspectRatio (1260.0 / 660.0);
    setView (View::Tape);
    startTimerHz (60);
}

UnspoolEditor::~UnspoolEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void UnspoolEditor::setView (View v)
{
    view = v;
    viewTape.setLit (v == View::Tape); viewLooper.setLit (v == View::Looper); viewDeep.setLit (v == View::Deep); viewPedal.setLit (v == View::Pedal);
    for (auto* c : panel) c->setVisible (v == View::Tape || v == View::Looper);
    for (auto* c : tapeOnly) c->setVisible (v == View::Tape);
    for (auto* c : looperOnly) c->setVisible (v == View::Looper);
    for (auto* c : deepOnly) c->setVisible (v == View::Deep);
    for (auto* c : pedalOnly) c->setVisible (v == View::Pedal);
    showTrick();
    repaint();
}

void UnspoolEditor::showTrick()
{
    lastTrick = idx (P::trick);
    const bool here = view == View::Tape || view == View::Looper;
    for (int t = 0; t < un::kTricks; ++t) for (auto& d : trickDials[(size_t) t]) d->setVisible (here && t == lastTrick);
    repaint();
}

void UnspoolEditor::resized()
{
    const float s = (float) getWidth() / 1260.0f;
    for (auto* c : getChildren()) c->setTransform (AffineTransform::scale (s));

    viewTape.setBounds (420, 24, 98, 32); viewLooper.setBounds (524, 24, 98, 32);
    presetPicker.setBounds (716, 24, 290, 32);
    viewDeep.setBounds (1061, 24, 86, 32); viewPedal.setBounds (1154, 24, 86, 32);

    // wear
    wordCard.setBounds (36, 114, 220, 68);
    wearCard.setBounds (266, 114, 118, 68);
    reel.setBounds (36, 188, 348, 268);
    wearSlider.setBounds (36, 458, 348, 28);

    // tape
    saturate.setBounds (624, 84, 200, 30);
    Dial* grid[3][4] = { { &mix, &lp, &hp, &squeeze }, { &wow, &wowSpeed, &flutter, &flutterSpeed }, { &dropout, &chance, &crinkle, &noise } };
    for (int y = 0; y < 3; ++y) for (int x = 0; x < 4; ++x) grid[y][x]->setBounds (432 + x * 99, 122 + y * 138, 98, 96);

    // looper
    for (int i = 0; i < 4; ++i) rows[(size_t) i]->setBounds (436, 116 + i * 86, 388, 78);
    recordButton.setBounds (436, 468, 164, 34); clearButton.setBounds (606, 468, 112, 34); clearAllButton.setBounds (724, 468, 100, 34);

    // tricks and reverb
    trickCard.setBounds (876, 114, 236, 60);
    trickButton.setBounds (1120, 126, 104, 36);
    tricks.setBounds (876, 182, 348, 70);
    for (auto& t : trickDials) for (int k = 0; k < 2; ++k) t[(size_t) k]->setBounds (868 + k * 98, 260, 98, 96);
    place.setBounds (868, 396, 98, 96); decay.setBounds (966, 396, 98, 96);

    // deep page
    resonance.setBounds (30, 124, 120, 112); gain.setBounds (150, 124, 120, 112); output.setBounds (270, 124, 120, 112);
    loopSync.setBounds (436, 124, 388, 32); stutterFollows.setBounds (436, 252, 388, 32); smearHifi.setBounds (436, 380, 388, 32);
    attack.setBounds (870, 124, 120, 112); release.setBounds (990, 124, 120, 112); synth.setBounds (1110, 124, 120, 112);

    // pedal page
    for (int i = 0; i < 4; ++i) footCards[(size_t) i]->setBounds (20 + i * 305, 76, 290, 396);
    footInput.setBounds (24, 484, 380, 26);
    expression.setBounds (750, 482, 470, 40);

    // strip
    pebble.setBounds (28, 518, 118, 124);
    for (int i = 0; i < 4; ++i) foot[(size_t) i]->setBounds (322 + i * 142, 546, 132, 84);
    keepButton.setBounds (1046, 552, 84, 72);
    bypassButton.setBounds (1138, 552, 90, 72);
    noteEditor.setBounds (150, 604, 160, 26);
}

void UnspoolEditor::paint (Graphics& g)
{
    g.fillAll (ff::bg);
    g.addTransform (AffineTransform::scale ((float) getWidth() / 1260.0f));
    ff::label (g, "UNSPOOL", { 20, 20, 130, 40 }, Justification::centredLeft, ff::ink, 28.0f);
    ff::label (g, "WORN TAPE MACHINE", { 150, 22, 220, 40 });
    ff::label (g, "PRESET", { 654, 20, 60, 40 });

    auto face = [&] (int x, int y, int w, int h) { g.setColour (ff::face); g.fillRoundedRectangle ((float) x, (float) y, (float) w, (float) h, 12.0f); };
    auto text = [&] (const char* t, Rectangle<int> r, int lines)
    { g.setColour (ff::dim); g.setFont (ff::font (12.0f, 0.06f)); g.drawFittedText (String::fromUTF8 (t), r, Justification::topLeft, lines); };
    if (view == View::Tape || view == View::Looper)
    {
        face (20, 76, 380, 440); face (420, 76, 420, 440); face (860, 76, 380, 290); face (860, 376, 380, 140);
        ff::label (g, "WEAR", { 36, 88, 200, 20 });
        ff::label (g, "EXPRESSION", { 184, 88, 200, 20 }, Justification::centredRight, ff::teal);
        ff::label (g, String::fromUTF8 ("HEEL · NEW TAPE"), { 36, 490, 180, 18 });
        ff::label (g, String::fromUTF8 ("TOE · YOUR KNOBS"), { 204, 490, 180, 18 }, Justification::centredRight, ff::worn);
        if (view == View::Tape)
        {
            ff::label (g, "MIX", { 436, 88, 100, 20 });
            ff::label (g, "WOBBLE", { 436, 236, 100, 18 }, Justification::centredLeft, ff::wow);
            ff::label (g, "DAMAGE", { 436, 374, 100, 18 }, Justification::centredLeft, ff::worn);
        }
        else
        {
            ff::label (g, "FOUR LOOP TRACKS", { 436, 88, 200, 20 });
            ff::label (g, String::fromUTF8 ("SPEED · DIRECTION · LEVEL"), { 604, 88, 220, 20 }, Justification::centredRight);
        }
        ff::label (g, "TRICK", { 876, 88, 100, 20 }, Justification::centredLeft, ff::trick);
        static const char* what[un::kTricks] = { "HOLDS A TINY LOOP AND PLAYS IT FROM FOUR HEADS AS A CHORD. HOLD B WHILE YOU PLAY IT", "THE REEL SLOWS TO NOTHING. LET GO AND IT SPINS BACK UP", "THE MOTOR MISBEHAVES AT RANDOM", "REPEATS THE LAST MOMENT, IN TIME WITH ABLETON",
                                                 "BAD PHONE LINE, BROKEN SAMPLER", "A LOOP THAT WEARS OUT A LITTLE MORE ON EVERY PASS. HOLD B WHILE YOU PLAY IT", "BAD STREAMING AUDIO, BLURRED INTO A PAD" };
        text (what[jlimit (0, un::kTricks - 1, lastTrick)], { 1072, 266, 156, 90 }, 5);
        ff::label (g, "REVERB", { 1072, 390, 150, 20 }, Justification::centredLeft, ff::teal);
        text ("TURN PLACE LEFT AND THE TAPE RUINS THE REVERB. TURN IT RIGHT AND THE REVERB STAYS CLEAN", { 1072, 416, 156, 90 }, 5);
    }
    else if (view == View::Deep)
    {
        face (20, 76, 380, 440); face (420, 76, 420, 440); face (860, 76, 380, 440);
        ff::label (g, String::fromUTF8 ("TAPE · DEEPER"), { 36, 88, 200, 20 });
        text ("RESONANCE GIVES BOTH FILTERS A PEAK WHERE THEY CUT", { 36, 254, 348, 34 }, 2);
        text ("TAPE GAIN TURNS THE TAPE UP OR DOWN AGAINST YOUR DRY SOUND. OUTPUT TRIMS EVERYTHING", { 36, 292, 348, 34 }, 2);
        ff::label (g, "THE FEET", { 36, 340, 200, 20 });
        struct Row { const char *k, *v; };
        int y = 362;
        for (const Row& r : { Row { "A", "TAP ON / OFF, HOLD NEXT PRESET" }, { "B", "TAP THE TRICK IN, OR HOLD IT IN" }, { "C", "TAP NEXT TRICK, HOLD NEXT TRACK" }, { "D", "TAP RECORD / LOOP, HOLD TO CLEAR" }, { "C+D", "HOLD 1 S FOR KEEPER" } })
        {
            g.setColour (ff::ring); g.fillRect (36, y, 348, 2);
            ff::label (g, r.k, { 36, y + 3, 50, 25 }, Justification::centredLeft, ff::ink, 14.0f);
            ff::label (g, r.v, { 80, y + 3, 304, 25 }, Justification::centredRight, ff::dim, 12.0f);
            y += 29;
        }
        ff::label (g, "LOOP LENGTH", { 436, 88, 200, 20 });
        text ("BEATS AND BARS TIDY A NEW LOOP TO ABLETON'S TEMPO WHEN YOU STOP RECORDING", { 436, 166, 388, 34 }, 2);
        ff::label (g, "STUTTER GRABS WITH", { 436, 218, 200, 20 }, Justification::centredLeft, ff::trick);
        text ("YOUR NOTES GRABS A NEW REPEAT EVERY TIME YOU PLAY ONE, WHILE THE TRICK IS IN", { 436, 294, 388, 34 }, 2);
        ff::label (g, "SMEAR QUALITY", { 436, 346, 200, 20 }, Justification::centredLeft, ff::trick);
        text ("HI-FI IS SMOOTHER AND MORE IN TUNE ON LOW NOTES, AND ARRIVES ABOUT 40 MS LATER THAN LO-FI", { 436, 422, 388, 34 }, 2);
        ff::label (g, "SYNTH", { 876, 88, 200, 20 }, Justification::centredLeft, ff::red);
        text ("FOUR SINE VOICES, PLAYED OVER MIDI. THEY GO THROUGH THE TAPE, THE TRICKS AND THE LOOPER LIKE EVERYTHING ELSE", { 876, 254, 348, 50 }, 3);
        ff::label (g, "TO PLAY IT IN ABLETON", { 876, 330, 300, 20 });
        text ("1. MAKE A MIDI TRACK AND PUT YOUR KEYBOARD ON IT\n2. SET MIDI TO: TO THE TRACK UNSPOOL IS ON\n3. PICK UNSPOOL IN THE BOX UNDERNEATH\n4. SET MONITOR TO IN AND PLAY", { 876, 358, 348, 90 }, 5);
        text ("PITCH BEND MOVES IT 5 SEMITONES. A SUSTAIN PEDAL HOLDS NOTES", { 876, 460, 348, 34 }, 2);
    }
    else
        ff::label (g, "SET UP IN ABLETON: TURN TRACK, SYNC AND REMOTE OFF FOR YOUR FOOTSWITCH IN SETTINGS, TEMPO AND MIDI. UNSPOOL READS IT DIRECTLY.", { 24, 514, 1200, 18 }, Justification::centredLeft, ff::dim, 11.0f);

    // the strip
    face (20, 532, 1220, 112);
    ff::label (g, "PEBBLE", { 150, 548, 160, 16 });
    g.setColour (ff::ink); g.setFont (ff::font (22.0f, 0.04f));
    g.drawFittedText (mood, { 150, 566, 168, 30 }, Justification::centredLeft, 1, 0.6f);
    if (! noteEditor.isVisible()) ff::label (g, moodSub, { 150, 598, 170, 18 });
    ff::label (g, "EXPRESSION", { 892, 550, 150, 18 });
    ff::label (g, "WEAR", { 892, 572, 150, 18 }, Justification::centredLeft, ff::teal);
    ff::label (g, "C+D HOLD KEEPER", { 892, 594, 150, 18 });
}

void UnspoolEditor::keeperMenu()
{
    PopupMenu m;
    m.addItem (1, "Add a note to Keeper No. " + String (proc.lastKeeper()), proc.lastKeeper() > 0);
    m.addItem (2, "Export for Claude");
    m.addItem (3, "Open the Keepers folder");
    m.addSeparator();
    m.addItem (5, "Live", true, proc.keeperLive());
    m.addItem (6, "Studio", true, ! proc.keeperLive());
    m.addItem (4, "Learn a Keeper footswitch");
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&keepButton), [this] (int r)
    {
        if (r == 1)
        {
            noteNumber = proc.lastKeeper();
            noteEditor.clear();
            noteEditor.setVisible (true);
            noteEditor.grabKeyboardFocus();
            noteUntil = nowSeconds() + 20.0;
        }
        else if (r == 2) proc.exportKeepers();
        else if (r == 3) proc.openKeepersFolder();
        else if (r == 4) proc.learnKeeper();
        else if (r == 5 || r == 6) proc.setKeeperLive (r == 5);
    });
}

void UnspoolEditor::closeNote (bool save)
{
    if (save) proc.addKeeperNote (noteNumber, noteEditor.getText());
    if (save && noteEditor.getText().trim().isNotEmpty()) proc.say ("NOTED");
    noteEditor.setVisible (false);
    noteEditor.clear();
    noteUntil = 0.0;
    repaint();
}

void UnspoolEditor::timerCallback()
{
    const double now = nowSeconds();
    const double dt = jlimit (0.0, 0.1, now - lastTick);
    lastTick = now;
    auto& eng = proc.getEngine();
    const bool bypassed = raw (P::bypass) > 0.5f;
    const float wear = eng.ui.wear.load();
    shownWear += ((bypassed ? 0.0f : wear) - shownWear) * (float) jmin (1.0, dt * 16.0);

    for (auto* c : { &wordCard, &wearCard, &trickCard }) c->advance (dt);
    wordCard.setValue (stageAt (wear).name);
    wearCard.setNow (String (roundToInt (wear * 100.0f)) + "%");
    const int trick = jlimit (0, un::kTricks - 1, idx (P::trick)), state = eng.ui.trickState.load();
    trickCard.setValue (trickNames()[trick].toUpperCase());
    if (trick != lastTrick) showTrick();
    trickButton.setLit (state > 0);
    trickButton.setText (state == 1 ? "LISTENING" : (state == 2 ? "LET GO" : "START"));

    presetPicker.repaint();
    const int track = jlimit (0, 3, idx (P::track));
    const int loop = eng.looper.ui[(size_t) track].state.load();
    const bool recording = raw (P::record) > 0.5f;
    if (view == View::Tape || view == View::Looper) reel.update (dt);
    if (view == View::Looper)
    {
        for (auto& r : rows) r->tick();
        recordButton.setLit (recording);
        recordButton.setText ((recording ? "STOP TRACK " : (loop == un::LooperUi::Empty ? "RECORD TRACK " : "OVERDUB TRACK ")) + String (track + 1));
    }

    // the strip
    foot[0]->setJob ("ON / OFF", "HOLD NEXT PRESET", false);
    foot[1]->setJob (state == 1 ? "FINISH LOOP" : "TRICK IN / OUT", state == 1 ? "OR LET GO" : "OR WHILE HELD", state > 0, ff::trick);
    foot[2]->setJob ("NEXT TRICK", "HOLD NEXT TRACK", false);
    foot[3]->setJob (recording ? "CLOSE LOOP" : "RECORD LOOP", "HOLD TO CLEAR", recording, ff::red);
    for (auto& f : foot) f->repaint();

    int loops = 0;
    for (auto& l : eng.looper.ui) if (l.state.load() != un::LooperUi::Empty) ++loops;
    String md, sub = recording ? "TRACK " + String (track + 1) + " RECORDING" : (loops > 0 ? String (loops) + (loops > 1 ? " LOOPS RUNNING" : " LOOP RUNNING") : String ("TAPE ROLLING"));
    static const char* doing[un::kTricks] = { "HARMONISING", "SLOWING DOWN", "GLITCHING", "ST-ST-STUCK", "CRUNCHED", "CRUMBLING", "DISSOLVING" };
    if (now - proc.uiMessageAt < 2.0 && proc.uiMessage.isNotEmpty()) md = proc.uiMessage;
    else if (bypassed) { md = "PAUSED"; if (! loops) sub = "BYPASSED"; }
    else if (state > 0) md = state == 1 ? "ALL EARS" : doing[trick];
    else md = wear < 0.1f ? "SPOOLED UP" : (wear < 0.42f ? "WARMED UP" : (wear < 0.8f ? "WARPED" : "WRAPPED UP"));
    if (md != mood || sub != moodSub) { mood = md; moodSub = sub; repaint (Rectangle<int> (140, 540, 190, 90).transformedBy (AffineTransform::scale ((float) getWidth() / 1260.0f))); }

    bypassButton.set (bypassed ? "OFF" : "ON", "BYPASS", bypassed ? ff::line : ff::ink);
    keepButton.set (proc.learningWhat() == UnspoolProcessor::LearnKeeper ? "PRESS IT" : "KEEP", "HOLD C+D", ff::line);

    // Keeper: Pebble nods, a note field for ten seconds
    const int kp = proc.uiKeepPulse.load();
    if (kp != lastKeepPulse)
    {
        lastKeepPulse = kp;
        pebble.nod();
        noteNumber = proc.lastKeeper();
        noteEditor.clear();
        noteEditor.setVisible (true);
        noteUntil = now + 10.0;
    }
    if (noteEditor.isVisible() && now > noteUntil && ! noteEditor.hasKeyboardFocus (true)) closeNote (false);

    if (view == View::Pedal) { for (auto& c : footCards) c->tick(); expression.repaint(); footInput.repaint(); }
    pebble.update (now, dt, shownWear);
}
