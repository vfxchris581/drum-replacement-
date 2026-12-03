// Headless tests of the real plugin processor (no host needed):
// factory preset loading, processing (float + double), latency, MIDI output,
// state save/restore, user presets, WAV layer loading and automation.
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include "TestSignals.h"

#include <cstdio>

using namespace juce;

static int failures = 0, checks = 0;
#define EXPECT(cond, msg) do { ++checks; if (! (cond)) { ++failures; std::printf ("    FAIL %s:%d  %s  %s\n", __FILE__, __LINE__, #cond, String (msg).toRawUTF8()); } } while (0)

static bool waitForLayers (DrumReplacerProcessor& p, int expectedLayers, int timeoutMs = 20000)
{
    const auto end = Time::getMillisecondCounter() + (uint32) timeoutMs;
    while (Time::getMillisecondCounter() < end)
    {
        int loaded = 0, loading = 0;
        for (int l = 0; l < dre::kNumLayers; ++l)
        {
            loaded += p.layers.getContent (l) != nullptr;
            loading += p.layers.getInfo (l).loading;
        }
        if (loaded >= expectedLayers && loading == 0) return true;
        Thread::sleep (20);
    }
    return false;
}

struct Run { std::vector<float> out; int midiNoteOns = 0; std::vector<int> midiTimes; };

template <typename Sample>
static Run runThrough (DrumReplacerProcessor& p, const std::vector<float>& input, int block)
{
    Run r;
    AudioBuffer<Sample> buf (2, block);
    MidiBuffer midi;
    int64_t pos = 0;
    while (pos < (int64_t) input.size())
    {
        const int n = (int) jmin<int64_t> (block, (int64_t) input.size() - pos);
        buf.setSize (2, n, false, false, true);
        for (int i = 0; i < n; ++i) for (int c = 0; c < 2; ++c) buf.setSample (c, i, (Sample) input[(size_t) (pos + i)]);
        midi.clear();
        p.processBlock (buf, midi);
        for (int i = 0; i < n; ++i) r.out.push_back ((float) buf.getSample (0, i));
        for (const auto m : midi)
            if (m.getMessage().isNoteOn()) { ++r.midiNoteOns; r.midiTimes.push_back ((int) pos + m.samplePosition); }
        pos += n;
    }
    return r;
}

static void testFactoryPresetAndProcessing()
{
    std::printf ("[ RUN  ] processor: factory preset, processing, latency, MIDI out\n");
    DrumReplacerProcessor p;
    p.setPlayConfigDetails (2, 2, 48000.0, 256);
    p.prepareToPlay (48000.0, 256);
    EXPECT (p.getLatencySamples() == 480, String (p.getLatencySamples()));

    // Rock Snare is the default preset: 3 layers rendered at 48 kHz
    EXPECT (waitForLayers (p, 3), "layers did not load");
    for (int l = 0; l < 3; ++l)
    {
        auto c = p.layers.getContent (l);
        EXPECT (c != nullptr && c->zones.size() >= 3, "layer " + String (l));
        if (c && ! c->zones.empty()) EXPECT (c->zones[0].roundRobin[0]->sampleRate == 48000.0, "sample rate conversion");
    }

    auto rec = dretest::snareDynamics (48000.0);
    const auto r = runThrough<float> (p, rec.main, 256);
    std::printf ("    %d truth hits, %d MIDI note-ons\n", (int) rec.truth.size(), r.midiNoteOns);
    EXPECT (r.midiNoteOns == (int) rec.truth.size(), String (r.midiNoteOns));
    // MIDI notes are latency compensated: note time - latency == onset
    int aligned = 0;
    for (size_t i = 0; i < r.midiTimes.size() && i < rec.truth.size(); ++i)
        aligned += std::abs (r.midiTimes[i] - p.getLatencySamples() - (int) rec.truth[i].time) <= 24;
    EXPECT (aligned == (int) rec.truth.size(), String (aligned) + " aligned");

    // replacement audible right at the hits (mix = 1 -> replacement only)
    float atHit = 0, quiet = 0;
    for (auto& t : rec.truth)
        for (int i = 0; i < 480; ++i)
            atHit = jmax (atHit, std::abs (r.out[(size_t) (t.time + p.getLatencySamples() + i)]));
    for (int i = 0; i < 4000; ++i) quiet = jmax (quiet, std::abs (r.out[(size_t) i]));
    EXPECT (atHit > 0.1f, String (atHit));
    EXPECT (quiet < 1e-4f, String (quiet));

    // double precision path
    p.prepareToPlay (48000.0, 256);
    const auto rd = runThrough<double> (p, rec.main, 256);
    EXPECT (rd.midiNoteOns == (int) rec.truth.size(), String (rd.midiNoteOns));
    std::printf ("[ %s ]\n", failures ? "FAIL" : " OK ");
}

