#include "LayerModel.h"
#include "SampleEngine/DrumSynth.h"
#include "SampleEngine/WavIO.h"
#include "TCI/TciLoader.h"

using namespace juce;

// ---- serialisation -------------------------------------------------------------------

ValueTree LayerSource::toValueTree (int index) const
{
    ValueTree v ("Layer");
    v.setProperty ("index", index, nullptr);
    v.setProperty ("name", name, nullptr);
    v.setProperty ("synth", synthRecipe, nullptr);
    v.setProperty ("synthVel", synthVelocities, nullptr);
    v.setProperty ("synthRR", synthRoundRobins, nullptr);
    v.setProperty ("zoneMode", zoneMode, nullptr);
    v.setProperty ("rrTolerance", rrToleranceDb, nullptr);
    for (auto& f : files)
    {
        ValueTree c ("File");
        c.setProperty ("path", f, nullptr);
        v.appendChild (c, nullptr);
    }
    return v;
}

LayerSource LayerSource::fromValueTree (const ValueTree& v)
{
    LayerSource s;
    s.name = v.getProperty ("name").toString();
    s.synthRecipe = v.getProperty ("synth").toString();
    s.synthVelocities = (int) v.getProperty ("synthVel", 5);
    s.synthRoundRobins = (int) v.getProperty ("synthRR", 3);
    s.zoneMode = (int) v.getProperty ("zoneMode", 0);
    s.rrToleranceDb = (float) (double) v.getProperty ("rrTolerance", 1.0);
    for (auto c : v)
        if (c.hasType ("File")) s.files.add (c.getProperty ("path").toString());
    return s;
}

// ---- file loading ------------------------------------------------------------------------

static bool juceInflate (const uint8_t* data, size_t size, bool raw, tci::Bytes& out)
{
    if (size == 0) return false;
    auto* src = new MemoryInputStream (data, size, false);
    GZIPDecompressorInputStream z (src, true, raw ? GZIPDecompressorInputStream::deflateFormat
                                                   : GZIPDecompressorInputStream::zlibFormat);
    MemoryBlock mb;
    z.readIntoMemoryBlock (mb);
    if (mb.getSize() == 0) return false;
    const auto* p = static_cast<const uint8_t*> (mb.getData());
    out.assign (p, p + mb.getSize());
    return true;
}

bool LayerModel::isSupportedFile (const File& f)
{
    return f.hasFileExtension ("wav;wave;tci");
}

std::vector<dre::SamplePtr> LayerModel::loadFile (const File& f, double targetRate, StringArray& warnings)
{
    std::vector<dre::SamplePtr> out;
    MemoryBlock mb;
    if (! f.loadFileAsData (mb) || mb.getSize() == 0)
    {
        warnings.add (f.getFileName() + ": cannot read file");
        return out;
    }
    const auto* bytes = static_cast<const uint8_t*> (mb.getData());

    if (f.hasFileExtension ("tci"))
    {
        std::vector<uint8_t> v (bytes, bytes + mb.getSize());
        auto r = dre::loadTci (v, f.getFullPathName().toStdString(), juceInflate);
        if (! r.recognised)
            warnings.add (f.getFileName() + ": TCI layout not recognised (" + String ((int64) mb.getSize()) + " bytes, starts with "
                          + String::toHexString (bytes, (int) jmin<size_t> (16, mb.getSize()), 1) + ")");
        else for (auto& w : r.warnings) warnings.add (f.getFileName() + ": " + String (w));
        out = r.samples;
    }
    else
    {
        dre::AudioData a;
        std::string err;
        if (! dre::readWav (bytes, mb.getSize(), a, &err) || a.numFrames() == 0)
        {
            warnings.add (f.getFileName() + ": " + String (err.empty() ? "empty WAV" : err));
            return out;
        }
        auto s = std::make_shared<dre::SampleBuffer>();
        s->left = a.channels[0];
        if (a.numChannels() > 1) s->right = a.channels[1];
        if (a.numChannels() > 2) warnings.add (f.getFileName() + ": only the first two channels are used");
        s->sampleRate = a.sampleRate;
        s->name = f.getFileNameWithoutExtension().toStdString();
        s->source = f.getFullPathName().toStdString();
        dre::analyzeSample (*s);
        out.push_back (s);
    }
    for (auto& s : out) dre::convertSampleRate (*s, targetRate);
    return out;
}

// ---- model --------------------------------------------------------------------------------

struct LayerModel::LoadJob : public ThreadPoolJob
{
    LoadJob (LayerModel& m, int l, int gen, LayerSource s, double sr, std::shared_ptr<std::atomic<bool>> a)
        : ThreadPoolJob ("load layer"), model (m), layer (l), generation (gen), source (std::move (s)), rate (sr), alive (std::move (a)) {}

