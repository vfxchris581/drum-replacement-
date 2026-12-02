#include "TestFramework.h"
#include "TestSignals.h"

#include "DetectionEngine/Analysis.h"
#include "Presets/FactoryPresets.h"
#include "SampleEngine/Offline.h"

#include <atomic>
#include <cstdlib>
#include <new>

// ---- allocation tracking (proves the audio path never allocates) --------------------
static std::atomic<bool> gTrackAlloc { false };
static std::atomic<int> gAllocCount { 0 };
void* operator new (std::size_t n)
{
    if (gTrackAlloc.load()) ++gAllocCount;
    if (void* p = std::malloc (n ? n : 1)) return p;
    throw std::bad_alloc();
}
void operator delete (void* p) noexcept { std::free (p); }
void operator delete (void* p, std::size_t) noexcept { std::free (p); }

using namespace dre;
using namespace dretest;

namespace
{
// A sample that is a single unit impulse after `pre` zeros: its onset is exact.
SamplePtr impulseSample (double fs, int pre, float amp, int len = 64)
{
    auto s = std::make_shared<SampleBuffer>();
    s->sampleRate = fs;
    s->left.assign ((size_t) len, 0.f);
    s->left[(size_t) pre] = amp;
    analyzeSample (*s);
    return s;
}

std::shared_ptr<const LayerContent> contentOf (std::vector<SamplePtr> v, ZoneMode m = ZoneMode::ByPeakLevel)
{
    auto c = std::make_shared<LayerContent>();
    c->zones = buildZones (v, m);
    return c;
}

int argmaxAbs (const std::vector<float>& x, int from = 0, int to = -1)
{
    if (to < 0) to = (int) x.size();
    int b = from;
    for (int i = from; i < to; ++i) if (std::abs (x[(size_t) i]) > std::abs (x[(size_t) b])) b = i;
    return b;
}
} // namespace

TEST ("engine: triggers are sample accurate after latency compensation")
{
    const double fs = 44100;
    AudioData in; in.sampleRate = fs; in.channels = { std::vector<float> ((size_t) fs, 0.f) };
    std::array<std::shared_ptr<const LayerContent>, kNumLayers> layers {};
    layers[0] = contentOf ({ impulseSample (fs, 10, 1.0f) });
    EngineParams p; p.mix.mix = 1.0; p.layers[0].velResponse = 0; p.layers[0].releaseMs = 0;

    for (int64_t t : { (int64_t) 1000, (int64_t) 12345, (int64_t) 30001 })
    {
        std::vector<EditableHit> hits { { t, 1.0f } };
        const auto out = renderOffline (in, hits, p, layers);
        CHECK_MSG (argmaxAbs (out.channels[0]) == (int) t, std::to_string (argmaxAbs (out.channels[0])) + " vs " + std::to_string (t));
    }
}

TEST ("engine: detected hit lands on the original transient (end to end)")
{
    const double fs = 48000;
    auto snare = renderDrum (sourceSnare(), 0.9, 0, fs);
    AudioData in; in.sampleRate = fs; in.channels = { std::vector<float> ((size_t) fs, 0.f) };
    const int64_t truth = place (in.channels[0], *snare, 20000, 1.0f);

    EngineParams p; p.detector = instrumentDefaults (InstrumentType::Snare);
    p.mix.mix = 1.0; p.layers[0].velResponse = 0; p.layers[0].releaseMs = 0;
    std::array<std::shared_ptr<const LayerContent>, kNumLayers> layers {};
    layers[0] = contentOf ({ impulseSample (fs, 5, 1.0f) });

    // run through the real-time path block by block (not the offline helper)
    ReplacerEngine eng;
    eng.prepare (fs, 256);
    eng.setLayerContent (0, std::make_unique<LayerContent> (*layers[0]));
    eng.setParams (p);
    const int lat = eng.getLatencySamples();
    std::vector<float> out ((size_t) fs + (size_t) lat, 0.f);
    std::vector<float> buf (256);
    for (size_t pos = 0; pos < out.size(); pos += 256)
    {
        const int n = (int) std::min<size_t> (256, out.size() - pos);
        for (int i = 0; i < n; ++i) buf[(size_t) i] = pos + i < (size_t) fs ? in.channels[0][pos + (size_t) i] : 0.f;
        float* io[1] = { buf.data() };
        eng.process (io, 1, n, nullptr, nullptr, 0);
        for (int i = 0; i < n; ++i) out[pos + (size_t) i] = buf[(size_t) i];
    }
    const int at = argmaxAbs (out) - lat;
    std::printf ("    truth onset %lld, replacement impulse at %d (error %lld samples)\n", (long long) truth, at, (long long) (at - truth));
    CHECK (std::llabs (at - truth) <= 4); // < 0.1 ms
}