static void testAutomationAndMix()
{
    std::printf ("[ RUN  ] processor: automation of mix / original level\n");
    const int before = failures;
    DrumReplacerProcessor p;
    p.setPlayConfigDetails (2, 2, 44100.0, 512);
    p.prepareToPlay (44100.0, 512);
    waitForLayers (p, 3);
    setParam (p.state, ids::mix, 0.f);     // original only
    setParam (p.state, ids::detect, 0.f);
    std::vector<float> in (44100);
    for (size_t i = 0; i < in.size(); ++i) in[i] = 0.25f * std::sin ((float) i * 0.05f);
    const auto r = runThrough<float> (p, in, 512);
    const int lat = p.getLatencySamples();
    float maxErr = 0;
    for (size_t i = (size_t) lat + 2000; i < in.size(); ++i) maxErr = jmax (maxErr, std::abs (r.out[i] - in[i - (size_t) lat]));
    EXPECT (maxErr < 1e-4f, String (maxErr)); // dry path is a pure, latency-compensated delay

    setParam (p.state, ids::original, -6.0206f);
    const auto r2 = runThrough<float> (p, in, 512);
    float ratio = 0;
    for (size_t i = (size_t) lat + 4000; i < (size_t) lat + 4100; ++i) ratio = jmax (ratio, std::abs (r2.out[i]) / 0.25f);
    EXPECT (std::abs (ratio - 0.5f) < 0.01f, String (ratio));
    std::printf ("[ %s ]\n", failures != before ? "FAIL" : " OK ");
}

static void testStateRoundTrip()
{
    std::printf ("[ RUN  ] processor: state save / restore (params + layer sources)\n");
    const int before = failures;
    MemoryBlock blob;
    {
        DrumReplacerProcessor a;
        a.prepareToPlay (44100.0, 512);
        setParam (a.state, ids::threshold, -27.5f);
        setParam (a.state, ids::layer (2, "pitch"), -3.25f);
        setParam (a.state, ids::layer (1, "invert"), 1.f);
        LayerSource s; s.synthRecipe = "tom.floor.metal"; s.synthVelocities = 3; s.synthRoundRobins = 2; s.name = "test";
        a.layers.setSource (3, s);
        a.presets.setCurrentName ("Round Trip");
        a.getStateInformation (blob);
    }
    DrumReplacerProcessor b;
    b.prepareToPlay (44100.0, 512);
    waitForLayers (b, 3);
    b.setStateInformation (blob.getData(), (int) blob.getSize());
    EXPECT (std::abs (b.state.getRawParameterValue (ids::threshold)->load() + 27.5f) < 0.05f, "threshold");
    EXPECT (std::abs (b.state.getRawParameterValue (ids::layer (2, "pitch"))->load() + 3.25f) < 0.01f, "pitch");
    EXPECT (b.state.getRawParameterValue (ids::layer (1, "invert"))->load() > 0.5f, "invert");
    EXPECT (b.layers.getSource (3).synthRecipe == "tom.floor.metal", b.layers.getSource (3).synthRecipe);
    EXPECT (b.presets.getCurrentName() == "Round Trip", b.presets.getCurrentName());
    EXPECT (waitForLayers (b, 4), "restored layers load");
    auto c = b.layers.getContent (3);
    EXPECT (c != nullptr && c->zones.size() == 3, "restored layer zones");
    std::printf ("[ %s ]\n", failures != before ? "FAIL" : " OK ");
}

static void testPresetsAndWavLayers()
{
    std::printf ("[ RUN  ] processor: user presets, import/export, WAV layer loading\n");
    const int before = failures;
    const auto tmp = File::createTempFile ("drtest");
    tmp.createDirectory();

    // multi-velocity WAV set: 3 velocities x 2 round robins, mixed formats
    StringArray paths;
    const int bits[] = { 16, 24, 32 };
    for (int v = 0; v < 3; ++v)
        for (int rr = 0; rr < 2; ++rr)
        {
            auto s = dre::renderDrum (dretest::sourceKick(), 0.3 + 0.35 * v, rr, 96000.0); // 96k source -> converted
            dre::AudioData a; a.sampleRate = 96000.0; a.channels = { s->left };
            if (rr == 1) a.channels.push_back (s->left); // some stereo files
            const auto f = tmp.getChildFile ("kick_v" + String (v + 1) + "_rr" + String (rr + 1) + ".wav");
            const auto bytes = dre::writeWav (a, bits[v]);
            f.replaceWithData (bytes.data(), bytes.size());
            paths.add (f.getFullPathName());
        }

    DrumReplacerProcessor p;
    p.prepareToPlay (44100.0, 512);
    waitForLayers (p, 3);
    LayerSource src; src.files = paths; src.name = "kick test";
    p.layers.setSource (0, src);
    EXPECT (waitForLayers (p, 3), "wav layer loading");
    auto c = p.layers.getContent (0);
    EXPECT (c != nullptr && c->zones.size() == 3, c ? String ((int) c->zones.size()) : String ("null"));
    if (c != nullptr)
        for (auto& z : c->zones)
        {
            EXPECT (z.roundRobin.size() == 2, "rr per zone");
            for (auto& s : z.roundRobin) EXPECT (s->sampleRate == 44100.0, "converted to host rate");
        }

    // export, change, import
    setParam (p.state, ids::sensitivity, 0.123f);
    String err;
    const auto presetFile = tmp.getChildFile ("my kick.drpreset");
    EXPECT (p.presets.exportTo (presetFile, err), err);
    setParam (p.state, ids::sensitivity, 0.9f);
    p.layers.setSource (0, {});
    EXPECT (p.presets.loadFile (presetFile, err), err);
    EXPECT (std::abs (p.state.getRawParameterValue (ids::sensitivity)->load() - 0.123f) < 0.002f, "preset param");
    EXPECT (p.layers.getSource (0).files.size() == 6, "preset layer files");
    EXPECT (p.presets.getCurrentName() == "my kick", p.presets.getCurrentName());
    EXPECT (! p.presets.loadFile (tmp.getChildFile ("kick_v1_rr1.wav"), err), "rejects non-presets");

    // every factory preset loads and produces playable layers
    for (int i = 0; i < p.presets.getFactoryNames().size(); ++i)
    {
        p.presets.loadFactory (i);
        int expected = 0;
        for (int l = 0; l < dre::kNumLayers; ++l) expected += ! p.layers.getSource (l).empty();
        EXPECT (waitForLayers (p, expected), p.presets.getFactoryNames()[i]);
    }
    tmp.deleteRecursively();
    std::printf ("[ %s ]\n", failures != before ? "FAIL" : " OK ");
}

