#include "Offline.h"

#include <algorithm>

namespace dre
{

std::vector<EditableHit> detectOffline (const AudioData& audio, const EngineParams& params,
                                        const std::vector<float>* key)
{
    std::vector<EditableHit> out;
    if (audio.numFrames() == 0) return out;

    HitDetector det;
    det.prepare (audio.sampleRate);
    auto ds = params.detector;
    ds.keyConnected = key != nullptr;
    det.setSettings (ds);

    const size_t frames = audio.numFrames();
    std::vector<float> mono (frames);
    for (size_t i = 0; i < frames; ++i)
    {
        const float l = audio.channels[0][i];
        const float r = audio.numChannels() > 1 ? audio.channels[1][i] : l;
        mono[i] = params.input == InputSource::Left ? l : params.input == InputSource::Right ? r : 0.5f * (l + r);
    }

    std::vector<Hit> hits;
    hits.reserve (4096);
    const int block = 512;
    for (size_t pos = 0; pos < frames; pos += block)
    {
        const int n = (int) std::min<size_t> (block, frames - pos);
        if (hits.size() + 64 > hits.capacity()) hits.reserve (hits.capacity() * 2);
        det.process (mono.data() + pos, key ? key->data() + pos : nullptr, n, (int64_t) pos, hits);
    }
    // flush a hit that is still measuring at the end
    std::vector<float> tail ((size_t) (audio.sampleRate * 0.02), 0.f);
    det.process (tail.data(), nullptr, (int) tail.size(), (int64_t) frames, hits);

    for (const auto& h : hits)
    {
        if (h.onset >= (int64_t) frames) continue;
        EditableHit e;
        e.time = std::max<int64_t> (0, h.onset);
        e.velocity = h.velocity;
        e.peakDb = h.peakDb;
        e.rejected = h.reject != HitReject::None;
        e.reject = (int) h.reject;
        e.bandShareDb = h.bandShareDb; e.hfRatioDb = h.hfRatioDb; e.keyRatioDb = h.keyRatioDb;
        out.push_back (e);
    }
    return out;
}

AudioData renderOffline (const AudioData& audio, const std::vector<EditableHit>& hitsIn,
                         const EngineParams& paramsIn,
                         const std::array<std::shared_ptr<const LayerContent>, kNumLayers>& layers,
                         const std::function<bool (double)>& progress)
{
    AudioData out;
    out.sampleRate = audio.sampleRate;
    const size_t frames = audio.numFrames();
    const int ch = std::clamp (audio.numChannels(), 1, 2);
    if (frames == 0) return out;

    ReplacerEngine eng;
    const int block = 512;
    eng.prepare (audio.sampleRate, block);
    for (int l = 0; l < kNumLayers; ++l)
        if (layers[(size_t) l]) eng.setLayerContent (l, std::make_unique<LayerContent> (*layers[(size_t) l]));

    auto params = paramsIn;
    params.detectionEnabled = false; // the hit list is authoritative
    eng.setParams (params);

    std::vector<EditableHit> hits;
    for (auto& h : hitsIn) if (! h.rejected) hits.push_back (h);
    std::sort (hits.begin(), hits.end(), [] (auto& a, auto& b) { return a.time < b.time; });

    const int lat = eng.getLatencySamples();
    const size_t total = frames + (size_t) lat;
    out.channels.assign ((size_t) ch, std::vector<float> (frames, 0.f));
    std::vector<float> bl ((size_t) block), br ((size_t) block);
    std::vector<ReplacerEngine::Trigger> trig;
    trig.reserve (256);
    size_t hi = 0;

    for (size_t pos = 0; pos < total; pos += block)
    {
        const int n = (int) std::min<size_t> (block, total - pos);
        for (int i = 0; i < n; ++i)
        {
            const size_t k = pos + (size_t) i;
            bl[(size_t) i] = k < frames ? audio.channels[0][k] : 0.f;
            br[(size_t) i] = k < frames ? (audio.numChannels() > 1 ? audio.channels[1][k] : bl[(size_t) i]) : 0.f;
        }
        trig.clear();
        while (hi < hits.size() && hits[hi].time < (int64_t) (pos + (size_t) n))
        {
            if (hits[hi].time >= (int64_t) pos)
                trig.push_back ({ (int) (hits[hi].time - (int64_t) pos), hits[hi].velocity });
            ++hi;
        }
        float* io[2] = { bl.data(), br.data() };
        eng.process (io, ch, n, nullptr, trig.data(), (int) trig.size());
        eng.collectGarbage();

        for (int i = 0; i < n; ++i)
        {
            const int64_t o = (int64_t) (pos + (size_t) i) - lat;
            if (o < 0 || o >= (int64_t) frames) continue;
            out.channels[0][(size_t) o] = bl[(size_t) i];
            if (ch > 1) out.channels[1][(size_t) o] = br[(size_t) i];
        }
        if (progress && ! progress ((double) pos / (double) total)) break;
    }
    return out;
}

} // namespace dre
