// Host-automatable parameters and their mapping onto the engine.
#pragma once

#include "JuceIncludes.h"
#include "SampleEngine/ReplacerEngine.h"
#include "Presets/FactoryPresets.h"

namespace ids
{
// global
inline const juce::String instrument = "instrument", input = "input", detect = "detect", sidechain = "sidechain";
inline const juce::String threshold = "threshold", sensitivity = "sensitivity", adaptive = "adaptive", retrigger = "retrigger",
                          protect = "protect", detail = "detail", focusHp = "focusHp", focusLp = "focusLp", emphasis = "emphasis",
                          cymbal = "cymbal", isolation = "isolation", velCeiling = "velCeiling", velRange = "velRange",
                          velCurve = "velCurve", timing = "timing";
inline const juce::String original = "original", replacement = "replacement", mix = "mix", output = "output", width = "width",
                          pan = "pan", gate = "gate", gateHold = "gateHold", gateRelease = "gateRelease", gateFloor = "gateFloor";
inline const juce::String midiOutNote = "midiOutNote", midiInEnable = "midiInEnable", midiInNote = "midiInNote", killOnStop = "killOnStop";

// per layer: "l1_vol" ...
inline juce::String layer (int l, const char* what) { return "l" + juce::String (l + 1) + "_" + what; }
constexpr const char* kLayerParams[] = { "vol", "pan", "pitch", "attack", "release", "start", "length", "invert",
                                         "offset", "velresp", "velcurve", "mute", "solo" };
} // namespace ids

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

// Cached raw parameter pointers for allocation-free reads on the audio thread.
class ParamCache
{
public:
    void init (juce::AudioProcessorValueTreeState& s);
    void fill (dre::EngineParams& p, bool sidechainAvailable) const noexcept;

    float get (const juce::String& id) const;
    int midiOutNote() const noexcept { return (int) midiOut->load(); }
    bool midiInEnabled() const noexcept { return midiIn->load() > 0.5f; }
    int midiInNote() const noexcept { return (int) midiInNoteP->load(); }

private:
    juce::AudioProcessorValueTreeState* state = nullptr;
    std::atomic<float>* g (const juce::String& id) const { return state->getRawParameterValue (id); }

    std::atomic<float> *input {}, *detect {}, *sidechain {}, *threshold {}, *sensitivity {}, *adaptive {}, *retrigger {},
        *protect {}, *detail {}, *focusHp {}, *focusLp {}, *emphasis {}, *cymbal {}, *isolation {}, *velCeiling {},
        *velRange {}, *velCurve {}, *timing {}, *original {}, *replacement {}, *mix {}, *output {}, *width {}, *pan {},
        *gate {}, *gateHold {}, *gateRelease {}, *gateFloor {}, *midiOut {}, *midiIn {}, *midiInNoteP {}, *killOnStop {};
    struct LayerPtrs { std::atomic<float>* p[13] {}; };
    std::array<LayerPtrs, dre::kNumLayers> layers;
};

// Writes detection defaults for an instrument type into the parameters (message thread).
void applyDetectorSettings (juce::AudioProcessorValueTreeState& s, const dre::DetectorSettings& d);
void applyLayerParams (juce::AudioProcessorValueTreeState& s, int layer, const dre::LayerParams& p);
void applyMixParams (juce::AudioProcessorValueTreeState& s, const dre::MixParams& m);
void setParam (juce::AudioProcessorValueTreeState& s, const juce::String& id, float plainValue);
