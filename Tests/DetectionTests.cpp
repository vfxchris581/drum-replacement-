#include "TestFramework.h"
#include "TestSignals.h"

#include "DetectionEngine/Analysis.h"
#include "Presets/FactoryPresets.h"
#include "SampleEngine/Offline.h"

#include <algorithm>
#include <cstdio>

using namespace dre;
using namespace dretest;

namespace
{
struct Score
{
    int truth = 0, detected = 0, matched = 0;
    double meanAbsErrMs = 0, maxAbsErrMs = 0, velCorr = 0;
    double precision() const { return detected ? (double) matched / detected : 1.0; }
    double recall() const { return truth ? (double) matched / truth : 1.0; }
};

Score evaluate (const Recording& r, const std::vector<EditableHit>& hits, double tolMs = 5.0)
{
    Score s;
    s.truth = (int) r.truth.size();
    std::vector<const EditableHit*> acc;
    for (auto& h : hits) if (! h.rejected) acc.push_back (&h);
    s.detected = (int) acc.size();
    std::vector<bool> used (acc.size(), false);
    const int64_t tol = (int64_t) (tolMs * 0.001 * r.fs);
    std::vector<double> tv, dv;
    double errSum = 0;
    for (auto& t : r.truth)
    {
        int best = -1; int64_t bestD = tol + 1;
        for (size_t i = 0; i < acc.size(); ++i)
        {
            if (used[i]) continue;
            const int64_t d = std::llabs (acc[i]->time - t.time);
            if (d < bestD) { bestD = d; best = (int) i; }
        }
        if (best < 0) continue;
        used[(size_t) best] = true;
        ++s.matched;
        const double e = (double) (acc[(size_t) best]->time - t.time) * 1000.0 / r.fs;
        errSum += std::abs (e);
        s.maxAbsErrMs = std::max (s.maxAbsErrMs, std::abs (e));
        tv.push_back (gainToDb (t.velocity));
        dv.push_back (acc[(size_t) best]->velocity);
    }
    s.meanAbsErrMs = s.matched ? errSum / s.matched : 0;
    if (tv.size() > 2)
    {
        double mt = 0, md = 0;
        for (size_t i = 0; i < tv.size(); ++i) { mt += tv[i]; md += dv[i]; }
        mt /= tv.size(); md /= dv.size();
        double num = 0, a = 0, b = 0;
        for (size_t i = 0; i < tv.size(); ++i) { num += (tv[i] - mt) * (dv[i] - md); a += (tv[i] - mt) * (tv[i] - mt); b += (dv[i] - md) * (dv[i] - md); }
        s.velCorr = (a > 0 && b > 0) ? num / std::sqrt (a * b) : 0;
    }
    return s;
}

Score runScenario (const Recording& r, EngineParams p, bool useKey, const char* label)
{
    AudioData a;
    a.sampleRate = r.fs;
    a.channels = { r.main };
    const auto hits = detectOffline (a, p, useKey ? &r.key : nullptr);
    const auto s = evaluate (r, hits);
    std::printf ("    %-34s truth %3d  det %3d  P %.3f  R %.3f  |err| mean %.3f ms max %.3f ms  velCorr %.3f\n",
                 label, s.truth, s.detected, s.precision(), s.recall(), s.meanAbsErrMs, s.maxAbsErrMs, s.velCorr);
    return s;
}

EngineParams defaultsFor (int instrument)
{
    EngineParams p;
    p.detector = instrumentDefaults ((InstrumentType) instrument);
    return p;
}
} // namespace

TEST ("detection: snare dynamics incl. ghost notes")
{
    const auto r = snareDynamics();
    const auto s = runScenario (r, defaultsFor (r.instrument), false, r.name.c_str());
    CHECK (s.recall() >= 0.99);
    CHECK (s.precision() >= 0.99);
    CHECK (s.meanAbsErrMs < 0.5);
    CHECK (s.velCorr > 0.95);
}

TEST ("detection: fast double kicks")
{
    const auto r = fastKicks();
    const auto s = runScenario (r, defaultsFor (r.instrument), false, r.name.c_str());
    CHECK (s.recall() >= 0.99);
    CHECK (s.precision() >= 0.99);
    CHECK (s.meanAbsErrMs < 0.5);
}

TEST ("detection: fast tom fill with floor-tom bleed")
{
    const auto r = tomFill();
    const auto s = runScenario (r, defaultsFor (r.instrument), false, r.name.c_str());
    CHECK (s.recall() >= 0.99);
    CHECK (s.precision() >= 0.8); // floor-tom bleed looks like a tom without a sidechain (0.83-0.89 by platform)
    CHECK (s.meanAbsErrMs < 0.6);
    const auto k = runScenario (r, defaultsFor (r.instrument), true, "  + floor tom mic as sidechain");
    CHECK (k.recall() >= 0.99);
    CHECK (k.precision() >= 0.99);
}

