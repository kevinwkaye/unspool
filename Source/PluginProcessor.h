#pragma once

#include "Params.h"
#include "PedalControl.h"
#include "Keeper.h"
#include "engine/UnspoolEngine.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <map>

class UnspoolProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    UnspoolProcessor();
    ~UnspoolProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Unspool"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 12.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    un::Engine& getEngine() { return engine; }

    // ---- called from the panel (message thread) ----
    void footDown (int sw);   // the on-screen footswitches act exactly like the real ones
    void footUp (int sw);
    void nextPreset (int by = 1);
    void nextTrick();
    void pickTrack (int k);
    void clearTrack (int k);
    void recordPressed();   // the panel's record button and footswitch D
    void trickPressed();    // the panel's trick button
    juce::String presetName() const { return presets::all()[(size_t) juce::jlimit (0, (int) presets::all().size() - 1, idx (ParamIDs::preset))].name; }

    // footswitch and expression setup, shared with every Flip Fella plugin
    PedalSettings& pedals() { return settings; }
    void savePedals();
    void learnFootswitch (int sw);
    void learnExpression();
    void calibrateExpression();
    void resetFootswitches();

    // Keeper
    void keepNow();
    void addKeeperNote (int number, const juce::String& note) { keeper.addNote (number, note); }
    juce::File exportKeepers();
    void openKeepersFolder();
    void learnKeeper();
    bool keeperLive() const { return settings.keeperLive; }
    void setKeeperLive (bool live);
    int lastKeeper() const { return keeper.lastNumber(); }

    // footswitch MIDI read straight from the device, so every copy works without a MIDI track
    void handleDirectMidi (const juce::MidiMessage&);   // MIDI thread
    bool pedalsDirect() const { return direct->connected(); }
    juce::String footInputStatus() const { return direct->status(); }
    juce::String footDevice() const { return settings.footDevice; }
    void setFootDevice (const juce::String& device);
    std::atomic<bool> hostFeedsPedals { false };
    bool isLearning() const { return learnTarget != LearnNone; }
    int learningWhat() const { return learnTarget; }
    bool isCalibrating() const { return calibrating; }
    enum { LearnNone = -1, LearnExpression = 4, LearnKeeper = 5 };

    // ---- what the panel and Pebble show ----
    float expressionLevel() const { return uiExp.load(); }
    double lastExpressionMove() const { return expMovedAt; }
    std::atomic<int> uiFootPulse { 0 }, uiKeepPulse { 0 }, uiFootDown { 0 };
    juce::String uiMessage;
    double uiMessageAt = 0.0;
    void say (const juce::String& s);

private:
    void timerCallback() override;
    un::EngineParams readParams();
    void handleMidi (const juce::MidiMessage&, bool fromDevice, int offset);
    void onFootEvent (int sw, FootswitchLogic::Event);
    void setNorm (const juce::String& id, float v01);
    void setPlain (const juce::String& id, float plain);
    void toggle (const char* id);

    un::Engine engine;
    Keeper keeper;
    std::map<juce::String, std::atomic<float>*> raw;
    std::array<std::array<std::atomic<float>*, 2>, un::kTricks> trickRaw {};
    std::array<std::array<std::atomic<float>*, 4>, 4> trackRaw {};
    float f (const char* id) const { return raw.at (id)->load (std::memory_order_relaxed); }
    bool on (const char* id) const { return f (id) > 0.5f; }
    int idx (const char* id) const { return (int) std::lround (f (id)); }

    // expression for the audio thread, from the MIDI thread
    juce::AbstractFifo audioFifo { 256 };
    std::array<float, 256> audioMsgs {};
    juce::SpinLock audioWriteLock;
    void wearToAudio (float v);
    void applyPreset (int number);
    void originalMap (int cc, int val);

    // MIDI handed to the message thread
    struct Pending { int kind = 0; int a = 0; float v = 0; };
    enum PendingKind { FootPress, FootRelease, Expression, Learned, KeepCC, PedalMap };
    juce::AbstractFifo fifo { 512 };
    std::array<Pending, 512> pending;
    juce::AbstractFifo directFifo { 512 };
    std::array<Pending, 512> directPending;
    juce::SpinLock directWriteLock;
    juce::SharedResourcePointer<DirectMidiInput> direct;
    void queue (int kind, int a, float v);
    juce::Time settingsStamp;
    bool wasDirect = false;
    double nextSettingsCheck = 0.0;

    PedalSettings settings;
    FootswitchLogic footswitches;
    std::atomic<int> learnTarget { LearnNone };
    bool calibrating = false;
    double calibrateUntil = 0.0;
    int calLo = 127, calHi = 0, calFirst = -1;
    double expMovedAt = 0.0;
    std::atomic<float> uiExp { 0.0f };
    std::atomic<int> expSmoothNow { 1 };
    std::atomic<double> hostBpm { 120.0 };

    std::atomic<int> lastPreset { 0 };   // the preset already in place
    bool trickFromThisPress = false;     // B: this press started the trick, so letting go can end it

    // a press C+D can take back if the other one joins within the combo window
    int undoSw = -1;
    std::function<void()> undo;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (UnspoolProcessor)
};
