#pragma once

#include <algorithm>
#include <cmath>

#include "plugin/CurveMap.h"

namespace rookeq::spectrum
{
constexpr int kMinOrder = 10;
constexpr int kMaxOrder = 13;
constexpr int kMaxSize  = 1 << kMaxOrder;
constexpr int kMaxBins  = kMaxSize / 2 + 1;
constexpr int kNumSizes = kMaxOrder - kMinOrder + 1;

inline int sizeForIndex (int i) noexcept
{
    return 1 << (kMinOrder + std::min (kNumSizes - 1, std::max (0, i)));
}

inline double hann (int n, int size) noexcept
{
    return 0.5 - 0.5 * std::cos (2.0 * 3.14159265358979323846 * double (n) / double (size));
}

inline void fft (double* re, double* im, int size) noexcept
{
    for (int i = 1, j = 0; i < size; ++i)
    {
        int bit = size >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
        {
            std::swap (re[i], re[j]);
            std::swap (im[i], im[j]);
        }
    }

    for (int len = 2; len <= size; len <<= 1)
    {
        const double ang = -2.0 * 3.14159265358979323846 / double (len);
        const double wr = std::cos (ang), wi = std::sin (ang);
        const int half = len / 2;

        for (int base = 0; base < size; base += len)
        {
            double cr = 1.0, ci = 0.0;
            for (int j = 0; j < half; ++j)
            {
                const int a = base + j, b = a + half;
                const double vr = re[b] * cr - im[b] * ci;
                const double vi = re[b] * ci + im[b] * cr;
                const double ur = re[a], ui = im[a];
                re[a] = ur + vr;  im[a] = ui + vi;
                re[b] = ur - vr;  im[b] = ui - vi;
                const double nr = cr * wr - ci * wi;
                ci = cr * wi + ci * wr;
                cr = nr;
            }
        }
    }
}

inline void powerSpectrum (const float* x, int size,
                           double* re, double* im, double* power) noexcept
{
    for (int n = 0; n < size; ++n)
    {
        const double s = double (x[n]);
        re[n] = (std::isfinite (s) ? s : 0.0) * hann (n, size);
        im[n] = 0.0;
    }

    fft (re, im, size);

    const int bins = size / 2 + 1;
    for (int k = 0; k < bins; ++k)
        power[k] = re[k] * re[k] + im[k] * im[k];
}

inline void meanChannelPower (const double* left, const double* right,
                              int bins, double* out) noexcept
{
    for (int k = 0; k < bins; ++k)
    {
        const double l = (std::isfinite (left[k]) && left[k] > 0.0) ? left[k] : 0.0;
        const double r = (std::isfinite (right[k]) && right[k] > 0.0) ? right[k] : 0.0;
        out[k] = 0.5 * (l + r);
    }
}

inline void averagePower (double* state, const double* power, int bins,
                          double alpha, bool haveState) noexcept
{
    const double a = std::min (1.0, std::max (0.0, alpha));

    for (int k = 0; k < bins; ++k)
    {
        const double p = (std::isfinite (power[k]) && power[k] > 0.0) ? power[k] : 0.0;

        state[k] = (haveState && std::isfinite (state[k]))
                       ? state[k] + a * (p - state[k])
                       : p;
    }
}

constexpr double kAverageSlowSeconds   = 1.00;
constexpr double kAverageMediumSeconds = 0.30;
constexpr double kAverageFastSeconds   = 0.0;

inline double averagingSeconds (int index) noexcept
{
    switch (index)
    {
        case 0:  return kAverageSlowSeconds;
        case 2:  return kAverageFastSeconds;
        default: return kAverageMediumSeconds;
    }
}

inline double averagingAlpha (double seconds, double framesPerSecond) noexcept
{
    if (! (seconds > 0.0) || ! (framesPerSecond > 0.0))
        return 1.0;

    return 1.0 - std::exp (-1.0 / (framesPerSecond * seconds));
}

constexpr double kLobeNorm = 32.0 / 3.0;

constexpr double kSilentDb = -400.0;

inline double dbFromAmplitude (double amp) noexcept
{
    return amp > 0.0 ? 20.0 * std::log10 (amp) : kSilentDb;
}

inline void binLevelsDb (const double* power, int bins, int size, double* outDb) noexcept
{
    const int lo = 1, hi = bins - 2;
    for (int k = 0; k < bins; ++k)
    {
        double sum = 0.0;
        for (int j = k - 1; j <= k + 1; ++j)
            if (j >= lo && j <= hi)
                sum += power[j];

        outDb[k] = dbFromAmplitude (std::sqrt (sum * kLobeNorm) / double (size));
    }
}

inline void columnLevelsDb (const double* binDb, int bins, int size, double sampleRate,
                            int numColumns, double warp, double* outDb) noexcept
{
    if (numColumns <= 0)
        return;

    const double binHz = sampleRate / double (size);
    const double w     = double (numColumns);

    double edge = curve::xToF (0.0, 0.0, w, warp);

    for (int i = 0; i < numColumns; ++i)
    {
        const double fLo = edge;
        const double fHi = curve::xToF (double (i + 1), 0.0, w, warp);
        // Advance even when no bins fall in this column.
        edge = fHi;

        int kLo = int (std::ceil (fLo / binHz));
        int kHi = int (std::ceil (fHi / binHz)) - 1;

        if (kHi < kLo)
        {
            if (fLo > double (bins - 1) * binHz || fHi < binHz)
            {
                outDb[i] = kSilentDb;
                continue;
            }

            auto at = [&] (double f)
            {
                const double t    = f / binHz;
                const int    k0   = std::min (bins - 2, std::max (1, int (std::floor (t))));
                const double frac = std::min (1.0, std::max (0.0, t - double (k0)));
                return binDb[k0] + frac * (binDb[k0 + 1] - binDb[k0]);
            };

            outDb[i] = std::max (at (fLo), at (fHi));
            continue;
        }

        kLo = std::max (kLo, 1);
        kHi = std::min (kHi, bins - 1);

        if (kHi < kLo)
        {
            outDb[i] = kSilentDb;
            continue;
        }

        double best = kSilentDb;
        for (int k = kLo; k <= kHi; ++k)
            best = std::max (best, binDb[k]);
        outDb[i] = best;
    }
}

inline int smoothingHalfColumns (double octaveFraction, int numColumns) noexcept
{
    if (! (octaveFraction > 0.0) || numColumns <= 0)
        return 0;

    const double columnsPerOctave = double (numColumns) * std::log (2.0) / curve::logSpan();
    return std::max (0, int (0.5 * octaveFraction * columnsPerOctave + 0.5));
}

inline void smoothDb (const double* inDb, int numColumns, int halfColumns,
                      double* outDb) noexcept
{
    if (halfColumns <= 0)
    {
        for (int i = 0; i < numColumns; ++i)
            outDb[i] = inDb[i];
        return;
    }

    for (int i = 0; i < numColumns; ++i)
    {
        double num = 0.0, den = 0.0;
        for (int j = -halfColumns; j <= halfColumns; ++j)
        {
            const int k = i + j;
            if (k < 0 || k >= numColumns)
                continue;
            const double weight = 1.0 - double (std::abs (j)) / double (halfColumns + 1);
            num += weight * std::pow (10.0, inDb[k] * 0.1);
            den += weight;
        }
        outDb[i] = den > 0.0 ? 10.0 * std::log10 (num / den) : inDb[i];
    }
}

constexpr double kSpeedSlowDbPerSecond   =  10.0;
constexpr double kSpeedMediumDbPerSecond =  30.0;
constexpr double kSpeedFastDbPerSecond   =  90.0;

inline double speedDbPerSecond (int index) noexcept
{
    switch (index)
    {
        case 0:  return kSpeedSlowDbPerSecond;
        case 2:  return kSpeedFastDbPerSecond;
        default: return kSpeedMediumDbPerSecond;
    }
}

inline double traceStep (double current, double target, double fallDbPerFrame) noexcept
{
    if (! std::isfinite (target)) target = kSilentDb;
    if (! std::isfinite (current)) current = kSilentDb;

    if (target >= current)
        return target;
    return std::max (target, current - std::max (0.0, fallDbPerFrame));
}

constexpr double kHoldFallDbPerSecond = 6.0;

constexpr int kNumHoldTimes = 4;
constexpr double kHoldTimeSeconds[kNumHoldTimes] = { 1.0, 3.0, 5.0, -1.0 };

static_assert (kHoldTimeSeconds[0] > 0.0 && kHoldTimeSeconds[1] > 0.0
                   && kHoldTimeSeconds[2] > 0.0 && kHoldTimeSeconds[3] < 0.0,
               "hold durations must be strictly positive and the sentinel strictly "
               "negative: a zero entry makes holdIsInfinite's < and <= differ");

inline double holdTimeForIndex (int i) noexcept
{
    return (i >= 0 && i < kNumHoldTimes) ? kHoldTimeSeconds[i] : kHoldTimeSeconds[1];
}
inline bool holdIsInfinite (int i) noexcept { return holdTimeForIndex (i) < 0.0; }

inline double holdStep (double hold, double level, int& dwellFrames,
                        int dwellReset, double fallDbPerFrame) noexcept
{
    if (! std::isfinite (hold)) hold = kSilentDb;
    if (! std::isfinite (level)) level = kSilentDb;

    if (level >= hold)
    {
        dwellFrames = dwellReset;
        return level;
    }
    if (dwellReset < 0)
        return hold;
    if (dwellFrames > 0)
    {
        --dwellFrames;
        return hold;
    }
    return std::max (level, hold - std::max (0.0, fallDbPerFrame));
}

inline void runningMaxDb (const double* inDb, int numColumns, int halfColumns,
                          double* outDb) noexcept
{
    if (halfColumns <= 0)
    {
        for (int i = 0; i < numColumns; ++i)
            outDb[i] = inDb[i];
        return;
    }

    for (int i = 0; i < numColumns; ++i)
    {
        double best = kSilentDb;
        const int lo = std::max (0, i - halfColumns);
        const int hi = std::min (numColumns - 1, i + halfColumns);
        for (int j = lo; j <= hi; ++j)
            best = std::max (best, inDb[j]);
        outDb[i] = best;
    }
}

constexpr int kHoldDisplayHalfColumns = 3;

inline int firstResolvedColumn (double sampleRate, int size, int numColumns,
                                double warp) noexcept
{
    if (numColumns <= 0)
        return 0;

    const double binHz = sampleRate / double (size);
    for (int i = 0; i < numColumns; ++i)
        if (curve::xToF (double (i + 1), 0.0, double (numColumns), warp) >= binHz)
            return i;
    return numColumns;
}

constexpr double kAnalyzerFloorDb = -96.0;
constexpr double kAnalyzerTopDb   =   0.0;

constexpr double kTraceStopFallDbPerSecond = 30.0;

inline double traceFallDbPerSecond (double target, double trackingDbPerSecond) noexcept
{
    return (target <= kAnalyzerFloorDb) ? kTraceStopFallDbPerSecond : trackingDbPerSecond;
}

inline double analyzerFraction (double db) noexcept
{
    if (! (db > kAnalyzerFloorDb))
        return 0.0;
    if (db >= kAnalyzerTopDb)
        return 1.0;
    return (db - kAnalyzerFloorDb) / (kAnalyzerTopDb - kAnalyzerFloorDb);
}

constexpr double kTailMaxExcursionDb = 12.0;

constexpr int kTailSlopeSpan = 4;

inline void inferLowTailDb (const double* measuredDb, int columns, int firstLive,
                            double* tailDb) noexcept
{
    if (firstLive <= 0 || firstLive >= columns)
        return;

    const double anchor = measuredDb[firstLive];

    const int span = std::min (kTailSlopeSpan, columns - firstLive);
    const double slope = span >= 2
        ? (measuredDb[firstLive + span - 1] - anchor) / double (span - 1)
        : 0.0;

    const double L = std::max (4.0, double (firstLive) * 0.5);

    for (int i = 0; i < firstLive; ++i)
    {
        const double d = double (firstLive - i);
        double rise = -slope * L * (1.0 - std::exp (-d / L));
        rise = std::min (kTailMaxExcursionDb, std::max (-kTailMaxExcursionDb, rise));

        double v = anchor + rise;
        if (! std::isfinite (v))
            v = kAnalyzerFloorDb;
        tailDb[i] = std::min (kAnalyzerTopDb, std::max (kAnalyzerFloorDb, v));
    }
}
}
