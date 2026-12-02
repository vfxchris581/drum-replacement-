// Offline analysis run on the message thread from hit captures:
//  * alignPhase   - automatic phase / polarity alignment of a replacement layer
//                   to the original drum (cross-correlation, averaged over hits)
//  * learnFocus   - adaptive detection filter: finds the band holding the drum's
//                   energy and returns focus HP/LP settings
//  * learnVelocity- calibrates velocity ceiling/range from observed hit peaks
#pragma once

#include "../SampleEngine/Sample.h"

#include <vector>

namespace dre
{

struct PhaseResult
{
    bool valid = false;
    double offsetMs = 0;    // add to the layer's timing offset
    bool flipPolarity = false;
    double correlation = 0; // normalised 0..1 strength of the best match
};

// captures: original audio starting `capturePre` samples before the detected
// onset. currentOffsetMs / currentInvert / startMs describe the layer as it is
// currently played. maxLagMs bounds the search.
PhaseResult alignPhase (const std::vector<std::vector<float>>& captures, int capturePre,
                        const SampleBuffer& sample, double fs, double startMs,
                        double currentOffsetMs, bool currentInvert, double maxLagMs = 4.0);

struct FocusResult
{
    bool valid = false;
    double hpHz = 30, lpHz = 12000, centreHz = 1000;
};

FocusResult learnFocus (const std::vector<std::vector<float>>& captures, double fs);

struct VelocityResult
{
    bool valid = false;
    double ceilingDb = -6, rangeDb = 36;
};

VelocityResult learnVelocity (const std::vector<float>& peakDbs);

} // namespace dre
