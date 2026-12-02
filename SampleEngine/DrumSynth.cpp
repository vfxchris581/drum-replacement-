#include "DrumSynth.h"
#include "../DSP/Biquad.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>

namespace dre
{

namespace
{
struct Rng
{
    uint32_t s;
    explicit Rng (uint32_t seed) : s (seed * 2654435761u + 0x9e3779b9u) {}
    double next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (s / 4294967296.0) * 2.0 - 1.0; }
};

struct Comb
{
    std::vector<float> buf; size_t i = 0; float fb = 0.8f, damp = 0.3f, z = 0;
    float process (float x) { float y = buf[i]; z = y * (1 - damp) + z * damp; buf[i] = x + z * fb; i = (i + 1) % buf.size(); return y; }
};
struct Allpass
{
    std::vector<float> buf; size_t i = 0;
    float process (float x) { float b = buf[i]; float y = -x + b; buf[i] = x + b * 0.5f; i = (i + 1) % buf.size(); return y; }
};

void addRoom (SampleBuffer& s, double amount, double fs, uint32_t seed)
{
    // Schroeder-style room: 4 combs + 2 allpasses per side, different tunings per side.
    const int combL[] = { 1116, 1188, 1277, 1356 }, combR[] = { 1139, 1211, 1300, 1379 };
    const int apL[] = { 556, 441 }, apR[] = { 579, 464 };
    const double scale = fs / 44100.0 * 0.55; // small room
    const size_t n = s.left.size();
    std::vector<float> dry = s.left;
    s.right.assign (n, 0.f);

    for (int side = 0; side < 2; ++side)
    {
        std::vector<Comb> combs (4);
        std::vector<Allpass> aps (2);
        for (int c = 0; c < 4; ++c) { combs[c].buf.assign ((size_t) std::max (8.0, (side ? combR[c] : combL[c]) * scale), 0.f); combs[c].fb = 0.78f; combs[c].damp = 0.35f; }
        for (int a = 0; a < 2; ++a) aps[a].buf.assign ((size_t) std::max (8.0, (side ? apR[a] : apL[a]) * scale), 0.f);
        const size_t pre = (size_t) (fs * (0.006 + 0.002 * side));
        Biquad lp; lp.setLowPass (fs, 7000);
        Rng rng (seed + (uint32_t) side * 77u);
        auto& out = side ? s.right : s.left;
        std::vector<float> wet (n, 0.f);
        for (size_t i = 0; i < n; ++i)
        {
            const float in = i >= pre ? dry[i - pre] : 0.f;
            float acc = 0;
            for (auto& c : combs) acc += c.process (in * 0.25f);
            for (auto& a : aps) acc = a.process (acc);
            wet[i] = (float) lp.process (acc + rng.next() * 1e-6);
        }
        for (size_t i = 0; i < n; ++i)
            out[i] = (float) (dry[i] * (1.0 - amount) * 0.6 + wet[i] * amount * 2.2);
    }
}
} // namespace

