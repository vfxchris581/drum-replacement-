// Real-time drum replacement engine (JUCE-free, used by the plugin, the
// offline renderer and the tests).
//
//  input ─┬─ detection signal ─ HitDetector ─ hits ─┬─ voices (4 layers) ─ width/pan ─┐
//         │                                          └─ original gate                  ├─ mix ─ out
//         └─ look-ahead delay (kLookaheadMs) ─ gate ─ original level ──────────────────┘
//
// Everything runs with a fixed look-ahead that is reported as plugin latency,
// so replacement samples land on the detected onset sample and stay aligned
// with the original after host delay compensation.
//
// Thread model: process() is the audio thread. Layer content is swapped through
// atomic hand-off; retired content goes back through a lock-free queue and is
// deleted by collectGarbage() on the message thread. No allocation, locks or
// file I/O happen in process().
#pragma once

#include "../DetectionEngine/HitDetector.h"
#include "../DSP/SpscQueue.h"
#include "Sample.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <random>
#include <vector>

namespace dre
{

constexpr int kNumLayers = 4;

struct LayerParams
{
    double volumeDb = 0.0;
    double pan = 0.0;            // -1..1
    double pitchSemis = 0.0;     // -24..24
    double attackMs = 0.0;       // fade-in at sample start
    double releaseMs = 30.0;     // fade-out before sample end
    double startMs = 0.0;        // relative to the sample's transient (negative = include pre-attack)
    double lengthMs = 0.0;       // 0 = whole sample (sample end)
    bool invert = false;         // polarity
    double offsetMs = 0.0;       // timing / phase offset
    double velResponse = 0.7;    // 0..1: how strongly velocity scales gain
    double velSelectCurve = 0.0; // -1..1: skews velocity-to-zone selection
    bool mute = false, solo = false;
};

struct MixParams
{
    double originalDb = 0.0;
    double replacementDb = 0.0;
    double mix = 1.0;            // 0 = original only, 0.5 = both full, 1 = replacement only
    double outputDb = 0.0;
    double width = 1.0;          // replacement stereo width 0..2
    double pan = 0.0;            // replacement pan
    bool gateOriginal = false;   // isolate the original between detected hits
    double gateHoldMs = 120.0;
    double gateReleaseMs = 60.0;
    double gateFloorDb = -40.0;
};

enum class InputSource { Sum = 0, Left = 1, Right = 2 };

struct EngineParams
{
    DetectorSettings detector;
    std::array<LayerParams, kNumLayers> layers;
    MixParams mix;
    InputSource input = InputSource::Sum;
    bool detectionEnabled = true;
    bool killOnStop = true;
};

struct DisplayFrame          // one per kDisplayDecimation input samples
{
    float minV = 0, maxV = 0, envDb = -160, thrDb = -160;
    int64_t start = 0;       // input-timeline sample index of the frame's first sample
};

struct HitEvent              // for the UI; times are in the input timeline
{
    int64_t time = 0;
    float velocity = 0, peakDb = -160;
    uint8_t reject = 0;
    uint8_t zone[kNumLayers] {};
    bool fromMidi = false;
};

constexpr int kDisplayDecimation = 64;
constexpr int kCaptureSlots = 8;
constexpr double kCaptureMs = 40.0;
constexpr double kCapturePreMs = 2.0;

class ReplacerEngine
{
public:
    ReplacerEngine();
    ~ReplacerEngine();

    // Message thread (not concurrently with process()).
    void prepare (double sampleRate, int maxBlockSize);
    void reset();
    int getLatencySamples() const noexcept { return latency; }
    double getSampleRate() const noexcept { return fs; }

    // Any thread except the audio thread. Takes ownership (null clears the layer).
    void setLayerContent (int layer, std::unique_ptr<LayerContent> content);
    // Message thread: frees retired content. Call regularly (timer).
    void collectGarbage();

    // Audio thread.
    void setParams (const EngineParams& p) noexcept; // copy, no allocation
    // io: numChannels (1 or 2) in/out buffers. key: optional mono sidechain.
    // External triggers (MIDI / manual hits) are merged with detected hits.
    struct Trigger { int offset; float velocity; };
    template <typename Sample>
    void process (Sample* const* io, int numChannels, int numSamples, const float* key,
                  const Trigger* triggers, int numTriggers);
    void transportStopped() noexcept { stopRequested.store (true); }

