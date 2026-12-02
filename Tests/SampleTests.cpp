#include "TestFramework.h"

#include "DSP/Biquad.h"
#include "DSP/Resampler.h"
#include "Presets/FactoryPresets.h"
#include "SampleEngine/DrumSynth.h"
#include "SampleEngine/WavIO.h"

#include <cmath>
#include <cstring>

using namespace dre;

static AudioData sine (double fs, int ch, int frames, double hz)
{
    AudioData a; a.sampleRate = fs;
    a.channels.assign ((size_t) ch, std::vector<float> ((size_t) frames));
    for (int c = 0; c < ch; ++c)
        for (int i = 0; i < frames; ++i)
            a.channels[(size_t) c][(size_t) i] = (float) (0.5 * std::sin (2 * kPi * hz * i / fs + c));
    return a;
}

TEST ("wav: 16/24/32f round trip, mono and stereo")
{
    for (int ch : { 1, 2 })
        for (int bits : { 16, 24, 32 })
        {
            const auto a = sine (48000, ch, 1000, 440);
            const auto bytes = writeWav (a, bits);
            AudioData b;
            std::string err;
            CHECK_MSG (readWav (bytes.data(), bytes.size(), b, &err), err);
            CHECK (b.numChannels() == ch && b.numFrames() == 1000 && b.sampleRate == 48000);
            CHECK (b.bitsPerSample == bits);
            const double tol = bits == 16 ? 1.0 / 32000 : bits == 24 ? 1.0 / 8000000 : 1e-7;
            double md = 0;
            for (int c = 0; c < ch; ++c)
                for (int i = 0; i < 1000; ++i)
                    md = std::max (md, (double) std::abs (a.channels[(size_t) c][(size_t) i] - b.channels[(size_t) c][(size_t) i]));
            CHECK_MSG (md <= tol, std::to_string (md));
        }
}

TEST ("wav: WAVE_FORMAT_EXTENSIBLE, odd chunks, 8-bit and 64-bit float")
{
    auto a = sine (44100, 2, 100, 1000);
    auto bytes = writeWav (a, 24);
    // turn into EXTENSIBLE: rebuild fmt chunk with cbSize/GUID, add a LIST chunk before data
    std::vector<uint8_t> x (bytes.begin(), bytes.begin() + 12);
    auto put32 = [&] (uint32_t v) { for (int i = 0; i < 4; ++i) x.push_back ((uint8_t) (v >> (8 * i))); };
    auto put16 = [&] (uint16_t v) { x.push_back ((uint8_t) v); x.push_back ((uint8_t) (v >> 8)); };
    x.insert (x.end(), { 'f', 'm', 't', ' ' }); put32 (40);
    put16 (0xFFFE); put16 (2); put32 (44100); put32 (44100 * 6); put16 (6); put16 (24);
    put16 (22); put16 (24); put32 (3);
    put16 (1); for (int i = 0; i < 14; ++i) x.push_back (0); // sub-format GUID: PCM
    x.insert (x.end(), { 'L', 'I', 'S', 'T' }); put32 (3); x.push_back ('a'); x.push_back ('b'); x.push_back ('c'); x.push_back (0); // odd + pad
    x.insert (x.end(), bytes.begin() + 36, bytes.end());
    AudioData b; std::string err;
    CHECK_MSG (readWav (x.data(), x.size(), b, &err), err);
    CHECK (b.numChannels() == 2 && b.numFrames() == 100);
    CHECK_NEAR (b.channels[1][50], a.channels[1][50], 1e-6);

    // 8-bit PCM
    std::vector<uint8_t> e { 'R','I','F','F',0,0,0,0,'W','A','V','E','f','m','t',' ',16,0,0,0,1,0,1,0,0x44,0xAC,0,0,0x44,0xAC,0,0,1,0,8,0,'d','a','t','a',3,0,0,0,128,255,0 };
    CHECK (readWav (e.data(), e.size(), b));
    CHECK (b.numFrames() == 3);
    CHECK_NEAR (b.channels[0][0], 0.0, 1e-6);
    CHECK_NEAR (b.channels[0][2], -1.0, 1e-6);

    // 64-bit float
    std::vector<uint8_t> d { 'R','I','F','F',0,0,0,0,'W','A','V','E','f','m','t',' ',16,0,0,0,3,0,1,0,0x44,0xAC,0,0,0,0,0,0,8,0,64,0,'d','a','t','a',8,0,0,0 };
    const double v = -0.25; uint8_t raw[8]; std::memcpy (raw, &v, 8); d.insert (d.end(), raw, raw + 8);
    CHECK (readWav (d.data(), d.size(), b));
    CHECK_NEAR (b.channels[0][0], -0.25, 1e-9);

    std::vector<uint8_t> junk { 'n', 'o', 'p', 'e' };
    CHECK (! readWav (junk.data(), junk.size(), b));
}