    JobStatus runJob() override
    {
        auto content = std::make_unique<dre::LayerContent>();
        LayerInfo info;
        std::vector<dre::SamplePtr> samples;

        if (! source.files.isEmpty())
        {
            for (auto& path : source.files)
            {
                if (shouldExit()) return jobHasFinished;
                const File f (path);
                if (! f.existsAsFile()) { info.warnings.add (f.getFileName() + ": file not found (" + path + ")"); continue; }
                auto loaded = LayerModel::loadFile (f, rate, info.warnings);
                samples.insert (samples.end(), loaded.begin(), loaded.end());
            }
            content->zones = dre::buildZones (samples, (dre::ZoneMode) source.zoneMode, source.rrToleranceDb);
        }
        else if (source.synthRecipe.isNotEmpty())
        {
            dre::SynthRecipe r;
            if (dre::findRecipe (source.synthRecipe.toStdString(), r))
                *content = dre::renderKit (r, source.synthVelocities, source.synthRoundRobins, rate);
            else
                info.warnings.add ("unknown factory kit '" + source.synthRecipe + "'");
        }

        int total = 0, maxRR = 0;
        for (auto& z : content->zones)
        {
            total += (int) z.roundRobin.size();
            maxRR = jmax (maxRR, (int) z.roundRobin.size());
            for (auto& s : z.roundRobin) info.sampleNames.add (String (s->name) + "  (" + String (s->peakDb, 1) + " dB"
                                                               + (s->isStereo() ? ", stereo)" : ")"));
        }
        if (total > 0)
            info.summary = String (total) + " samples, " + String ((int) content->zones.size()) + " velocity layer"
                         + (content->zones.size() == 1 ? "" : "s") + (maxRR > 1 ? ", up to " + String (maxRR) + " round robins" : "");
        else if (! source.empty())
            info.summary = "no playable samples";

        if (shouldExit() || ! alive->load()) return jobHasFinished;

        std::shared_ptr<const dre::LayerContent> shared (new dre::LayerContent (*content));
        {
            const ScopedLock sl (model.lock);
            if (model.generation[(size_t) layer] != generation) return jobHasFinished; // superseded
            model.contents[(size_t) layer] = shared;
            info.loading = false;
            model.infos[(size_t) layer] = info;
        }
        model.engine.setLayerContent (layer, std::move (content));

        auto a = alive;
        auto* m = &model;
        MessageManager::callAsync ([a, m] { if (a->load() && m->onChange) m->onChange(); });
        return jobHasFinished;
    }

    LayerModel& model;
    int layer, generation;
    LayerSource source;
    double rate;
    std::shared_ptr<std::atomic<bool>> alive;
};

LayerModel::LayerModel (dre::ReplacerEngine& e) : engine (e) {}

LayerModel::~LayerModel()
{
    alive->store (false);
    pool.removeAllJobs (true, 10000);
}

void LayerModel::setSampleRate (double sr)
{
    if (sr <= 0 || std::abs (sr - sampleRate) < 1e-6) return;
    sampleRate = sr;
    reloadAll();
}

void LayerModel::reloadAll()
{
    for (int l = 0; l < dre::kNumLayers; ++l) startJob (l);
}

void LayerModel::setSource (int layer, const LayerSource& s)
{
    if (layer < 0 || layer >= dre::kNumLayers) return;
    sources[(size_t) layer] = s;
    startJob (layer);
}

void LayerModel::startJob (int layer)
{
    int gen;
    {
        const ScopedLock sl (lock);
        gen = ++generation[(size_t) layer];
        infos[(size_t) layer].loading = ! sources[(size_t) layer].empty();
        if (sources[(size_t) layer].empty())
        {
            infos[(size_t) layer] = {};
            contents[(size_t) layer].reset();
        }
    }
    if (sources[(size_t) layer].empty())
    {
        engine.setLayerContent (layer, nullptr);
        if (onChange) onChange();
        return;
    }
    if (onChange) onChange();
    pool.addJob (new LoadJob (*this, layer, gen, sources[(size_t) layer], sampleRate, alive), true);
}

LayerInfo LayerModel::getInfo (int layer) const
{
    const ScopedLock sl (lock);
    return infos[(size_t) layer];
}

std::shared_ptr<const dre::LayerContent> LayerModel::getContent (int layer) const
{
    const ScopedLock sl (lock);
    return contents[(size_t) layer];
}

ValueTree LayerModel::toValueTree() const
{
    ValueTree v ("Layers");
    for (int l = 0; l < dre::kNumLayers; ++l)
        v.appendChild (sources[(size_t) l].toValueTree (l), nullptr);
    return v;
}

void LayerModel::fromValueTree (const ValueTree& v)
{
    for (int l = 0; l < dre::kNumLayers; ++l) sources[(size_t) l] = {};
    for (auto c : v)
        if (c.hasType ("Layer"))
        {
            const int idx = (int) c.getProperty ("index", -1);
            if (idx >= 0 && idx < dre::kNumLayers) sources[(size_t) idx] = LayerSource::fromValueTree (c);
        }
    reloadAll();
}
