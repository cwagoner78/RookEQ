#pragma once

#include <algorithm>
#include <atomic>
#include <array>
#include <cmath>
#include <vector>

#include "Band.h"
#include "Biquad.h"

namespace rookeq
{
namespace design
{
inline constexpr double pi = 3.14159265358979323846;
inline constexpr double qConventionScale = 0.7071067811865476;   // 1/sqrt(2), excluding shelves
inline constexpr double blendTemperature = 0.1;
inline constexpr double shelfFadeFrom = 0.05;
inline constexpr double shelfFadeTo   = 0.20;
inline constexpr double shelfAngleFadeFrom = 0.95;

inline double dbToGain (double db) { return std::pow (10.0, db / 20.0); }

inline double angularFrequency (double f0, double sampleRate) noexcept
{
    return 2.0 * pi * std::clamp (f0, 1.0, 0.49 * sampleRate) / sampleRate;
}

// Counts rejected candidates even when another design succeeds.
inline std::atomic<long long>& rejectionCount()
{
    static std::atomic<long long> n { 0 };
    return n;
}

enum class Fallback { bellOrfanidisUnavailable, bellMatchedUnavailable, bellRbjOnly,
                      bellBlendFallback, shelfHandover, shelfGuardFallback, count };

inline std::atomic<long long>& fallbackCount (Fallback reason)
{
    static std::array<std::atomic<long long>, size_t (Fallback::count)> counts {};
    return counts[size_t (reason)];
}

inline bool usable (const Biquad& bq)
{
    const double c[5] = { bq.b0, bq.b1, bq.b2, bq.a1, bq.a2 };
    for (double v : c)
        if (! std::isfinite (v))
            return false;
    return std::abs (bq.a2) < 1.0 && std::abs (bq.a1) < 1.0 + bq.a2;
}

inline Biquad sanitize (const Biquad& bq)
{
    if (usable (bq))
        return bq;
    rejectionCount().fetch_add (1, std::memory_order_relaxed);
    return Biquad {};
}

inline double analogBellDb (double f, double f0, double gainDb, double q)
{
    const double A = std::pow (10.0, gainDb / 40.0);
    const double r = f / f0;
    const double re = 1.0 - r * r;
    const double numIm = r * A / q;
    const double denIm = r / (A * q);
    const double num = std::sqrt (re * re + numIm * numIm);
    const double den = std::sqrt (re * re + denIm * denIm);
    return 20.0 * std::log10 (num / den);
}

inline double analogShelfDb (double f, double f0, double gainDb, double q, bool high)
{
    const double A = std::pow (10.0, gainDb / 40.0);
    const double r = f / f0;
    const double k = std::sqrt (A) / std::max (q, 1.0e-4);
    const double rr = r * r;
    const double im = k * r;
    const double gainSide = 1.0 - A * rr;
    const double unitSide = A - rr;
    const double gs = std::sqrt (gainSide * gainSide + im * im);
    const double us = std::sqrt (unitSide * unitSide + im * im);
    return 20.0 * std::log10 (high ? A * gs / us : A * us / gs);
}

inline double polyMagSq (double c0, double c1, double c2, double phi)
{
    const double sum = c0 + c1 + c2;
    return sum * sum - 4.0 * (c0 * c1 + 4.0 * c0 * c2 + c1 * c2) * phi
         + 16.0 * c0 * c2 * phi * phi;
}

inline Biquad rbjPeaking (double f0, double gainDb, double q, double sampleRate)
{
    const double A = std::pow (10.0, gainDb / 40.0);
    const double w0 = angularFrequency (f0, sampleRate);
    const double alpha = std::sin (w0) / (2.0 * std::max (q, 1.0e-4));
    const double a0 = 1.0 + alpha / A;
    Biquad bq;
    bq.b0 = (1.0 + alpha * A) / a0;
    bq.b1 = (-2.0 * std::cos (w0)) / a0;
    bq.b2 = (1.0 - alpha * A) / a0;
    bq.a1 = (-2.0 * std::cos (w0)) / a0;
    bq.a2 = (1.0 - alpha / A) / a0;
    return sanitize (bq);
}

inline bool matchedPeaking (double f0, double gainDb, double q, double sampleRate, Biquad& out)
{
    if (std::abs (gainDb) < 1.0e-9)
    {
        out = Biquad {};
        return true;
    }

    // The matched design assumes a boost. Invert it for cuts.
    if (gainDb < 0.0)
    {
        Biquad up;
        if (! matchedPeaking (f0, -gainDb, q, sampleRate, up) || std::abs (up.b0) < 1.0e-300)
            return false;
        Biquad inv;
        inv.b0 = 1.0 / up.b0;
        inv.b1 = up.a1 / up.b0;
        inv.b2 = up.a2 / up.b0;
        inv.a1 = up.b1 / up.b0;
        inv.a2 = up.b2 / up.b0;
        if (! usable (inv))
            return false;
        out = inv;
        return true;
    }

    const double nyq = 0.5 * sampleRate;
    const double w0  = angularFrequency (f0, sampleRate);
    const double qq  = std::max (q, 1.0e-4);
    const double A   = std::pow (10.0, gainDb / 40.0);

    const double zp = 1.0 / (2.0 * A * qq);
    const double e  = std::exp (-zp * w0);
    const double a1 = zp <= 1.0 ? -2.0 * e * std::cos  (w0 * std::sqrt (1.0 - zp * zp))
                                : -2.0 * e * std::cosh (w0 * std::sqrt (zp * zp - 1.0));
    const double a2 = e * e;

    const double dcSum = 1.0 + a1 + a2;
    const double W     = dcSum * dcSum;
    if (! (W > 1.0e-300))
        return false;

    const double sin0 = std::sin (w0 * 0.5);
    const double phi0 = sin0 * sin0;
    const double phiN = 1.0;
    const double det  = 64.0 * phiN * phi0 * (phiN - phi0);
    if (std::abs (det) < 1.0e-300)
        return false;

    const double Gf0 = dbToGain (gainDb);
    const double Gny = dbToGain (analogBellDb (nyq, f0, gainDb, qq));

    const double rhsN = polyMagSq (1.0, a1, a2, phiN) * Gny * Gny - W;
    const double rhs0 = polyMagSq (1.0, a1, a2, phi0) * Gf0 * Gf0 - W;
    const double X = (rhsN * 16.0 * phi0 * phi0 - 16.0 * phiN * phiN * rhs0) / det;
    const double Y = (-4.0 * phiN * rhs0 + 4.0 * phi0 * rhsN) / det;

    const double sW = std::sqrt (W);
    const double disc = W - 4.0 * (X - 4.0 * Y);
    if (! (disc >= 0.0))
        return false;
    const double b1 = 0.5 * (sW - std::sqrt (disc));
    const double s  = sW - b1;
    const double disc2 = s * s - 4.0 * Y;
    if (! (disc2 >= 0.0))
        return false;
    const double r = std::sqrt (disc2);

    Biquad bq;
    bq.b0 = 0.5 * (s + r);
    bq.b1 = b1;
    bq.b2 = 0.5 * (s - r);
    bq.a1 = a1;
    bq.a2 = a2;
    if (! usable (bq))
        return false;
    out = bq;
    return true;
}

inline bool orfanidisPeaking (double f0, double gainDb, double q, double sampleRate, Biquad& out)
{
    Biquad bq;
    if (std::abs (gainDb) < 1.0e-9)
    {
        out = bq;
        return true;
    }

    const double nyq = 0.5 * sampleRate;
    const double w0 = angularFrequency (f0, sampleRate);
    const double G0 = 1.0;
    const double G = dbToGain (gainDb);
    const double G1 = dbToGain (analogBellDb (nyq, f0, gainDb, q));
    const double GB = std::sqrt (G0 * G);
    const double Dw = w0 / std::max (q, 1.0e-4);

    const double F   = std::abs (G * G - GB * GB);
    const double G00 = std::abs (G * G - G0 * G0);
    const double F00 = std::abs (GB * GB - G0 * G0);
    const double G01 = std::abs (G * G - G0 * G1);
    const double G11 = std::abs (G * G - G1 * G1);
    const double F01 = std::abs (GB * GB - G0 * G1);
    const double F11 = std::abs (GB * GB - G1 * G1);

    if (F < 1.0e-30 || G00 < 1.0e-30)
        return false;

    const double W2 = std::sqrt (G11 / G00) * std::pow (std::tan (w0 * 0.5), 2.0);
    const double DW = (F11 > 1.0e-30 ? (1.0 + std::sqrt (F00 / F11) * W2)
                                     : (1.0 + W2)) * std::tan (Dw * 0.5);

    const double C = F11 * DW * DW - 2.0 * W2 * (F01 - std::sqrt (F00 * F11));
    const double D = 2.0 * W2 * (G01 - std::sqrt (G00 * G11));
    const double A = std::sqrt ((C + D) / F);
    const double B = std::sqrt ((G * G * C + GB * GB * D) / F);
    const double den = 1.0 + W2 + A;

    bq.b0 = (G1 + G0 * W2 + B) / den;
    bq.b1 = -2.0 * (G1 - G0 * W2) / den;
    bq.b2 = (G1 - B + G0 * W2) / den;
    bq.a1 = -2.0 * (1.0 - W2) / den;
    bq.a2 = (1.0 + W2 - A) / den;

    if (! usable (bq))
        return false;
    out = bq;
    return true;
}

inline Biquad peaking (double f0, double gainDb, double q, double sampleRate)
{
    if (std::abs (gainDb) < 1.0e-9)
        return Biquad {};

    const double fc = std::clamp (f0, 1.0, 0.49 * sampleRate);

    Biquad cands[3];
    int n = 0;
    if (orfanidisPeaking (fc, gainDb, q, sampleRate, cands[n]))
        ++n;
    else
        fallbackCount (Fallback::bellOrfanidisUnavailable).fetch_add (1, std::memory_order_relaxed);
    if (matchedPeaking (fc, gainDb, q, sampleRate, cands[n]))
        ++n;
    else
        fallbackCount (Fallback::bellMatchedUnavailable).fetch_add (1, std::memory_order_relaxed);
    cands[n++] = rbjPeaking (fc, gainDb, q, sampleRate);
    if (n == 1)
    {
        fallbackCount (Fallback::bellRbjOnly).fetch_add (1, std::memory_order_relaxed);
        return cands[0];
    }

    double err[3] = { 0.0, 0.0, 0.0 };
    const double top = 0.499 * sampleRate;
    for (double f = 20.0; f < top; f *= 1.25)
    {
        const double c1 = std::cos (2.0 * pi * f / sampleRate);
        const double c2 = std::cos (4.0 * pi * f / sampleRate);
        const double s1 = -std::sin (2.0 * pi * f / sampleRate);
        const double s2 = -std::sin (4.0 * pi * f / sampleRate);
        const double want = analogBellDb (f, fc, gainDb, q);
        for (int k = 0; k < n; ++k)
            err[k] += std::abs (10.0 * std::log10 (cands[k].magnitudeSquared (c1, c2, s1, s2) + 1e-300)
                                - want);
    }
    int best = 0;
    for (int k = 1; k < n; ++k)
        if (err[k] < err[best])
            best = k;

    if (err[best] > 0.0)
    {
        const double temp = blendTemperature * err[best];
        double w[3] = { 0.0, 0.0, 0.0 };
        double sum = 0.0;
        // Candidates with opposite numerator signs would cancel.
        bool signsAgree = true;
        for (int k = 0; k < n; ++k)
        {
            const double z = (err[k] - err[best]) / temp;
            w[k] = z > 700.0 ? 0.0 : std::exp (-z);
            sum += w[k];
            if (w[k] > 0.0 && cands[k].b0 * cands[best].b0 < 0.0)
                signsAgree = false;
        }

        if (signsAgree && sum > 0.0)
        {
            Biquad mix { 0.0, 0.0, 0.0, 0.0, 0.0 };
            for (int k = 0; k < n; ++k)
            {
                const double u = w[k] / sum;
                mix.b0 += u * cands[k].b0;
                mix.b1 += u * cands[k].b1;
                mix.b2 += u * cands[k].b2;
                mix.a1 += u * cands[k].a1;
                mix.a2 += u * cands[k].a2;
            }
            if (usable (mix))
                return mix;
        }
        fallbackCount (Fallback::bellBlendFallback).fetch_add (1, std::memory_order_relaxed);
    }
    return cands[best];
}

inline Biquad rbjShelf (double f0, double gainDb, double q, double sampleRate, bool high)
{
    Biquad bq;
    if (std::abs (gainDb) < 1.0e-9)
        return bq;
    const double A = std::pow (10.0, gainDb / 40.0);
    const double w0 = angularFrequency (f0, sampleRate);
    const double c = std::cos (w0);
    const double qq = std::max (q, 1.0e-4);
    // The slope form is undefined for part of the Q range.
    const double alpha = std::sin (w0) / (2.0 * qq);
    const double tsa = 2.0 * std::sqrt (A) * alpha;

    if (high)
    {
        const double a0 = (A + 1.0) - (A - 1.0) * c + tsa;
        bq.b0 = A * ((A + 1.0) + (A - 1.0) * c + tsa) / a0;
        bq.b1 = -2.0 * A * ((A - 1.0) + (A + 1.0) * c) / a0;
        bq.b2 = A * ((A + 1.0) + (A - 1.0) * c - tsa) / a0;
        bq.a1 = 2.0 * ((A - 1.0) - (A + 1.0) * c) / a0;
        bq.a2 = ((A + 1.0) - (A - 1.0) * c - tsa) / a0;
    }
    else
    {
        const double a0 = (A + 1.0) + (A - 1.0) * c + tsa;
        bq.b0 = A * ((A + 1.0) - (A - 1.0) * c + tsa) / a0;
        bq.b1 = 2.0 * A * ((A - 1.0) - (A + 1.0) * c) / a0;
        bq.b2 = A * ((A + 1.0) - (A - 1.0) * c - tsa) / a0;
        bq.a1 = -2.0 * ((A - 1.0) + (A + 1.0) * c) / a0;
        bq.a2 = ((A + 1.0) + (A - 1.0) * c - tsa) / a0;
    }
    return sanitize (bq);
}

inline void matchedFactor (double wd, double zeta, double& c1, double& c2)
{
    const double e = std::exp (-wd * zeta);
    c1 = zeta <= 1.0 ? -2.0 * e * std::cos  (wd * std::sqrt (1.0 - zeta * zeta))
                     : -2.0 * e * std::cosh (wd * std::sqrt (zeta * zeta - 1.0));
    c2 = e * e;
}

inline double fadeOutWeight (double value, double start, double end) noexcept
{
    if (value <= start) return 1.0;
    if (value >= end)   return 0.0;
    const double t = (end - value) / (end - start);
    return t * t * (3.0 - 2.0 * t);
}

inline double matchedShelfWeight (double inconsistencyDb)
{
    return fadeOutWeight (inconsistencyDb, shelfFadeFrom, shelfFadeTo);
}

inline double matchedShelfAngleWeight (double angle)
{
    return fadeOutWeight (angle, shelfAngleFadeFrom * pi, 0.999 * pi);
}

inline Biquad shelf (double f0, double gainDb, double q, double sampleRate, bool high)
{
    const double fc = std::clamp (f0, 1.0, 0.49 * sampleRate);
    const Biquad fallback = rbjShelf (fc, gainDb, q, sampleRate, high);
    if (std::abs (gainDb) < 1.0e-9)
        return fallback;

    const auto useFallback = [&fallback] (Fallback reason)
    {
        fallbackCount (reason).fetch_add (1, std::memory_order_relaxed);
        return fallback;
    };

    const double A    = std::pow (10.0, gainDb / 40.0);
    const double w0   = 2.0 * pi * fc / sampleRate;
    const double qq   = std::max (q, 1.0e-4);
    const double zeta = 1.0 / (2.0 * qq);
    const double sA   = std::sqrt (A);
    const double wp   = w0 * (high ? sA : 1.0 / sA);
    const double wz   = w0 * (high ? 1.0 / sA : sA);

    const double scale = zeta < 1.0 ? std::sqrt (1.0 - zeta * zeta) : 0.0;
    const double angleWeight = matchedShelfAngleWeight (std::max (wp, wz) * scale);
    if (angleWeight <= 0.0)
        return useFallback (Fallback::shelfHandover);

    double d1, d2, n1, n2;
    matchedFactor (wp, zeta, d1, d2);
    matchedFactor (wz, zeta, n1, n2);

    Biquad m { 1.0, n1, n2, d1, d2 };
    const double atCorner = std::abs (m.response (w0));
    const double denAtDc  = 1.0 + d1 + d2;
    if (! (atCorner > 1.0e-300) || ! (std::abs (denAtDc) > 1.0e-300))
        return useFallback (Fallback::shelfGuardFallback);
    const double atDc = std::abs ((1.0 + n1 + n2) / denAtDc);
    if (! (atDc > 1.0e-300))
        return useFallback (Fallback::shelfGuardFallback);

    const double wantDc = high ? 1.0 : A * A;
    const double weight = std::min (angleWeight, matchedShelfWeight (
        std::abs (20.0 * std::log10 (A * atDc / (atCorner * wantDc)))));
    if (weight <= 0.0)
        return useFallback (Fallback::shelfHandover);

    const double k = A / atCorner;
    m.b0 = k; m.b1 = k * n1; m.b2 = k * n2;
    if (! usable (m))
        return useFallback (Fallback::shelfGuardFallback);
    if (weight >= 1.0)
        return m;

    // Restore corner gain after blending so both halves of a tilt meet.
    const double u = weight, v = 1.0 - weight;
    Biquad mix { u * m.b0 + v * fallback.b0, u * m.b1 + v * fallback.b1,
                 u * m.b2 + v * fallback.b2, u * m.a1 + v * fallback.a1,
                 u * m.a2 + v * fallback.a2 };
    if (! usable (mix))
        return useFallback (Fallback::shelfGuardFallback);
    const double mixAtCorner = std::abs (mix.response (w0));
    if (mixAtCorner > 1.0e-300)
    {
        const double s = A / mixAtCorner;
        mix.b0 *= s; mix.b1 *= s; mix.b2 *= s;
    }
    if (usable (mix))
        return mix;
    return useFallback (Fallback::shelfGuardFallback);
}

inline Biquad notch (double f0, double q, double sampleRate)
{
    const double w0 = angularFrequency (f0, sampleRate);
    const double alpha = std::sin (w0) / (2.0 * std::max (q, 1.0e-4));
    const double a0 = 1.0 + alpha;
    Biquad bq;
    bq.b0 = 1.0 / a0;
    bq.b1 = -2.0 * std::cos (w0) / a0;
    bq.b2 = bq.b0;
    bq.a1 = bq.b1;
    bq.a2 = (1.0 - alpha) / a0;
    return sanitize (bq);
}

inline Biquad bandPass (double f0, double q, double sampleRate)
{
    const double w0 = angularFrequency (f0, sampleRate);
    const double alpha = std::sin (w0) / (2.0 * std::max (q, 1.0e-4));
    const double a0 = 1.0 + alpha;
    Biquad bq;
    bq.b0 = alpha / a0;
    bq.b1 = 0.0;
    bq.b2 = -alpha / a0;
    bq.a1 = -2.0 * std::cos (w0) / a0;
    bq.a2 = (1.0 - alpha) / a0;
    return sanitize (bq);
}

inline constexpr double cutSectionQMin = 0.025;
inline constexpr double cutSectionQMax = 40.0;

inline double onePoleK (double f0, double q, double sampleRate, bool high)
{
    const double w0 = angularFrequency (f0, sampleRate);
    const double qq = std::clamp (q, 1.0e-4, 1.4142135623730950);
    const double A  = std::clamp (qq * qq * 0.5, 1.0e-12, 1.0 - 1.0e-12);
    const double f  = high ? std::sqrt (A / (1.0 - A)) : std::sqrt ((1.0 - A) / A);
    return std::tan (w0 * 0.5) * f;
}

inline int cut (double f0, int poles, double q, double sampleRate, bool high,
                Biquad* out, int maxOut)
{
    const double w0 = angularFrequency (f0, sampleRate);
    const double c = std::cos (w0), s = std::sin (w0);
    int n = 0;
    poles = std::clamp (poles, 1, 2 * maxOut);
    const int pairs = poles / 2;

    q = std::clamp (q, cutSectionQMin, cutSectionQMax);

    // Snap to the neutral Q used by older sessions.
    if (std::abs (q - 1.0) < 1e-6)
        q = 1.0;

    double remaining = std::max (q, 1e-12);

    for (int k = 1; k <= pairs && n < maxOut; ++k)
    {
        // Butterworth pole pairs start at 1, including for odd orders.
        const double qb = 1.0 / (2.0 * std::sin (pi * (2.0 * k - 1.0) / (2.0 * poles)));

        const double room = (k == pairs) ? remaining
                                         : std::max (cutSectionQMax / qb, 1.0);
        const double take = std::min (remaining, room);
        remaining /= take;

        const double qk = qb * take;
        const double alpha = s / (2.0 * qk);
        const double a0 = 1.0 + alpha;
        Biquad bq;
        if (high)
        {
            bq.b0 = ((1.0 - c) * 0.5) / a0;
            bq.b1 = (1.0 - c) / a0;
            bq.b2 = bq.b0;
        }
        else
        {
            bq.b0 = ((1.0 + c) * 0.5) / a0;
            bq.b1 = -(1.0 + c) / a0;
            bq.b2 = bq.b0;
        }
        bq.a1 = (-2.0 * c) / a0;
        bq.a2 = (1.0 - alpha) / a0;
        out[n++] = sanitize (bq);
    }
    if ((poles % 2) && n < maxOut)
    {
        const double K = (poles == 1 && q < 1.0)
                       ? onePoleK (f0, q, sampleRate, high)
                       : std::tan (w0 * 0.5);
        const double a0 = K + 1.0;
        Biquad bq;
        if (high) { bq.b0 = K / a0;   bq.b1 = K / a0;  }
        else      { bq.b0 = 1.0 / a0; bq.b1 = -1.0 / a0; }
        bq.b2 = 0.0;
        bq.a1 = (K - 1.0) / a0;
        bq.a2 = 0.0;
        out[n++] = sanitize (bq);
    }

    if (poles == 1 && n < maxOut)
        out[n++] = (q > 1.0) ? rbjPeaking (f0, 20.0 * std::log10 (q),
                                           std::sqrt (q) / std::sqrt (2.0), sampleRate)
                             : Biquad {};
    return n;
}
}

struct BandDesign
{
    static constexpr int maxSections = 8;

