// RBJ biquad filters, Direct Form I in double precision (stable at low corner
// frequencies used for kick focus filters).
#pragma once

#include <cmath>

namespace dre
{

constexpr double kPi = 3.14159265358979323846;

struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    double x1 = 0, x2 = 0, y1 = 0, y2 = 0;

    void reset() noexcept { x1 = x2 = y1 = y2 = 0; }

    void setIdentity() noexcept { b0 = 1; b1 = b2 = a1 = a2 = 0; }

    void setHighPass (double fs, double f, double q = 0.70710678) noexcept
    {
        f = clampFreq (fs, f);
        const double w = 2 * kPi * f / fs, c = std::cos (w), al = std::sin (w) / (2 * q);
        set ((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al);
    }

    void setLowPass (double fs, double f, double q = 0.70710678) noexcept
    {
        f = clampFreq (fs, f);
        const double w = 2 * kPi * f / fs, c = std::cos (w), al = std::sin (w) / (2 * q);
        set ((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + al, -2 * c, 1 - al);
    }

    void setBandPass (double fs, double f, double q) noexcept
    {
        f = clampFreq (fs, f);
        const double w = 2 * kPi * f / fs, c = std::cos (w), al = std::sin (w) / (2 * q);
        set (al, 0, -al, 1 + al, -2 * c, 1 - al);
    }

    void setPeak (double fs, double f, double q, double gainDb) noexcept
    {
        f = clampFreq (fs, f);
        const double A = std::pow (10.0, gainDb / 40.0);
        const double w = 2 * kPi * f / fs, c = std::cos (w), al = std::sin (w) / (2 * q);
        set (1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A);
    }

    inline double process (double x) noexcept
    {
        const double y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1; x1 = x; y2 = y1; y1 = y;
        return y;
    }

private:
    static double clampFreq (double fs, double f) noexcept
    {
        if (f < 5.0) f = 5.0;
        if (f > fs * 0.45) f = fs * 0.45;
        return f;
    }

    void set (double nb0, double nb1, double nb2, double na0, double na1, double na2) noexcept
    {
        b0 = nb0 / na0; b1 = nb1 / na0; b2 = nb2 / na0; a1 = na1 / na0; a2 = na2 / na0;
    }
};

// 24 dB/oct (two cascaded Butterworth-Q sections) band limiter.
struct BandFocus
{
    Biquad hp1, hp2, lp1, lp2;
    bool hpOn = true, lpOn = true;

    void set (double fs, double hpHz, double lpHz) noexcept
    {
        hpOn = hpHz > 10.0;
        lpOn = lpHz < fs * 0.45 && lpHz < 20000.0;
        hp1.setHighPass (fs, hpHz, 0.5411961); hp2.setHighPass (fs, hpHz, 1.3065630);
        lp1.setLowPass (fs, lpHz, 0.5411961);  lp2.setLowPass (fs, lpHz, 1.3065630);
    }

    void reset() noexcept { hp1.reset(); hp2.reset(); lp1.reset(); lp2.reset(); }

    inline double process (double x) noexcept
    {
        if (hpOn) x = hp2.process (hp1.process (x));
        if (lpOn) x = lp2.process (lp1.process (x));
        return x;
    }
};

inline double dbToGain (double db) noexcept { return db <= -144.0 ? 0.0 : std::pow (10.0, db / 20.0); }
inline double gainToDb (double g) noexcept { return g <= 1.0e-8 ? -160.0 : 20.0 * std::log10 (g); }

// One-pole coefficient so that the response reaches 1 - 1/e after `ms`.
inline double onePoleCoeff (double fs, double ms) noexcept
{
    if (ms <= 0.0) return 0.0;
    return std::exp (-1.0 / (fs * ms * 0.001));
}

} // namespace dre
