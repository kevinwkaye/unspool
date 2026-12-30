#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace juce;

// Several Unspool windows can be open at once. Footswitches drive one of them at a time:
// the one whose panel was last touched.
namespace
{
SpinLock focusLock;
Array<UnspoolProcessor*> instances;
std::atomic<UnspoolProcessor*> focused { nullptr };

bool hasFocus (UnspoolProcessor* p)
{
    auto* f = focused.load();
    return f == nullptr || f == p;
}

thread_local bool fromDeviceNow = false;

void sendToFocused (const MidiMessage& m)
{
    const SpinLock::ScopedLockType l (focusLock);
    UnspoolProcessor* target = nullptr;
    for (auto* p : instances) if (p->isLearning()) target = p;
    if (target == nullptr) target = focused.load();
    if (target == nullptr && ! instances.isEmpty()) target = instances.getLast();
    if (target != nullptr) target->handleDirectMidi (m);
}

double nowSeconds() { return Time::getMillisecondCounterHiRes() * 0.001; }
} // namespace

UnspoolProcessor::UnspoolProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", AudioChannelSet::stereo(), true)
                          .withOutput ("Output", AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "UnspoolState", createParameterLayout())
{
    for (auto* p : getParameters())
        if (auto* rp = dynamic_cast<RangedAudioParameter*> (p))
            raw[rp->getParameterID()] = apvts.getRawParameterValue (rp->getParameterID());
    for (size_t t = 0; t < un::kTricks; ++t) for (size_t k = 0; k < 2; ++k) trickRaw[t][k] = raw.at (ParamIDs::trickKnob[t][k]);
    for (size_t i = 0; i < 4; ++i) trackRaw[i] = { raw.at (ParamIDs::speed[i]), raw.at (ParamIDs::scale[i]), raw.at (ParamIDs::back[i]), raw.at (ParamIDs::level[i]) };
    settings.load();
    settingsStamp = PedalSettings::file().getLastModificationTime();
    direct->setSink (&sendToFocused);
    direct->setWanted (settings.footDevice);
    footswitches.pairEnabled = { false, true, false };   // C+D Keeper
    footswitches.holdSeconds[3] = 0.7;                   // D held clears a loop, so it takes a deliberate press
    footswitches.onEvent = [this] (int sw, FootswitchLogic::Event e) { onFootEvent (sw, e); };
    {
        const SpinLock::ScopedLockType l (focusLock);
        instances.add (this);
    }
    focused.store (this);
    startTimerHz (100);
}

UnspoolProcessor::~UnspoolProcessor()
{
    stopTimer();
    const SpinLock::ScopedLockType l (focusLock);
    instances.removeAllInstancesOf (this);
    if (focused.load() == this) focused.store (instances.isEmpty() ? nullptr : instances.getLast());
}

void UnspoolProcessor::prepareToPlay (double sampleRate, int)
{
    engine.prepare (sampleRate);
    keeper.prepare (sampleRate);
}

bool UnspoolProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    const auto in = layouts.getMainInputChannelSet();
    if (out != AudioChannelSet::stereo() && out != AudioChannelSet::mono()) return false;
    return in == AudioChannelSet::stereo() || in == AudioChannelSet::mono();
}

