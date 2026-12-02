// Synthetic multi-mic drum "recordings" with exact ground truth.
//
// The source drums are rendered with DrumSynth recipes that differ from the
// factory replacement kits (different tuning, decay, noise) and are placed
// with realistic bleed, cymbals, room reverb and a noise floor. Truth onsets
// use the same 10 %-of-peak rule as the detector, so timing error is measured
// against the true transient start.
#pragma once

#include "DSP/Biquad.h"
#include "SampleEngine/DrumSynth.h"
#include "SampleEngine/WavIO.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace dretest
{

struct TruthHit { int64_t time; float velocity; };

struct Recording
{
    std::string name;
    double fs = 44100;
    std::vector<float> main;      // the mic being replaced
    std::vector<float> key;       // optional sidechain mic (empty if none)
    std::vector<TruthHit> truth;  // hits that SHOULD trigger
    int instrument = 0;           // dre::InstrumentType
};

struct Noise
{
    uint32_t s = 22222;
    float next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (float) ((s / 4294967296.0) * 2.0 - 1.0); }
};

inline dre::SynthRecipe sourceKick()
{
    dre::SynthRecipe r; r.kind = dre::SynthRecipe::Kick; r.pitchHz = 61; r.pitchDrop = 2.2; r.dropMs = 22;
    r.decayMs = 550; r.click = 0.4; r.overtones = 0.25; r.drive = 0.15; r.lengthMs = 700; return r;
}
inline dre::SynthRecipe sourceSnare()
{
    dre::SynthRecipe r; r.kind = dre::SynthRecipe::Snare; r.pitchHz = 205; r.pitchDrop = 1.2; r.dropMs = 10;
    r.decayMs = 350; r.click = 0.5; r.noise = 0.85; r.noiseDecayMs = 420; r.noiseLowHz = 1600;
    r.noiseHighHz = 10000; r.overtones = 0.5; r.drive = 0.1; r.lengthMs = 800; return r;
}
inline dre::SynthRecipe sourceTom (double hz)
{
    dre::SynthRecipe r; r.kind = dre::SynthRecipe::Tom; r.pitchHz = hz; r.pitchDrop = 1.3; r.dropMs = 35;
    r.decayMs = 1400; r.click = 0.4; r.noise = 0.05; r.overtones = 0.4; r.lengthMs = 1500; return r;
}

// Places a rendered drum. Returns the truth onset (placement + sample transient).
inline int64_t place (std::vector<float>& dst, const dre::SampleBuffer& s, int64_t at, float gain)
{
    for (int i = 0; i < s.length(); ++i)
    {
        const int64_t k = at + i;
        if (k >= 0 && k < (int64_t) dst.size()) dst[(size_t) k] += s.left[(size_t) i] * gain;
    }
    return at + s.onset;
}

inline void addNoiseFloor (std::vector<float>& x, float db, uint32_t seed)
{
    Noise n; n.s = seed;
    const float g = (float) dre::dbToGain (db);
    for (auto& v : x) v += n.next() * g;
}

// Cymbal: high-passed noise, instant attack, long decay. Hat: short.
inline std::vector<float> cymbal (double fs, double decayMs, double hpHz, uint32_t seed, double lengthMs)
{
    Noise n; n.s = seed;
    dre::Biquad a, b; a.setHighPass (fs, hpHz); b.setHighPass (fs, hpHz);
    const size_t len = (size_t) (fs * lengthMs * 0.001);
    std::vector<float> v (len);
    for (size_t i = 0; i < len; ++i)
        v[i] = (float) (b.process (a.process (n.next())) * std::exp (-(double) i / (fs * decayMs * 0.001)));
    return v;
}

inline void placeRaw (std::vector<float>& dst, const std::vector<float>& s, int64_t at, float gain)
{
    for (size_t i = 0; i < s.size(); ++i)
    {
        const int64_t k = at + (int64_t) i;
        if (k >= 0 && k < (int64_t) dst.size()) dst[(size_t) k] += s[i] * gain;
    }
}

inline int64_t ms (double fs, double t) { return (int64_t) std::llround (t * 0.001 * fs); }

// ---- scenarios --------------------------------------------------------------------------