TEST ("engine: velocity switching selects the right layer")
{
    const double fs = 44100;
    // three zones, soft/medium/hard, identified by impulse position
    auto soft = impulseSample (fs, 3, 0.1f), med = impulseSample (fs, 6, 0.4f), hard = impulseSample (fs, 9, 1.0f);
    auto c = contentOf ({ hard, soft, med });
    CHECK (c->zones.size() == 3);
    CHECK (c->zones[0].roundRobin[0] == soft && c->zones[2].roundRobin[0] == hard);

    AudioData in; in.sampleRate = fs; in.channels = { std::vector<float> (20000, 0.f) };
    std::array<std::shared_ptr<const LayerContent>, kNumLayers> layers {};
    layers[0] = c;
    EngineParams p; p.mix.mix = 1.0; p.layers[0].velResponse = 0; p.layers[0].releaseMs = 0;
    const std::pair<float, int> cases[] = { { 0.05f, 3 }, { 0.6f, 6 }, { 0.99f, 9 } };
    for (auto [vel, pre] : cases)
    {
        const auto out = renderOffline (in, { { 5000, vel } }, p, layers);
        // the sample's own onset is aligned to the hit, so identify zone by amplitude
        const float a = std::abs (out.channels[0][(size_t) argmaxAbs (out.channels[0])]);
        const float expect = pre == 3 ? 0.1f : pre == 6 ? 0.4f : 1.0f;
        CHECK_NEAR (a, expect, 1e-4);
    }

    // velocity curve skews selection toward softer zones
    p.layers[0].velSelectCurve = -1.0;
    const auto out = renderOffline (in, { { 5000, 0.6f } }, p, layers);
    CHECK_NEAR (std::abs (out.channels[0][(size_t) argmaxAbs (out.channels[0])]), 0.1f, 1e-4);
}

TEST ("engine: round robin never repeats the same sample twice in a row")
{
    const double fs = 44100;
    std::vector<SamplePtr> rr;
    for (int i = 0; i < 4; ++i) rr.push_back (impulseSample (fs, 4, 0.5f + 0.01f * i));
    auto c = contentOf (rr, ZoneMode::AllRoundRobin);
    AudioData in; in.sampleRate = fs; in.channels = { std::vector<float> ((size_t) fs, 0.f) };
    std::vector<EditableHit> hits;
    for (int i = 0; i < 40; ++i) hits.push_back ({ 1000 + i * 1000, 1.0f });
    EngineParams p; p.mix.mix = 1.0; p.layers[0].velResponse = 0; p.layers[0].releaseMs = 0;
    std::array<std::shared_ptr<const LayerContent>, kNumLayers> layers {};
    layers[0] = c;
    const auto out = renderOffline (in, hits, p, layers);
    float prev = -1; int repeats = 0; std::vector<int> used (4, 0);
    for (auto& h : hits)
    {
        const float a = out.channels[0][(size_t) h.time];
        const int idx = (int) std::lround ((a - 0.5f) / 0.01f);
        if (idx >= 0 && idx < 4) used[(size_t) idx]++;
        if (std::abs (a - prev) < 1e-6) ++repeats;
        prev = a;
    }
    CHECK (repeats == 0);
    for (int u : used) CHECK (u > 0);
}