static void testEditorOpens()
{
    if (SystemStats::getEnvironmentVariable ("DRE_TEST_EDITOR", {}).isEmpty()) return;
    std::printf ("[ RUN  ] editor: create, lay out, destroy\n");
    const int before = failures;
    DrumReplacerProcessor p;
    p.setPlayConfigDetails (2, 2, 44100.0, 512);
    p.prepareToPlay (44100.0, 512);
    waitForLayers (p, 3);
    // play a snare take through it so the hit display shows real detections
    auto rec = dretest::snareDynamics (44100.0);
    rec.main.resize ((size_t) (44100 * 3.4));
    runThrough<float> (p, rec.main, 512);
    p.updateUiState();
    {
        std::unique_ptr<AudioProcessorEditor> ed (p.createEditor());
        EXPECT (ed != nullptr, "editor");
        const int W = SystemStats::getEnvironmentVariable ("DRE_EDITOR_W", "1400").getIntValue();
        const int H = SystemStats::getEnvironmentVariable ("DRE_EDITOR_H", "900").getIntValue();
        ed->setSize (W, H);
        TabbedComponent* tabs = nullptr;
        std::function<void (Component&)> find = [&] (Component& c)
        {
            for (auto* ch : c.getChildren())
            {
                if (auto* t = dynamic_cast<TabbedComponent*> (ch)) tabs = t;
                find (*ch);
            }
        };
        find (*ed);
        EXPECT (tabs != nullptr && tabs->getNumTabs() == 4, "tabs");
        for (int t = 0; tabs != nullptr && t < tabs->getNumTabs(); ++t)
        {
            tabs->setCurrentTabIndex (t);
            Image img (Image::ARGB, W, H, true);
            Graphics g (img);
            ed->paintEntireComponent (g, false);
            const auto out = File::getCurrentWorkingDirectory().getChildFile ("editor_tab" + String (t) + ".png");
            out.deleteFile();
            FileOutputStream os (out);
            PNGImageFormat().writeImageToStream (img, os);
        }
    }
    std::printf ("[ %s ]\n", failures != before ? "FAIL" : " OK ");
}

static void testTciThroughJuce()
{
    const auto dir = SystemStats::getEnvironmentVariable ("DRE_TCI_FIXTURES", {});
    if (dir.isEmpty()) return;
    std::printf ("[ RUN  ] layer model: TCI loading through the plugin's JUCE inflate\n");
    const int before = failures;
    int files = 0, ok = 0;
    for (auto& f : File (dir).findChildFiles (File::findFiles, true, "*.tci"))
    {
        ++files;
        StringArray w;
        const auto s = LayerModel::loadFile (f, 44100.0, w);
        const bool expectUnrecognised = f.getFileName().startsWith ("garbage");
        const bool unrecognised = w.joinIntoString (" ").contains ("not recognised");
        const bool good = expectUnrecognised ? unrecognised : ! unrecognised;
        ok += good;
        if (! good) std::printf ("    %s: %s\n", f.getFileName().toRawUTF8(), w.joinIntoString ("; ").toRawUTF8());
    }
    std::printf ("    %d / %d TCI files recognised\n", ok, files);
    EXPECT (files > 0 && ok == files, String (ok) + "/" + String (files));
    std::printf ("[ %s ]\n", failures != before ? "FAIL" : " OK ");
}

int main()
{
    ScopedJuceInitialiser_GUI juce;
    testFactoryPresetAndProcessing();
    testAutomationAndMix();
    testStateRoundTrip();
    testPresetsAndWavLayers();
    testEditorOpens();
    testTciThroughJuce();
    std::printf ("\nplugin tests: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
