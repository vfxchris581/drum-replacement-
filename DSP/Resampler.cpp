#include "Resampler.h"
#include "Biquad.h"

#include <algorithm>
#include <cmath>

namespace dre
{

static double besselI0 (double x)
{
    double sum = 1, term = 1;
    for (int k = 1; k < 30; ++k)
    {
        term *= (x / (2 * k)) * (x / (2 * k));
        sum += term;
        if (term < 1e-12 * sum) break;
    }
    return sum;
}

std::vector<float> resample (const std::vector<float>& in, double fromRate, double toRate)
{
    if (in.empty() || fromRate <= 0 || toRate <= 0 || std::abs (fromRate - toRate) < 1e-6)
        return in;

    const double ratio = toRate / fromRate;          // output samples per input sample
    const double cutoff = std::min (1.0, ratio) * 0.97; // normalised to input Nyquist
    const int zeros = 32;
    const double halfWidth = zeros / cutoff;          // in input samples
    const double beta = 9.0;
    const double i0b = besselI0 (beta);

    // Tabulate the kernel for speed.
    const int tableRes = 512;
    const int tableSize = (int) std::ceil (halfWidth * tableRes) + 2;
    std::vector<double> table ((size_t) tableSize);
    for (int i = 0; i < tableSize; ++i)
    {
        const double t = (double) i / tableRes;
        const double x = t * cutoff;
        const double sinc = t == 0 ? 1.0 : std::sin (kPi * x) / (kPi * x);
        const double r = t / halfWidth;
        const double win = r >= 1.0 ? 0.0 : besselI0 (beta * std::sqrt (1 - r * r)) / i0b;
        table[(size_t) i] = cutoff * sinc * win;
    }
    auto kernel = [&] (double t)
    {
        t = std::abs (t) * tableRes;
        const int i = (int) t;
        if (i + 1 >= tableSize) return 0.0;
        const double f = t - i;
        return table[(size_t) i] + f * (table[(size_t) i + 1] - table[(size_t) i]);
    };

    const size_t outLen = (size_t) std::floor ((double) in.size() * ratio);
    std::vector<float> out (outLen);
    const long long n = (long long) in.size();
    for (size_t o = 0; o < outLen; ++o)
    {
        const double centre = (double) o / ratio;
        const long long lo = std::max (0LL, (long long) std::ceil (centre - halfWidth));
        const long long hi = std::min (n - 1, (long long) std::floor (centre + halfWidth));
        double acc = 0;
        for (long long i = lo; i <= hi; ++i)
            acc += in[(size_t) i] * kernel (centre - (double) i);
        out[o] = (float) acc;
    }
    return out;
}

} // namespace dre
