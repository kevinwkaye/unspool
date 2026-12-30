// Renders the panel to PNG files for checking the layout: tape, looper, Deep and Pedal pages, and checks every footswitch job.
// Not part of the release build: cmake -DUNSPOOL_BUILD_SNAPSHOT=ON, then run with an output folder.
#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace juce;

static void set (UnspoolProcessor& p, const char* id, float plain)
{
    auto* prm = p.apvts.getParameter (id);
    prm->setValueNotifyingHost (prm->convertTo0to1 (plain));
}

static void run (UnspoolProcessor& p, int ms, float freq = 146.8f, float level = 0.3f)
{
    AudioBuffer<float> b (2, 128);
    MidiBuffer midi;
    static double ph = 0, t = 0;
    const int blocks = ms * 48 / 128;
    for (int k = 0; k < blocks; ++k)
    {
        for (int i = 0; i < 128; ++i)
        {
            // a note every half second, so Auto has something to follow
            const float env = level * (float) std::exp (-std::fmod (t, 0.5) * 4.0);
            const float v = env * (float) (std::sin (ph) + 0.5 * std::sin (2 * ph) + 0.3 * std::sin (3 * ph));
            ph += 2.0 * MathConstants<double>::pi * freq / 48000.0; t += 1.0 / 48000.0;
            b.setSample (0, i, v); b.setSample (1, i, v);
        }
        p.processBlock (b, midi);
        if (k % 3 == 0) MessageManager::getInstance()->runDispatchLoopUntil (8);
    }
    MessageManager::getInstance()->runDispatchLoopUntil (50);
}

static void shot (Component& c, const File& f)
{
    auto img = c.createComponentSnapshot (c.getLocalBounds(), true, 1.0f);
    f.deleteFile();
    FileOutputStream out (f);
    PNGImageFormat().writeImageToStream (img, out);
    std::printf ("wrote %s\n", f.getFullPathName().toRawUTF8());
}

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI init;
    const File dir (argc > 1 ? String (argv[1]) : File::getCurrentWorkingDirectory().getFullPathName());
    UnspoolProcessor p;
    p.prepareToPlay (48000.0, 128);
    std::unique_ptr<AudioProcessorEditor> ed (p.createEditor());
    ed->setVisible (true);

    auto* we = dynamic_cast<UnspoolEditor*> (ed.get());
    int fails = 0;
    auto expect = [&] (const char* what, bool ok) { std::printf ("%s  %s\n", ok ? "ok  " : "FAIL", what); if (! ok) ++fails; };
    auto val = [&] (const char* id) { return p.apvts.getRawParameterValue (id)->load(); };
    auto tap = [&] (int sw, int ms = 60) { p.footDown (sw); run (p, ms); p.footUp (sw); run (p, 40); };

    run (p, 400);
    set (p, "wear", 0.55f); run (p, 500);
    shot (*ed, dir.getChildFile ("1-tape.png"));
    set (p, "wear", 1.0f); set (p, "trick", 0); tap (1, 600); run (p, 500);
    expect ("Halo: hold B, let go, it plays on", val ("engage") > 0.5f && val ("capture") < 0.5f && p.getEngine().ui.trickState.load() == 2);
    shot (*ed, dir.getChildFile ("2-halo-worn.png"));
    tap (1); expect ("Halo: B again ends it", val ("engage") < 0.5f);
    tap (1); expect ("Halo: a tap starts recording", val ("capture") > 0.5f); run (p, 300); tap (1); expect ("Halo: the next tap plays it", val ("capture") < 0.5f && val ("engage") > 0.5f); tap (1);
    we->setView (UnspoolEditor::View::Looper);
    tap (3); expect ("D records", val ("record") > 0.5f); run (p, 1200); tap (3); expect ("D closes the loop", val ("record") < 0.5f && p.getEngine().looper.ui[0].state.load() == un::LooperUi::Playing);
    set (p, "scale1", 4); set (p, "speed1", -1); run (p, 300);
    tap (2, 600); expect ("C held moves to the next track", val ("track") == 1.0f && val ("trick") == 0.0f);
    tap (3); run (p, 700); shot (*ed, dir.getChildFile ("3-looper.png")); tap (3);
    tap (3, 900); expect ("D held clears the track", p.getEngine().looper.ui[1].state.load() == un::LooperUi::Empty && val ("record") < 0.5f && p.getEngine().looper.ui[0].state.load() == un::LooperUi::Playing);
    we->setView (UnspoolEditor::View::Deep); run (p, 200);
    shot (*ed, dir.getChildFile ("4-deep.png"));
    we->setView (UnspoolEditor::View::Pedal); run (p, 200);
    shot (*ed, dir.getChildFile ("5-pedal.png"));
    we->setView (UnspoolEditor::View::Tape);

    tap (0); expect ("A tap bypasses", val ("bypass") > 0.5f); tap (0); expect ("A tap again comes back", val ("bypass") < 0.5f);
    const float was = val ("preset"); tap (0, 600); expect ("A held is the next preset", val ("preset") == was + 1.0f && val ("bypass") < 0.5f);
    set (p, "trick", 1); tap (1); expect ("Stop: tap latches", val ("engage") > 0.5f); tap (1); expect ("Stop: tap lets go", val ("engage") < 0.5f);
    p.footDown (1); run (p, 600); expect ("Stop: held is only while held", val ("engage") > 0.5f); p.footUp (1); run (p, 60); expect ("Stop: let go comes back", val ("engage") < 0.5f);
    tap (2); expect ("C tap is the next trick", val ("trick") == 2.0f);
    p.footDown (3); run (p, 30); p.footDown (2); run (p, 200); p.footUp (2); p.footUp (3); run (p, 60);
    expect ("C+D leaves the looper and the trick alone", val ("record") < 0.5f && val ("trick") == 2.0f && p.getEngine().looper.ui[1].state.load() == un::LooperUi::Empty);
    set (p, "clearall", 1); run (p, 200); expect ("Clear all", p.getEngine().looper.ui[0].state.load() == un::LooperUi::Empty && val ("clearall") < 0.5f);

    set (p, "wow", 0.11f); set (p, "lp", 1234.0f); set (p, "engage", 1);
    MemoryBlock saved; p.getStateInformation (saved);
    UnspoolProcessor q; q.prepareToPlay (48000.0, 128);
    q.setStateInformation (saved.getData(), (int) saved.getSize()); run (q, 200);
    auto qv = [&] (const char* id) { return q.apvts.getRawParameterValue (id)->load(); };
    expect ("A saved set comes back as it was", qv ("preset") == val ("preset") && std::abs (qv ("wow") - 0.11f) < 0.001f && std::abs (qv ("lp") - 1234.0f) < 3.0f && qv ("engage") < 0.5f);
    MidiBuffer m; AudioBuffer<float> b (2, 128); b.clear();
    m.addEvent (MidiMessage::controllerEvent (16, 11, 0), 0); q.processBlock (b, m); m.clear();
    run (q, 200); expect ("The expression pedal moves Wear", qv ("wear") < 0.01f && q.getEngine().ui.wear.load() < 0.01f);
    m.addEvent (MidiMessage::noteOn (1, 60, 0.8f), 40); float before = 0, after = 0;
    for (int k = 0; k < 40; ++k) { b.clear(); q.processBlock (b, m); m.clear(); if (k == 0) for (int i = 0; i < 40; ++i) before = jmax (before, std::abs (b.getSample (0, i))); after = jmax (after, b.getMagnitude (0, 0, 128)); }
    expect ("The synth plays over MIDI", after > 0.03f);
    ignoreUnused (before);
    return fails;
}