// Snare top mic: a 16th-note groove at 100 BPM with backbeat accents, medium hits
// and ghost notes down to about -30 dB, plus hi-hat bleed.
// Ghosts sit on the 16ths that a drummer plays them on, but not on the 16th right
// after a full accent (there the accent's decay is louder than the ghost in every
// band - see Documentation/DETECTION.md, use manual correction for those).
inline Recording snareDynamics (double fs = 44100)
{
    Recording r; r.name = "snare_dynamics_ghosts"; r.fs = fs; r.instrument = 1;
    r.main.assign ((size_t) (fs * 10.5), 0.f);
    // one bar of 16ths: velocity per step (0 = no hit)
    const float bar[16] = { 0.f, 0.f, 0.14f, 0.f, 1.0f, 0.f, 0.f, 0.2f, 0.f, 0.12f, 0.f, 0.3f, 0.95f, 0.f, 0.f, 0.18f };
    const float alt[16] = { 0.45f, 0.f, 0.16f, 0.f, 0.85f, 0.f, 0.f, 0.25f, 0.f, 0.6f, 0.f, 0.13f, 1.0f, 0.f, 0.f, 0.22f };
    int rr = 0;
    const double step = 150.0;
    for (int b = 0; b < 4; ++b)
        for (int i = 0; i < 16; ++i)
        {
            const float v = (b % 2 ? alt : bar)[i];
            if (v <= 0.f) continue;
            auto s = dre::renderDrum (sourceSnare(), v, rr++, fs);
            r.truth.push_back ({ place (r.main, *s, ms (fs, 200 + (b * 16 + i) * step), 1.0f), v });
        }
    for (int i = 0; i < 32; ++i) // closed hat bleed on 8ths, off-grid by 3 ms
        placeRaw (r.main, cymbal (fs, 45, 7000, 100 + (uint32_t) i, 200), ms (fs, 203 + i * 2 * step), 0.05f);
    addNoiseFloor (r.main, -72, 1);
    return r;
}

// Kick mic: fast doubles (16ths @ 190 BPM, 79 ms) and 32nd-note bursts (~47 ms).
inline Recording fastKicks (double fs = 44100)
{
    Recording r; r.name = "kick_fast_doubles"; r.fs = fs; r.instrument = 0;
    r.main.assign ((size_t) (fs * 7.0), 0.f);
    double t = 200;
    int rr = 0;
    for (int i = 0; i < 48; ++i)
    {
        const float v = 0.65f + 0.35f * (float) ((i * 7) % 5) / 4.0f;
        auto s = dre::renderDrum (sourceKick(), v, rr++, fs);
        r.truth.push_back ({ place (r.main, *s, ms (fs, t), 1.0f), v });
        t += 79.0;
    }
    t += 300;
    for (int b = 0; b < 6; ++b)
    {
        for (int i = 0; i < 4; ++i)
        {
            const float v = 0.75f + 0.05f * (float) i;
            auto s = dre::renderDrum (sourceKick(), v, rr++, fs);
            r.truth.push_back ({ place (r.main, *s, ms (fs, t), 1.0f), v });
            t += 47.0;
        }
        t += 250;
    }
    addNoiseFloor (r.main, -70, 2);
    return r;
}

// Rack tom close mic: fast fill on this tom with sympathetic ring and floor-tom bleed.
inline Recording tomFill (double fs = 44100)
{
    Recording r; r.name = "tom_fast_fill"; r.fs = fs; r.instrument = 2;
    r.main.assign ((size_t) (fs * 6.0), 0.f);
    r.key.assign (r.main.size(), 0.f); // floor tom close mic (sidechain)
    int rr = 0;
    double t = 300;
    for (int bar = 0; bar < 4; ++bar)
    {
        for (int i = 0; i < 6; ++i) // sextuplet run on this tom, 62 ms apart
        {
            const float v = 0.55f + 0.07f * (float) i;
            auto s = dre::renderDrum (sourceTom (135), v, rr++, fs);
            r.truth.push_back ({ place (r.main, *s, ms (fs, t), 1.0f), v });
            place (r.key, *s, ms (fs, t + 1.0), 0.16f);
            t += 62.0;
        }
        for (int i = 0; i < 6; ++i) // continues on floor tom: bleed only
        {
            auto s = dre::renderDrum (sourceTom (82), 0.8, rr++, fs);
            place (r.main, *s, ms (fs, t), 0.16f); // ~ -16 dB
            place (r.key, *s, ms (fs, t - 1.0), 1.0f);
            t += 62.0;
        }
        t += 400;
    }
    addNoiseFloor (r.main, -70, 3);
    addNoiseFloor (r.key, -70, 33);
    return r;
}

// Snare mic with heavy cymbal bleed: crashes and open hats close to the snare.
inline Recording cymbalBleed (double fs = 44100)
{
    Recording r; r.name = "snare_cymbal_bleed"; r.fs = fs; r.instrument = 1;
    r.main.assign ((size_t) (fs * 8.0), 0.f);
    int rr = 0;
    for (int i = 0; i < 16; ++i)
    {
        const float v = 0.7f + 0.3f * (float) (i % 3) / 2.0f;
        auto s = dre::renderDrum (sourceSnare(), v, rr++, fs);
        r.truth.push_back ({ place (r.main, *s, ms (fs, 500 + i * 450.0), 1.0f), v });
    }
    for (int i = 0; i < 8; ++i) // crashes between snare hits, about -6 dB under the snare
        placeRaw (r.main, cymbal (fs, 1200, 3500, 300 + (uint32_t) i, 1800), ms (fs, 275 + i * 900.0), 0.35f);
    for (int i = 0; i < 32; ++i) // open hats
        placeRaw (r.main, cymbal (fs, 180, 6000, 500 + (uint32_t) i, 400), ms (fs, 390 + i * 225.0), 0.25f);
    addNoiseFloor (r.main, -70, 4);
    return r;
}

