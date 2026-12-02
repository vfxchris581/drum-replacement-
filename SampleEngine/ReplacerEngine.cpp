#include "ReplacerEngine.h"

#include <algorithm>
#include <cmath>

namespace dre
{

ReplacerEngine::ReplacerEngine()
{
    for (auto& p : pending) p.store (nullptr);
}

ReplacerEngine::~ReplacerEngine()
{
    for (auto& c : content) delete c;
    for (auto& p : pending) delete p.exchange (nullptr);
    collectGarbage();
}

void ReplacerEngine::prepare (double sampleRate, int maxBlockSize)
{
    fs = sampleRate > 0 ? sampleRate : 44100.0;
    maxBlock = std::max (16, maxBlockSize);
    latency = (int) std::lround (kLookaheadMs * 0.001 * fs);

    detector.prepare (fs);
    detector.setSettings (params.detector);

    for (auto* v : { &mono, &keyBuf, &wetL, &wetR, &prevL, &prevR })
        v->assign ((size_t) maxBlock, 0.f);

    delaySize = latency + maxBlock + 4;
    delay.assign (2, std::vector<float> ((size_t) delaySize, 0.f));
    delayWrite = 0;

    hits.clear();
    hits.reserve (256);
    blockHits.clear();
    blockHits.reserve (256);

    captureLen = (int) std::lround (kCaptureMs * 0.001 * fs);
    capturePre = (int) std::lround (kCapturePreMs * 0.001 * fs);
    int h = 1;
    while (h < captureLen + capturePre + latency + maxBlock * 2 + 64) h <<= 1;
    history.assign ((size_t) h, 0.f);
    historyMask = h - 1;
    for (auto& c : captures) { c.data.assign ((size_t) captureLen, 0.f); c.state.store (0); }

    voices.assign (96, Voice {});
    previewKeep.reserve (8);
    reset();
}

void ReplacerEngine::reset()
{
    detector.reset();
    for (auto& v : voices) v.active = false;
    for (auto& d : delay) std::fill (d.begin(), d.end(), 0.f);
    std::fill (history.begin(), history.end(), 0.f);
    position = 0;
    gateCount = 0;
    gateHoldUntil = -1;
    gateGain = params.mix.gateOriginal ? dbToGain (params.mix.gateFloorDb) : 1.0;
    accCount = 0;
    acc = {};
    gainsInitialised = false;
}

void ReplacerEngine::setLayerContent (int layer, std::unique_ptr<LayerContent> c)
{
    if (layer < 0 || layer >= kNumLayers) return;
    LayerContent* raw = c ? c.release() : new LayerContent(); // empty = cleared
    delete pending[(size_t) layer].exchange (raw);             // never consumed -> safe to delete
}

void ReplacerEngine::collectGarbage()
{
    LayerContent* old = nullptr;
    while (retired.pop (old)) delete old;
}

void ReplacerEngine::setParams (const EngineParams& p) noexcept
{
    const auto& a = p.detector;
    const auto& b = params.detector;
    const bool detChanged = a.thresholdDb != b.thresholdDb || a.sensitivity != b.sensitivity || a.adaptive != b.adaptive
        || a.retriggerMs != b.retriggerMs || a.retriggerProtect != b.retriggerProtect || a.peakWindowMs != b.peakWindowMs
        || a.focusHpHz != b.focusHpHz || a.focusLpHz != b.focusLpHz || a.transientEmphasis != b.transientEmphasis
        || a.cymbalReject != b.cymbalReject || a.bleedReject != b.bleedReject || a.velCeilingDb != b.velCeilingDb
        || a.velRangeDb != b.velRangeDb || a.velCurve != b.velCurve || a.timingOffsetMs != b.timingOffsetMs
        || a.keyConnected != b.keyConnected;
    if (p.mix.gateOriginal && ! params.mix.gateOriginal)
    {
        gateGain = dbToGain (p.mix.gateFloorDb); // gate starts closed
        gateHoldUntil = -1;
    }
    params = p;
    if (detChanged) detector.setSettings (p.detector);
}

std::vector<std::vector<float>> ReplacerEngine::takeCaptures()
{
    std::vector<std::vector<float>> out;
    for (auto& c : captures)
        if (c.state.load (std::memory_order_acquire) == 2)
        {
            out.push_back (c.data);
            c.state.store (0, std::memory_order_release);
        }
    return out;
}

void ReplacerEngine::preview (std::shared_ptr<SampleBuffer> s)
{
    if (! s) { previewPending.store (nullptr); return; }
    // Keep the last few previews alive; the audio thread has long switched away
    // from a buffer by the time it falls out of this window.
    if (previewKeep.size() >= 8) previewKeep.erase (previewKeep.begin());
    previewKeep.push_back (s);
    previewPending.store (s.get());
}

void ReplacerEngine::swapPendingContent()
{
    for (int l = 0; l < kNumLayers; ++l)
    {
        LayerContent* p = pending[(size_t) l].exchange (nullptr);
        if (p == nullptr) continue;
        for (auto& v : voices)
            if (v.active && v.layer == l && ! v.preview) v.active = false;
        if (content[(size_t) l] != nullptr && ! retired.push (content[(size_t) l]))
        {
            // retire queue full (message thread stalled): keep the new content
            // pending until next block rather than leak or free here.
            pending[(size_t) l].store (p);
            continue;
        }
        content[(size_t) l] = p;
    }
}

ReplacerEngine::Voice* ReplacerEngine::allocateVoice (int layer)
{
    // Per-layer polyphony: choke the oldest voice of the layer with a 5 ms fade.
    constexpr int kPerLayer = 8;
    int count = 0;
    Voice* oldestLayer = nullptr;
    for (auto& v : voices)
        if (v.active && v.layer == layer && v.fadeStep == 0)
        {
            ++count;
            if (oldestLayer == nullptr || v.age < oldestLayer->age) oldestLayer = &v;
        }
    if (count >= kPerLayer && oldestLayer != nullptr)
        oldestLayer->fadeStep = 1.0 / std::max (1.0, fs * 0.005);

    Voice* oldest = nullptr;
    for (auto& v : voices)
    {
        if (! v.active) return &v;
        if (oldest == nullptr || v.age < oldest->age) oldest = &v;
    }
    return oldest; // steal
}

void ReplacerEngine::startVoice (int layer, const SampleBuffer* sb, int64_t startOut, float velocity)
{
    const auto& lp = params.layers[(size_t) layer];
    Voice* v = allocateVoice (layer);
    if (v == nullptr) return;

    const double ratio = sb->sampleRate / fs;
    v->sb = sb;
    v->layer = layer;
    v->preview = false;
    v->inc = std::pow (2.0, lp.pitchSemis / 12.0) * ratio;
    double startPos = sb->onset + lp.startMs * 0.001 * sb->sampleRate;
    startPos = std::clamp (startPos, 0.0, (double) std::max (0, sb->length() - 1));
    double end = sb->length();
    if (lp.lengthMs > 0) end = std::min (end, startPos + lp.lengthMs * 0.001 * sb->sampleRate);
    v->pos = startPos;
    v->end = end;
    v->start = startOut + (int64_t) std::lround (lp.offsetMs * 0.001 * fs);
    if (v->start < position)
    {
        // Later than possible (negative offset beyond the look-ahead): keep the
        // waveform aligned by skipping its first samples instead of starting late.
        v->pos += (double) (position - v->start) * v->inc;
        v->start = position;
    }
    v->attackLen = lp.attackMs * 0.001 * fs;
    v->releaseLen = lp.releaseMs * 0.001 * fs;
    v->fadeGain = 1.0;
    v->fadeStep = 0.0;

    const double velGain = std::pow (std::max (velocity, 0.001f), 1.2 * std::clamp (lp.velResponse, 0.0, 1.0));
    const double g = dbToGain (lp.volumeDb) * velGain * (lp.invert ? -1.0 : 1.0);
    const double pan = std::clamp (lp.pan, -1.0, 1.0);
    if (sb->isStereo())
    {
        v->gl = (float) (g * std::min (1.0, 1.0 - pan));
        v->gr = (float) (g * std::min (1.0, 1.0 + pan));
    }
    else
    {
        const double ang = (pan + 1.0) * kPi * 0.25;
        v->gl = (float) (g * std::cos (ang) * 1.41421356);
        v->gr = (float) (g * std::sin (ang) * 1.41421356);
    }
    v->age = ++voiceCounter;
    v->active = v->pos < v->end;
}

void ReplacerEngine::startVoices (int64_t onsetOut, float velocity, HitEvent* ev)
{
    bool anySolo = false;
    for (auto& l : params.layers) anySolo |= l.solo;

    for (int l = 0; l < kNumLayers; ++l)
    {
        LayerContent* c = content[(size_t) l];
        const auto& lp = params.layers[(size_t) l];
        if (c == nullptr || c->zones.empty() || lp.mute || (anySolo && ! lp.solo)) continue;

        const double vSel = std::pow ((double) velocity, std::pow (3.0, -std::clamp (lp.velSelectCurve, -1.0, 1.0)));
        int zi = (int) c->zones.size() - 1;
        for (int z = 0; z < (int) c->zones.size(); ++z)
            if (vSel <= c->zones[(size_t) z].highVel) { zi = z; break; }
        Zone& zone = c->zones[(size_t) zi];
        if (zone.roundRobin.empty()) continue;

        int rr = 0;
        const int n = (int) zone.roundRobin.size();
        if (n > 1)
        {
            // random without immediate repetition (avoids "machine gun")
            rr = (int) (rng() % (uint32_t) (n - 1));
            if (rr >= zone.lastRR && zone.lastRR >= 0) ++rr;
            rr = std::min (rr, n - 1);
        }
        zone.lastRR = rr;
        if (ev != nullptr) ev->zone[l] = (uint8_t) (zi + 1);
        startVoice (l, zone.roundRobin[(size_t) rr].get(), onsetOut, velocity);
    }
}

static inline float hermite (const std::vector<float>& d, double pos) noexcept
{
    const int n = (int) d.size();
    const int i = (int) pos;
    const float f = (float) (pos - i);
    const float xm1 = i > 0 ? d[(size_t) i - 1] : 0.f;
    const float x0 = i < n ? d[(size_t) i] : 0.f;
    const float x1 = i + 1 < n ? d[(size_t) i + 1] : 0.f;
    const float x2 = i + 2 < n ? d[(size_t) i + 2] : 0.f;
    const float c1 = 0.5f * (x1 - xm1);
    const float c2 = xm1 - 2.5f * x0 + 2.f * x1 - 0.5f * x2;
    const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
    return ((c3 * f + c2) * f + c1) * f + x0;
}

void ReplacerEngine::renderVoices (int64_t blockStart, int n)
{
    std::fill (wetL.begin(), wetL.begin() + n, 0.f);
    std::fill (wetR.begin(), wetR.begin() + n, 0.f);
    std::fill (prevL.begin(), prevL.begin() + n, 0.f);
    std::fill (prevR.begin(), prevR.begin() + n, 0.f);

    for (auto& v : voices)
    {
        if (! v.active) continue;
        const int64_t first = v.start - blockStart;
        if (first >= n) continue;
        float* outL = v.preview ? prevL.data() : wetL.data();
        float* outR = v.preview ? prevR.data() : wetR.data();
        const SampleBuffer& sb = *v.sb;
        const bool exact = std::abs (v.inc - 1.0) < 1e-9 && v.pos == std::floor (v.pos);
        const double startPos = v.pos;
        double played = (double) (blockStart + std::max<int64_t> (first, 0) - v.start);

        for (int i = (int) std::max<int64_t> (first, 0); i < n; ++i)
        {
            if (v.pos >= v.end) { v.active = false; break; }
            float l, r;
            if (exact)
            {
                const size_t k = (size_t) v.pos;
                l = sb.left[k];
                r = sb.isStereo() ? sb.right[k] : l;
            }
            else
            {
                l = hermite (sb.left, v.pos);
                r = sb.isStereo() ? hermite (sb.right, v.pos) : l;
            }

            double g = v.fadeGain;
            if (v.attackLen > 0 && played < v.attackLen) g *= played / v.attackLen;
            if (v.releaseLen > 0)
            {
                const double remaining = (v.end - v.pos) / v.inc;
                if (remaining < v.releaseLen) g *= remaining / v.releaseLen;
            }
            if (v.fadeStep > 0)
            {
                v.fadeGain -= v.fadeStep;
                if (v.fadeGain <= 0) { v.active = false; break; }
            }
            outL[i] += (float) (l * v.gl * g);
            outR[i] += (float) (r * v.gr * g);
            v.pos += v.inc;
            played += 1.0;
        }
        (void) startPos;
    }
}

void ReplacerEngine::serviceCaptures()
{
    const int64_t written = position; // input samples written so far
    for (auto& c : captures)
    {
        if (c.state.load (std::memory_order_relaxed) != 1) continue;
        if (written < c.start + captureLen) continue;
        for (int i = 0; i < captureLen; ++i)
        {
            const int64_t t = c.start + i;
            c.data[(size_t) i] = t < 0 ? 0.f : history[(size_t) (t & historyMask)];
        }
        c.state.store (2, std::memory_order_release);
    }
}

template <typename Sample>
void ReplacerEngine::process (Sample* const* io, int numChannels, int numSamples, const float* key,
                              const Trigger* triggers, int numTriggers)
{
    blockHits.clear();
    int done = 0;
    while (done < numSamples)
    {
        const int n = std::min (maxBlock, numSamples - done);
        Sample* chans[2] = { io[0] + done, numChannels > 1 ? io[1] + done : nullptr };
        processChunk (chans, std::min (numChannels, 2), n, key != nullptr ? key + done : nullptr,
                      triggers, numTriggers, done);
        done += n;
    }
}

template <typename Sample>
void ReplacerEngine::processChunk (Sample* const* io, int numChannels, int n, const float* key,
                                   const Trigger* triggers, int numTriggers, int triggerBase)
{
    swapPendingContent();

    if (stopRequested.exchange (false) && params.killOnStop)
        for (auto& v : voices)
            if (v.active && ! v.preview) v.fadeStep = 1.0 / std::max (1.0, fs * 0.01);

    if (SampleBuffer* p = previewPending.exchange (nullptr))
    {
        for (auto& v : voices) if (v.preview) v.active = false;
        Voice* v = allocateVoice (-1);
        *v = Voice {};
        v->sb = p; v->layer = -1; v->preview = true;
        v->inc = p->sampleRate / fs; v->pos = 0; v->end = p->length();
        v->start = position; v->gl = v->gr = 0.8f; v->active = true; v->age = ++voiceCounter;
    }

    // ---- detection input ----------------------------------------------------------
    float peakIn = 0.f;
    for (int i = 0; i < n; ++i)
    {
        const float l = (float) io[0][i];
        const float r = numChannels > 1 ? (float) io[1][i] : l;
        float m;
        switch (params.input)
        {
            case InputSource::Left: m = l; break;
            case InputSource::Right: m = r; break;
            default: m = 0.5f * (l + r); break;
        }
        mono[(size_t) i] = m;
        history[(size_t) ((position + i) & historyMask)] = m;
        peakIn = std::max (peakIn, std::max (std::abs (l), std::abs (r)));
    }
    meterIn.store (peakIn);

    hits.clear();
    if (params.detectionEnabled)
        detector.process (mono.data(), key, n, position, hits);

    for (const auto& h : hits)
    {
        HitEvent ev;
        ev.time = h.onset;
        ev.velocity = h.velocity;
        ev.peakDb = h.peakDb;
        ev.reject = (uint8_t) h.reject;
        if (h.reject == HitReject::None)
        {
            const int64_t onsetOut = h.onset + latency;
            startVoices (onsetOut, h.velocity, &ev);
            if (gateCount < (int) gateOpens.size()) gateOpens[(size_t) gateCount++] = onsetOut;
            if (blockHits.size() < blockHits.capacity()) blockHits.push_back ({ h.onset, h.velocity });
            for (auto& c : captures)
                if (c.state.load (std::memory_order_acquire) == 0)
                {
                    c.start = h.onset - capturePre;
                    c.state.store (1, std::memory_order_release);
                    break;
                }
        }
        hitEvents.push (ev);
    }

    for (int t = 0; t < numTriggers; ++t)
    {
        const int off = triggers[t].offset - triggerBase;
        if (off < 0 || off >= n) continue;
        HitEvent ev;
        ev.time = position + off;
        ev.velocity = triggers[t].velocity;
        ev.peakDb = (float) gainToDb (triggers[t].velocity);
        ev.fromMidi = true;
        const int64_t onsetOut = position + off + latency;
        startVoices (onsetOut, triggers[t].velocity, &ev);
        if (gateCount < (int) gateOpens.size()) gateOpens[(size_t) gateCount++] = onsetOut;
        hitEvents.push (ev);
    }

    // ---- render replacement -------------------------------------------------------
    renderVoices (position, n);

    // width + pan of the replacement bus
    const double width = std::clamp (params.mix.width, 0.0, 2.0);
    const double pan = std::clamp (params.mix.pan, -1.0, 1.0);
    const float panL = (float) std::min (1.0, 1.0 - pan), panR = (float) std::min (1.0, 1.0 + pan);
    for (int i = 0; i < n; ++i)
    {
        const float m = 0.5f * (wetL[(size_t) i] + wetR[(size_t) i]);
        const float s = 0.5f * (wetL[(size_t) i] - wetR[(size_t) i]) * (float) width;
        wetL[(size_t) i] = (m + s) * panL;
        wetR[(size_t) i] = (m - s) * panR;
    }

    // ---- mix ---------------------------------------------------------------------------
    const auto& mp = params.mix;
    const double dryG = dbToGain (mp.originalDb) * std::min (1.0, 2.0 * (1.0 - std::clamp (mp.mix, 0.0, 1.0)));
    const double wetG = dbToGain (mp.replacementDb) * std::min (1.0, 2.0 * std::clamp (mp.mix, 0.0, 1.0));
    const double outG = dbToGain (mp.outputDb);
    if (! gainsInitialised) { lastDryG = dryG; lastWetG = wetG; lastOutG = outG; gainsInitialised = true; }

    const double gateFloor = dbToGain (mp.gateFloorDb);
    const double gateAtt = onePoleCoeff (fs, 0.3);
    const double gateRel = onePoleCoeff (fs, std::max (1.0, mp.gateReleaseMs));
    const int64_t gateHold = (int64_t) (mp.gateHoldMs * 0.001 * fs);
    const int64_t gateEarly = (int64_t) (0.001 * fs);

    float peakOut = 0.f;
    for (int i = 0; i < n; ++i)
    {
        const int64_t t = position + i; // output timeline
        double gate = 1.0;
        if (mp.gateOriginal)
        {
            for (int g = 0; g < gateCount;)
            {
                if (t >= gateOpens[(size_t) g] - gateEarly)
                {
                    gateHoldUntil = std::max (gateHoldUntil, gateOpens[(size_t) g] + gateHold);
                    gateOpens[(size_t) g] = gateOpens[(size_t) --gateCount];
                }
                else ++g;
            }
            const double target = t <= gateHoldUntil ? 1.0 : gateFloor;
            gateGain = target + (target > gateGain ? gateAtt : gateRel) * (gateGain - target);
            gate = gateGain;
        }

        const double fr = (double) (i + 1) / n;
        const double dg = lastDryG + (dryG - lastDryG) * fr;
        const double wg = lastWetG + (wetG - lastWetG) * fr;
        const double og = lastOutG + (outG - lastOutG) * fr;

        for (int c = 0; c < numChannels; ++c)
        {
            auto& d = delay[(size_t) c];
            const float in = (float) io[c][i];
            d[(size_t) delayWrite] = in;
            int rd = delayWrite - latency;
            if (rd < 0) rd += delaySize;
            const double dry = d[(size_t) rd] * gate;
            double wet;
            if (numChannels == 1) wet = 0.5 * (wetL[(size_t) i] + wetR[(size_t) i]);
            else wet = c == 0 ? wetL[(size_t) i] : wetR[(size_t) i];
            const double prev = numChannels == 1 ? 0.5 * (prevL[(size_t) i] + prevR[(size_t) i]) : (c == 0 ? prevL[(size_t) i] : prevR[(size_t) i]);
            const double y = (dry * dg + wet * wg) * og + prev;
            io[c][i] = (Sample) y;
            peakOut = std::max (peakOut, (float) std::abs (y));
        }
        if (++delayWrite >= delaySize) delayWrite = 0;
        if (! mp.gateOriginal) gateGain = 1.0;
    }
    if (gateCount > 0 && ! mp.gateOriginal) gateCount = 0;
    lastDryG = dryG; lastWetG = wetG; lastOutG = outG;
    meterOut.store (peakOut);

    // ---- display feed ---------------------------------------------------------------
    const float envDb = detector.getEnvelopeDb(), thrDb = detector.getThresholdDb();
    for (int i = 0; i < n; ++i)
    {
        const float m = mono[(size_t) i];
        if (accCount == 0) { acc.minV = acc.maxV = m; acc.start = position + i; }
        acc.minV = std::min (acc.minV, m);
        acc.maxV = std::max (acc.maxV, m);
        if (++accCount >= kDisplayDecimation)
        {
            acc.envDb = envDb; acc.thrDb = thrDb;
            display.push (acc);
            accCount = 0;
        }
    }

    position += n;
    serviceCaptures();
}

template void ReplacerEngine::process<float> (float* const*, int, int, const float*, const Trigger*, int);
template void ReplacerEngine::process<double> (double* const*, int, int, const float*, const Trigger*, int);

} // namespace dre