un::EngineParams UnspoolProcessor::readParams()
{
    using namespace ParamIDs;
    un::EngineParams p;
    p.wear = f (wear); p.mix = f (mix); p.lpHz = f (lp); p.hpHz = f (hp); p.squeeze = f (squeeze); p.saturate = idx (saturate);
    p.wow = f (wow); p.wowSpeed = f (wowSpeed); p.flutter = f (flutter); p.flutterSpeed = f (flutterSpeed);
    p.dropout = f (dropout); p.chance = f (chance); p.crinkle = f (crinkle); p.noise = f (noise);
    p.place = f (place); p.decay = f (decay); p.resonance = f (resonance); p.gainDb = f (gain); p.outputDb = f (output);
    p.trick = idx (trick); p.engaged = on (engage); p.capture = on (capture);
    for (size_t t = 0; t < un::kTricks; ++t) for (size_t k = 0; k < 2; ++k) p.knob[t][k] = trickRaw[t][k]->load (std::memory_order_relaxed);
    p.smearHifi = idx (smearHifi) == 1; p.stutterFollows = idx (stutterFollows) == 1;
    p.track = idx (track); p.record = on (record); p.loopSync = idx (loopSync);
    for (size_t i = 0; i < 4; ++i) p.tracks[i] = { trackRaw[i][0]->load(), roundToInt (trackRaw[i][1]->load()), trackRaw[i][2]->load() > 0.5f, trackRaw[i][3]->load() };
    p.attack = f (attack); p.release = f (release); p.synthLevel = f (synth);
    p.bpm = hostBpm.load(); p.bypass = on (bypass); p.expSmooth = expSmoothNow.load();
    return p;
}

void UnspoolProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer& midi)
{
    ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    const int chIn = getTotalNumInputChannels(), chOut = getTotalNumOutputChannels();
    if (n == 0 || chOut == 0) return;
    for (int c = chIn; c < chOut; ++c) buffer.copyFrom (c, 0, buffer, 0, 0, n);   // mono in, stereo out

    // expression from the device, then from Ableton at its sample offsets
    {
        const auto scope = audioFifo.read (audioFifo.getNumReady());
        for (int i = 0; i < scope.blockSize1; ++i) engine.wearCc (audioMsgs[(size_t) (scope.startIndex1 + i)], 0);
        for (int i = 0; i < scope.blockSize2; ++i) engine.wearCc (audioMsgs[(size_t) (scope.startIndex2 + i)], 0);
    }
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
            if (auto bpm = pos->getBpm()) hostBpm.store (*bpm);

    const auto p = readParams();
    float* L = buffer.getWritePointer (0);
    float* R = chOut > 1 ? buffer.getWritePointer (1) : L;
    keeper.pushInput (L, R, n);
    // notes and pedal moves land on their own sample
    int done = 0;
    for (const auto meta : midi)
    {
        const int at = jlimit (done, n, meta.samplePosition);
        if (at > done) { engine.process (L + done, R + done, L + done, R + done, at - done, p); done = at; }
        const auto m = meta.getMessage();
        if (m.isNoteOn()) engine.synth.noteOn (m.getNoteNumber(), m.getFloatVelocity());
        else if (m.isNoteOff()) engine.synth.noteOff (m.getNoteNumber());
        else if (m.isPitchWheel()) engine.synth.setBend ((float) (m.getPitchWheelValue() - 8192) / 8192.0f * 5.0f);
        else if (m.isAllNotesOff() || m.isAllSoundOff()) engine.synth.allOff();
        else if (m.isController())
        {
            if (m.getControllerNumber() == 64) engine.synth.setSustain (m.getControllerValue() >= 64);
            handleMidi (m, false, 0);
        }
    }
    if (done < n) engine.process (L + done, R + done, L + done, R + done, n - done, p);
    keeper.pushOutput (L, R, n);
}

// =====================================================================================
// MIDI: footswitches and expression
// =====================================================================================
void UnspoolProcessor::wearToAudio (float v)
{
    const SpinLock::ScopedLockType l (audioWriteLock);
    const auto scope = audioFifo.write (1);
    if (scope.blockSize1 > 0) audioMsgs[(size_t) scope.startIndex1] = v;
}

void UnspoolProcessor::queue (int kind, int a, float v)
{
    if (fromDeviceNow)
    {
        const auto scope = directFifo.write (1);
        if (scope.blockSize1 > 0) directPending[(size_t) scope.startIndex1] = { kind, a, v };
        return;
    }
    const auto scope = fifo.write (1);
    if (scope.blockSize1 > 0) pending[(size_t) scope.startIndex1] = { kind, a, v };
}

void UnspoolProcessor::handleDirectMidi (const MidiMessage& m)
{
    const SpinLock::ScopedLockType l (directWriteLock);
    fromDeviceNow = true;
    handleMidi (m, true, 0);
    fromDeviceNow = false;
}

