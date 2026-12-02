#include "HitDetector.h"

#include <algorithm>
#include <cmath>

namespace dre
{

void HitDetector::prepare (double sampleRate)
{
    fs = sampleRate > 0 ? sampleRate : 44100.0;
    const int need = (int) std::ceil (fs * (kLookaheadMs + kMaxPeakWindowMs + 12.0) * 0.001) + 8;
    int size = 1;
    while (size < need) size <<= 1;
    rawRing.assign ((size_t) size, 0.f);
    envRing.assign ((size_t) size, 0.f);
    attRing.assign ((size_t) size, 0.f);
    keyRing.assign ((size_t) size, 0.f);
    ringMask = size - 1;
    updateCoefficients();
    reset();
}

void HitDetector::reset()
{
    hp20.reset(); keyHp20.reset(); hf1.reset(); hf2.reset(); focus.reset();
    prevBand = fastEnv = slowEnv = rawEnv = hitThr = 0;
    noiseFloor = 0;
    measuring = false;
    lastOnset = -((int64_t) 1 << 40);
    avgPeakDb = -160.0; avgPeakTime = 0;
    std::fill (rawRing.begin(), rawRing.end(), 0.f);
    std::fill (envRing.begin(), envRing.end(), 0.f);
    std::fill (attRing.begin(), attRing.end(), 0.f);
    std::fill (keyRing.begin(), keyRing.end(), 0.f);
    att1.reset(); att2.reset(); attEnv = 0;
    recentMax = 0; holdLeft = 0;
}

void HitDetector::setSettings (const DetectorSettings& s)
{
    const bool filtersChanged = s.focusHpHz != st.focusHpHz || s.focusLpHz != st.focusLpHz;
    st = s;
    if (filtersChanged) focus.set (fs, st.focusHpHz, st.focusLpHz);
    updateCoefficients();
}

void HitDetector::updateCoefficients()
{
    hp20.setHighPass (fs, 20.0);
    keyHp20.setHighPass (fs, 20.0);
    hf1.setHighPass (fs, 7000.0, 0.5411961);
    hf2.setHighPass (fs, 7000.0, 1.3065630);
    att1.setHighPass (fs, 700.0, 0.5411961);
    att2.setHighPass (fs, 700.0, 1.3065630);
    focus.set (fs, st.focusHpHz, st.focusLpHz);

    // Fast envelope release scales with the lowest frequency in the focus band
    // so a 50 Hz kick does not ripple below the threshold between half-cycles.
    const double fastMs = std::clamp (500.0 / std::max (st.focusHpHz, 40.0), 5.0, 15.0);
    fastRel = onePoleCoeff (fs, fastMs);
    slowAtt = onePoleCoeff (fs, 15.0);
    slowRel = onePoleCoeff (fs, 120.0);
    rawRel = onePoleCoeff (fs, 0.7);
    nfRise = std::pow (10.0, 6.0 / 20.0 / fs); // +6 dB per second
    nfFall = onePoleCoeff (fs, 20.0);

    const double prot = std::clamp (st.retriggerProtect, 0.0, 1.0);
    hitThrDecay = onePoleCoeff (fs, 10.0 + prot * 100.0);

    const double sens = std::clamp (st.sensitivity, 0.0, 1.0);
    ratioReq = dbToGain (0.5 + (1.0 - sens) * 9.0);
    absThr = dbToGain (st.thresholdDb);
    adaptMargin = st.adaptive <= 0.0 ? 0.0 : dbToGain (3.0 + std::clamp (st.adaptive, 0.0, 1.0) * 15.0);
    emph = std::clamp (st.transientEmphasis, 0.0, 1.0);
    {
        // normalise the first difference to unity gain at the focus band centre,
        // so emphasis tilts the spectrum instead of changing the level
        const double fc = std::sqrt (std::max (st.focusHpHz, 20.0) * std::min (st.focusLpHz, fs * 0.45));
        emphNorm = 1.0 / std::max (1e-4, 2.0 * std::sin (kPi * fc / fs));
    }

    // Rise test: compare the envelope with its own maximum over the window
    // [now - gap - hold, now - gap]. The gap keeps the rising edge itself out;
    // the hold spans at least one period of the lowest focus frequency.
    // gap >= a quarter period of the lowest focus frequency (a kick needs ~6 ms to rise)
    gapSamples = std::max (1, (int) std::lround (fs * std::clamp (std::max (250.0 / std::max (st.focusHpHz, 20.0), st.peakWindowMs), 1.0, 8.0) * 0.001));
    holdSamples = std::max (1, (int) std::lround (fs * std::max (12.0, 1000.0 / std::max (st.focusHpHz, 20.0)) * 0.001));
    recentRel = onePoleCoeff (fs, 3.0);

    keyLookback = (int) std::lround (fs * 0.015);
    // the onset can precede the crossing by up to the rise gap (plus margin)
    backtrackSamples = std::min ((int) rawRing.size() / 2, gapSamples + (int) std::lround (fs * 0.002));

    retriggerSamples = std::max (1, (int) std::lround (fs * std::max (st.retriggerMs, 1.0) * 0.001));
    windowSamples = std::max (1, (int) std::lround (fs * std::clamp (st.peakWindowMs, 0.25, kMaxPeakWindowMs) * 0.001));

}

float HitDetector::mapVelocity (double peakDb, const DetectorSettings& s) noexcept
{
    const double range = std::max (s.velRangeDb, 1.0);
    double v = (peakDb - (s.velCeilingDb - range)) / range;
    v = std::clamp (v, 0.0, 1.0);
    const double expo = std::pow (3.0, -std::clamp (s.velCurve, -1.0, 1.0));
    v = std::pow (v, expo);
    return (float) std::clamp (v, 0.004, 1.0);
}

void HitDetector::finalizeHit (std::vector<Hit>& out)
{
    measuring = false;

    Hit h;
    h.peakDb = (float) gainToDb (bandPeak);
    h.velocity = mapVelocity (h.peakDb, st);

    // ---- classification ------------------------------------------------------
    h.bandShareDb = (float) (gainToDb (bandPeak) - gainToDb (rawPeakBody));
    h.hfRatioDb = (float) (gainToDb (hfPeak) - gainToDb (bandPeak));
    if (st.keyConnected)
    {
        // the key drum may have started before our crossing: look back over the
        // whole onset search range in both mics
        float k = (float) keyPeak, m = (float) rawPeakBody;
        for (int64_t i = crossIndex - backtrackSamples; i <= idx; ++i)
            m = std::max (m, rawRing[(size_t) (i & ringMask)]);
        // key: 15 ms further back - a low drum in the key mic can peak well
        // before the bleed builds up into a crossing in this mic
        const int64_t keyFrom = std::max (crossIndex - backtrackSamples - keyLookback, idx - (int64_t) ringMask + 1);
        for (int64_t i = keyFrom; i <= idx; ++i)
            k = std::max (k, keyRing[(size_t) (i & ringMask)]);
        h.keyRatioDb = (float) (gainToDb (k) - gainToDb (m));
    }

    if (st.cymbalReject > 0.0)
    {
        // A drum hit has most of its energy in the focus band; cymbals/hats leaking
        // into the mic have far more energy above 7 kHz relative to the band.
        const double limitDb = 18.0 - std::clamp (st.cymbalReject, 0.0, 1.0) * 30.0;
        if (h.hfRatioDb > limitDb)
            h.reject = HitReject::Cymbal;
    }
    if (h.reject == HitReject::None && st.bleedReject > 0.0)
    {
        const double b = std::clamp (st.bleedReject, 0.0, 1.0);
        // Isolation without sidechain: another drum bleeding into this mic puts
        // most of its energy outside this drum's focus band.
        if (h.bandShareDb < -(30.0 - b * 24.0))
            h.reject = HitReject::OutOfBand;
        // Sidechain isolation: the hit belongs to the key drum when the key mic is
        // much louder than this mic for the same event.
        else if (st.keyConnected && h.keyRatioDb > 24.0 - b * 30.0)
            h.reject = HitReject::Bleed;
    }

    // Adaptive level rule: reject hits far below the running level of recent hits
    // (bleed from other drums). The reference decays 6 dB/s so a player who gets
    // quieter is followed rather than locked out.
    if (h.reject == HitReject::None && st.adaptive > 0.0)
    {
        const double ref = avgPeakDb - 6.0 * (double) (crossIndex - avgPeakTime) / fs;
        const double drop = 48.0 - std::clamp (st.adaptive, 0.0, 1.0) * 36.0;
        if (h.peakDb < ref - drop)
            h.reject = HitReject::BelowAdaptive;
    }

    // ---- onset refinement ----------------------------------------------------------
    // Use the attack envelope (HP 700 Hz): low-frequency tails of previous hits are
    // absent there, so the start of the new hit is sharp. Fall back to the broadband
    // envelope for hits without attack content (sub kicks, mallets).
    const int64_t earliest = crossIndex - backtrackSamples;
    float attPk = 0.f, rawPk = 0.f;
    for (int64_t i = earliest; i <= idx; ++i)
    {
        attPk = std::max (attPk, attRing[(size_t) (i & ringMask)]);
        rawPk = std::max (rawPk, rawRing[(size_t) (i & ringMask)]);
    }
    const std::vector<float>& ring = attPk > rawPk * 0.03f ? attRing : rawRing;
    int64_t peakAt = crossIndex;
    float pk = 0.f;
    for (int64_t i = earliest; i <= idx; ++i)
    {
        const float v = ring[(size_t) (i & ringMask)];
        if (v > pk) { pk = v; peakAt = i; }
    }
    // pre-hit level = minimum just before the search window's first rise
    float pre = pk;
    for (int64_t i = earliest; i < peakAt; ++i) pre = std::min (pre, ring[(size_t) (i & ringMask)]);
    const float level = pre + (pk - pre) * 0.1f;
    int64_t onset = peakAt;
    while (onset > earliest && ring[(size_t) ((onset - 1) & ringMask)] > level)
        --onset;
    onset += (int64_t) std::lround (st.timingOffsetMs * 0.001 * fs);
    h.onset = onset;

    if (out.size() < out.capacity())
        out.push_back (h);

    if (h.reject == HitReject::None)
    {
        const double ref = avgPeakDb - 6.0 * (double) (crossIndex - avgPeakTime) / fs;
        avgPeakDb = ref < -150.0 ? h.peakDb : std::max ((double) h.peakDb, ref * 0.75 + h.peakDb * 0.25);
        avgPeakTime = crossIndex;
        const double prot = std::clamp (st.retriggerProtect, 0.0, 1.0);
        hitThr = std::max (hitThr, fastEnv * dbToGain (-36.0 + prot * 36.0));
        lastOnset = crossIndex;
    }
}

void HitDetector::process (const float* in, const float* key, int n, int64_t start, std::vector<Hit>& out)
{
    idx = start;
    double thr = std::max (absThr, std::max (hitThr, noiseFloor * adaptMargin));

    for (int s = 0; s < n; ++s, ++idx)
    {
        const double x = hp20.process ((double) in[s]);
        const double band = focus.process (x);
        const double hf = hf2.process (hf1.process (x));
        const double k = key != nullptr ? keyHp20.process ((double) key[s]) : 0.0;
        keyRing[(size_t) (idx & ringMask)] = (float) std::abs (k);

        // transient emphasis: blend in the (normalised) first difference
        const double d = (band - prevBand) * emphNorm;
        prevBand = band;
        const double det = std::abs ((1.0 - emph) * band + emph * d);

        fastEnv = det > fastEnv ? det : det + fastRel * (fastEnv - det);
        // slow envelope follows the (peak) fast envelope, so noise crest factor
        // does not look like a transient: only genuinely new energy does.
        slowEnv = fastEnv + (fastEnv > slowEnv ? slowAtt : slowRel) * (slowEnv - fastEnv);

        envRing[(size_t) (idx & ringMask)] = (float) fastEnv;
        {
            const double past = envRing[(size_t) ((idx - gapSamples) & ringMask)];
            if (past >= recentMax) { recentMax = past; holdLeft = holdSamples; }
            else if (holdLeft > 0) --holdLeft;
            else recentMax = past + recentRel * (recentMax - past);
        }

        const double ax = std::abs (x);
        rawEnv = ax > rawEnv ? ax : ax + rawRel * (rawEnv - ax);
        rawRing[(size_t) (idx & ringMask)] = (float) rawEnv;
        const double aa = std::abs (att2.process (att1.process (x)));
        attEnv = aa > attEnv ? aa : aa + rawRel * (attEnv - aa);
        attRing[(size_t) (idx & ringMask)] = (float) attEnv;

        hitThr *= hitThrDecay;

        if (! measuring)
        {
            // Noise floor = minimum tracker: falls with the envelope, rises at a
            // fixed slow rate (~6 dB/s) so busy playing does not lift it into the hits.
            if (fastEnv < noiseFloor) noiseFloor = fastEnv + nfFall * (noiseFloor - fastEnv);
            else noiseFloor = std::min (fastEnv, std::max (noiseFloor, 1.0e-7) * nfRise);

            thr = std::max (absThr, std::max (hitThr, noiseFloor * adaptMargin));
            if (fastEnv > thr
                && fastEnv > recentMax * ratioReq
                && idx - lastOnset >= retriggerSamples)
            {
                measuring = true;
                crossIndex = idx;
                measureLeft = windowSamples;
                bandPeak = std::abs (band);
                hfPeak = std::abs (hf);
                keyPeak = std::abs (k);
                rawPeakBody = ax;
                // stops the same rising edge from re-crossing if the hit is rejected
                lastOnset = idx;
            }
        }
        else
        {
            bandPeak = std::max (bandPeak, std::abs (band));
            hfPeak = std::max (hfPeak, std::abs (hf));
            keyPeak = std::max (keyPeak, std::abs (k));
            rawPeakBody = std::max (rawPeakBody, ax);
            if (--measureLeft <= 0)
                finalizeHit (out);
        }
    }

    lastEnv = fastEnv;
    lastThr = thr;
}

} // namespace dre
