// Offline analysis + render, used by the standalone "Offline / Edit" page
// (manual hit correction and export) and by the test suite.
#pragma once

#include "ReplacerEngine.h"
#include "WavIO.h"

#include <array>
#include <functional>
#include <vector>

namespace dre
{

struct EditableHit
{
    int64_t time = 0;     // onset in samples
    float velocity = 0.f; // 0..1
    float peakDb = -160.f;
    bool rejected = false;
    int reject = 0;
    float bandShareDb = 0, hfRatioDb = 0, keyRatioDb = -99;
};

// Detects hits over a whole file (key = optional sidechain channel data).
std::vector<EditableHit> detectOffline (const AudioData& audio, const EngineParams& params,
                                        const std::vector<float>* key = nullptr);

// Renders the replacement using the given (possibly hand-edited) hit list.
// Output has the same length as the input and is latency compensated.
AudioData renderOffline (const AudioData& audio, const std::vector<EditableHit>& hits,
                         const EngineParams& params,
                         const std::array<std::shared_ptr<const LayerContent>, kNumLayers>& layers,
                         const std::function<bool (double)>& progress = {});

} // namespace dre