void UnspoolProcessor::setFootDevice (const String& device)
{
    settings.footDevice = device;
    savePedals();
    direct->setWanted (device);
}

void UnspoolProcessor::handleMidi (const MidiMessage& m, bool fromDevice, int offset)
{
    if (! m.isController()) return;
    const int ch = m.getChannel(), cc = m.getControllerNumber(), val = m.getControllerValue();

    if (learnTarget.load() != LearnNone)
    {
        if (val > 0) queue (Learned, ch * 128 + cc, 0.0f);
        return;
    }

    // the original pedal's own controller numbers, only on the channel chosen for them (off by default)
    if (! fromDevice && settings.pedalMapChannel > 0 && ch == settings.pedalMapChannel) { queue (PedalMap, cc * 128 + val, 0.0f); return; }

    // Straight from the footswitch device, any channel will do. Through Ableton, the channel must
    // match. When the device is read directly, the same messages arriving through Ableton are ignored.
    if (! fromDevice && pedalsDirect()) return;

    int foot = -1;
    for (int k = 0; k < 4 && foot < 0; ++k)
        if ((fromDevice || ch == settings.fsChannel[(size_t) k]) && cc == settings.fsCC[(size_t) k]) foot = k;
    const bool keep = foot < 0 && settings.keeperCC >= 0 && (fromDevice || ch == settings.keeperChannel) && cc == settings.keeperCC;
    const bool expression = foot < 0 && ! keep && (fromDevice || ch == settings.expChannel) && cc == settings.expCC;
    if (foot < 0 && ! keep && ! expression) return;

    if (! fromDevice)
    {
        // the copy Ableton sends footswitch MIDI to takes charge, unless the copy in charge is fed too
        hostFeedsPedals.store (true);
        const SpinLock::ScopedLockType l (focusLock);
        auto* fc = focused.load();
        if (fc != this && (fc == nullptr || ! fc->hostFeedsPedals.load())) focused.store (this);
        if (focused.load() != this) return;
    }

    if (foot >= 0) queue (val >= 64 ? FootPress : FootRelease, foot, 0.0f);
    else if (keep) { if (val >= 64) queue (KeepCC, 0, 0.0f); }
    else
    {
        // Wear moves on the audio thread, gliding between MIDI steps. The parameter follows from the
        // message thread, so the panel, the phone and a saved set all agree
        if (! calibrating)
        {
            const float v = settings.expressionValue (val);
            uiExp.store (v);
            if (fromDevice) wearToAudio (v);
            else engine.wearCc (v, offset);
        }
        queue (Expression, val, 0.0f);
    }
}

void UnspoolProcessor::setNorm (const String& id, float v01)
{
    if (auto* p = apvts.getParameter (id))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (jlimit (0.0f, 1.0f, v01));
        p->endChangeGesture();
    }
}

void UnspoolProcessor::setPlain (const String& id, float plain)
{
    if (auto* p = apvts.getParameter (id))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (plain));
        p->endChangeGesture();
    }
}

void UnspoolProcessor::toggle (const char* id) { setPlain (id, on (id) ? 0.0f : 1.0f); }

void UnspoolProcessor::say (const String& s)
{
    uiMessage = s;
    uiMessageAt = nowSeconds();
}

void UnspoolProcessor::savePedals()
{
    settings.save();
    settingsStamp = PedalSettings::file().getLastModificationTime();
}

