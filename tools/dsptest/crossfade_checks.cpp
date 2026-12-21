#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <memory>
#include <tuple>
#include <vector>

#include "dsp/BandChain.h"

using namespace rookeq;

template <typename T>
static T worseOf (T a, T b) { return b != b ? b : std::max (a, b); }

namespace
{
int checks = 0;
int failures = 0;

void expectTrue (bool ok, const char* what)
{
    ++checks;
    if (! ok) { ++failures; std::printf ("  FAIL %s\n", what); }
}

void expectNear (double got, double want, double tol, const char* what)
{
    ++checks;
    if (! (std::abs (got - want) <= tol))
    {
        ++failures;
        std::printf ("  FAIL %-58s got %.10f want %.10f (tol %.3e)\n",
                     what, got, want, tol);
    }
}

void expectWithin (double got, double lo, double hi, const char* what)
{
    ++checks;
    if (! (got >= lo && got <= hi))
    {
        ++failures;
        std::printf ("  FAIL %-58s got %.4f, wanted [%.4f, %.4f]\n", what, got, lo, hi);
    }
}

constexpr double kPi = 3.14159265358979323846;
constexpr double kSr = 48000.0;

Band bell (double f, double gainDb, double q)
{
    Band b;
    b.enabled = true; b.shape = Shape::bell;
    b.frequencyHz = f; b.gainDb = gainDb; b.q = q;
    return b;
}

void curveMatchesTheFilterItDescribes()
{
    std::printf ("the drawn curve agrees with the filter\n");

    const double freqs[] = { 20.0, 47.0, 120.0, 440.0, 1000.0, 3150.0, 8000.0, 17000.0 };
    const double gains[] = { -18.0, -6.0, 0.0, 6.0, 18.0 };
    const double qs[]    = { 0.3, 0.707, 1.0, 4.0, 12.0 };
    const Shape shapes[] = { Shape::bell, Shape::lowShelf, Shape::highShelf,
                             Shape::tiltShelf, Shape::notch, Shape::bandPass,
                             Shape::lowCut, Shape::highCut };

    double worst = 0.0;
    for (auto shape : shapes)
        for (double f0 : freqs)
            for (double g : gains)
                for (double q : qs)
                {
                    Band b = bell (f0, g, q);
                    b.shape = shape;
                    b.slopeDbPerOct = 24.0;

                    BandDesign d;
                    d.build (b, kSr);

                    for (double f : freqs)
                    {
                        const double w = 2.0 * kPi * f / kSr;
                        const double drawn = magnitudeToDb (magnitudeSquared (d, ResponseTrig (w)));

                        double mag = 1.0;
                        for (int k = 0; k < d.numSections; ++k)
                            mag *= std::abs (d.sections[k].response (w));
                        const double measured = 20.0 * std::log10 (mag + 1e-300);

                        // The two magnitude formulas have different numerical floors below -150 dB.
                        if (measured < -150.0)
                            continue;

                        worst = worseOf (worst, std::abs (drawn - measured));
                        ++checks;
                        if (std::abs (drawn - measured) > 1.0e-6)
                        {
                            ++failures;
                            std::printf ("  FAIL drawn curve != filter: shape %d f0 %.0f q %.3f "
                                         "g %.1f at %.0f Hz -- drawn %.6f, measured %.6f\n",
                                         int (shape), f0, q, g, f, drawn, measured);
                            return;
                        }
                    }
                }

    std::printf ("  worst disagreement over the grid: %.3e dB\n", worst);
}

struct Tone
{
    double phase = 0.0;
    float next() { const float v = float (0.5 * std::sin (phase));
                   phase += 2.0 * kPi * 1000.0 / kSr;
                   if (phase > 2.0 * kPi) phase -= 2.0 * kPi;
                   return v; }
};

void pump (BandChain<4, 2>& chain, Tone& t, int blocks, int block,
           std::vector<float>* out)
{
    std::vector<float> l (size_t (block), 0.0f), r (size_t (block), 0.0f);
    float* ch[2] = { l.data(), r.data() };
    for (int i = 0; i < blocks; ++i)
    {
        for (int s = 0; s < block; ++s) { l[size_t (s)] = t.next(); r[size_t (s)] = l[size_t (s)]; }
        chain.process (ch, 2, block);
        if (out != nullptr)
            out->insert (out->end(), l.begin(), l.end());
    }
}

void crossfadeIsLinearAndFifteenMilliseconds()
{
    std::printf ("the structural crossfade\n");

    constexpr int block = 64;
    const int fadeLen = int (0.015 * kSr);
    const int span = fadeLen * 2;

    const Band before = bell (1000.0, 12.0, 2.0);
    Band after = before;
    after.shape = Shape::highShelf;

    BandChain<4, 2> fading, stayOld, freshNew;
    Tone tf, to, tn;

    fading.prepare (kSr, block);   fading.setBand (0, before);
    stayOld.prepare (kSr, block);  stayOld.setBand (0, before);
    pump (fading, tf, 200, block, nullptr);
    pump (stayOld, to, 200, block, nullptr);

    // Set the target before prepare() to prevent the reference filter gliding from its defaults.
    freshNew.setBand (0, after);
    freshNew.prepare (kSr, block);
    tn.phase = tf.phase;

    fading.setBand (0, after);

    std::vector<float> fade, old, fresh;
    pump (fading, tf, span / block, block, &fade);
    pump (stayOld, to, span / block, block, &old);
    pump (freshNew, tn, span / block, block, &fresh);

    int usable = 0;
    double worstErr = 0.0;
    double lastG = -1.0;
    bool monotonic = true;
    for (int i = 0; i < int (fade.size()) && i < fadeLen; ++i)
    {
        const double denom = double (fresh[size_t (i)]) - double (old[size_t (i)]);
        if (std::abs (denom) < 0.02)
            continue;
        const double g = (double (fade[size_t (i)]) - double (old[size_t (i)])) / denom;
        const double want = double (i) / double (fadeLen);
        worstErr = worseOf (worstErr, std::abs (g - want));
        if (! (g >= lastG - 0.05)) monotonic = false;
        lastG = g;
        ++usable;
    }

    std::printf ("  reconstructed the blend at %d of %d samples, worst error %.4f\n",
                 usable, fadeLen, worstErr);

    expectTrue (usable > fadeLen / 8, "the crossfade is observable at all");

    // Reversing the ramp inside each 32-sample chunk produces only 0.086 error.
    expectTrue (worstErr < 0.03, "the crossfade is a linear 0->1 ramp over fadeLen");
    expectTrue (monotonic, "the crossfade never runs backwards");

    {
        const int probe = int (0.010 * kSr);
        const double denom = double (fresh[size_t (probe)]) - double (old[size_t (probe)]);
        if (std::abs (denom) > 0.02)
        {
            const double g = (double (fade[size_t (probe)]) - double (old[size_t (probe)])) / denom;
            expectWithin (g, 0.45, 0.95, "10 ms into the fade, the blend is still mid-way");
        }
    }
}

void zeroLengthBlockDoesNotAdvanceTheFade()
{
    std::printf ("a zero-length block does not finish the fade\n");

    constexpr int block = 64;
    const Band before = bell (1000.0, 12.0, 2.0);
    Band after = before;
    after.shape = Shape::highShelf;

    BandChain<4, 2> withZeros, without;
    Tone a, b;
    withZeros.prepare (kSr, block); withZeros.setBand (0, before);
    without.prepare (kSr, block);   without.setBand (0, before);
    pump (withZeros, a, 200, block, nullptr);
    pump (without, b, 200, block, nullptr);

    withZeros.setBand (0, after);
    without.setBand (0, after);

    std::vector<float> withOut, withoutOut;
    float* none[2] = { nullptr, nullptr };
    std::vector<float> l (size_t (block), 0.0f), r (size_t (block), 0.0f);
    float* ch[2] = { l.data(), r.data() };

    for (int i = 0; i < 8; ++i)
    {
        withZeros.process (none, 2, 0);
        for (int s = 0; s < block; ++s) { l[size_t (s)] = a.next(); r[size_t (s)] = l[size_t (s)]; }
        withZeros.process (ch, 2, block);
        withOut.insert (withOut.end(), l.begin(), l.end());

        for (int s = 0; s < block; ++s) { l[size_t (s)] = b.next(); r[size_t (s)] = l[size_t (s)]; }
        without.process (ch, 2, block);
        withoutOut.insert (withoutOut.end(), l.begin(), l.end());
    }

    double worst = 0.0;
    for (size_t i = 0; i < withOut.size(); ++i)
        worst = worseOf (worst, std::abs (double (withOut[i]) - double (withoutOut[i])));

    std::printf ("  worst divergence from the empty callbacks: %.3e\n", worst);
    expectNear (worst, 0.0, 1.0e-6, "empty callbacks do not change the fade");
}

void placementChangeCrossfades()
{
    std::printf ("a placement change crossfades\n");

    constexpr int block = 64;
    Band b = bell (1000.0, 12.0, 2.0);
    b.placement = Placement::stereo;

    BandChain<4, 2> chain;
    Tone t;
    chain.prepare (kSr, block);
    chain.setBand (0, b);
    pump (chain, t, 200, block, nullptr);

    std::vector<float> before;
    pump (chain, t, 1, block, &before);
    const double lastBefore = before.back();

    b.placement = Placement::side;
    chain.setBand (0, b);

    std::vector<float> after;
    pump (chain, t, 1, block, &after);

    double typical = 0.0;
    for (size_t i = 1; i < before.size(); ++i)
        typical = std::max (typical, std::abs (double (before[i]) - double (before[i - 1])));

    const double seam = std::abs (double (after.front()) - lastBefore);
    std::printf ("  step across the placement change: %.5f (signal's own slope %.5f)\n",
                 seam, typical);
    expectTrue (seam < typical * 2.0 + 1.0e-4,
                "a placement change does not step beyond the signal's own slope");

    std::vector<float> settled;
    pump (chain, t, 32, block, &settled);
    double peakBefore = 0.0, peakAfter = 0.0;
    for (float v : before)  peakBefore = worseOf (peakBefore, std::abs (double (v)));
    for (size_t i = settled.size() / 2; i < settled.size(); ++i)
        peakAfter = worseOf (peakAfter, std::abs (double (settled[i])));

    std::printf ("  mid-channel peak: %.4f boosted -> %.4f once side-placed\n",
                 peakBefore, peakAfter);
    expectTrue (peakAfter < peakBefore * 0.6,
                "a placement change reaches the DSP at all");
}

void listenCapacityIsHonoured()
{
    std::printf ("the listen buffer's capacity guard\n");

    constexpr int block = 64;
    BandChain<4, 2> chain;
    chain.prepare (kSr, block);
    chain.setBand (0, bell (1000.0, 12.0, 2.0));

    std::vector<float> l (size_t (block), 0.0f), r (size_t (block), 0.0f);
    float* ch[2] = { l.data(), r.data() };

    const int capacity = block / 2;
    const int margin = 64;
    std::vector<float> lb (size_t (capacity + margin), -12345.0f);
    std::vector<float> rb (size_t (capacity + margin), -12345.0f);
    float* listen[2] = { lb.data(), rb.data() };

    Tone t;
    for (int s = 0; s < block; ++s) { l[size_t (s)] = t.next(); r[size_t (s)] = l[size_t (s)]; }
    chain.process (ch, 2, block, nullptr, 0, -1, nullptr, 0, 0, listen, capacity);

    bool clobbered = false;
    for (int i = capacity; i < capacity + margin; ++i)
        if (lb[size_t (i)] != -12345.0f || rb[size_t (i)] != -12345.0f)
            clobbered = true;

    std::printf ("  sentinel past a %d-sample capacity intact: %s\n",
                 capacity, clobbered ? "NO" : "yes");
    expectTrue (! clobbered, "an undersized listen buffer is not written past");
}

void structuralChangeSparesOtherBands()
{
    std::printf ("a structural change spares the other bands\n");

    constexpr int block = 64;
    BandChain<4, 2> chain;
    chain.prepare (kSr, block);

    Band cut;
    cut.enabled = true; cut.shape = Shape::lowCut;
    cut.frequencyHz = 200.0; cut.q = 1.0; cut.slopeDbPerOct = 48.0;
    chain.setBand (0, cut);

    Band other = bell (1000.0, 0.0, 1.0);
    chain.setBand (1, other);

    struct Low { double p = 0.0;
                 float next() { const float v = float (0.5 * std::sin (p));
                                p += 2.0 * kPi * 40.0 / kSr;
                                if (p > 2.0 * kPi) p -= 2.0 * kPi; return v; } } low;

    std::vector<float> l (size_t (block), 0.0f), r (size_t (block), 0.0f);
    float* ch[2] = { l.data(), r.data() };
    auto run = [&] (int blocks, double& worst)
    {
        worst = 0.0;
        for (int i = 0; i < blocks; ++i)
        {
            for (int s = 0; s < block; ++s) { l[size_t (s)] = low.next(); r[size_t (s)] = l[size_t (s)]; }
            chain.process (ch, 2, block);
            for (int s = 0; s < block; ++s)
                worst = worseOf (worst, std::abs (double (l[size_t (s)])));
        }
    };

    double floorLevel = 0.0;
    run (1500, floorLevel);
    run (150, floorLevel);

    other.enabled = false;
    chain.setBand (1, other);

    double during = 0.0, after = 0.0;
    run (16, during);
    run (64, after);

    auto toDb = [] (double a) { return 20.0 * std::log10 (std::max (a, 1e-30)); };
    std::printf ("  floor %.2f dBFS, during %.2f dBFS, after %.2f dBFS\n",
                 toDb (floorLevel), toDb (during), toDb (after));

    expectTrue (toDb (during) - toDb (floorLevel) < 6.0,
                "toggling another band does not leak during the crossfade");
    expectTrue (toDb (after) - toDb (floorLevel) < 6.0,
                "toggling another band does not leak after the crossfade");
}

void detectorAgreesAcrossPanning()
{
    std::printf ("the detector is panning-independent\n");

    constexpr int block = 32;
    auto envelopeFor = [&] (int pan)
    {
        BandChain<4, 2> chain;
        chain.prepare (kSr, block);
        Band b = bell (1000.0, -18.0, 1.0);
        b.dynOn = true;
        b.dynThresholdDb = -12.0;
        b.dynAttackMs = 5.0;
        b.dynReleaseMs = 50.0;
        b.placement = Placement::stereo;
        chain.setBand (0, b);

        std::vector<float> l (size_t (block), 0.0f), r (size_t (block), 0.0f);
        float* ch[2] = { l.data(), r.data() };
        Tone t;
        for (int i = 0; i < int (0.5 * kSr / block); ++i)
        {
            for (int s = 0; s < block; ++s)
            {
                const float v = t.next() * 0.7079f;
                l[size_t (s)] = v;
                r[size_t (s)] = pan == 0 ? v : pan == 1 ? 0.0f : -v;
            }
            chain.process (ch, 2, block);
        }
        return double (chain.liveDynamicEnvelopeDb (0));
    };

    const double centred = envelopeFor (0);
    const double hardLeft = envelopeFor (1);
    const double pureSide = envelopeFor (2);
    const double spread = std::max (std::max (centred, hardLeft), pureSide)
                        - std::min (std::min (centred, hardLeft), pureSide);

    std::printf ("  centred %.2f, hard left %.2f, pure side %.2f -> spread %.2f dB\n",
                 centred, hardLeft, pureSide, spread);
    expectTrue (spread < 0.5, "the detector reads the same level at any pan");
}

void envelopeEngagesPromptly()
{
    std::printf ("the envelope engages within an attack\n");

    constexpr int block = 32;
    BandChain<4, 2> chain;
    chain.prepare (kSr, block);
    Band b = bell (200.0, -12.0, 1.0);
    b.dynOn = true;
    b.dynThresholdDb = -18.0;
    b.dynAttackMs = 20.0;
    b.dynReleaseMs = 40.0;
    chain.setBand (0, b);

    std::vector<float> l (size_t (block), 0.0f), r (size_t (block), 0.0f);
    float* ch[2] = { l.data(), r.data() };
    struct Low { double p = 0.0;
                 float next() { const float v = float (0.5 * std::sin (p));
                                p += 2.0 * kPi * 200.0 / kSr;
                                if (p > 2.0 * kPi) p -= 2.0 * kPi; return v; } } low;

    int crossed = -1;
    for (int i = 0; i < int (0.5 * kSr / block); ++i)
    {
        for (int s = 0; s < block; ++s) { l[size_t (s)] = low.next(); r[size_t (s)] = l[size_t (s)]; }
        chain.process (ch, 2, block);
        if (crossed < 0 && chain.liveDynamicEnvelopeDb (0) > -18.0f)
            crossed = i;
    }

    const double ms = crossed < 0 ? 1.0e9 : 1000.0 * double ((crossed + 1) * block) / kSr;
    std::printf ("  threshold crossed at %.2f ms (attack is 20 ms)\n", ms);
    expectTrue (ms < 40.0, "the envelope crosses its threshold within two attacks");
}

void disabledBandRunsNoDetector()
{
    std::printf ("a disabled band runs no detector\n");

    constexpr int block = 32;
    BandChain<4, 2> chain;
    chain.prepare (kSr, block);

    Band b = bell (1000.0, -12.0, 1.0);
    b.dynOn = true;
    b.dynThresholdDb = -40.0;
    b.dynAttackMs = 5.0;
    b.dynReleaseMs = 50.0;
    b.enabled = true;
    chain.setBand (0, b);

    std::vector<float> l (size_t (block), 0.0f), r (size_t (block), 0.0f);
    float* ch[2] = { l.data(), r.data() };
    Tone t;
    auto run = [&] (int blocks)
    {
        for (int i = 0; i < blocks; ++i)
        {
            for (int s = 0; s < block; ++s) { l[size_t (s)] = t.next(); r[size_t (s)] = l[size_t (s)]; }
            chain.process (ch, 2, block);
        }
    };

    run (int (0.3 * kSr / block));
    const double ducking = chain.liveDynamicOffsetDb (0);

    b.enabled = false;
    chain.setBand (0, b);
    run (int (0.3 * kSr / block));

    const double offset = chain.liveDynamicOffsetDb (0);
    const double env = chain.liveDynamicEnvelopeDb (0);
    std::printf ("  ducking %.3f dB while on; off -> offset %.3f dB, envelope %.1f dB\n",
                 ducking, offset, env);
    expectTrue (std::abs (ducking) > 1.0, "the band really was ducking while on");
    expectNear (offset, 0.0, 1.0e-6, "an off band reports no dynamic offset");
    expectTrue (env <= -179.0, "an off band's detector never ran");
}

void envelopeRecoversFromNonFinite()
{
    std::printf ("the envelope recovers from a non-finite time\n");

    constexpr int block = 32;
    BandChain<4, 2> chain;
    chain.prepare (kSr, block);

    Band b = bell (1000.0, -12.0, 1.0);
    b.dynOn = true;
    b.dynThresholdDb = -30.0;
    b.dynAttackMs = std::numeric_limits<double>::quiet_NaN();
    b.dynReleaseMs = std::numeric_limits<double>::quiet_NaN();
    chain.setBand (0, b);

    std::vector<float> l (size_t (block), 0.0f), r (size_t (block), 0.0f);
    float* ch[2] = { l.data(), r.data() };
    Tone t;
    for (int i = 0; i < 200; ++i)
    {
        for (int s = 0; s < block; ++s) { l[size_t (s)] = t.next(); r[size_t (s)] = l[size_t (s)]; }
        chain.process (ch, 2, block);
    }

    const bool finiteUnderNaN = std::isfinite (chain.liveDynamicEnvelopeDb (0));

    b.dynAttackMs = 20.0;
    b.dynReleaseMs = 40.0;
    chain.setBand (0, b);
    for (int i = 0; i < 400; ++i)
    {
        for (int s = 0; s < block; ++s) { l[size_t (s)] = t.next(); r[size_t (s)] = l[size_t (s)]; }
        chain.process (ch, 2, block);
    }

    const double env = chain.liveDynamicEnvelopeDb (0);
    std::printf ("  finite while NaN: %s; after repair: %.2f dB\n",
                 finiteUnderNaN ? "yes" : "no", env);
    expectTrue (finiteUnderNaN, "a NaN attack time does not produce a NaN envelope");
    expectTrue (std::isfinite (env) && env > -100.0,
                "the envelope recovers once the times are sane again");
}

void cutAttenuationAcrossSlopes()
{
    std::puts ("Cut attenuation across slopes");
    const double want = -10.0 * std::log10 (17.0);
    double worst = 0.0;
    int worstSlope = 0;
    bool worstLow = true;
    for (Shape shape : { Shape::lowCut, Shape::highCut })
        for (int slope = 6; slope <= 96; slope += 6)
        {
            Band b;
            b.enabled = true; b.shape = shape; b.frequencyHz = 1000.0;
            b.q = 1.0; b.slopeDbPerOct = double (slope);
            BandDesign d;
            d.build (b, kSr);

            const double oct = 12.0 / double (slope);
            const double f = shape == Shape::lowCut ? 1000.0 / std::exp2 (oct)
                                                    : 1000.0 * std::exp2 (oct);
            double mag = 1.0;
            for (int k = 0; k < d.numSections; ++k)
                mag *= std::abs (d.sections[k].response (2.0 * kPi * f / kSr));
            const double err = std::abs (20.0 * std::log10 (mag) - want);
            if (err > worst || ! std::isfinite (err))
            {
                worst = worseOf (worst, err);
                worstSlope = slope;
                worstLow = shape == Shape::lowCut;
            }
        }

    std::printf ("  every slope, both cuts: worst %.3f dB off %.2f dB (%s, %d dB/oct)\n",
                 worst, want, worstLow ? "low cut" : "high cut", worstSlope);
    // A one-pole cut bends near Nyquist, allowing about 0.18 dB deviation.
    expectTrue (worst < 0.25, "cut attenuation stays within 0.25 dB of the Butterworth prediction");
}

void parametersGlideAtTheirTimeConstants()
{
    std::printf ("parameters glide at their time constants\n");

    constexpr int block = BandChain<4, 2>::updateInterval;
    const double alpha = 1.0 - std::exp (-(double (block) / kSr) / 0.035);
    const double coefAlpha = 1.0 - std::exp (-(double (block) / kSr) / 0.015);

    BandChain<4, 2> chain;
    Band b = bell (100.0, 0.0, 1.0);
    chain.setBand (0, b);
    chain.prepare (kSr, block);

    std::vector<float> l (size_t (block), 0.0f), r (size_t (block), 0.0f);
    float* ch[2] = { l.data(), r.data() };
    for (int i = 0; i < 10; ++i)
        chain.process (ch, 2, block);

    const BandDesign before = [&] { BandDesign d; d.build (chain.smoothedBand (0), kSr); return d; }();

    b.frequencyHz = 10000.0;
    b.q = 8.0;
    b.gainDb = 0.05;
    chain.setBand (0, b);
    chain.process (ch, 2, block);

    const Band& s = chain.smoothedBand (0);
    const double wantF = std::exp (std::log (100.0) + (std::log (10000.0) - std::log (100.0)) * alpha);
    const double wantQ = std::exp (std::log (1.0) + (std::log (8.0) - std::log (1.0)) * alpha);
    std::printf ("  one step: freq %.4f (want %.4f), q %.6f (want %.6f), gain %.8f (want %.8f)\n",
                 s.frequencyHz, wantF, s.q, wantQ, s.gainDb, 0.05 * alpha);
    expectNear (s.frequencyHz / wantF, 1.0, 1.0e-9, "frequency glides in log space at 35 ms");
    expectNear (s.q / wantQ, 1.0, 1.0e-9, "Q glides in log space at 35 ms");
    expectNear (s.gainDb, 0.05 * alpha, 1.0e-12, "a small gain step glides rather than snaps");

    BandDesign want = before;
    BandDesign target;
    target.build (s, kSr);
    slewToward (want, target, coefAlpha);
    double worst = 0.0;
    for (double f : { 100.0, 300.0, 1000.0, 3000.0, 10000.0 })
    {
        const double w = 2.0 * kPi * f / kSr;
        double mag = 1.0;
        for (int k = 0; k < want.numSections; ++k)
            mag *= std::abs (want.sections[k].response (w));
        worst = worseOf (worst, std::abs (chain.magnitudeDb (f) - 20.0 * std::log10 (mag)));
    }
    std::printf ("  coefficient slew: worst %.3e dB from a 15 ms model\n", worst);
    expectTrue (worst < 1.0e-6, "coefficients slew at 15 ms");
}

void stabilityBoundaryIsRefused()
{
    std::printf ("the stability test refuses the unit circle itself\n");

    auto bq = [] (double a1, double a2) { Biquad b; b.a1 = a1; b.a2 = a2; return b; };
    expectTrue (design::usable (bq (0.0, 0.5)),         "a stable section is usable");
    expectTrue (! design::usable (bq (0.0, 1.0)),       "|a2| = 1 (poles on the circle) is refused");
    expectTrue (! design::usable (bq (0.0, -1.0)),      "a2 = -1 is refused");
    expectTrue (! design::usable (bq (1.5, 0.5)),       "|a1| = 1 + a2 (a pole at z = -1) is refused");
    expectTrue (! design::usable (bq (-1.5, 0.5)),      "|a1| = 1 + a2 (a pole at z = +1) is refused");
    expectTrue (design::usable (bq (1.4999, 0.5)),      "just inside the triangle is usable");
}

void listenOutputIsAlwaysWritten()
{
    std::printf ("listen output is written even with nothing to play\n");

    constexpr int block = 64;
    BandChain<4, 2> chain;
    Band off = bell (1000.0, 6.0, 1.0);
    off.enabled = false;
    chain.setBand (0, off);
    chain.prepare (kSr, block);

    std::vector<float> l (size_t (block), 0.3f), r (size_t (block), 0.3f);
    std::vector<float> lb (size_t (block), 99.0f), rb (size_t (block), 99.0f);
    float* ch[2] = { l.data(), r.data() };
    float* listen[2] = { lb.data(), rb.data() };
    chain.process (ch, 2, block, nullptr, 0, -1, nullptr, 0, 0, listen, block);

    bool silent = true;
    for (int i = 0; i < block; ++i)
        silent = silent && lb[size_t (i)] == 0.0f && rb[size_t (i)] == 0.0f;
    expectTrue (silent, "listen on a band with nothing to play writes silence");
}

void toggledBandResumesWarm()
{
    std::printf ("a band switched off and back on resumes its settled filter\n");

    struct Case { double q; double offSeconds; const char* off; const char* on; };
    const Case cases[] = {
        { 4.0,  1.0, "Q 4, off 1 s: output while off is exactly the input to the band",
                     "Q 4, off 1 s: back on, identical to a band never switched off" },
        { 40.0, 0.1, "Q 40, off 100 ms: output while off is exactly the input to the band",
                     "Q 40, off 100 ms: back on, identical to a band never switched off" },
    };
    for (const Case& k : cases)
    {
        constexpr int block = 512;
        Band cut;
        cut.enabled = true; cut.shape = Shape::lowCut; cut.frequencyHz = 46.0;
        cut.slopeDbPerOct = 18.0; cut.q = k.q;
        Band cutOff = cut;
        cutOff.enabled = false;
        const Band ahead = bell (60.0, 6.0, 1.0);

        auto render = [&] (bool toggle, bool bandIn)
        {
            auto owner = std::make_unique<BandChain<4, 2>>();
            auto& chain = *owner;
            chain.setBand (0, ahead);
            chain.setBand (1, bandIn ? cut : cutOff);
            chain.prepare (kSr, block);
            const int tOff = (int (2.0 * kSr) / block) * block;
            const int tOn = tOff + (int (k.offSeconds * kSr) / block + 1) * block;
            const int total = tOn + int (0.5 * kSr);
            std::vector<float> out (static_cast<size_t> (total));
            std::vector<float> l (block), r (block);
            for (int done = 0; done + block <= total; done += block)
            {
                if (toggle && done == tOff) chain.setBand (1, cutOff);
                if (toggle && done == tOn)  chain.setBand (1, cut);
                for (int i = 0; i < block; ++i)
                    l[size_t (i)] = r[size_t (i)] = float (0.25 * std::sin (2.0 * kPi * 46.0 * double (done + i) / kSr));
                float* p[2] = { l.data(), r.data() };
                chain.process (p, 2, block);
                std::copy (l.begin(), l.end(), out.begin() + done);
            }
            return std::make_tuple (out, tOff, tOn);
        };

        const auto [got, tOff, tOn] = render (true, true);
        const auto always = std::get<0> (render (false, true));
        const auto never = std::get<0> (render (false, false));
        const int fade = int (0.050 * kSr) + block;
        double offErr = 0.0, onErr = 0.0;
        for (int i = tOff + fade; i < tOn; ++i)
            offErr = worseOf (offErr, std::abs (double (got[size_t (i)]) - never[size_t (i)]));
        for (int i = tOn + fade; i < int (got.size()) - block; ++i)
            onErr = worseOf (onErr, std::abs (double (got[size_t (i)]) - always[size_t (i)]));
        expectNear (offErr, 0.0, 1.0e-6, k.off);
        expectNear (onErr, 0.0, 1.0e-6, k.on);
    }
}

void onOffFadesOverFiftyMilliseconds()
{
    std::printf ("switching a band on or off fades over 50 ms\n");

    constexpr int block = 32;
    Band cut;
    cut.enabled = true; cut.shape = Shape::lowCut; cut.frequencyHz = 500.0;
    cut.slopeDbPerOct = 24.0; cut.q = 1.0;
    Band cutOff = cut;
    cutOff.enabled = false;

    auto owner = std::make_unique<BandChain<4, 2>>();
    auto& chain = *owner;
    chain.setBand (0, cut);
    chain.prepare (kSr, block);
    auto tone = [] (int n) { return float (0.25 * std::sin (2.0 * kPi * 60.0 * double (n) / kSr)); };
    std::vector<float> l (block), r (block);
    int n = 0;
    auto run = [&] (int blocks, std::vector<float>* out)
    {
        for (int k = 0; k < blocks; ++k)
        {
            for (int i = 0; i < block; ++i) l[size_t (i)] = r[size_t (i)] = tone (n + i);
            float* p[2] = { l.data(), r.data() };
            chain.process (p, 2, block);
            if (out != nullptr) out->insert (out->end(), l.begin(), l.end());
            n += block;
        }
    };
    run (int (kSr) / block, nullptr);
    const int start = n;
    chain.setBand (0, cutOff);
    std::vector<float> fade;
    run (int (0.1 * kSr) / block, &fade);

    auto gAt = [&] (double seconds)
    {
        double num = 0.0, den = 0.0;
        const int c = int (seconds * kSr);
        for (int i = c - 48; i < c + 48; ++i)
        {
            const double d = tone (start + i);
            num += double (fade[size_t (i)]) * d;
            den += d * d;
        }
        return num / den;
    };
    expectNear (gAt (0.025), 0.5, 0.05, "half way through an on/off fade at 25 ms");
    expectNear (gAt (0.070), 1.0, 0.01, "an on/off fade is complete by 70 ms");
}

void unrelatedAutomationSurvivesStructuralFades()
{
    std::printf ("unrelated Side automation stays live through Mid structural fades\n");
    const int ragged[] = { 1, 17, 63, 257, 1024, 5, 511 };
    double worst = 0.0;
    for (double sr : { 48000.0, 96000.0 })
        for (bool irregular : { false, true })
            for (int toggleBand : { 0, 1 })
                for (int event = 0; event < 3; ++event)
                    for (int parameter = 0; parameter < 6; ++parameter)
                        for (int offsetMs : { -20, 0, 4 })
                        {
                            const int toggleAt = int (0.25 * sr);
                            const int automateAt = toggleAt + int (double (offsetMs) * sr / 1000.0);
                            const int total = toggleAt + int (0.15 * sr);
                            Band toggled = bell (400.0, 9.0, 1.0);
                            toggled.placement = Placement::mid;
                            toggled.enabled = event != 1;
                            Band moving = bell (parameter == 1 || parameter >= 4 ? 500.0 : 1000.0,
                                                parameter == 0 ? -3.0 : -12.0,
                                                parameter == 2 || parameter == 5 ? 0.5 : 1.0);
                            moving.placement = Placement::side;
                            if (parameter == 3)
                            {
                                moving.dynOn = true;
                                moving.dynThresholdDb = -6.0;
                                moving.dynAttackMs = 5.0;
                            }
                            if (parameter >= 4)
                            {
                                moving.shape = Shape::lowCut;
                                moving.slopeDbPerOct = 24.0;
                            }
                            const double toneHz = parameter == 1 ? 1500.0 : parameter == 2 ? 1600.0 : 1000.0;
                            auto render = [&] (bool toggle, bool automate)
                            {
                                auto chain = std::make_unique<BandChain<12, 2>>();
                                chain->setBand (toggleBand, toggled);
                                chain->setBand (1 - toggleBand, moving);
                                chain->prepare (sr, 1024);
                                std::vector<float> output (size_t (total), 0.0f);
                                std::vector<float> left (1024), right (1024);
                                int done = 0, blockIndex = 0;
                                while (done < total)
                                {
                                    if (toggle && done == toggleAt)
                                    {
                                        Band changed = toggled;
                                        if (event == 2) changed.shape = Shape::highShelf;
                                        else changed.enabled = event == 1;
                                        chain->setBand (toggleBand, changed);
                                    }
                                    if (automate && done == automateAt)
                                    {
                                        Band changed = moving;
                                        if (parameter == 0) changed.gainDb = -12.0;
                                        if (parameter == 1 || parameter == 4) changed.frequencyHz = 1500.0;
                                        if (parameter == 2) changed.q = 4.0;
                                        if (parameter == 3) changed.dynThresholdDb = -36.0;
                                        if (parameter == 5) changed.q = 1.2;
                                        chain->setBand (1 - toggleBand, changed);
                                    }
                                    int n = irregular ? ragged[blockIndex++ % 7] : 512;
                                    n = std::min (n, total - done);
                                    if (done < toggleAt) n = std::min (n, toggleAt - done);
                                    if (done < automateAt) n = std::min (n, automateAt - done);
                                    for (int i = 0; i < n; ++i)
                                    {
                                        const double t = double (done + i) / sr;
                                        const double mid = 0.075 * std::sin (2.0 * kPi * 300.0 * t);
                                        const double side = 0.1 * std::sin (2.0 * kPi * toneHz * t);
                                        left[size_t (i)] = float (mid + side);
                                        right[size_t (i)] = float (mid - side);
                                    }
                                    float* channels[] = { left.data(), right.data() };
                                    chain->process (channels, 2, n);
                                    for (int i = 0; i < n; ++i)
                                        output[size_t (done + i)] = 0.5f * (left[size_t (i)] - right[size_t (i)]);
                                    done += n;
                                }
                                return output;
                            };
                            const auto held = render (false, false);
                            const auto heldToggle = render (true, false);
                            const auto control = render (false, true);
                            const auto subject = render (true, true);
                            double staticError = 0.0, automationError = 0.0, response = 0.0;
                            for (int i = std::min (toggleAt, automateAt); i < total; ++i)
                            {
                                const size_t j = size_t (i);
                                staticError = worseOf (staticError, std::abs (double (heldToggle[j]) - held[j]));
                                automationError = worseOf (automationError, std::abs (double (subject[j]) - control[j]));
                                response = worseOf (response, std::abs (double (control[j]) - held[j]));
                            }
                            char label[160];
                            std::snprintf (label, sizeof (label), "Side automation param=%d event=%d band=%d offset=%d @%.0f %s",
                                           parameter, event, toggleBand + 1, offsetMs, sr, irregular ? "ragged" : "512");
                            expectNear (staticError, 0.0, 1.0e-6, "Mid change alone preserves Side audio");
                            expectTrue (std::isfinite (response) && response > 1.0e-4, "control automation changes audio");
                            expectNear (automationError, 0.0, 1.0e-6, label);
                            worst = worseOf (worst, automationError);
                        }
    std::printf ("  worst unrelated automation difference: %.9g\n", worst);
}

void queuedStructuralChangesWaitForTheCurrentFade()
{
    std::printf ("queued structural changes wait for the current fade and then complete\n");
    const int ragged[] = { 1, 17, 63, 257, 1024, 5, 511 };
    for (double sr : { 48000.0, 96000.0 })
        for (bool irregular : { false, true })
            for (int event = 0; event < 5; ++event)
            {
                const int firstAt = int (0.25 * sr);
                const int earlyAt = firstAt + int (0.010 * sr);
                const int laterAt = firstAt + int (0.050 * sr);
                const int total = firstAt + int (0.15 * sr);
                Band mid = bell (400.0, 9.0, 1.0);
                mid.placement = Placement::mid;
                Band side = bell (1000.0, -12.0, 1.0);
                side.placement = Placement::side;
                side.enabled = event != 1;
                if (event == 3)
                {
                    side.shape = Shape::lowCut;
                    side.slopeDbPerOct = 12.0;
                }
                auto render = [&] (bool early, bool change)
                {
                    auto chain = std::make_unique<BandChain<12, 2>>();
                    chain->setBand (0, mid);
                    chain->setBand (1, side);
                    chain->prepare (sr, 1024);
                    std::vector<float> output (size_t (total), 0.0f);
                    std::vector<float> left (1024), right (1024);
                    int done = 0, blockIndex = 0;
                    while (done < total)
                    {
                        if (done == firstAt && (early || event == 4))
                        {
                            Band changed = mid;
                            changed.enabled = false;
                            chain->setBand (0, changed);
                        }
                        if (change && done == (early ? earlyAt : laterAt))
                        {
                            Band changed = event == 4 ? mid : side;
                            if (event == 0) changed.enabled = false;
                            if (event == 1) changed.enabled = true;
                            if (event == 2) changed.shape = Shape::highShelf;
                            if (event == 3) changed.slopeDbPerOct = 24.0;
                            chain->setBand (event == 4 ? 0 : 1, changed);
                        }
                        int n = irregular ? ragged[blockIndex++ % 7] : 512;
                        n = std::min (n, total - done);
                        for (int boundary : { firstAt, earlyAt, laterAt })
                            if (done < boundary) n = std::min (n, boundary - done);
                        for (int i = 0; i < n; ++i)
                        {
                            const double t = double (done + i) / sr;
                            const double m = 0.075 * std::sin (2.0 * kPi * 300.0 * t);
                            const double s = 0.1 * std::sin (2.0 * kPi * 600.0 * t);
                            left[size_t (i)] = float (m + s);
                            right[size_t (i)] = float (m - s);
                        }
                        float* channels[] = { left.data(), right.data() };
                        chain->process (channels, 2, n);
                        for (int i = 0; i < n; ++i)
                            output[size_t (done + i)] = 0.5f * (left[size_t (i)]
                                + (event == 4 ? right[size_t (i)] : -right[size_t (i)]));
                        done += n;
                    }
                    return output;
                };
                const auto subject = render (true, true);
                const auto control = render (false, true);
                const auto held = render (false, false);
                double error = 0.0, response = 0.0;
                for (int i = firstAt; i < total; ++i)
                {
                    error = worseOf (error, std::abs (double (subject[size_t (i)]) - control[size_t (i)]));
                    response = worseOf (response, std::abs (double (control[size_t (i)]) - held[size_t (i)]));
                }
                char label[120];
                std::snprintf (label, sizeof (label), "queued event=%d @%.0f %s matches delayed control",
                               event, sr, irregular ? "ragged" : "512");
                expectTrue (std::isfinite (response) && response > 1.0e-4, "queued control changes audio");
                expectNear (error, 0.0, 1.0e-6, label);
            }
}
}

int main()
{
    std::printf ("Rook EQ crossfade and drawn-curve checks.\n\n");

    curveMatchesTheFilterItDescribes();
    crossfadeIsLinearAndFifteenMilliseconds();
    zeroLengthBlockDoesNotAdvanceTheFade();
    placementChangeCrossfades();
    listenCapacityIsHonoured();
    disabledBandRunsNoDetector();
    envelopeRecoversFromNonFinite();
    structuralChangeSparesOtherBands();
    cutAttenuationAcrossSlopes();
    parametersGlideAtTheirTimeConstants();
    listenOutputIsAlwaysWritten();
    stabilityBoundaryIsRefused();
    detectorAgreesAcrossPanning();
    envelopeEngagesPromptly();
    toggledBandResumesWarm();
    onOffFadesOverFiftyMilliseconds();
    unrelatedAutomationSurvivesStructuralFades();
    queuedStructuralChangesWaitForTheCurrentFade();

    std::printf ("\n%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