TEST ("resampler: preserves frequency and length, rejects aliasing")
{
    const auto a = sine (96000, 1, 96000, 1000);
    const auto r = resample (a.channels[0], 96000, 44100);
    CHECK_NEAR ((double) r.size(), 44100, 1);
    // zero crossings over the middle 0.5 s ~ 1000 Hz * 2 * 0.5
    int zc = 0;
    for (size_t i = 11025 + 1; i < 11025 + 22050; ++i) zc += (r[i - 1] < 0) != (r[i] < 0);
    CHECK_NEAR (zc, 1000, 2);
    double pk = 0; for (size_t i = 1000; i < r.size() - 1000; ++i) pk = std::max (pk, (double) std::abs (r[i]));
    CHECK_NEAR (pk, 0.5, 0.01);

    // 30 kHz tone at 96k must be removed when converting to 44.1k
    const auto hi = sine (96000, 1, 96000, 30000);
    const auto rh = resample (hi.channels[0], 96000, 44100);
    double hpk = 0; for (size_t i = 1000; i < rh.size() - 1000; ++i) hpk = std::max (hpk, (double) std::abs (rh[i]));
    CHECK_MSG (hpk < 0.005, std::to_string (hpk));
}

TEST ("samples: onset analysis and sample-rate conversion")
{
    SampleBuffer s;
    s.sampleRate = 48000;
    s.left.assign (4800, 0.f);
    for (int i = 0; i < 1000; ++i) s.left[(size_t) (300 + i)] = (float) (std::sin (i * 0.05) * std::exp (-i / 300.0));
    analyzeSample (s);
    CHECK (s.onset >= 300 && s.onset <= 303);
    convertSampleRate (s, 96000);
    CHECK (s.length() == 9600);
    CHECK (s.onset >= 598 && s.onset <= 608);
}

TEST ("zones: velocity layers and round robin grouping")
{
    std::vector<SamplePtr> v;
    const float lv[] = { -30, -29.6f, -18, -17.5f, -6, -6.3f, -5.9f };
    for (float db : lv)
    {
        auto s = std::make_shared<SampleBuffer>();
        s->left.assign (10, 0.f); s->left[0] = (float) dbToGain (db);
        analyzeSample (*s);
        v.push_back (s);
    }
    const auto z = buildZones (v, ZoneMode::ByPeakLevel, 1.0f);
    CHECK (z.size() == 3);
    CHECK (z[0].roundRobin.size() == 2 && z[1].roundRobin.size() == 2 && z[2].roundRobin.size() == 3);
    CHECK (z.front().lowVel == 0.f && z.back().highVel == 1.f);
    CHECK (z[0].highVel == z[1].lowVel && z[1].highVel == z[2].lowVel);
    CHECK (buildZones (v, ZoneMode::EvenSplit).size() == 7);
    CHECK (buildZones (v, ZoneMode::AllRoundRobin).size() == 1);
}

TEST ("synth: factory kits have real velocity layers and round robins")
{
    for (const auto& id : recipeIds())
    {
        SynthRecipe r; CHECK (findRecipe (id, r));
        const auto kit = renderKit (r, 5, 3, 44100);
        CHECK_MSG (kit.zones.size() == 5, id + " zones " + std::to_string (kit.zones.size()));
        for (size_t i = 0; i < kit.zones.size(); ++i)
        {
            CHECK (kit.zones[i].roundRobin.size() == 3);
            if (i > 0) CHECK (kit.zones[i].roundRobin[0]->peak > kit.zones[i - 1].roundRobin[0]->peak);
            // round robins differ
            CHECK (kit.zones[i].roundRobin[0]->left != kit.zones[i].roundRobin[1]->left);
        }
    }
    for (const auto& p : factoryPresets())
        for (const auto& l : p.layers) { SynthRecipe r; CHECK_MSG (findRecipe (l.recipe, r), l.recipe); }
    CHECK (factoryPresets().size() >= 7);
}