void UnspoolProcessor::timerCallback()
{
    const double now = nowSeconds();
    if (now >= nextSettingsCheck)
    {
        // another Flip Fella plugin changed the shared pedal setup: pick it up
        nextSettingsCheck = now + 1.0;
        const auto stamp = PedalSettings::file().getLastModificationTime();
        if (stamp != settingsStamp && learnTarget.load() == LearnNone && ! calibrating)
        {
            settingsStamp = stamp;
            settings.load();
            direct->setWanted (settings.footDevice);
        }
        const bool d = pedalsDirect();
        if (d != wasDirect)
        {
            wasDirect = d;
            if (d && hasFocus (this)) say ("FOOTSWITCHES READY");
        }
    }
    if (const int n = idx (ParamIDs::preset); n != lastPreset.load()) applyPreset (n);
    expSmoothNow.store (settings.expSmooth);

    auto apply = [&] (const std::array<Pending, 512>& from, int start, int size)
    {
        for (int i = start; i < start + size; ++i)
        {
            const auto& q = from[(size_t) i];
            switch (q.kind)
            {
                case FootPress: footswitches.press (q.a, now); break;
                case FootRelease: footswitches.release (q.a, now); break;
                case KeepCC: keepNow(); break;
                case PedalMap: originalMap (q.a / 128, q.a % 128); break;
                case Expression:
                {
                    const int cc = q.a;
                    expMovedAt = now;
                    if (calibrating)
                    {
                        if (calFirst < 0) calFirst = cc;
                        calLo = jmin (calLo, cc);
                        calHi = jmax (calHi, cc);
                        uiExp.store ((float) cc / 127.0f);
                        break;
                    }
                    const float v = settings.expressionValue (cc);
                    uiExp.store (v);
                    setNorm (ParamIDs::wear, v);
                    break;
                }
                case Learned:
                {
                    const int ch = q.a / 128, cc = q.a % 128;
                    const int what = learnTarget.exchange (LearnNone);
                    if (what >= 0 && what < 4)
                    {
                        settings.fsChannel[(size_t) what] = ch;
                        settings.fsCC[(size_t) what] = cc;
                        say ("FOOTSWITCH " + String::charToString ((juce_wchar) ('A' + what)) + " IS CC " + String (cc));
                    }
                    else if (what == LearnKeeper) { settings.keeperChannel = ch; settings.keeperCC = cc; say ("KEEPER IS CC " + String (cc)); }
                    else if (what == LearnExpression) { settings.expChannel = ch; settings.expCC = cc; say ("EXPRESSION IS CC " + String (cc)); }
                    savePedals();
                    break;
                }
                default: break;
            }
        }
    };
    {
        const auto scope = fifo.read (fifo.getNumReady());
        apply (pending, scope.startIndex1, scope.blockSize1);
        apply (pending, scope.startIndex2, scope.blockSize2);
    }
    {
        const auto scope = directFifo.read (directFifo.getNumReady());
        apply (directPending, scope.startIndex1, scope.blockSize1);
        apply (directPending, scope.startIndex2, scope.blockSize2);
    }

    if (on (ParamIDs::clear)) { setPlain (ParamIDs::clear, 0.0f); clearTrack (idx (ParamIDs::track)); }
    if (on (ParamIDs::clearAll)) { setPlain (ParamIDs::clearAll, 0.0f); for (int k = 0; k < 4; ++k) clearTrack (k); say ("ALL CLEAR"); }
    if (on (ParamIDs::keeper)) { setPlain (ParamIDs::keeper, 0.0f); keepNow(); }

    footswitches.tick (now);
    int mask = 0;
    for (int k = 0; k < 4; ++k) if (footswitches.isDown (k)) mask |= 1 << k;
    uiFootDown.store (mask);

    if (calibrating && now > calibrateUntil)
    {
        calibrating = false;
        if (calHi - calLo > 20)
        {
            const bool startedLow = std::abs (calFirst - calLo) < std::abs (calFirst - calHi);
            settings.heel = startedLow ? calLo : calHi;
            settings.toe = startedLow ? calHi : calLo;
            savePedals();
            say ("EXPRESSION CALIBRATED");
        }
        else say ("NO MOVEMENT, TRY AGAIN");
    }
}