    Biquad sections[maxSections];
    int numSections = 0;
    // Retain routing while the old filter fades out.
    Placement placement = Placement::stereo;

    void build (const Band& b, double sampleRate)
    {
        numSections = 0;
        placement = b.placement;
        if (! b.enabled)
            return;

        switch (b.shape)
        {
            // Dropping a stage at zero gain would interrupt a sweep.
            case Shape::bell:
                sections[numSections++] = design::peaking (b.frequencyHz, b.gainDb,
                                                          b.q * design::qConventionScale, sampleRate);
                break;
            case Shape::lowShelf:
                sections[numSections++] = design::shelf (b.frequencyHz, b.gainDb, b.q, sampleRate, false);
                break;
            case Shape::highShelf:
                sections[numSections++] = design::shelf (b.frequencyHz, b.gainDb, b.q, sampleRate, true);
                break;
            case Shape::tiltShelf:
                sections[numSections++] = design::shelf (b.frequencyHz, -b.gainDb * 0.5, b.q, sampleRate, false);
                sections[numSections++] = design::shelf (b.frequencyHz,  b.gainDb * 0.5, b.q, sampleRate, true);
                break;
            case Shape::notch:
                sections[numSections++] = design::notch (b.frequencyHz,
                                                        b.q * design::qConventionScale, sampleRate);
                break;
            case Shape::bandPass:
                sections[numSections++] = design::bandPass (b.frequencyHz,
                                                           b.q * design::qConventionScale, sampleRate);
                break;
            case Shape::lowCut:
            case Shape::highCut:
            {
                const int poles = std::clamp (int (std::lround (b.slopeDbPerOct / 6.0)), 1, 2 * maxSections);
                numSections = design::cut (b.frequencyHz, poles, b.q, sampleRate,
                                           b.shape == Shape::highCut, sections, maxSections);
                break;
            }
        }
    }
};

inline bool buildListenDesign (const Band& b, double sampleRate, BandDesign& out)
{
    out.numSections = 0;
    out.placement = b.placement;
    if (! b.enabled)
        return false;

    switch (b.shape)
    {
        case Shape::bell:
        case Shape::notch:
        case Shape::bandPass:
            out.sections[out.numSections++] = design::bandPass (b.frequencyHz,
                                                               b.q * design::qConventionScale, sampleRate);
            break;
        case Shape::lowShelf:
        case Shape::highShelf:
            out.numSections = design::cut (b.frequencyHz, 2, 1.0, sampleRate,
                                           b.shape == Shape::lowShelf,
                                           out.sections, BandDesign::maxSections);
            break;
        case Shape::lowCut:
        case Shape::highCut:
        {
            const int poles = std::clamp (int (std::lround (b.slopeDbPerOct / 6.0)), 1, 2 * BandDesign::maxSections);
            out.numSections = design::cut (b.frequencyHz, poles, 1.0, sampleRate,
                                           b.shape == Shape::highCut,
                                           out.sections, BandDesign::maxSections);
            break;
        }
        case Shape::tiltShelf:
            break;
    }
    return out.numSections > 0;
}

// An open end of the -3.01 dB listen range is reported as -1.
inline void listenEdgesHz (const BandDesign& d, double f0, double sampleRate, double& lo, double& hi)
{
    const double halfPowerDb = -10.0 * std::log10 (2.0);
    auto magDb = [&] (double f)
    {
        const double w = 2.0 * design::pi * f / sampleRate;
        double db = 0.0;
        for (int k = 0; k < d.numSections; ++k)
            db += 20.0 * std::log10 (std::abs (d.sections[k].response (w)) + 1e-300);
        return db;
    };
    auto edge = [&] (double inside, double outside)
    {
        for (int i = 0; i < 80; ++i)
        {
            const double mid = std::sqrt (inside * outside);
            (magDb (mid) > halfPowerDb ? inside : outside) = mid;
        }
        return std::sqrt (inside * outside);
    };
    const double fTop = 0.4999 * sampleRate;
    const double centre = std::clamp (f0, 1.0, fTop);
    const double fLow = std::max (1.0, centre / 4096.0);
    lo = magDb (fLow) > halfPowerDb ? -1.0 : edge (centre, fLow);
    hi = magDb (fTop) > halfPowerDb ? -1.0 : edge (centre, fTop);
}

struct ResponseTrig
{
    double c1, c2, s1, s2;
    explicit ResponseTrig (double w) noexcept
        : c1 (std::cos (w)), c2 (std::cos (2.0 * w)),
          s1 (-std::sin (w)), s2 (-std::sin (2.0 * w)) {}
};

inline double magnitudeSquared (const BandDesign& d, const ResponseTrig& t) noexcept
{
    double m = 1.0;
    for (int k = 0; k < d.numSections; ++k)
        m *= d.sections[k].magnitudeSquared (t.c1, t.c2, t.s1, t.s2);
    return m;
}

inline double magnitudeToDb (double magSquared) noexcept
{
    return 10.0 * std::log10 (magSquared + 1e-300);
}

inline void slewToward (BandDesign& live, const BandDesign& want, double a) noexcept
{
    if (live.numSections != want.numSections || live.placement != want.placement)
    {
        live = want;
        return;
    }
    for (int k = 0; k < want.numSections; ++k)
    {
        Biquad& c = live.sections[k];
        const Biquad& t = want.sections[k];
        const double d = std::abs (t.b0 - c.b0) + std::abs (t.b1 - c.b1)
                       + std::abs (t.b2 - c.b2) + std::abs (t.a1 - c.a1)
                       + std::abs (t.a2 - c.a2);
        if (d < 1.0e-9)
        {
            c.b0 = t.b0; c.b1 = t.b1; c.b2 = t.b2; c.a1 = t.a1; c.a2 = t.a2;
            continue;
        }
        c.b0 += (t.b0 - c.b0) * a;
        c.b1 += (t.b1 - c.b1) * a;
        c.b2 += (t.b2 - c.b2) * a;
        c.a1 += (t.a1 - c.a1) * a;
        c.a2 += (t.a2 - c.a2) * a;
    }
}
}
