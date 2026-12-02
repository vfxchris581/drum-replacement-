#include "Sample.h"
#include "../DSP/Biquad.h"
#include "../DSP/Resampler.h"

#include <algorithm>
#include <cmath>

namespace dre
{

void analyzeSample (SampleBuffer& s)
{
    const int n = s.length();
    s.peak = 0.f;
    std::vector<float> env ((size_t) n);
    const double rel = onePoleCoeff (s.sampleRate, 0.7);
    double e = 0;
    for (int i = 0; i < n; ++i)
    {
        float a = std::abs (s.left[(size_t) i]);
        if (s.isStereo()) a = std::max (a, std::abs (s.right[(size_t) i]));
        s.peak = std::max (s.peak, a);
        e = a > e ? a : a + rel * (e - a);
        env[(size_t) i] = (float) e;
    }
    s.peakDb = (float) gainToDb (s.peak);
    s.onset = 0;
    if (s.peak <= 0.f) return;
    const float level = s.peak * 0.1f;
    for (int i = 0; i < n; ++i)
        if (env[(size_t) i] > level) { s.onset = i; break; }
}

void convertSampleRate (SampleBuffer& s, double targetRate)
{
    if (targetRate <= 0 || std::abs (s.sampleRate - targetRate) < 1e-6) return;
    s.left = resample (s.left, s.sampleRate, targetRate);
    if (s.isStereo()) s.right = resample (s.right, s.sampleRate, targetRate);
    s.sampleRate = targetRate;
    analyzeSample (s);
}

std::vector<Zone> buildZones (const std::vector<SamplePtr>& samplesIn, ZoneMode mode, float rrToleranceDb)
{
    std::vector<SamplePtr> samples;
    for (auto& s : samplesIn) if (s && s->length() > 0) samples.push_back (s);
    std::stable_sort (samples.begin(), samples.end(), [] (const SamplePtr& a, const SamplePtr& b) { return a->peak < b->peak; });

    std::vector<Zone> zones;
    if (samples.empty()) return zones;

    if (mode == ZoneMode::AllRoundRobin)
    {
        Zone z; z.roundRobin = samples; zones.push_back (z);
        return zones;
    }

    std::vector<std::vector<SamplePtr>> groups;
    for (auto& s : samples)
    {
        if (mode == ZoneMode::ByPeakLevel && ! groups.empty()
            && s->peakDb - groups.back().front()->peakDb <= rrToleranceDb)
            groups.back().push_back (s);
        else
            groups.push_back ({ s });
    }

    if (mode == ZoneMode::ByPeakLevel && groups.size() > 1)
    {
        // Velocity boundaries follow the sample levels on a dB scale, so a hit
        // whose (mapped) velocity sits between two layers picks the nearer one.
        const float lo = groups.front().front()->peakDb, hi = groups.back().front()->peakDb;
        const float span = std::max (hi - lo, 1.0f);
        std::vector<float> centres;
        for (auto& g : groups) centres.push_back ((g.front()->peakDb - lo) / span);
        for (size_t i = 0; i < groups.size(); ++i)
        {
            Zone z;
            z.roundRobin = groups[i];
            z.lowVel = i == 0 ? 0.f : (centres[i - 1] + centres[i]) * 0.5f;
            z.highVel = i + 1 == groups.size() ? 1.f : (centres[i] + centres[i + 1]) * 0.5f;
            zones.push_back (z);
        }
        return zones;
    }

    const float step = 1.0f / (float) groups.size();
    for (size_t i = 0; i < groups.size(); ++i)
    {
        Zone z;
        z.roundRobin = groups[i];
        z.lowVel = step * (float) i;
        z.highVel = i + 1 == groups.size() ? 1.f : step * (float) (i + 1);
        zones.push_back (z);
    }
    return zones;
}

const SampleBuffer* LayerContent::representative() const
{
    if (zones.empty() || zones.back().roundRobin.empty()) return nullptr;
    return zones.back().roundRobin.front().get();
}

} // namespace dre