// =====================================================================================
// Presets
// =====================================================================================
void UnspoolProcessor::applyPreset (int number)
{
    const auto& all = presets::all();
    number = jlimit (0, (int) all.size() - 1, number);
    lastPreset.store (number);
    const auto& chosen = all[(size_t) number].sets;
    using namespace ParamIDs;
    std::vector<const char*> ids { mix, lp, hp, squeeze, saturate, wow, wowSpeed, flutter, flutterSpeed, dropout, chance, crinkle, noise, place, decay, resonance, gain, output };
    for (auto& t : trickKnob) { ids.push_back (t[0]); ids.push_back (t[1]); }
    // a trick you're in the middle of carries on
    if (! on (engage)) ids.push_back (trick);
    for (const char* id : ids)
    {
        auto* prm = apvts.getParameter (id);
        float v = prm->convertFrom0to1 (prm->getDefaultValue());
        for (const auto& s : chosen) if (String (s.id) == id) v = s.v;
        setPlain (id, v);
    }
    say (String (all[(size_t) number].name).toUpperCase());
}

void UnspoolProcessor::nextPreset (int by)
{
    const int n = (int) presets::all().size();
    const int to = ((idx (ParamIDs::preset) + by) % n + n) % n;
    setPlain (ParamIDs::preset, (float) to);
    applyPreset (to);
}

// =====================================================================================
// Footswitches
//   A tap on or off, held next preset     B the trick: tap in, tap out, or held just while it's down
//   C tap next trick, held next track     D record the loop, held clears it       C+D held 1 s Keeper
//   Halo and Erode record a loop first: hold B while you play it, or tap to start and tap to finish.
//   B and D act on the press. If D turns out to be half of C+D, a recording it started is dropped.
// =====================================================================================
static bool recordsFirst (int trick) { return trick == un::Halo || trick == un::Erode; }

void UnspoolProcessor::trickPressed()
{
    const int t = idx (ParamIDs::trick);
    trickFromThisPress = false;
    if (on (ParamIDs::capture)) { setPlain (ParamIDs::capture, 0.0f); say (t == un::Halo ? "HOLDING" : "ERODING"); }
    else if (on (ParamIDs::engage)) { setPlain (ParamIDs::engage, 0.0f); say ("LET GO"); }
    else
    {
        trickFromThisPress = true;
        if (recordsFirst (t)) setPlain (ParamIDs::capture, 1.0f);
        setPlain (ParamIDs::engage, 1.0f);
        say (recordsFirst (t) ? String ("LISTENING") : trickNames()[t].toUpperCase());
    }
}

void UnspoolProcessor::nextTrick()
{
    setPlain (ParamIDs::engage, 0.0f); setPlain (ParamIDs::capture, 0.0f);
    const int n = (idx (ParamIDs::trick) + 1) % un::kTricks;
    setPlain (ParamIDs::trick, (float) n);
    say (trickNames()[n].toUpperCase());
}

void UnspoolProcessor::pickTrack (int k)
{
    if (on (ParamIDs::record)) setPlain (ParamIDs::record, 0.0f);
    setPlain (ParamIDs::track, (float) k);
    say ("TRACK " + String (k + 1));
}

void UnspoolProcessor::clearTrack (int k)
{
    if (k == idx (ParamIDs::track) && on (ParamIDs::record)) setPlain (ParamIDs::record, 0.0f);
    engine.looper.clear (k);
    say ("TRACK " + String (k + 1) + " CLEARED");
}

void UnspoolProcessor::recordPressed()
{
    if (on (ParamIDs::bypass) && ! on (ParamIDs::record)) { say ("TURN IT ON FIRST"); return; }
    const bool empty = engine.looper.ui[(size_t) idx (ParamIDs::track)].state.load() == un::LooperUi::Empty;
    toggle (ParamIDs::record);
    say (on (ParamIDs::record) ? (empty ? "RECORDING" : "OVERDUBBING") : "LOOPING");
}

