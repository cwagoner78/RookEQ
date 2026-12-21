#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "dsp/Dynamics.h"

using namespace rookeq;

template <typename T>
static T worseOf (T a, T b) { return b != b ? b : std::max (a, b); }

constexpr double kPi = 3.14159265358979323846;

static int failures = 0;
static int checks = 0;

static void expectNear (double got, double want, double tol, const char* what)
{
    ++checks;
    if (! (std::abs (got - want) <= tol))
    {
        ++failures;
        std::printf ("  FAIL %-64s got %.10f want %.10f (tol %.1e)\n", what, got, want, tol);
    }
}

static void expectTrue (bool ok, const char* what)
{
    ++checks;
    if (! ok) { ++failures; std::printf ("  FAIL %s\n", what); }
}

int main()
{
    expectNear (EnvelopeFollowerDb::coeffForTime (10.0, 48000.0), 0.002081164700700744, 1e-15,
                "coeffForTime(10ms, 48kHz)");
    expectNear (EnvelopeFollowerDb::coeffForTime (50.0, 44100.0), 0.0004534119169640194, 1e-15,
                "coeffForTime(50ms, 44.1kHz)");
    expectNear (EnvelopeFollowerDb::coeffForTime (1.0, 96000.0), 0.01036260108500342, 1e-15,
                "coeffForTime(1ms, 96kHz)");
    expectTrue (EnvelopeFollowerDb::coeffForTime (0.0, 48000.0) == 1.0,
                "coeffForTime(0ms) is exactly instantaneous (coeff=1)");
    expectTrue (EnvelopeFollowerDb::coeffForTime (-5.0, 48000.0) == 1.0,
                "a negative time is treated the same as instantaneous");

    {
        EnvelopeFollowerDb env;
        env.prepare (48000.0);
        env.setTimes (10.0, 500.0);
        env.reset (-80.0);
        const float loud = 1.0f;
        const double start = -80.0, target = 0.0;
        int n = 0;
        auto stepTo = [&] (int untilSample)
        {
            while (n < untilSample) { env.processSample (loud); ++n; }
        };
        stepTo (480);
        expectNear (env.currentDb(), start + (target - start) * (1.0 - std::exp (-1.0)), 1e-9,
                    "attack: 1 tau (10ms @ 48kHz) covers 1-1/e of the gap");
        stepTo (960);
        expectNear (env.currentDb(), start + (target - start) * (1.0 - std::exp (-2.0)), 1e-9,
                    "attack: 2 tau covers 1-1/e^2 of the gap");
        stepTo (1440);
        expectNear (env.currentDb(), start + (target - start) * (1.0 - std::exp (-3.0)), 1e-9,
                    "attack: 3 tau covers 1-1/e^3 of the gap");
    }
    {
        EnvelopeFollowerDb env;
        env.prepare (48000.0);
        env.setTimes (5.0, 10.0);
        env.reset (0.0);
        const float quiet = 0.0001f;
        const double start = 0.0, target = 20.0 * std::log10 (double (quiet));
        int n = 0;
        auto stepTo = [&] (int untilSample)
        {
            while (n < untilSample) { env.processSample (quiet); ++n; }
        };
        stepTo (480);
        expectNear (env.currentDb(), start + (target - start) * (1.0 - std::exp (-1.0)), 1e-9,
                    "release: 1 tau (10ms @ 48kHz) covers 1-1/e of the gap");
        stepTo (960);
        expectNear (env.currentDb(), start + (target - start) * (1.0 - std::exp (-2.0)), 1e-9,
                    "release: 2 tau covers 1-1/e^2 of the gap");
        stepTo (1440);
        expectNear (env.currentDb(), start + (target - start) * (1.0 - std::exp (-3.0)), 1e-9,
                    "release: 3 tau covers 1-1/e^3 of the gap");
    }
    {
        EnvelopeFollowerDb env;
        env.prepare (48000.0);
        env.setTimes (0.0, 0.0);
        env.reset (-80.0);
        env.processSample (1.0f);
        expectNear (env.currentDb(), 0.0, 1e-9, "0ms attack snaps to the target on sample 1");
    }

    expectTrue (dynamicGainDb (-10.0, 0.0, -12.0) == 0.0,
                "well below threshold -> gain 0");
    expectTrue (dynamicGainDb (0.0, 0.0, -12.0) == 0.0,
                "exactly at threshold -> gain 0 (not yet triggered)");
    expectTrue (dynamicGainDb (0.0, 0.0, -12.0) == 0.0 && dynamicGainDb (1e-9, 0.0, -12.0) > -1e-6,
                "a hair above threshold -> a hair of gain, not a snap to the ceiling");

    expectNear (dynamicGainDb (kDynReactivityWidthDb, 0.0, -12.0), -6.0, 1e-12,
                "at x = W above threshold, exactly half the ceiling is reached");
    expectNear (dynamicGainDb (2.0 * kDynReactivityWidthDb, 0.0, -12.0), -8.0, 1e-12,
                "at x = 2W, f = 2/3 of the ceiling (2/(2+1) of W's own fraction)");
    expectNear (kDynReactivityWidthDb, 6.0, 0.0,
                "the reactivity width IS 6 dB - only a literal pins it");

    {
        bool monotone = true, bounded = true;
        double prev = dynamicGainDb (-30.0, 5.0, -18.0);
        for (double e = -29.9; e <= 60.0; e += 0.1)
        {
            const double v = dynamicGainDb (e, 5.0, -18.0);
            if (! (v <= prev + 1e-12)) monotone = false;
            if (! (std::abs (v) < 18.0 - 1e-9)) bounded = false;
            prev = v;
        }
        expectTrue (monotone, "gain is monotonic in envelope level (negative target: non-increasing)");
        expectTrue (bounded, "gain never reaches |target| in magnitude, even far above threshold");
    }
    expectTrue (dynamicGainDb (50.0, 0.0, 9.0) > 0.0,
                "positive target triggered -> positive gain (expansion/boost direction)");
    expectTrue (dynamicGainDb (50.0, 0.0, -9.0) < 0.0,
                "negative target triggered -> negative gain (compression/cut direction)");

    {
        double prev = dynamicGainDb (-10.0, 0.0, -24.0);
        double worstJump = 0.0;
        for (double e = -9.99; e <= 40.0; e += 0.01)
        {
            const double v = dynamicGainDb (e, 0.0, -24.0);
            worstJump = worseOf (worstJump, std::abs (v - prev));
            prev = v;
        }
        expectTrue (worstJump < 0.1, "no discontinuity across the threshold (worst 0.01dB step < 0.1dB jump)");
    }

    {
        BandDynamics dyn;
        const double sr = 48000.0;
        dyn.prepare (sr);
        dyn.setParams (-20.0, -18.0, 5.0, 80.0);
        dyn.reset (-80.0);

        const int silenceSamples = 2000;
        const int burstSamples = 20000;
        const int tailSamples = 40000;
        std::vector<double> trace;
        trace.reserve (silenceSamples + burstSamples + tailSamples);

        for (int i = 0; i < silenceSamples; ++i)
            trace.push_back (dyn.processSample (0.0f));
        for (int i = 0; i < burstSamples; ++i)
            trace.push_back (dyn.processSample (float (std::sin (2.0 * kPi * 1000.0 * i / sr))));
        for (int i = 0; i < tailSamples; ++i)
            trace.push_back (dyn.processSample (0.0f));

        const double beforeBurst = trace[size_t (silenceSamples - 1)];
        const double afterSettled = trace[size_t (silenceSamples + burstSamples - 1)];
        const double longAfterBurstEnds = trace.back();

        std::printf ("  tone-burst trace: beforeBurst=%.6f afterSettled=%.6f longAfter=%.6f\n",
                     beforeBurst, afterSettled, longAfterBurstEnds);

        expectTrue (std::abs (beforeBurst) < 0.01, "gain sits at ~0 before the burst (below threshold)");
        expectTrue (afterSettled < -5.0 && afterSettled > -18.0,
                    "gain settles well into negative territory but strictly short of the ceiling");
        expectTrue (std::abs (longAfterBurstEnds) < 0.1, "release: fully recovers to ~0 given enough silence afterward");
    }

    for (const float bad : { std::nanf (""), HUGE_VALF })
    {
        EnvelopeFollowerDb env;
        env.prepare (48000.0);
        env.setTimes (5.0, 50.0);
        env.reset (-180.0);
        env.processSample (bad);
        double last = 0.0;
        for (int i = 0; i < 48000; ++i)
            last = env.processSample (0.5f);
        expectNear (last, 20.0 * std::log10 (0.5), 0.01,
                    "one NaN or infinite sample: the envelope recovers and tracks the signal again");
    }

    std::printf ("\n%d checks, %d failures\n", checks, failures);
    std::printf ("%s\n", failures == 0 ? "ALL DYNAMICS CHECKS PASSED" : "DYNAMICS CHECKS FAILED");
    return failures == 0 ? 0 : 1;
}