TEST ("detection: cymbal bleed rejection")
{
    const auto r = cymbalBleed();
    const auto s = runScenario (r, defaultsFor (r.instrument), false, r.name.c_str());
    // one snare sits 225 ms after a crash that is only 6 dB below it in the
    // snare mic; with default sensitivity it can be masked (documented)
    CHECK (s.recall() >= 0.93);
    CHECK (s.precision() >= 0.99);

    auto off = defaultsFor (r.instrument);
    off.detector.cymbalReject = 0.0;
    off.detector.adaptive = 0.0;
    off.detector.thresholdDb = -50;
    off.detector.focusHpHz = 30; off.detector.focusLpHz = 18000;
    const auto naive = runScenario (r, off, false, "  (rejection + focus off)");
    CHECK_MSG (naive.precision() < s.precision(), "rejection must matter in this scenario");
}

TEST ("detection: snare bleed in kick mic (focus filter and sidechain)")
{
    const auto r = snareBleedInKick();
    const auto focus = runScenario (r, defaultsFor (r.instrument), false, "kick+snare bleed, focus only");
    CHECK (focus.recall() >= 0.99);

    auto p = defaultsFor (r.instrument);
    p.detector.focusHpHz = 20; p.detector.focusLpHz = 18000; // worst case: no band focus
    p.detector.thresholdDb = -30;
    const auto noKey = runScenario (r, p, false, "  broadband, no sidechain");
    const auto withKey = runScenario (r, p, true, "  broadband + sidechain isolation");
    CHECK (withKey.recall() >= 0.99);
    CHECK (withKey.precision() >= 0.99);
    CHECK_MSG (withKey.precision() > noKey.precision(), "sidechain isolation must remove bleed hits");
}

TEST ("detection: room mic")
{
    const auto r = roomMic();
    auto p = defaultsFor (r.instrument);
    // room-mic settings: tighter focus, strong adaptive level rule, isolation on
    p.detector.focusHpHz = 160; p.detector.focusLpHz = 5000;
    p.detector.adaptive = 0.85; p.detector.bleedReject = 0.8; p.detector.cymbalReject = 0.5;
    const auto s = runScenario (r, p, false, r.name.c_str());
    CHECK (s.recall() >= 0.9);
    CHECK (s.precision() >= 0.8); // room mics: loud kick through the room; close mics are preferred
    CHECK (s.meanAbsErrMs < 1.5);
}

TEST ("detection: works at 48k, 96k and 192k")
{
    for (double fs : { 48000.0, 96000.0, 192000.0 })
    {
        const auto r = snareDynamics (fs);
        char label[64];
        std::snprintf (label, sizeof label, "snare dynamics @ %.0f Hz", fs);
        const auto s = runScenario (r, defaultsFor (r.instrument), false, label);
        CHECK (s.recall() >= 0.99);
        CHECK (s.precision() >= 0.99);
        CHECK (s.meanAbsErrMs < 0.5);
    }
}

TEST ("detection: retrigger window blocks buzz retriggers")
{
    // A single snare with long buzzy noise tail must produce exactly one hit.
    const double fs = 44100;
    auto rec = sourceSnare();
    rec.noise = 1.5; rec.noiseDecayMs = 500;
    auto s = renderDrum (rec, 1.0, 0, fs);
    AudioData a; a.sampleRate = fs; a.channels = { std::vector<float> ((size_t) fs, 0.f) };
    place (a.channels[0], *s, 4410, 1.0f);
    EngineParams p; p.detector = instrumentDefaults (InstrumentType::Snare);
    const auto hits = detectOffline (a, p);
    int acc = 0;
    for (auto& h : hits) acc += ! h.rejected;
    CHECK_MSG (acc == 1, std::to_string (acc) + " hits");
}

TEST ("analysis: learn focus finds the drum's band")
{
    const double fs = 44100;
    std::vector<std::vector<float>> kicks, snares;
    for (int i = 0; i < 4; ++i)
    {
        kicks.push_back (renderDrum (sourceKick(), 0.9, i, fs)->left);
        kicks.back().resize ((size_t) (fs * 0.04));
        snares.push_back (renderDrum (sourceSnare(), 0.9, i, fs)->left);
        snares.back().resize ((size_t) (fs * 0.04));
    }
    const auto k = learnFocus (kicks, fs);
    const auto s = learnFocus (snares, fs);
    std::printf ("    kick focus %.0f-%.0f Hz (peak %.0f), snare focus %.0f-%.0f Hz (peak %.0f)\n",
                 k.hpHz, k.lpHz, k.centreHz, s.hpHz, s.lpHz, s.centreHz);
    CHECK (k.valid && s.valid);
    CHECK (k.centreHz < 150);
    CHECK (s.centreHz > k.centreHz);
    CHECK (k.lpHz < s.lpHz);
}

TEST ("analysis: learn velocity calibrates to observed peaks")
{
    const auto v = learnVelocity ({ -30.f, -12.f, -8.f, -20.f });
    CHECK (v.valid);
    CHECK_NEAR (v.ceilingDb, -7.0, 1e-6);
    CHECK_NEAR (v.rangeDb, 30.0, 1e-6);
}