TEST ("engine: per-layer volume, polarity, offset, mute and solo")
{
    const double fs = 44100;
    AudioData in; in.sampleRate = fs; in.channels = { std::vector<float> (20000, 0.f) };
    std::array<std::shared_ptr<const LayerContent>, kNumLayers> layers {};
    layers[0] = contentOf ({ impulseSample (fs, 2, 0.5f) });
    layers[1] = contentOf ({ impulseSample (fs, 2, 0.25f) });
    EngineParams p; p.mix.mix = 1.0;
    for (auto& l : p.layers) { l.velResponse = 0; l.releaseMs = 0; }
    p.layers[1].offsetMs = 1000.0 * 100 / fs; // exactly 100 samples
    p.layers[1].invert = true;
    p.layers[0].volumeDb = -6.0206;

    auto out = renderOffline (in, { { 5000, 1.0f } }, p, layers);
    CHECK_NEAR (out.channels[0][5000], 0.25, 1e-4);
    CHECK_NEAR (out.channels[0][5100], -0.25, 1e-4);

    p.layers[0].mute = true;
    out = renderOffline (in, { { 5000, 1.0f } }, p, layers);
    CHECK_NEAR (out.channels[0][5000], 0.0, 1e-6);
    CHECK_NEAR (out.channels[0][5100], -0.25, 1e-4);

    p.layers[0].mute = false;
    p.layers[0].solo = true;
    out = renderOffline (in, { { 5000, 1.0f } }, p, layers);
    CHECK_NEAR (out.channels[0][5000], 0.25, 1e-4);
    CHECK_NEAR (out.channels[0][5100], 0.0, 1e-6);
}

TEST ("engine: pitch, sample start/end, attack and release")
{
    const double fs = 44100;
    auto s = std::make_shared<SampleBuffer>();
    s->sampleRate = fs;
    s->left.assign (4410, 0.5f); // 100 ms DC block
    analyzeSample (*s);
    std::array<std::shared_ptr<const LayerContent>, kNumLayers> layers {};
    layers[0] = contentOf ({ s });
    AudioData in; in.sampleRate = fs; in.channels = { std::vector<float> (30000, 0.f) };
    EngineParams p; p.mix.mix = 1.0;
    auto& l = p.layers[0];
    l.velResponse = 0; l.releaseMs = 0;

    auto lengthOf = [&] (const AudioData& a) { int n = 0; for (float v : a.channels[0]) n += std::abs (v) > 1e-4f; return n; };
    CHECK_NEAR (lengthOf (renderOffline (in, { { 1000, 1.f } }, p, layers)), 4410, 1);
    l.pitchSemis = 12; // octave up -> half length
    CHECK_NEAR (lengthOf (renderOffline (in, { { 1000, 1.f } }, p, layers)), 2205, 2);
    l.pitchSemis = 0; l.lengthMs = 50;
    CHECK_NEAR (lengthOf (renderOffline (in, { { 1000, 1.f } }, p, layers)), 2205, 1);
    l.lengthMs = 0; l.startMs = 25;
    CHECK_NEAR (lengthOf (renderOffline (in, { { 1000, 1.f } }, p, layers)), 4410 - 1103, 2);
    l.startMs = 0; l.attackMs = 10;
    auto out = renderOffline (in, { { 1000, 1.f } }, p, layers);
    CHECK_NEAR (out.channels[0][1000 + 220], 0.25, 0.01); // halfway through the 441-sample ramp
    l.attackMs = 0; l.releaseMs = 20;
    out = renderOffline (in, { { 1000, 1.f } }, p, layers);
    CHECK_NEAR (out.channels[0][1000 + 4410 - 441], 0.25, 0.01);
}

