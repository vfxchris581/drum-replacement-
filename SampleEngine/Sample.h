// Sample data, velocity zones / round robins, and per-layer content.
#pragma once

#include <memory>
#include <string>
#include <vector>

namespace dre
{

struct SampleBuffer
{
    std::vector<float> left, right; // right empty for mono
    double sampleRate = 44100.0;
    int onset = 0;          // transient start (same rule the detector uses)
    float peak = 0.f;       // absolute peak
    float peakDb = -160.f;
    std::string name;       // display name
    std::string source;     // file path (+ "#index" for TCI waves) or "synth:..."

    bool isStereo() const noexcept { return ! right.empty(); }
    int length() const noexcept { return (int) left.size(); }
};

using SamplePtr = std::shared_ptr<SampleBuffer>;

// Measures peak and transient onset. Onset = first sample whose broadband
// envelope (instant attack, 0.7 ms release) exceeds 10 % of the peak, which is
// the same rule the hit detector uses to place triggers, so sample transients
// land exactly on detected onsets.
void analyzeSample (SampleBuffer& s);

// Converts the sample to `targetRate` (no-op if equal).
void convertSampleRate (SampleBuffer& s, double targetRate);

struct Zone
{
    float lowVel = 0.f, highVel = 1.f;  // inclusive selection range (0..1)
    std::vector<SamplePtr> roundRobin;
    int lastRR = -1;                     // mutated only on the audio thread
};

enum class ZoneMode
{
    ByPeakLevel,   // softest-to-loudest, samples within rrToleranceDb share a zone (round robin)
    EvenSplit,     // every sample its own zone, evenly spaced, sorted by peak
    AllRoundRobin  // one zone, every sample is a round robin variation
};

// Sorts by peak level and assigns velocity zones and round-robin groups.
std::vector<Zone> buildZones (const std::vector<SamplePtr>& samples, ZoneMode mode, float rrToleranceDb = 1.0f);

// Immutable once handed to the audio thread (except Zone::lastRR).
struct LayerContent
{
    std::vector<Zone> zones;
    std::string label;

    bool empty() const noexcept { return zones.empty(); }
    const SampleBuffer* representative() const; // loudest-zone first sample (phase analysis)
};

} // namespace dre
