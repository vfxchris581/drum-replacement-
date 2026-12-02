// Factory presets and per-instrument detection defaults.
// Factory kits use samples rendered by DrumSynth (no third-party audio).
#pragma once

#include "../SampleEngine/ReplacerEngine.h"

#include <string>
#include <vector>

namespace dre
{

enum class InstrumentType { Kick = 0, Snare, RackTom, FloorTom, Percussion };
const char* instrumentName (InstrumentType t);
DetectorSettings instrumentDefaults (InstrumentType t);
int defaultMidiNote (InstrumentType t); // GM drum map

struct FactoryLayer
{
    std::string recipe;      // DrumSynth recipe id
    int velocities = 5, roundRobins = 3;
    LayerParams params;
};

struct FactoryPreset
{
    std::string name;
    InstrumentType type = InstrumentType::Kick;
    DetectorSettings detector;
    MixParams mix;
    std::vector<FactoryLayer> layers;
};

const std::vector<FactoryPreset>& factoryPresets();

} // namespace dre
