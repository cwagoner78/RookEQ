#pragma once

#include <algorithm>
#include <cmath>
#include <limits>

namespace rookeq
{

class EnvelopeFollowerDb
{
public:
    void prepare (double sampleRate) noexcept { sr = sampleRate; }

    void setTimes (double attackMs, double releaseMs) noexcept
    {
        attackCoeff  = coeffForTime (attackMs);
        releaseCoeff = coeffForTime (releaseMs);
    }

    void reset (double startDb) noexcept { envelopeDb = startDb; }

    double processSample (float x, double inactiveThresholdDb = -std::numeric_limits<double>::infinity()) noexcept
    {
        const double levelDb = 20.0 * std::log10 (std::max (std::abs (double (x)), kFloorLinear));

        if (! std::isfinite (envelopeDb))
            envelopeDb = levelDb;

        if (envelopeDb < inactiveThresholdDb && levelDb > inactiveThresholdDb)
            envelopeDb = inactiveThresholdDb;

        const double coeff = (levelDb > envelopeDb) ? attackCoeff : releaseCoeff;
        envelopeDb += (levelDb - envelopeDb) * coeff;
        return envelopeDb;
    }

    double currentDb() const noexcept { return envelopeDb; }

    // One time constant covers 63.2% of the change in dB.
    static double coeffForTime (double timeMs, double sampleRate) noexcept
    {
        if (! (timeMs > 0.0))
            return 1.0;
        const double tauSamples = (timeMs * 0.001) * sampleRate;
        const double c = 1.0 - std::exp (-1.0 / tauSamples);
        return std::isfinite (c) ? std::clamp (c, 0.0, 1.0) : 1.0;
    }

private:
    double coeffForTime (double timeMs) const noexcept { return coeffForTime (timeMs, sr); }

    static constexpr double kFloorLinear = 1.0e-9;
    double sr = 48000.0;
    double attackCoeff = 1.0;
    double releaseCoeff = 1.0;
    double envelopeDb = -180.0;
};

inline constexpr double kDynReactivityWidthDb = 6.0;

inline double dynamicGainFraction (double envelopeDb, double thresholdDb) noexcept
{
    const double x = envelopeDb - thresholdDb;
    if (x <= 0.0)
        return 0.0;
    return x / (x + kDynReactivityWidthDb);
}

inline double dynamicGainDb (double envelopeDb, double thresholdDb, double targetGainDb) noexcept
{
    return dynamicGainFraction (envelopeDb, thresholdDb) * targetGainDb;
}

class BandDynamics
{
public:
    void prepare (double sampleRate) noexcept { follower.prepare (sampleRate); }

    void setParams (double thresholdDb, double targetGainDb, double attackMs,
                    double releaseMs) noexcept
    {
        threshold = thresholdDb;
        target = targetGainDb;
        follower.setTimes (attackMs, releaseMs);
    }

    void reset (double startDb = -180.0) noexcept { follower.reset (startDb); }

    // The result replaces the static band gain.
    double processSample (float sidechain) noexcept
    {
        const double envDb = follower.processSample (sidechain, threshold);
        return dynamicGainDb (envDb, threshold, target);
    }

    double envelopeDb() const noexcept { return follower.currentDb(); }

private:
    EnvelopeFollowerDb follower;
    double threshold = 0.0, target = 0.0;
};

}