// Kick mic with loud snare bleed; key = snare mic (with kick bleed).
inline Recording snareBleedInKick (double fs = 44100)
{
    Recording r; r.name = "kick_with_snare_bleed"; r.fs = fs; r.instrument = 0;
    const size_t len = (size_t) (fs * 8.0);
    r.main.assign (len, 0.f);
    r.key.assign (len, 0.f);
    int rr = 0;
    for (int i = 0; i < 16; ++i)
    {
        const float v = 0.7f + 0.3f * (float) (i % 4) / 3.0f;
        auto k = dre::renderDrum (sourceKick(), v, rr++, fs);
        const int64_t at = ms (fs, 300 + i * 480.0);
        r.truth.push_back ({ place (r.main, *k, at, 1.0f), v });
        place (r.key, *k, at + ms (fs, 1.2), 0.12f); // kick bleed in snare mic
    }
    for (int i = 0; i < 16; ++i)
    {
        auto s = dre::renderDrum (sourceSnare(), 1.0, rr++, fs);
        const int64_t at = ms (fs, 540 + i * 480.0);
        place (r.key, *s, at, 1.0f);
        place (r.main, *s, at + ms (fs, 1.5), 0.3f); // ~ -10 dB snare bleed in kick mic
    }
    addNoiseFloor (r.main, -70, 5);
    addNoiseFloor (r.key, -70, 6);
    return r;
}

// Mono room mic: kick + snare + cymbals through a room; replace the snare.
inline Recording roomMic (double fs = 44100)
{
    Recording r; r.name = "room_mic_snare"; r.fs = fs; r.instrument = 1;
    const size_t len = (size_t) (fs * 8.0);
    std::vector<float> dry (len, 0.f);
    int rr = 0;
    for (int i = 0; i < 16; ++i)
    {
        const float v = 0.6f + 0.4f * (float) (i % 3) / 2.0f;
        auto s = dre::renderDrum (sourceSnare(), v, rr++, fs);
        r.truth.push_back ({ place (dry, *s, ms (fs, 500 + i * 460.0), 1.0f), v });
    }
    for (int i = 0; i < 32; ++i)
    {
        auto k = dre::renderDrum (sourceKick(), 0.9, rr++, fs);
        place (dry, *k, ms (fs, 270 + i * 230.0), 0.9f);
    }
    for (int i = 0; i < 4; ++i)
        placeRaw (dry, cymbal (fs, 1500, 3000, 700 + (uint32_t) i, 2000), ms (fs, 500 + i * 1840.0), 0.3f);

    // room: direct sound at 3 ms + dense recirculating tail (8 damped combs + 2 allpasses)
    r.main.assign (len, 0.f);
    const int combLen[] = { 1557, 1617, 1491, 1422, 1277, 1356, 1188, 1116 };
    std::vector<std::vector<float>> combs;
    for (int c : combLen) combs.emplace_back ((size_t) (c * fs / 44100.0), 0.f);
    std::vector<size_t> ci (8, 0);
    std::vector<float> lpz (8, 0.f);
    std::vector<float> ap1 ((size_t) (556 * fs / 44100.0), 0.f), ap2 ((size_t) (441 * fs / 44100.0), 0.f);
    size_t a1 = 0, a2 = 0;
    const size_t pre = (size_t) ms (fs, 8), dl = (size_t) ms (fs, 3);
    for (size_t t = 0; t < len; ++t)
    {
        const float in = t >= pre ? dry[t - pre] : 0.f;
        float acc = 0;
        for (int c = 0; c < 8; ++c)
        {
            auto& b = combs[(size_t) c];
            const float y = b[ci[(size_t) c]];
            lpz[(size_t) c] = y * 0.7f + lpz[(size_t) c] * 0.3f;
            b[ci[(size_t) c]] = in * 0.02f + lpz[(size_t) c] * 0.84f;
            ci[(size_t) c] = (ci[(size_t) c] + 1) % b.size();
            acc += y;
        }
        float b1 = ap1[a1]; float y1 = -acc + b1; ap1[a1] = acc + b1 * 0.5f; a1 = (a1 + 1) % ap1.size();
        float b2 = ap2[a2]; float y2 = -y1 + b2; ap2[a2] = y1 + b2 * 0.5f; a2 = (a2 + 1) % ap2.size();
        r.main[t] = (t >= dl ? dry[t - dl] * 0.5f : 0.f) + y2;
    }
    const int64_t direct = ms (fs, 3);
    for (auto& h : r.truth) h.time += direct;
    addNoiseFloor (r.main, -66, 7);
    return r;
}

inline std::vector<Recording> allRecordings (double fs = 44100)
{
    return { snareDynamics (fs), fastKicks (fs), tomFill (fs), cymbalBleed (fs), snareBleedInKick (fs), roomMic (fs) };
}

} // namespace dretest