SamplePtr renderDrum (const SynthRecipe& r, double velocity, int rr, double fs)
{
    velocity = std::clamp (velocity, 0.02, 1.0);
    Rng rng ((uint32_t) (rr * 7919 + (int) (velocity * 1000) * 31 + (int) r.kind * 101 + (int) r.pitchHz));

    const double tune = 1.0 + rng.next() * 0.012;
    const double lvl = dbToGain (rng.next() * 0.5);
    const double bright = 0.35 + 0.65 * velocity; // harder hits are brighter
    const size_t n = (size_t) (fs * r.lengthMs * 0.001);

    auto s = std::make_shared<SampleBuffer>();
    s->sampleRate = fs;
    s->left.assign (n, 0.f);

    const double f0 = r.pitchHz * tune * (1.0 + 0.04 * velocity); // tension rises with force
    const double dropTau = r.dropMs * 0.001 / (0.6 + 0.8 * velocity);
    // decayMs / noiseDecayMs are T60 times (time to fall 60 dB), like real drums
    const double bodyTau = r.decayMs * 0.001 / 6.91 * (0.85 + 0.3 * velocity);
    const double noiseTau = r.noiseDecayMs * 0.001 / 6.91;
    const double ratios[] = { 1.0, 1.593, 2.136, 2.296, 2.653 }; // membrane modes
    double phase[5] = { 0, 0, 0, 0, 0 };

    Biquad nHp, nLp, cLp;
    nHp.setHighPass (fs, r.noiseLowHz);
    nLp.setLowPass (fs, std::min (r.noiseHighHz * (0.5 + 0.5 * bright), fs * 0.45));
    cLp.setLowPass (fs, 1500 + 9000 * bright);
    const double attackSamples = fs * 0.0004;

    for (size_t i = 0; i < n; ++i)
    {
        const double t = (double) i / fs;
        const double pitchEnv = 1.0 + (r.pitchDrop - 1.0) * std::exp (-t / std::max (dropTau, 1e-4));
        const double att = std::min (1.0, (double) i / attackSamples);
        double body = 0;
        const int modes = r.kind == SynthRecipe::Kick ? 2 : 5;
        for (int m = 0; m < modes; ++m)
        {
            const double f = f0 * ratios[m] * pitchEnv;
            phase[m] += 2 * kPi * f / fs;
            const double amp = m == 0 ? 1.0 : r.overtones * bright / (1.0 + m * 0.7);
            const double tau = bodyTau / (1.0 + m * 0.9);
            body += amp * std::sin (phase[m]) * std::exp (-t / tau);
        }

        const double clickEnv = std::exp (-t / 0.0012);
        const double click = cLp.process (rng.next()) * clickEnv * r.click * (0.3 + 0.9 * bright);
        const double noiseEnv = std::exp (-t / std::max (noiseTau * (0.8 + 0.4 * velocity), 1e-4));
        const double nz = nLp.process (nHp.process (rng.next())) * noiseEnv * r.noise * (0.5 + bright);

        s->left[i] = (float) ((body + click + nz * 1.6) * att);
    }

    // Saturation is applied to the peak-normalised signal so it shapes the
    // attack like a real mic pre / tape stage instead of flattening the decay.
    if (r.drive > 0)
    {
        float pk0 = 0;
        for (float v : s->left) pk0 = std::max (pk0, std::abs (v));
        const double k = 1.0 + r.drive * 2.0 * velocity;
        const double norm = std::tanh (k);
        if (pk0 > 0)
            for (auto& v : s->left) v = (float) (std::tanh (v / pk0 * k) / norm * pk0);
    }

    // 3 ms fade at the end so truncated tails never click.
    const size_t fade = std::min (n, (size_t) (fs * 0.003));
    for (size_t i = 0; i < fade; ++i) s->left[n - 1 - i] *= (float) i / (float) fade;

    if (r.room > 0) addRoom (*s, r.room, fs, (uint32_t) rr + 17u);

    // Normalise loudest layer to -1 dBFS; velocity scales level by ~ 30 dB over the range.
    float pk = 0;
    for (float v : s->left) pk = std::max (pk, std::abs (v));
    for (float v : s->right) pk = std::max (pk, std::abs (v));
    const double target = dbToGain (-1.0) * std::pow (velocity, 1.6) * lvl;
    const float g = pk > 0 ? (float) (target / pk) : 0.f;
    for (auto& v : s->left) v *= g;
    for (auto& v : s->right) v *= g;
    analyzeSample (*s);
    return s;
}

LayerContent renderKit (const SynthRecipe& r, int velocities, int roundRobins, double fs)
{
    std::vector<SamplePtr> all;
    for (int v = 0; v < velocities; ++v)
    {
        const double vel = velocities == 1 ? 1.0 : 0.15 + 0.85 * (double) v / (velocities - 1);
        for (int rr = 0; rr < roundRobins; ++rr)
        {
            auto s = renderDrum (r, vel, rr, fs);
            s->name = "V" + std::to_string (v + 1) + " RR" + std::to_string (rr + 1);
            all.push_back (s);
        }
    }
    LayerContent c;
    c.zones = buildZones (all, ZoneMode::ByPeakLevel, 1.0f);
    return c;
}

