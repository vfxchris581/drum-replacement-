// Message-thread model of what each layer contains (WAV files, a TCI
// instrument, or a built-in synth kit) and asynchronous loading of that content
// into the engine. File I/O, decoding and sample-rate conversion all run on a
// background thread; the engine receives finished content via lock-free hand-off.
#pragma once

#include "JuceIncludes.h"
#include "SampleEngine/ReplacerEngine.h"

struct LayerSource
{
    juce::String name;
    juce::StringArray files;     // WAV and/or TCI paths
    juce::String synthRecipe;    // DrumSynth recipe id (used when files is empty)
    int synthVelocities = 5, synthRoundRobins = 3;
    int zoneMode = 0;            // dre::ZoneMode
    float rrToleranceDb = 1.0f;

    bool empty() const { return files.isEmpty() && synthRecipe.isEmpty(); }
    juce::ValueTree toValueTree (int index) const;
    static LayerSource fromValueTree (const juce::ValueTree& v);
};

struct LayerInfo
{
    bool loading = false;
    juce::String summary;          // "12 samples, 4 velocity layers, 3 RR"
    juce::StringArray sampleNames;
    juce::StringArray warnings;
};

class LayerModel
{
public:
    explicit LayerModel (dre::ReplacerEngine& e);
    ~LayerModel();

    void setSampleRate (double sr);                          // reloads if it changed
    void setSource (int layer, const LayerSource& s);        // async load
    const LayerSource& getSource (int layer) const { return sources[(size_t) layer]; }
    LayerInfo getInfo (int layer) const;
    std::shared_ptr<const dre::LayerContent> getContent (int layer) const;
    void reloadAll();

    juce::ValueTree toValueTree() const;
    void fromValueTree (const juce::ValueTree& v);

    std::function<void()> onChange; // called on the message thread

    static bool isSupportedFile (const juce::File& f);
    // Loads a single file (WAV or TCI) into samples; used by layers and preview.
    static std::vector<dre::SamplePtr> loadFile (const juce::File& f, double targetRate, juce::StringArray& warnings);

private:
    void startJob (int layer);
    struct LoadJob;

    dre::ReplacerEngine& engine;
    std::array<LayerSource, dre::kNumLayers> sources;
    std::array<LayerInfo, dre::kNumLayers> infos;
    std::array<std::shared_ptr<const dre::LayerContent>, dre::kNumLayers> contents;
    std::array<int, dre::kNumLayers> generation {};
    double sampleRate = 44100.0;
    mutable juce::CriticalSection lock;
    juce::ThreadPool pool { 2 };
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
};
