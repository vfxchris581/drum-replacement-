#include "Analysis.h"
#include "../DSP/Biquad.h"

#include <algorithm>
#include <cmath>

namespace dre
{

static std::vector<double> lowpassed (const std::vector<float>& x, double fs, double hz)
{
    Biquad a, b;
    a.setLowPass (fs, hz, 0.5411961);
    b.setLowPass (fs, hz, 1.3065630);
    std::vector<double> y (x.size());
    for (size_t i = 0; i < x.size(); ++i) y[i] = b.process (a.process (x[i]));
    return y;
}

PhaseResult alignPhase (const std::vector<std::vector<float>>& captures, int capturePre,
                        const SampleBuffer& s, double fs, double startMs,
                        double currentOffsetMs, bool currentInvert, double maxLagMs)
{
    PhaseResult res;
    if (captures.empty() || s.length() == 0) return res;

    const int maxLag = std::max (1, (int) std::lround (maxLagMs * 0.001 * fs));
    const double ratio = s.sampleRate / fs;
    const double startPos = s.onset + startMs * 0.001 * s.sampleRate;
    const int offset = (int) std::lround (currentOffsetMs * 0.001 * fs);
    const double pol = currentInvert ? -1.0 : 1.0;

    std::vector<double> corr ((size_t) (2 * maxLag + 1), 0.0);
    double sumNorm = 0;
    int used = 0;

    for (const auto& cap : captures)
    {
        const int n = (int) cap.size();
        if (n <= capturePre + 2 * maxLag) continue;

        // The replacement exactly as the engine would play it for this hit.
        std::vector<float> rep ((size_t) n, 0.f);
        for (int i = 0; i < n; ++i)
        {
            const double t = (double) (i - capturePre - offset);
            if (t < 0) continue;
            const double p = startPos + t * ratio;
            const int k = (int) p;
            if (k + 1 >= s.length()) break;
            const double f = p - k;
            rep[(size_t) i] = (float) (pol * (s.left[(size_t) k] * (1 - f) + s.left[(size_t) k + 1] * f));
        }

        // Phase coherence matters most in the low end; band-limit both alike.
        const auto o = lowpassed (cap, fs, 1200.0);
        const auto r = lowpassed (rep, fs, 1200.0);
        double eo = 0, er = 0;
        for (int i = 0; i < n; ++i) { eo += o[(size_t) i] * o[(size_t) i]; er += r[(size_t) i] * r[(size_t) i]; }
        if (eo <= 1e-12 || er <= 1e-12) continue;
        const double norm = std::sqrt (eo * er);

        for (int lag = -maxLag; lag <= maxLag; ++lag)
        {
            // positive lag: delay the replacement by `lag` samples
            double acc = 0;
            for (int i = 0; i < n; ++i)
            {
                const int j = i - lag;
                if (j < 0 || j >= n) continue;
                acc += o[(size_t) i] * r[(size_t) j];
            }
            corr[(size_t) (lag + maxLag)] += acc / norm;
        }
        sumNorm += 1.0;
        ++used;
    }
    if (used == 0) return res;

    int best = 0;
    double bestAbs = -1;
    for (int i = 0; i < (int) corr.size(); ++i)
        if (std::abs (corr[(size_t) i]) > bestAbs) { bestAbs = std::abs (corr[(size_t) i]); best = i; }

    res.valid = true;
    res.offsetMs = (double) (best - maxLag) * 1000.0 / fs;
    res.flipPolarity = corr[(size_t) best] < 0;
    res.correlation = bestAbs / sumNorm;
    return res;
}

FocusResult learnFocus (const std::vector<std::vector<float>>& captures, double fs)
{
    FocusResult res;
    if (captures.empty()) return res;

    // 1/6-octave Goertzel analysis 30 Hz .. 14 kHz, Hann windowed.
    std::vector<double> freqs;
    for (double f = 30.0; f < std::min (14000.0, fs * 0.45); f *= std::pow (2.0, 1.0 / 6.0)) freqs.push_back (f);
    std::vector<double> power (freqs.size(), 0.0);

    for (const auto& cap : captures)
    {
        const int n = (int) cap.size();
        if (n < 64) continue;
        for (size_t b = 0; b < freqs.size(); ++b)
        {
            const double w = 2 * kPi * freqs[b] / fs, c = 2 * std::cos (w);
            double s1 = 0, s2 = 0;
            for (int i = 0; i < n; ++i)
            {
                const double win = 0.5 - 0.5 * std::cos (2 * kPi * i / (n - 1));
                const double s0 = cap[(size_t) i] * win + c * s1 - s2;
                s2 = s1; s1 = s0;
            }
            power[b] += s1 * s1 + s2 * s2 - c * s1 * s2;
        }
    }

    double total = 0;
    for (double p : power) total += p;
    if (total <= 1e-12) return res;

    // central 70 % of the energy defines the focus band
    double cum = 0;
    size_t lo = 0, hi = freqs.size() - 1, peak = 0;
    bool loSet = false;
    for (size_t b = 0; b < freqs.size(); ++b)
    {
        if (power[b] > power[peak]) peak = b;
        cum += power[b];
        if (! loSet && cum >= total * 0.15) { lo = b; loSet = true; }
        if (cum >= total * 0.85) { hi = b; break; }
    }
    res.valid = true;
    res.centreHz = freqs[peak];
    res.hpHz = std::clamp (freqs[lo] * 0.7, 20.0, 2000.0);
    res.lpHz = std::clamp (freqs[hi] * 1.4, res.hpHz * 3.0, 20000.0);
    return res;
}

VelocityResult learnVelocity (const std::vector<float>& peaks)
{
    VelocityResult r;
    if (peaks.size() < 3) return r;
    const float mx = *std::max_element (peaks.begin(), peaks.end());
    const float mn = *std::min_element (peaks.begin(), peaks.end());
    r.valid = true;
    r.ceilingDb = mx + 1.0;
    r.rangeDb = std::clamp ((double) (mx - mn) + 8.0, 12.0, 60.0);
    return r;
}

} // namespace dre