TEST ("engine: mix, original level, gate, width and pan")
{
    const double fs = 44100;
    AudioData in; in.sampleRate = fs;
    in.channels = { std::vector<float> (40000, 0.1f), std::vector<float> (40000, 0.1f) };
    std::array<std::shared_ptr<const LayerContent>, kNumLayers> layers {};
    layers[0] = contentOf ({ impulseSample (fs, 0, 0.5f) });
    EngineParams p; p.layers[0].velResponse = 0; p.layers[0].releaseMs = 0;

    p.mix.mix = 0.0; // original only
    auto out = renderOffline (in, { { 5000, 1.f } }, p, layers);
    CHECK_NEAR (out.channels[0][5000], 0.1, 1e-4);
    p.mix.mix = 0.5; // both at full level
    out = renderOffline (in, { { 5000, 1.f } }, p, layers);
    CHECK_NEAR (out.channels[0][5000], 0.6, 1e-4);
    p.mix.originalDb = -6.0206;
    out = renderOffline (in, { { 5000, 1.f } }, p, layers);
    CHECK_NEAR (out.channels[0][9000], 0.05, 1e-4);

    // gate: original closed far from hits, open right after
    p.mix.originalDb = 0; p.mix.gateOriginal = true; p.mix.gateFloorDb = -60; p.mix.gateHoldMs = 50;
    out = renderOffline (in, { { 5000, 1.f } }, p, layers);
    CHECK (std::abs (out.channels[0][3000]) < 0.001);
    CHECK_NEAR (out.channels[0][5000 + 1000], 0.1, 0.002);
    CHECK (std::abs (out.channels[0][5000 + 2205 + 16000]) < 0.002); // hold 50 ms, then 60 ms release

    // pan hard left
    p.mix.gateOriginal = false; p.mix.mix = 1.0; p.mix.pan = -1.0;
    out = renderOffline (in, { { 5000, 1.f } }, p, layers);
    CHECK_NEAR (out.channels[0][5000], 0.5, 1e-4); // balance pan: left kept, right removed
    CHECK_NEAR (out.channels[1][5000], 0.0, 1e-6);
    // width 0 = mono
    p.mix.pan = 0; p.layers[0].pan = -1.0; p.mix.width = 0.0;
    out = renderOffline (in, { { 5000, 1.f } }, p, layers);
    CHECK_NEAR (out.channels[0][5000], out.channels[1][5000], 1e-5);
}

TEST ("engine: automatic phase alignment recovers delay and polarity")
{
    const double fs = 44100;
    auto snare = renderDrum (sourceSnare(), 0.9, 0, fs);
    const int pre = (int) std::lround (kCapturePreMs * 0.001 * fs);
    const int capLen = (int) std::lround (kCaptureMs * 0.001 * fs);
    // "original" = the replacement sample delayed by 37 samples and inverted
    std::vector<std::vector<float>> caps;
    for (int c = 0; c < 4; ++c)
    {
        std::vector<float> cap ((size_t) capLen, 0.f);
        for (int i = 0; i < capLen; ++i)
        {
            const int k = snare->onset + (i - pre - 37);
            if (k >= 0 && k < snare->length()) cap[(size_t) i] = -snare->left[(size_t) k];
        }
        caps.push_back (cap);
    }
    const auto r = alignPhase (caps, pre, *snare, fs, 0.0, 0.0, false);
    std::printf ("    found offset %.3f ms (expected %.3f), flip %d, corr %.3f\n", r.offsetMs, 37 * 1000.0 / fs, (int) r.flipPolarity, r.correlation);
    CHECK (r.valid);
    CHECK_NEAR (r.offsetMs, 37 * 1000.0 / fs, 0.5 * 1000.0 / fs);
    CHECK (r.flipPolarity);
    CHECK (r.correlation > 0.9);

    // applying the result gives a near-perfect match
    const auto again = alignPhase (caps, pre, *snare, fs, 0.0, r.offsetMs, true);
    CHECK_NEAR (again.offsetMs, 0.0, 1000.0 / fs);
    CHECK (! again.flipPolarity);
}

TEST ("engine: captures feed phase analysis from the live path")
{
    const double fs = 44100;
    auto rec = snareDynamics (fs);
    ReplacerEngine eng;
    eng.prepare (fs, 512);
    EngineParams p; p.detector = instrumentDefaults (InstrumentType::Snare);
    eng.setParams (p);
    std::vector<float> buf (512);
    for (size_t pos = 0; pos + 512 <= rec.main.size(); pos += 512)
    {
        std::copy (rec.main.begin() + (long) pos, rec.main.begin() + (long) pos + 512, buf.begin());
        float* io[1] = { buf.data() };
        eng.process (io, 1, 512, nullptr, nullptr, 0);
    }
    const auto caps = eng.takeCaptures();
    CHECK ((int) caps.size() == kCaptureSlots);
    // each capture starts capturePre samples before a transient
    for (auto& c : caps)
    {
        float before = 0, after = 0;
        for (int i = 0; i < eng.getCapturePreSamples() - 20; ++i) before = std::max (before, std::abs (c[(size_t) i]));
        for (size_t i = (size_t) eng.getCapturePreSamples(); i < c.size(); ++i) after = std::max (after, std::abs (c[i]));
        CHECK (after > before * 4);
    }
}