static const std::map<std::string, SynthRecipe>& recipes()
{
    static const std::map<std::string, SynthRecipe> m = []
    {
        std::map<std::string, SynthRecipe> r;
        SynthRecipe k; k.kind = SynthRecipe::Kick;
        k.pitchHz = 52; k.pitchDrop = 2.6; k.dropMs = 28; k.decayMs = 700; k.click = 0.55; k.overtones = 0.2; k.drive = 0.25; k.lengthMs = 900;
        r["kick.studio"] = k;
        auto kt = k; kt.pitchHz = 58; kt.pitchDrop = 3.2; kt.dropMs = 18; kt.decayMs = 380; kt.click = 1.0; kt.drive = 0.5; kt.lengthMs = 600;
        r["kick.metal"] = kt;
        auto ks = k; ks.pitchHz = 40; ks.pitchDrop = 1.4; ks.dropMs = 60; ks.decayMs = 1000; ks.click = 0.0; ks.drive = 0.1; ks.lengthMs = 1100;
        r["kick.sub"] = ks;
        auto kr = k; kr.room = 0.75; kr.lengthMs = 1300;
        r["kick.studio.room"] = kr;

        SynthRecipe s; s.kind = SynthRecipe::Snare;
        s.pitchHz = 190; s.pitchDrop = 1.25; s.dropMs = 12; s.decayMs = 400; s.click = 0.6; s.noise = 0.75;
        s.noiseDecayMs = 450; s.noiseLowHz = 1800; s.noiseHighHz = 11000; s.overtones = 0.6; s.drive = 0.2; s.lengthMs = 900;
        r["snare.rock"] = s;
        auto sr = s; sr.room = 0.8; sr.lengthMs = 1500;
        r["snare.rock.room"] = sr;
        auto sm = s; sm.pitchHz = 230; sm.decayMs = 300; sm.click = 1.0; sm.noise = 0.6; sm.noiseDecayMs = 300; sm.drive = 0.45; sm.lengthMs = 700;
        r["snare.metal"] = sm;
        auto sv = s; sv.pitchHz = 165; sv.decayMs = 500; sv.click = 0.3; sv.noise = 0.95; sv.noiseDecayMs = 600; sv.noiseHighHz = 7000; sv.drive = 0.05; sv.lengthMs = 1100;
        r["snare.vintage"] = sv;
        auto sb = s; sb.noise = 1.3; sb.click = 0.15; sb.overtones = 0.2; sb.noiseLowHz = 2500; sb.noiseDecayMs = 500;
        r["snare.bottom"] = sb;

        SynthRecipe t; t.kind = SynthRecipe::Tom;
        t.pitchHz = 140; t.pitchDrop = 1.35; t.dropMs = 40; t.decayMs = 1300; t.click = 0.45; t.noise = 0.05; t.overtones = 0.45; t.drive = 0.2; t.lengthMs = 1400;
        r["tom.rack.modern"] = t;
        auto tf = t; tf.pitchHz = 85; tf.decayMs = 1700; tf.lengthMs = 1800;
        r["tom.floor.modern"] = tf;
        auto th = t; th.pitchHz = 150; th.click = 0.9; th.decayMs = 1000; th.drive = 0.45;
        r["tom.rack.metal"] = th;
        auto thf = tf; thf.click = 0.9; thf.decayMs = 1300; thf.drive = 0.45;
        r["tom.floor.metal"] = thf;

        SynthRecipe p; p.kind = SynthRecipe::Perc;
        p.pitchHz = 420; p.pitchDrop = 1.1; p.dropMs = 5; p.decayMs = 250; p.click = 0.8; p.noise = 0.2; p.noiseDecayMs = 120; p.overtones = 0.8; p.lengthMs = 400;
        r["perc.block"] = p;
        return r;
    }();
    return m;
}

bool findRecipe (const std::string& id, SynthRecipe& out)
{
    auto it = recipes().find (id);
    if (it == recipes().end()) return false;
    out = it->second;
    return true;
}

std::vector<std::string> recipeIds()
{
    std::vector<std::string> v;
    for (auto& kv : recipes()) v.push_back (kv.first);
    return v;
}

} // namespace dre
