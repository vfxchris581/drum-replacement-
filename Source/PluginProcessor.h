#pragma once

#include "JuceIncludes.h"
#include "LayerModel.h"
#include "Parameters.h"
#include "PresetManager.h"
#include "SampleEngine/ReplacerEngine.h"

#include <deque>
#include <thread>

class DrumReplacerProcessor : public juce::AudioProcessor,
                              private juce::Timer,
                              private juce::AudioProcessorValueTreeState::Listener
{
public:
    DrumReplacerProcessor();
    ~DrumReplacerProcessor() override;

    // AudioProcessor
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlock (juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    bool supportsDoublePrecisionProcessing() const override { return true; }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Drum Replacer"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 2.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return presets.getCurrentName(); }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // ---- shared with the editor (message thread) -------------------------------------
    juce::AudioProcessorValueTreeState state;
    LayerModel layers;
    PresetManager presets;

    juce::ValueTree createStateTree() const;      // params + layers + meta
    void restoreStateTree (const juce::ValueTree& v);

    void previewFile (const juce::File& f);
    void previewSample (std::shared_ptr<dre::SampleBuffer> s) { engine.preview (std::move (s)); }

    struct HitRecord { int64_t time; float velocity, peakDb; int reject; bool midi; };
    // History fed from the engine's lock-free queues by a timer (message thread).
    const std::vector<dre::DisplayFrame>& getDisplayHistory() const { return displayHistory; }
    int64_t getDisplayWritePos() const { return displayWritten; }  // total frames ever written
    int64_t getFrameBase() const { return frameBase; }  // display frame of engine sample 0 (since last reset)
    const std::deque<HitRecord>& getHitHistory() const { return hitHistory; }
    double getEngineSampleRate() const { return engine.getSampleRate(); }
    int getLatency() const { return engine.getLatencySamples(); }
    float getMeterIn() const { return engine.getMeterIn(); }
    float getMeterOut() const { return engine.getMeterOut(); }
    bool isSidechainActive() const { return sidechainActive.load(); }

    // Analysis (message thread)
    void updateUiState();                       // drains engine queues (timer; public for tests)
    juce::String alignLayerPhase (int layer);   // returns a status message
    juce::String learnFocus();
    juce::String learnVelocity();
    int numCapturedHits() const { return (int) captureStore.size(); }

    dre::EngineParams currentEngineParams() const;  // snapshot for offline rendering
    void applyInstrumentDefaults (int instrumentIndex);
    void setInstrumentWithoutDefaults (int instrumentIndex); // presets set their own detection values

private:
    template <typename Sample>
    void process (juce::AudioBuffer<Sample>& buffer, juce::MidiBuffer& midi);
    void timerCallback() override;
    void parameterChanged (const juce::String& id, float newValue) override;

    dre::ReplacerEngine engine;
    ParamCache params;
    dre::EngineParams engineParams;

    std::vector<float> keyBuffer;
    std::array<dre::ReplacerEngine::Trigger, 256> triggers {};
    struct PendingNote { int64_t time; uint8_t velocity; bool on; };
    std::array<PendingNote, 256> pendingNotes {};
    int numPendingNotes = 0;
    int64_t outputPosition = 0;
    bool wasPlaying = false;
    std::atomic<bool> sidechainActive { false };
    bool loadingState = false;
    std::shared_ptr<std::atomic<bool>> aliveToken = std::make_shared<std::atomic<bool>> (true);

    std::vector<dre::DisplayFrame> displayHistory;
    int64_t displayWritten = 0, frameBase = 0;
    std::atomic<bool> resetPending { false };
    std::deque<HitRecord> hitHistory;
    std::deque<std::vector<float>> captureStore;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DrumReplacerProcessor)
};
