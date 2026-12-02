// Physical-ish drum synthesiser used to generate the built-in factory kits
// (no third-party samples are shipped). Renders real multi-velocity,
// multi-round-robin sample sets: higher velocities are louder AND brighter,
// round robins differ slightly in tuning, level and noise.
#pragma once

#include "Sample.h"

#include <string>

namespace dre
{

struct SynthRecipe
{
    enum Kind { Kick, Snare, Tom, Perc } kind = Kick;
    double pitchHz = 55;        // fundamental
    double pitchDrop = 2.0;     // start pitch multiplier
    double dropMs = 30;         // pitch envelope time
    double decayMs = 350;       // body decay (T60)
    double click = 0.5;         // beater / stick transient
    double noise = 0.0;         // snare wires / shell noise
    double noiseDecayMs = 150;  // T60
    double noiseLowHz = 1500, noiseHighHz = 9000;
    double overtones = 0.3;     // inharmonic membrane modes
    double drive = 0.2;         // saturation
    double room = 0.0;          // 0 = close mic, >0 renders a stereo room-mic version
    double lengthMs = 800;
};

SamplePtr renderDrum (const SynthRecipe& r, double velocity, int roundRobin, double sampleRate);

// Builds a complete layer: `velocities` velocity layers x `roundRobins` variations.
LayerContent renderKit (const SynthRecipe& r, int velocities, int roundRobins, double sampleRate);

// Named recipes used by the factory presets ("kick.studio", "snare.rock.room", ...).
bool findRecipe (const std::string& id, SynthRecipe& out);
std::vector<std::string> recipeIds();

} // namespace dre