void UnspoolProcessor::onFootEvent (int sw, FootswitchLogic::Event e)
{
    using E = FootswitchLogic;
    if (e == E::Down || e == E::ComboCD) uiFootPulse.fetch_add (1);

    if (e == E::ComboCD)
    {
        if (undo) undo();
        undo = nullptr; undoSw = -1;
        say ("HOLD FOR KEEPER");
        return;
    }
    if (e == E::ComboHoldCD) { focused.store (this); keepNow(); return; }

    if (sw == 0)
    {
        if (e == E::Tap) { toggle (ParamIDs::bypass); if (on (ParamIDs::bypass)) setPlain (ParamIDs::record, 0.0f); say (on (ParamIDs::bypass) ? "BYPASSED" : "ON"); }
        else if (e == E::HoldStart) nextPreset();
    }
    else if (sw == 1)
    {
        if (e == E::Down) trickPressed();
        else if (e == E::HoldEnd && trickFromThisPress)
        {
            if (on (ParamIDs::capture)) { trickPressed(); return; }   // it has its loop: play it until the next press
            setPlain (ParamIDs::engage, 0.0f);
        }
    }
    else if (sw == 2)
    {
        if (e == E::Down) { undoSw = -1; undo = nullptr; }
        else if (e == E::Tap) nextTrick();
        else if (e == E::HoldStart) pickTrack ((idx (ParamIDs::track) + 1) % 4);
    }
    else if (sw == 3)
    {
        if (e == E::Down)
        {
            recordPressed();
            undoSw = 3; undo = on (ParamIDs::record) ? std::function<void()> ([this] { setPlain (ParamIDs::record, 0.0f); }) : nullptr;
        }
        else if (e == E::HoldStart) clearTrack (idx (ParamIDs::track));
    }
}

// The original pedal's published controller chart, for anyone with an editor or sequence made for it
void UnspoolProcessor::originalMap (int cc, int val)
{
    using namespace ParamIDs;
    const float v = (float) val / 127.0f;
    static const std::map<int, const char*> direct { { 14, hp }, { 15, lp }, { 16, mix }, { 17, squeeze }, { 18, wowSpeed }, { 19, wow }, { 20, flutter }, { 21, flutterSpeed }, { 22, chance }, { 23, dropout },
        { 24, crinkle }, { 25, noise }, { 26, decay }, { 27, place }, { 52, attack }, { 53, release }, { 54, synth }, { 57, resonance }, { 58, gain } };
    if (const auto it = direct.find (cc); it != direct.end()) setNorm (it->second, v);
    else if (cc == 28 || cc == 29) setNorm (trickKnob[idx (trick)][cc - 28], v);
    else if (cc == 30) setPlain (trick, (float) (val <= 18 ? 0 : val <= 36 ? 1 : val <= 54 ? 2 : val <= 73 ? 3 : val <= 91 ? 4 : val <= 109 ? 5 : 6));
    else if (cc == 32) pickTrack (val / 32);
    else if (cc == 33 && val >= 65) clearTrack (idx (track));
    else if (cc == 34 && val >= 65) setPlain (clearAll, 1.0f);
    else if (cc >= 35 && cc <= 50)
    {
        const int k = (cc - 35) / 4;
        switch ((cc - 35) % 4) { case 0: setPlain (back[k], val < 64 ? 1.0f : 0.0f); break; case 1: setNorm (speed[k], v); break; case 2: setNorm (level[k], v); break; default: setPlain (scale[k], (float) jmin (4, val * 5 / 128)); }
    }
    else if (cc == 55) setPlain (smearHifi, val >= 65 ? 1.0f : 0.0f);
    else if (cc == 59) setPlain (saturate, val >= 65 ? 1.0f : 0.0f);
    else if (cc == 80) setPlain (engage, val >= 65 ? 1.0f : 0.0f);
    else if (cc == 81) setPlain (bypass, val >= 65 ? 0.0f : 1.0f);
}

void UnspoolProcessor::footDown (int sw)
{
    focused.store (this);
    footswitches.press (sw, nowSeconds());
}

void UnspoolProcessor::footUp (int sw) { footswitches.release (sw, nowSeconds()); }

void UnspoolProcessor::learnFootswitch (int sw) { learnTarget.store (sw); say ("PRESS FOOTSWITCH " + String::charToString ((juce_wchar) ('A' + sw))); }
void UnspoolProcessor::learnExpression() { learnTarget.store (LearnExpression); say ("MOVE THE EXPRESSION PEDAL"); }

