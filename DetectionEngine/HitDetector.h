// Drum hit detector.
//
// Signal flow (per sample):
//
//   input ──HP20──┬── raw envelope (timing refinement ring)
//                 ├── HP 7k ────── cymbal / hi-hat energy
//                 └── band focus (HP/LP 24 dB/oct) ── transient emphasis ── |.|
//                         ├── fast envelope  (instant attack)
//                         └── slow envelope  (15 ms attack / 120 ms release)
//   key (optional sidechain) ──HP20── key peak (bleed rejection)
//
// Onset rule: fast env above the effective threshold, fast env risen above its
// own recent maximum (peak-hold of the envelope a few ms ago) by the
// sensitivity-derived margin, and outside the retrigger window.
// Effective threshold = max(absolute threshold, adaptive noise floor margin,
// decaying post-hit retrigger-protection threshold).
//
// After an onset the detector measures for `peakWindowMs` (the detection
// timing) to find the true peak (velocity) and to classify the hit
// (cymbal / sidechain bleed). The exact onset is then refined backwards on the
// broadband envelope, which removes the group delay of the focus filters.
// The engine runs with fixed look-ahead (`kLookaheadMs`) so that triggers are
// placed at the refined onset sample - i.e. sample accurate, not late.
#pragma once

#include "../DSP/Biquad.h"

#include <cstdint>
#include <vector>

namespace dre
{

constexpr double kLookaheadMs = 10.0;      // reported to the host as latency
constexpr double kMaxPeakWindowMs = 6.0;

struct DetectorSettings
{
    double thresholdDb = -30.0;      // absolute detection threshold (focus band, dBFS)
    double sensitivity = 0.6;        // 0..1, lower transient ratio required when high
    double adaptive = 0.3;           // 0..1, margin above noise floor + rejection of hits far below recent hits
    double retriggerMs = 25.0;       // minimum hit separation
    double retriggerProtect = 0.4;   // 0..1, post-hit decaying threshold (ring / buzz)
    double peakWindowMs = 2.5;       // detection timing: peak search window after onset
    double focusHpHz = 30.0;         // band focus
    double focusLpHz = 12000.0;
    double transientEmphasis = 0.3;  // 0..1, differentiate detection signal (transient shaping)
    double cymbalReject = 0.5;       // 0..1, 0 = off
    double bleedReject = 0.5;        // 0..1, needs key input; 0 = off
    double velCeilingDb = -6.0;      // peak level that maps to velocity 1
    double velRangeDb = 36.0;        // dynamic range mapped to velocity 0..1
    double velCurve = 0.0;           // -1..1 (negative = softer, positive = harder)
    double timingOffsetMs = 0.0;     // global detection timing trim (-2..+2 ms)
    bool keyConnected = false;
};

enum class HitReject : uint8_t { None = 0, Cymbal = 1, Bleed = 2, OutOfBand = 3, BelowAdaptive = 4 };

struct Hit
{
    int64_t onset = 0;        // absolute sample index in the (undelayed) input timeline
    float velocity = 0.f;     // 0..1 after velocity mapping
    float peakDb = -160.f;    // focus band peak
    HitReject reject = HitReject::None;
    // classification measurements (dB), shown in the UI
    float bandShareDb = 0.f;  // focus-band peak relative to broadband peak
    float hfRatioDb = 0.f;    // >7 kHz peak relative to focus-band peak
    float keyRatioDb = -99.f; // sidechain peak relative to this mic's peak
};

class HitDetector
{
public:
    void prepare (double sampleRate);
    void reset();
    void setSettings (const DetectorSettings& s);
    const DetectorSettings& getSettings() const noexcept { return st; }

    // Processes n samples starting at absolute index `start`. Hits (accepted and
    // rejected) are appended to `out` without allocating as long as its capacity
    // suffices (the caller reserves it). `key` may be null.
    void process (const float* in, const float* key, int n, int64_t start, std::vector<Hit>& out);

    double getSampleRate() const noexcept { return fs; }
    float getEnvelopeDb() const noexcept { return (float) gainToDb (lastEnv); }
    float getThresholdDb() const noexcept { return (float) gainToDb (lastThr); }

    // Maps a focus-band peak to a 0..1 velocity using current settings.
    static float mapVelocity (double peakDb, const DetectorSettings& s) noexcept;

public: // debug introspection
    double dbgFast() const { return fastEnv; } double dbgSlow() const { return slowEnv; } double dbgNf() const { return noiseFloor; } double dbgHit() const { return hitThr; } double dbgRecent() const { return recentMax; } bool dbgMeasuring() const { return measuring; }
private:
    void updateCoefficients();
    void finalizeHit (std::vector<Hit>& out);

    DetectorSettings st;
    double fs = 44100.0;

    Biquad hp20, keyHp20, hf1, hf2, att1, att2; // att: 700 Hz HP attack signal for onset refinement
    BandFocus focus;
    double prevBand = 0;

    double fastEnv = 0, slowEnv = 0, rawEnv = 0, noiseFloor = 0, hitThr = 0;
    double fastRel = 0, slowAtt = 0, slowRel = 0, rawRel = 0, nfRise = 0, nfFall = 0, hitThrDecay = 0;
    double ratioReq = 1, absThr = 0, adaptMargin = 0, emph = 0, emphNorm = 1;
    int retriggerSamples = 0, windowSamples = 0, backtrackSamples = 0, keyLookback = 0;

    // measuring state
    bool measuring = false;
    int64_t crossIndex = 0;
    int measureLeft = 0;
    double bandPeak = 0, hfPeak = 0, keyPeak = 0, rawPeak = 0, rawPeakBody = 0;
    int64_t lastOnset = -((int64_t) 1 << 40);
    int64_t idx = 0;

    std::vector<float> rawRing; // broadband envelope history for onset refinement
    std::vector<float> envRing; // detection envelope history (rise test)
    std::vector<float> attRing; // attack (HP 700 Hz) envelope history
    std::vector<float> keyRing; // sidechain |key| history (bleed check looks back to the onset)
    double attEnv = 0;
    double recentMax = 0;       // sliding-max approximation of the envelope before the gap
    int holdLeft = 0, holdSamples = 0, gapSamples = 0;
    double recentRel = 0;
    int ringMask = 0;

    double lastEnv = 0, lastThr = 0;
    double avgPeakDb = -160.0;   // running level of accepted hits (adaptive level rule)
    int64_t avgPeakTime = 0;
};

} // namespace dre
