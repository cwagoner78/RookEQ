#pragma once

#include <cmath>
#include <complex>

namespace rookeq
{

// Coefficients are normalised to a0 = 1.
struct Biquad
{
    double b0 = 1.0, b1 = 0.0, b2 = 0.0;
    double a1 = 0.0, a2 = 0.0;

    double z1 = 0.0, z2 = 0.0;

    void reset() noexcept { z1 = z2 = 0.0; }

    inline double processSample (double x) noexcept
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        // Negating the range test also rejects NaN.
        if (! (std::fabs (z1) > 1e-25 && std::fabs (z1) < 1e30)) z1 = 0.0;
        if (! (std::fabs (z2) > 1e-25 && std::fabs (z2) < 1e30)) z2 = 0.0;
        return y;
    }

    double magnitudeSquared (double c1, double c2, double s1, double s2) const noexcept
    {
        const double br = b0 + b1 * c1 + b2 * c2;
        const double bi = b1 * s1 + b2 * s2;
        const double ar = 1.0 + a1 * c1 + a2 * c2;
        const double ai = a1 * s1 + a2 * s2;
        const double den = ar * ar + ai * ai;
        return den > 1e-300 ? (br * br + bi * bi) / den : 0.0;
    }

    std::complex<double> response (double w) const
    {
        const std::complex<double> z1i = std::polar (1.0, -w);
        const std::complex<double> z2i = z1i * z1i;
        return (b0 + b1 * z1i + b2 * z2i) / (1.0 + a1 * z1i + a2 * z2i);
    }
};

}