void UnspoolProcessor::calibrateExpression()
{
    calibrating = true;
    calibrateUntil = nowSeconds() + 6.0;
    calLo = 127; calHi = 0; calFirst = -1;
    say ("HEEL DOWN, THEN ROCK TO TOE");
}

void UnspoolProcessor::resetFootswitches()
{
    settings.resetFootswitches();
    savePedals();
    say ("FOOTSWITCH DEFAULTS RESTORED");
}

// =====================================================================================
// Keeper
// =====================================================================================
void UnspoolProcessor::keepNow()
{
    DynamicObject::Ptr e = new DynamicObject();
    e->setProperty ("plugin", "Unspool");
   #ifdef JucePlugin_VersionString
    e->setProperty ("version", JucePlugin_VersionString);
   #endif
    e->setProperty ("recreates", "Kinotone Ribbons (tape effects, touch modes, looper and sine synth)");
    e->setProperty ("time", Time::getCurrentTime().toISO8601 (true));
    e->setProperty ("context", settings.keeperLive ? "Live" : "Studio");
    e->setProperty ("tempo", hostBpm.load());
    e->setProperty ("preset", presetName());
    e->setProperty ("wear", engine.ui.wear.load());

    DynamicObject::Ptr exp = new DynamicObject();
    exp->setProperty ("moves", "Wear");
    exp->setProperty ("position", uiExp.load());
    exp->setProperty ("movedSecondsAgo", nowSeconds() - expMovedAt);
    e->setProperty ("expression", var (exp.get()));

    DynamicObject::Ptr params = new DynamicObject();
    for (auto* prm : getParameters())
        if (auto* rp = dynamic_cast<RangedAudioParameter*> (prm))
        {
            if (rp->getParameterID() == ParamIDs::keeper) continue;
            DynamicObject::Ptr pv = new DynamicObject();
            pv->setProperty ("value", rp->convertFrom0to1 (rp->getValue()));
            pv->setProperty ("shown", rp->getCurrentValueAsText());
            params->setProperty (rp->getParameterID(), var (pv.get()));
        }
    e->setProperty ("parameters", var (params.get()));

    keeper.keep (e);
    uiKeepPulse.fetch_add (1);
    say ("KEPT");
}

File UnspoolProcessor::exportKeepers()
{
    const auto file = keeper.exportZip();
    if (file.existsAsFile()) { say ("EXPORTED TO DOCUMENTS"); file.revealToUser(); }
    else say ("NOTHING KEPT YET");
    return file;
}

void UnspoolProcessor::openKeepersFolder()
{
    Keeper::folder().createDirectory();
    Keeper::folder().startAsProcess();
}

void UnspoolProcessor::learnKeeper() { learnTarget.store (LearnKeeper); say ("PRESS YOUR KEEPER SWITCH"); }
void UnspoolProcessor::setKeeperLive (bool live) { settings.keeperLive = live; savePedals(); }

// =====================================================================================
// State
// =====================================================================================
void UnspoolProcessor::getStateInformation (MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml()) copyXmlToBinary (*xml, destData);
}

void UnspoolProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            // a saved set brings its own values, so the preset doesn't re-apply on top
            for (auto* c : xml->getChildIterator())
            {
                if (c->getStringAttribute ("id") == ParamIDs::preset) lastPreset.store (roundToInt (c->getDoubleAttribute ("value")));
            }
            apvts.replaceState (ValueTree::fromXml (*xml));
            // nothing that only makes sense with a foot on it comes back pressed
            for (auto* id : { ParamIDs::engage, ParamIDs::capture, ParamIDs::record, ParamIDs::clear, ParamIDs::clearAll }) setPlain (id, 0.0f);
        }
}

AudioProcessorEditor* UnspoolProcessor::createEditor() { return new UnspoolEditor (*this); }

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new UnspoolProcessor(); }
