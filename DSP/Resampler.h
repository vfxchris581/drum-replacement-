// Offline high-quality sample-rate conversion (Kaiser-windowed sinc,
// 32 zero crossings per side, anti-aliasing cutoff when downsampling).
// Runs on the loader thread when a sample's rate differs from the host's.
#pragma once

#include <vector>

namespace dre
{

std::vector<float> resample (const std::vector<float>& in, double fromRate, double toRate);

} // namespace dre