    // Accepted hits of the last process() call (input timeline offsets within
    // that block can be negative because of onset refinement).
    struct BlockHit { int64_t time; float velocity; };
    const std::vector<BlockHit>& getLastBlockHits() const noexcept { return blockHits; }
    int64_t getInputPosition() const noexcept { return position; }

    // UI feeds (audio thread -> UI).
    SpscQueue<DisplayFrame>& displayQueue() noexcept { return display; }
    SpscQueue<HitEvent>& hitQueue() noexcept { return hitEvents; }
    float getMeterIn() const noexcept { return meterIn.load(); }
    float getMeterOut() const noexcept { return meterOut.load(); }

    // Captures of the original around recent accepted hits (for phase / learn).
    // Message thread: returns copies of the finished captures.
    std::vector<std::vector<float>> takeCaptures();
    int getCapturePreSamples() const noexcept { return capturePre; }

    // Preview a sample on the output (message thread keeps `s` alive).
    void preview (std::shared_ptr<SampleBuffer> s);

private:
    struct Voice
    {
        const SampleBuffer* sb = nullptr;
        int layer = -1;
        double pos = 0, inc = 1, end = 0;
        int64_t start = 0;          // output timeline
        float gl = 0, gr = 0;
        double attackLen = 0, releaseLen = 0;
        double fadeGain = 1, fadeStep = 0; // choke fade
        bool active = false, preview = false;
        uint64_t age = 0;
    };

    void startVoices (int64_t onsetOut, float velocity, HitEvent* ev);
    void startVoice (int layer, const SampleBuffer* sb, int64_t startOut, float velocity);
    Voice* allocateVoice (int layer);
    void renderVoices (int64_t blockStart, int n);
    void swapPendingContent();
    void serviceCaptures();

    double fs = 44100.0;
    int maxBlock = 512;
    int latency = 0;
    int64_t position = 0;       // input timeline position of the current block start

    HitDetector detector;
    EngineParams params;
    std::atomic<bool> stopRequested { false };

    std::array<LayerContent*, kNumLayers> content {};
    std::array<std::atomic<LayerContent*>, kNumLayers> pending;
    SpscQueue<LayerContent*> retired { 64 };

    std::vector<Voice> voices;
    uint64_t voiceCounter = 0;
    std::mt19937 rng { 12345 };

    template <typename Sample>
    void processChunk (Sample* const* io, int numChannels, int n, const float* key,
                       const Trigger* triggers, int numTriggers, int triggerBase);

    std::vector<float> mono, keyBuf, wetL, wetR, prevL, prevR;
    double lastDryG = 0, lastWetG = 0, lastOutG = 0;
    bool gainsInitialised = false;
    std::vector<std::vector<float>> delay; // original look-ahead delay per channel
    int delaySize = 0, delayWrite = 0;
    std::vector<Hit> hits;
    std::vector<BlockHit> blockHits;

    // original gate (output timeline)
    std::array<int64_t, 64> gateOpens {};
    int gateCount = 0;
    int64_t gateHoldUntil = -1;
    double gateGain = 1.0;

    // display
    SpscQueue<DisplayFrame> display { 8192 };
    SpscQueue<HitEvent> hitEvents { 1024 };
    DisplayFrame acc;
    int accCount = 0;
    std::atomic<float> meterIn { 0 }, meterOut { 0 };

    // captures
    std::vector<float> history;   // mono input history
    int historyMask = 0;
    int captureLen = 0, capturePre = 0;
    struct Capture { std::vector<float> data; int64_t start = 0; std::atomic<int> state { 0 }; }; // 0 free, 1 waiting, 2 ready
    std::array<Capture, kCaptureSlots> captures;

    // preview
    std::atomic<SampleBuffer*> previewPending { nullptr };
    std::vector<std::shared_ptr<SampleBuffer>> previewKeep;
};

} // namespace dre