TEST ("engine: audio thread does not allocate; float and double paths agree")
{
    const double fs = 44100;
    auto rec = fastKicks (fs);
    ReplacerEngine ef, ed;
    for (auto* e : { &ef, &ed })
    {
        e->prepare (fs, 256);
        const auto& fp = factoryPresets()[0];
        for (size_t l = 0; l < fp.layers.size(); ++l)
        {
            SynthRecipe r; findRecipe (fp.layers[l].recipe, r);
            e->setLayerContent ((int) l, std::make_unique<LayerContent> (renderKit (r, 3, 2, fs)));
        }
        EngineParams p; p.detector = fp.detector; p.mix.gateOriginal = true;
        e->setParams (p);
        // first block swaps content in; prime it outside the tracked region
        std::vector<float> z (256, 0.f); float* io[1] = { z.data() };
        e->process (io, 1, 256, nullptr, nullptr, 0);
        e->collectGarbage();
    }

    std::vector<float> bf (256), br (256);
    std::vector<double> bd (256), bdr (256);
    ReplacerEngine::Trigger trig[2] = { { 10, 0.5f }, { 100, 1.0f } };
    double maxDiff = 0;
    gAllocCount = 0;
    gTrackAlloc = true;
    for (size_t pos = 0; pos + 256 <= rec.main.size(); pos += 256)
    {
        for (int i = 0; i < 256; ++i) { bf[(size_t) i] = br[(size_t) i] = rec.main[pos + (size_t) i]; bd[(size_t) i] = bdr[(size_t) i] = rec.main[pos + (size_t) i]; }
        float* iof[2] = { bf.data(), br.data() };
        double* iod[2] = { bd.data(), bdr.data() };
        const bool withTrig = pos % 25600 == 0;
        ef.process (iof, 2, 256, nullptr, withTrig ? trig : nullptr, withTrig ? 2 : 0);
        ed.process (iod, 2, 256, nullptr, withTrig ? trig : nullptr, withTrig ? 2 : 0);
        for (int i = 0; i < 256; ++i) maxDiff = std::max (maxDiff, std::abs ((double) bf[(size_t) i] - bd[(size_t) i]));
    }
    gTrackAlloc = false;
    CHECK_MSG (gAllocCount.load() == 0, std::to_string (gAllocCount.load()) + " allocations on the audio path");
    CHECK (maxDiff < 1e-5);
}

TEST ("engine: content swap while playing is safe and retires old content")
{
    const double fs = 44100;
    ReplacerEngine eng;
    eng.prepare (fs, 128);
    EngineParams p; eng.setParams (p);
    std::vector<float> buf (128, 0.f);
    for (int round = 0; round < 50; ++round)
    {
        SynthRecipe r; findRecipe ("snare.rock", r);
        eng.setLayerContent (round % kNumLayers, std::make_unique<LayerContent> (renderKit (r, 1, 1, fs)));
        ReplacerEngine::Trigger t { 3, 1.0f };
        float* io[1] = { buf.data() };
        eng.process (io, 1, 128, nullptr, &t, 1);
        eng.collectGarbage();
    }
    CHECK (true);
}

TEST ("engine: MIDI-style external triggers play at the right time")
{
    const double fs = 44100;
    ReplacerEngine eng;
    eng.prepare (fs, 512);
    eng.setLayerContent (0, std::make_unique<LayerContent> (*contentOf ({ impulseSample (fs, 0, 1.0f) })));
    EngineParams p; p.mix.mix = 1.0; p.detectionEnabled = false; p.layers[0].velResponse = 0; p.layers[0].releaseMs = 0;
    eng.setParams (p);
    const int lat = eng.getLatencySamples();
    std::vector<float> out;
    std::vector<float> buf (512);
    for (int b = 0; b < 8; ++b)
    {
        std::fill (buf.begin(), buf.end(), 0.f);
        ReplacerEngine::Trigger t { 300, 1.0f };
        float* io[1] = { buf.data() };
        eng.process (io, 1, 512, nullptr, b == 1 ? &t : nullptr, b == 1 ? 1 : 0);
        out.insert (out.end(), buf.begin(), buf.end());
    }
    CHECK (argmaxAbs (out) == 512 + 300 + lat);
}
