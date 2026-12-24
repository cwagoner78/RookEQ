#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <random>
#include <vector>

#include "dsp/BandChain.h"

using namespace rookeq;

template <typename T>
static T worseOf (T a, T b) { return b != b ? b : std::max (a, b); }

static int failures = 0;
static int checks = 0;

static void expectTrue (bool ok, const char* what)
{
    ++checks;
    if (! ok) { ++failures; std::printf ("  FAIL %s\n", what); }
}

static void expectNear (double got, double want, double tol, const char* what)
{
    ++checks;
    if (! (std::abs (got - want) <= tol))
    {
        ++failures;
        std::printf ("  FAIL %-64s got %.10f want %.10f (tol %.1e)\n", what, got, want, tol);
    }
}

namespace
{
constexpr double kSr = 48000.0;

Band bellAt (double freq, double gainDb)
{
    Band b;
    b.enabled = true;
    b.shape = Shape::bell;
    b.frequencyHz = freq;
    b.gainDb = gainDb;
    b.q = 1.0;
    b.placement = Placement::stereo;
    return b;
}

template <typename Chain>
void settle (Chain& chain, int n, int settleBlocks)
{
    std::vector<float> l (size_t (n), 0.0f), r (size_t (n), 0.0f);
    float* p[2] = { l.data(), r.data() };
    for (int i = 0; i < settleBlocks; ++i)
        chain.process (p, 2, n);
}

double peakAbs (const std::vector<float>& v)
{
    double m = 0.0;
    for (float x : v) m = worseOf (m, std::abs (double (x)));
    return m;
}

// Poison the stack so a missing write cannot pass as silence.
template <typename F>
void onPoisonedStack (F& f)
{
    {
        void (*volatile fill) () = [] { volatile float junk[16384]; for (auto& x : junk) x = 1.0f; };
        fill();
    }
    void (*volatile call) (F&) = [] (F& g) { g(); };
    call (f);
}

enum class AuditionRoute { centred, side, left, right, independent };

// Filter the two source channels independently to avoid repeating the routing under test.
void checkAuditionRouting (bool external, Placement placement, int mainChans,
                           int keyChans, AuditionRoute route, const char* label)
{
    constexpr int count = 1103, capacity = 512;
    Band b = bellAt (1000.0, -18.0);
    b.dynOn = true;
    b.dynExternalSidechain = external;
    b.dynThresholdDb = -50.0;
    b.dynAttackMs = 5.0;
    b.dynReleaseMs = 50.0;
    b.placement = placement;

    std::vector<float> sourceL (count), sourceR (count), mainL (count), mainR (count);
    for (int i = 0; i < count; ++i)
    {
        const double t = double (i) / kSr;
        const float a = float (0.31 * std::sin (2.0 * 3.14159265358979323846 * 997.0 * t)
                             + 0.17 * std::sin (2.0 * 3.14159265358979323846 * 313.0 * t));
        const float other = float (0.29 * std::sin (2.0 * 3.14159265358979323846 * 1207.0 * t + 0.7));
        sourceL[size_t (i)] = route == AuditionRoute::right ? 0.0f : a;
        sourceR[size_t (i)] = route == AuditionRoute::left ? 0.0f
                           : route == AuditionRoute::side ? -a
                           : route == AuditionRoute::independent ? other : a;
        if ((external ? keyChans : mainChans) == 1) sourceR[size_t (i)] = 0.0f;
        mainL[size_t (i)] = external ? other : sourceL[size_t (i)];
        mainR[size_t (i)] = external ? a : sourceR[size_t (i)];
    }

    auto filteredL = sourceL, filteredR = sourceR;
    BandDesign reference;
    buildListenDesign (b, kSr, reference);
    for (auto* channel : { &filteredL, &filteredR })
        for (int section = 0; section < reference.numSections; ++section)
        {
            Biquad filter = reference.sections[section];
            filter.reset();
            for (float& sample : *channel)
                sample = float (filter.processSample (double (sample)));
        }

    BandChain<2, 2> monitored, unmonitored;
    for (auto* chain : { &monitored, &unmonitored })
    {
        chain->setBand (0, b);
        chain->prepare (kSr, capacity);
    }
    auto controlL = mainL, controlR = mainR;
    std::vector<float> auditionL (count, 999.0f), auditionR (count, 999.0f);
    bool detectorIdentical = true;
    int done = 0;
    for (int block : { 257, 97, 512, 237 })
    {
        float* main[2] = { mainL.data() + done, mainR.data() + done };
        float* control[2] = { controlL.data() + done, controlR.data() + done };
        float* key[2] = { sourceL.data() + done, sourceR.data() + done };
        float* audition[2] = { auditionL.data() + done, auditionR.data() + done };
        monitored.process (main, mainChans, block, external ? key : nullptr, keyChans,
                           0, audition, block);
        unmonitored.process (control, mainChans, block, external ? key : nullptr, keyChans);
        detectorIdentical = detectorIdentical
            && monitored.liveDynamicOffsetDb (0) == unmonitored.liveDynamicOffsetDb (0)
            && monitored.liveDynamicEnvelopeDb (0) == unmonitored.liveDynamicEnvelopeDb (0);
        done += block;
    }

    double error = 0.0, expectedPeak = 0.0;
    for (int i = 0; i < count; ++i)
    {
        const float left = filteredL[size_t (i)], right = filteredR[size_t (i)];
        float wantL = left, wantR = right;
        if (external)
        {
            if (keyChans == 1) wantR = left;
            else if (mainChans == 1)
            {
                wantL = wantR = std::abs (left) >= std::abs (right) ? left : right;
            }
        }
        else if (mainChans == 1)
            wantL = wantR = placement == Placement::side ? 0.0f : left;
        else if (placement != Placement::stereo)
            wantL = wantR = 0.5f * (left + (placement == Placement::mid ? right : -right));

        expectedPeak = worseOf (expectedPeak, double (std::max (std::abs (wantL), std::abs (wantR))));
        error = worseOf (error, std::abs (double (auditionL[size_t (i)]) - wantL));
        error = worseOf (error, std::abs (double (auditionR[size_t (i)]) - wantR));
    }

    char what[240];
    std::snprintf (what, sizeof (what), "%s: filtered monitor channels, sign and level", label);
    expectNear (error, 0.0, 2.0e-6, what);
    const bool silentSide = ! external && mainChans == 1 && placement == Placement::side;
    std::snprintf (what, sizeof (what), "%s: fixture contains an audible, triggering key or an absent mono side", label);
    expectTrue (silentSide ? expectedPeak == 0.0
                          : expectedPeak > 0.1 && unmonitored.liveDynamicOffsetDb (0) < -0.1f, what);
    std::snprintf (what, sizeof (what), "%s: monitoring leaves main audio and dynamics bit-identical", label);
    expectTrue (mainL == controlL && mainR == controlR && detectorIdentical, what);
}
}

void dynamicsResumesAfterSilence()
{
    std::printf ("dynamics resumes after silence without an extra attack delay\n");
    const int ragged[] = { 1, 17, 63, 257, 1024, 5, 511 };
    double worst = 0.0;
    for (double sr : { 48000.0, 96000.0 })
        for (bool irregular : { false, true })
            for (bool external : { false, true })
                for (double gain : { -12.0, 12.0 })
                    for (double attack : { 5.0, 20.0 })
                        for (double silenceMs : { 250.0, 2000.0 })
                        {
                            Band b = bellAt (200.0, gain);
                            b.dynOn = true;
                            b.dynExternalSidechain = external;
                            b.dynThresholdDb = -18.0;
                            b.dynAttackMs = attack;
                            b.dynReleaseMs = 40.0;
                            const int signalLength = int (0.15 * sr);
                            auto render = [&] (double quietMs, double& restEnvelope)
                            {
                                auto chain = std::make_unique<BandChain<2, 2>>();
                                chain->setBand (0, b);
                                chain->prepare (sr, 1024);
                                const int start = int (quietMs * sr / 1000.0);
                                const int total = start + signalLength;
                                std::vector<float> output (size_t (signalLength), 0.0f);
                                std::vector<float> left (1024), right (1024), key (1024);
                                int done = 0, blockIndex = 0;
                                while (done < total)
                                {
                                    if (done == start)
                                    {
                                        restEnvelope = chain->liveDynamicEnvelopeDb (0);
                                        blockIndex = 0;
                                    }
                                    int n = irregular ? ragged[blockIndex++ % 7] : 32;
                                    n = std::min (n, total - done);
                                    if (done < start) n = std::min (n, start - done);
                                    for (int i = 0; i < n; ++i)
                                    {
                                        const int time = done + i - start;
                                        const float sample = time < 0 ? 0.0f : float (0.5 * std::sin (
                                            2.0 * 3.14159265358979323846 * 200.0 * double (time) / sr));
                                        left[size_t (i)] = right[size_t (i)] = key[size_t (i)] = sample;
                                    }
                                    float* channels[] = { left.data(), right.data() };
                                    float* keys[] = { key.data(), key.data() };
                                    chain->process (channels, 2, n, external ? keys : nullptr, external ? 2 : 0);
                                    if (done >= start)
                                        std::copy (left.begin(), left.begin() + n, output.begin() + done - start);
                                    done += n;
                                }
                                return output;
                            };
                            double freshEnvelope = 0.0, restEnvelope = 0.0;
                            const auto control = render (0.0, freshEnvelope);
                            const auto subject = render (silenceMs, restEnvelope);
                            double error = 0.0, response = 0.0;
                            for (int i = 0; i < signalLength; ++i)
                            {
                                error = worseOf (error, std::abs (double (subject[size_t (i)]) - control[size_t (i)]));
                                if (i < int (0.04 * sr))
                                {
                                    const double dry = 0.5 * std::sin (2.0 * 3.14159265358979323846 * 200.0 * double (i) / sr);
                                    response = worseOf (response, std::abs (double (control[size_t (i)]) - dry));
                                }
                            }
                            char label[180];
                            std::snprintf (label, sizeof (label), "after %.0f ms silence: %.0f Hz %s %s gain=%.0f attack=%.0f",
                                           silenceMs, sr, irregular ? "ragged" : "32", external ? "external" : "internal", gain, attack);
                            expectTrue (std::isfinite (response) && response > 0.05, "fresh dynamics changes the first 40 ms");
                            expectTrue (std::isfinite (restEnvelope) && restEnvelope < -170.0, "silence meter reaches its real floor");
                            expectNear (error, 0.0, 1.0e-6, label);
                            worst = worseOf (worst, error);
                        }
    std::printf ("  worst post-silence audio difference: %.9g\n", worst);

    for (double threshold : { -36.0, -18.0, -12.0 })
    {
        BandDynamics fresh, quiet;
        fresh.prepare (48000.0); quiet.prepare (48000.0);
        fresh.setParams (threshold, -12.0, 20.0, 40.0);
        quiet.setParams (-18.0, -12.0, 20.0, 40.0);
        fresh.reset (threshold); quiet.reset (-18.0);
        double silentOffset = 0.0;
        for (int i = 0; i < 48000; ++i) silentOffset = quiet.processSample (0.01f);
        expectNear (silentOffset, 0.0, 0.0, "below-threshold input remains dynamically neutral");
        quiet.setParams (threshold, -12.0, 20.0, 40.0);
        double error = 0.0;
        for (int i = 0; i < 9600; ++i)
            error = worseOf (error, std::abs (fresh.processSample (0.5f) - quiet.processSample (0.5f)));
        expectNear (error, 0.0, 1.0e-9, "threshold changes during inactivity leave no stale attack debt");
    }

    BandDynamics active;
    EnvelopeFollowerDb reference;
    active.prepare (48000.0); reference.prepare (48000.0);
    active.setParams (-18.0, -12.0, 20.0, 40.0); reference.setTimes (20.0, 40.0);
    active.reset (-6.0); reference.reset (-6.0);
    double error = 0.0;
    for (int i = 0; i < 48000; ++i)
    {
        const float input = (i / 4000) % 2 == 0 ? 0.5f : 0.25f;
        error = worseOf (error, std::abs (active.processSample (input)
            - dynamicGainDb (reference.processSample (input), -18.0, -12.0)));
    }
    expectNear (error, 0.0, 0.0, "already-active attack and release retain the original envelope law");

    active.reset (-6.0); reference.reset (-6.0);
    error = 0.0;
    for (int i = 0; i < 48000; ++i)
        error = worseOf (error, std::abs (active.processSample (0.0f)
            - dynamicGainDb (reference.processSample (0.0f), -18.0, -12.0)));
    expectNear (error, 0.0, 0.0, "release into silence retains the original law through inactivity");
    expectTrue (active.envelopeDb() < -179.0, "release telemetry reports silence below threshold");

    for (double levelDb : { -18.1, -18.0, -17.9 })
    {
        BandDynamics sparse;
        sparse.prepare (48000.0);
        sparse.setParams (-18.0, -12.0, 20.0, 40.0);
        sparse.reset (-40.0);
        const float input = float (std::pow (10.0, levelDb / 20.0));
        const double actualLevel = 20.0 * std::log10 (double (input));
        const double startingLevel = actualLevel > -18.0 ? -18.0 : -40.0;
        const double expected = dynamicGainDb (startingLevel + (actualLevel - startingLevel)
            * EnvelopeFollowerDb::coeffForTime (20.0, 48000.0), -18.0, -12.0);
        expectNear (sparse.processSample (input), expected, 1.0e-12, "isolated near-threshold peak uses the zero-gain starting point");
        for (int i = 0; i < 48000; ++i) sparse.processSample (0.01f);
        const double repeated = sparse.processSample (input);
        expectTrue (actualLevel <= -18.0 ? repeated == 0.0 : repeated < 0.0,
                    "quiet passages rearm above-threshold peaks without triggering below threshold");
    }

    active.setParams (-36.0, -12.0, 20.0, 40.0);
    active.reset (-12.0); reference.reset (-12.0);
    error = 0.0;
    for (int i = 0; i < 9600; ++i)
        error = worseOf (error, std::abs (active.processSample (0.25f)
            - dynamicGainDb (reference.processSample (0.25f), -36.0, -12.0)));
    expectNear (error, 0.0, 0.0, "lowering an active threshold preserves envelope continuity");
}

int main()
{
    dynamicsResumesAfterSilence();
    const int n = 4096;

    for (const auto route : { AuditionRoute::centred, AuditionRoute::side, AuditionRoute::left,
                              AuditionRoute::right, AuditionRoute::independent })
    {
        const char* name = route == AuditionRoute::centred ? "centred"
                         : route == AuditionRoute::side ? "pure side"
                         : route == AuditionRoute::left ? "hard left"
                         : route == AuditionRoute::right ? "hard right" : "independent L/R";
        char label[120];
        std::snprintf (label, sizeof (label), "internal stereo, %s", name);
        checkAuditionRouting (false, Placement::stereo, 2, 0, route, label);
        std::snprintf (label, sizeof (label), "external stereo, %s", name);
        checkAuditionRouting (true, Placement::stereo, 2, 2, route, label);
        std::snprintf (label, sizeof (label), "external stereo to mono main, %s", name);
        checkAuditionRouting (true, Placement::stereo, 1, 2, route, label);
    }
    for (const auto placement : { Placement::stereo, Placement::mid, Placement::side })
    {
        const char* name = placement == Placement::stereo ? "Stereo"
                         : placement == Placement::mid ? "Mid" : "Side";
        char label[120];
        std::snprintf (label, sizeof (label), "internal mono, %s band", name);
        checkAuditionRouting (false, placement, 1, 0, AuditionRoute::centred, label);
        std::snprintf (label, sizeof (label), "external right-only, %s band", name);
        checkAuditionRouting (true, placement, 2, 2, AuditionRoute::right, label);
        if (placement != Placement::stereo)
        {
            std::snprintf (label, sizeof (label), "internal independent L/R, %s band", name);
            checkAuditionRouting (false, placement, 2, 0, AuditionRoute::independent, label);
        }
    }
    checkAuditionRouting (true, Placement::stereo, 2, 1, AuditionRoute::centred,
                          "external mono key to stereo main");
    checkAuditionRouting (true, Placement::stereo, 1, 1, AuditionRoute::centred,
                          "external mono key to mono main");

    {
        std::mt19937 rng (7);
        std::uniform_real_distribution<float> u (-0.6f, 0.6f);
        std::vector<float> srcL (static_cast<size_t> (n)), srcR (static_cast<size_t> (n));
        for (int i = 0; i < n; ++i) { srcL[size_t (i)] = u (rng); srcR[size_t (i)] = u (rng); }

        BandChain<2, 2> off, onZeroGain;
        Band b = bellAt (1000.0, 0.0);
        Band bDyn = b;
        bDyn.dynOn = true;
        bDyn.dynThresholdDb = -40.0;
        bDyn.dynAttackMs = 5.0;
        bDyn.dynReleaseMs = 50.0;

        off.setBand (0, b);
        onZeroGain.setBand (0, bDyn);
        off.prepare (kSr, n);
        onZeroGain.prepare (kSr, n);
        settle (off, n, 5);
        settle (onZeroGain, n, 5);

        std::vector<float> l1 = srcL, r1 = srcR;
        std::vector<float> l2 = srcL, r2 = srcR;
        float* p1[2] = { l1.data(), r1.data() };
        float* p2[2] = { l2.data(), r2.data() };
        off.process (p1, 2, n);
        onZeroGain.process (p2, 2, n);

        bool identical = true;
        for (int i = 0; i < n; ++i)
            if (l1[size_t (i)] != l2[size_t (i)] || r1[size_t (i)] != r2[size_t (i)]) identical = false;
        expectTrue (identical, "dynOn=true with a 0dB ceiling is bit-identical to dynOn=false");
    }

    for (int bandIndex : { 0, 1 })
    {
        const int settleN = 512, burstBlocks = 40;
        Band b = bellAt (1000.0, 0.0);
        Band bDyn = b;
        bDyn.gainDb = -18.0;
        bDyn.dynOn = true;
        bDyn.dynThresholdDb = -30.0;
        bDyn.dynAttackMs = 5.0;
        bDyn.dynReleaseMs = 50.0;

        BandChain<2, 2> off, on;
        off.setBand (bandIndex, b);
        on.setBand (bandIndex, bDyn);
        off.prepare (kSr, settleN);
        on.prepare (kSr, settleN);

        std::vector<float> l (static_cast<size_t> (settleN)), r (static_cast<size_t> (settleN));
        float* p[2] = { l.data(), r.data() };
        for (int blk = 0; blk < burstBlocks; ++blk)
        {
            for (int i = 0; i < settleN; ++i)
            {
                const float s = float (std::sin (2.0 * 3.14159265358979323846 * 1000.0
                                                  * double (blk * settleN + i) / kSr));
                l[size_t (i)] = s; r[size_t (i)] = s;
            }
            std::vector<float> l1 = l, r1 = l;
            std::vector<float> l2 = l, r2 = l;
            float* p1[2] = { l1.data(), r1.data() };
            float* p2[2] = { l2.data(), r2.data() };
            off.process (p1, 2, settleN);
            on.process (p2, 2, settleN);
            if (blk == burstBlocks - 1)
            {
                const double peakOff = peakAbs (l1);
                const double peakOn = peakAbs (l2);
                const double reductionDb = 20.0 * std::log10 (peakOn / peakOff);
                expectTrue (reductionDb < -3.0 && reductionDb > -18.0,
                            bandIndex == 0 ? "band 0: a sustained loud tone produces a real, bounded reduction"
                                           : "band 1: the SAME check at a different band index (catches a wrong-index bug band 0 alone could not)");
            }
        }
        (void) p;
    }

    {
        std::mt19937 rng (11);
        std::uniform_real_distribution<float> u (-0.6f, 0.6f);
        std::vector<float> srcL (static_cast<size_t> (n)), srcR (static_cast<size_t> (n));
        for (int i = 0; i < n; ++i) { srcL[size_t (i)] = u (rng); srcR[size_t (i)] = u (rng); }

        Band cut;
        cut.enabled = true;
        cut.shape = Shape::lowCut;
        cut.frequencyHz = 200.0;
        cut.slopeDbPerOct = 24.0;
        cut.q = 1.0;
        Band cutDyn = cut;
        cutDyn.gainDb = -24.0;
        cutDyn.dynOn = true;
        cutDyn.dynThresholdDb = -60.0;

        BandChain<2, 2> off, on;
        off.setBand (0, cut);
        on.setBand (0, cutDyn);
        off.prepare (kSr, n);
        on.prepare (kSr, n);
        settle (off, n, 5);
        settle (on, n, 5);

        std::vector<float> l1 = srcL, r1 = srcR;
        std::vector<float> l2 = srcL, r2 = srcR;
        float* p1[2] = { l1.data(), r1.data() };
        float* p2[2] = { l2.data(), r2.data() };
        off.process (p1, 2, n);
        on.process (p2, 2, n);

        bool identical = true;
        for (int i = 0; i < n; ++i)
            if (l1[size_t (i)] != l2[size_t (i)] || r1[size_t (i)] != r2[size_t (i)]) identical = false;
        expectTrue (identical, "a low-cut with dynOn=true is bit-identical to dynOn=false (shapeUsesGain gates it)");
    }

    {
        const int settleN = 512, burstBlocks = 40;
        Band b = bellAt (1000.0, 0.0);
        Band bDyn = b;
        bDyn.gainDb = -18.0;
        bDyn.dynOn = true;
        bDyn.dynThresholdDb = -30.0;
        bDyn.dynAttackMs = 5.0;
        bDyn.dynReleaseMs = 50.0;

        BandChain<2, 2> off, on;
        off.setBand (0, b);
        on.setBand (0, bDyn);
        off.prepare (kSr, settleN);
        on.prepare (kSr, settleN);

        std::vector<float> l (static_cast<size_t> (settleN)), r (static_cast<size_t> (settleN));
        double peakOffLast = 0.0, peakOnLast = 0.0;
        for (int blk = 0; blk < burstBlocks; ++blk)
        {
            for (int i = 0; i < settleN; ++i)
            {
                const float s = float (std::sin (2.0 * 3.14159265358979323846 * 1000.0
                                                  * double (blk * settleN + i) / kSr));
                l[size_t (i)] = s; r[size_t (i)] = -s;
            }
            std::vector<float> l1 = l, r1 = r;
            std::vector<float> l2 = l, r2 = r;
            float* p1[2] = { l1.data(), r1.data() };
            float* p2[2] = { l2.data(), r2.data() };
            off.process (p1, 2, settleN);
            on.process (p2, 2, settleN);
            if (blk == burstBlocks - 1)
            {
                peakOffLast = std::max (peakAbs (l1), peakAbs (r1));
                peakOnLast = std::max (peakAbs (l2), peakAbs (r2));
            }
        }
        {
            const double reductionDb = 20.0 * std::log10 (peakOnLast / peakOffLast);
            expectTrue (reductionDb < -3.0 && reductionDb > -18.0,
                        "a stereo band's linked detector reacts to pure-side content with a real, bounded reduction");
        }
    }

    {
        const int settleN = 512, burstBlocks = 40;
        Band b = bellAt (1000.0, -18.0);
        b.dynOn = true;
        b.dynExternalSidechain = true;
        b.dynThresholdDb = -30.0;
        b.dynAttackMs = 5.0;
        b.dynReleaseMs = 50.0;

        BandChain<2, 2> chain;
        chain.setBand (0, b);
        chain.prepare (kSr, settleN);

        std::vector<float> mainL (static_cast<size_t> (settleN)), mainR (static_cast<size_t> (settleN));
        std::vector<float> scL (static_cast<size_t> (settleN)), scR (static_cast<size_t> (settleN));
        double peakScSilent = 0.0, peakScLoud = 0.0;

        for (int phase = 0; phase < 2; ++phase)
        {
            for (int blk = 0; blk < burstBlocks; ++blk)
            {
                for (int i = 0; i < settleN; ++i)
                {
                    const double t = double (blk * settleN + i) / kSr;
                    const float mainTone = float (std::sin (2.0 * 3.14159265358979323846 * 1000.0 * t));
                    const float scTone    = float (std::sin (2.0 * 3.14159265358979323846 * 1000.0 * t));
                    mainL[size_t (i)] = mainR[size_t (i)] = mainTone;
                    scL[size_t (i)]   = scR[size_t (i)]   = phase == 0 ? 0.0f : scTone;
                }
                float* mainP[2] = { mainL.data(), mainR.data() };
                float* scP[2]   = { scL.data(),   scR.data() };
                chain.process (mainP, 2, settleN, scP, 2);
                if (blk == burstBlocks - 1)
                {
                    const double peak = std::max (peakAbs (mainL), peakAbs (mainR));
                    if (phase == 0) peakScSilent = peak;
                    else            peakScLoud = peak;
                }
            }
        }

        expectNear (peakScSilent, 1.0, 0.01,
                    "external sidechain silent: the constant main tone passes with no reduction");
        {
            const double reductionDb = 20.0 * std::log10 (peakScLoud / peakScSilent);
            expectTrue (reductionDb < -3.0 && reductionDb > -18.0,
                        "external sidechain loud: the SAME main tone now shows a real, bounded reduction");
        }
    }

    {
        const int settleN = 512, burstBlocks = 40;
        Band b = bellAt (1000.0, -18.0);
        b.dynOn = true;
        b.dynExternalSidechain = true;
        b.dynThresholdDb = -30.0;
        b.dynAttackMs = 5.0;
        b.dynReleaseMs = 50.0;

        double peak[3] = {};
        for (int route = 0; route < 3; ++route)
        {
            BandChain<2, 2> chain;
            chain.setBand (0, b);
            chain.prepare (kSr, settleN);
            std::vector<float> mainL (static_cast<size_t> (settleN)), mainR (static_cast<size_t> (settleN));
            std::vector<float> scL (static_cast<size_t> (settleN)), scR (static_cast<size_t> (settleN));
            for (int blk = 0; blk < burstBlocks; ++blk)
            {
                for (int i = 0; i < settleN; ++i)
                {
                    const float s = float (std::sin (2.0 * 3.14159265358979323846 * 1000.0
                                                     * double (blk * settleN + i) / kSr));
                    mainL[size_t (i)] = mainR[size_t (i)] = s;
                    scL[size_t (i)] = route == 2 ? 0.0f : s;
                    scR[size_t (i)] = route == 1 ? 0.0f : s;
                }
                float* mainP[2] = { mainL.data(), mainR.data() };
                float* scP[2]   = { scL.data(),   scR.data() };
                chain.process (mainP, 2, settleN, scP, 2);
            }
            peak[route] = std::max (peakAbs (mainL), peakAbs (mainR));
        }
        const double centredDb = 20.0 * std::log10 (peak[0]);
        expectTrue (centredDb < -3.0 && centredDb > -18.0,
                    "a centred external key ducks the main tone by a real, bounded amount");
        expectNear (20.0 * std::log10 (peak[1]), centredDb, 0.05,
                    "an external key panned hard LEFT ducks exactly as much as a centred one");
        expectNear (20.0 * std::log10 (peak[2]), centredDb, 0.05,
                    "an external key panned hard RIGHT ducks exactly as much as a centred one");
    }

    {
        Band b = bellAt (1000.0, -6.0);
        b.dynOn = true;
        b.dynThresholdDb = -60.0;
        b.dynAttackMs = 5.0;
        b.dynReleaseMs = 50.0;

        BandChain<2, 2> chain;
        chain.setBand (0, b);
        chain.prepare (kSr, 1024);

        std::vector<float> l (1024), r (1024);
        for (int i = 0; i < 1024; ++i)
            l[size_t (i)] = r[size_t (i)] = float (std::sin (2.0 * 3.14159265358979323846 * 1000.0
                                                              * double (i) / kSr));
        float* p[2] = { l.data(), r.data() };

        std::vector<float> auditionL (1024, -1.0f), auditionR (1024, -1.0f);
        float* auditionP[2] = { auditionL.data(), auditionR.data() };

        chain.process (p, 2, 1024, nullptr, 0, 0, auditionP, 1024);
        expectTrue (peakAbs (auditionL) > 0.01,
                    "auditioning the actual dynOn band returns the real filtered signal, not silence");

        std::fill (auditionL.begin(), auditionL.end(), -1.0f);
        std::fill (auditionR.begin(), auditionR.end(), -1.0f);
        std::vector<float> l2 = l, r2 = r;
        float* p2[2] = { l2.data(), r2.data() };
        chain.process (p2, 2, 1024, nullptr, 0, 1, auditionP, 1024);
        expectTrue (peakAbs (auditionL) == 0.0 && peakAbs (auditionR) == 0.0,
                    "auditioning a band with dynamics off returns silence, not raw passthrough");
    }

    {
        const int blockN = 512;
        Band b = bellAt (1000.0, -18.0);
        b.dynOn = true;
        b.dynThresholdDb = -20.0;
        b.dynAttackMs = 5.0;
        b.dynReleaseMs = 50.0;

        BandChain<2, 2> chain;
        chain.setBand (0, b);
        chain.prepare (kSr, blockN);

        std::vector<float> loud (size_t (blockN), 0.0f), quiet (size_t (blockN), 0.0f), silence (size_t (blockN), 0.0f);
        for (int i = 0; i < blockN; ++i)
        {
            const double t = double (i) / kSr;
            loud[size_t (i)]  = float (0.9  * std::sin (2.0 * 3.14159265358979323846 * 1000.0 * t));
            quiet[size_t (i)] = float (0.01 * std::sin (2.0 * 3.14159265358979323846 * 1000.0 * t));
        }

        for (int blk = 0; blk < 40; ++blk)
        {
            std::vector<float> l = loud, r = loud;
            float* p[2] = { l.data(), r.data() };
            chain.process (p, 2, blockN);
        }

        b.dynOn = false;
        chain.setBand (0, b);
        for (int blk = 0; blk < 20; ++blk)
        {
            std::vector<float> l = silence, r = silence;
            float* p[2] = { l.data(), r.data() };
            chain.process (p, 2, blockN);
        }

        b.dynOn = true;
        chain.setBand (0, b);
        const double peakIn = peakAbs (quiet);
        std::vector<float> l = quiet, r = quiet;
        float* p[2] = { l.data(), r.data() };
        chain.process (p, 2, blockN);
        const double peakOut = std::max (peakAbs (l), peakAbs (r));

        expectNear (20.0 * std::log10 (peakOut / peakIn), 0.0, 1.0,
                    "re-enabling dynOn resets the envelope rather than resuming a stale loud reading");
    }

    for (const bool bandPower : { false, true })
    {
        constexpr int n = 480;
        Band b = bellAt (100.0, -18.0);
        b.q = 40.0;
        b.dynOn = true;
        b.dynThresholdDb = -36.0;
        b.dynReleaseMs = 500.0;
        BandChain<2, 2> chain;
        chain.setBand (0, b);
        chain.prepare (kSr, n);
        float samples[2][n] {}, monitor[2][n] {};
        float* input[] { samples[0], samples[1] };
        float* audition[] { monitor[0], monitor[1] };
        for (int block = 0; block < 100; ++block)
        {
            for (int i = 0; i < n; ++i)
                samples[0][i] = samples[1][i] = float (0.8 * std::sin (2 * 3.141592653589793 * 100 * (block * n + i) / kSr));
            chain.process (input, 2, n);
        }
        if (bandPower) b.enabled = false;
        else b.dynOn = false;
        chain.setBand (0, b);
        for (int block = 0; block < 101; ++block)
        {
            for (auto& channel : samples) std::fill_n (channel, n, 0.0f);
            chain.process (input, 2, n);
        }
        b.enabled = b.dynOn = true;
        chain.setBand (0, b);
        for (auto& channel : samples) std::fill_n (channel, n, 0.0f);
        chain.process (input, 2, n, nullptr, 0, 0, audition, n);
        double peak = 0;
        for (auto sample : monitor[0]) peak = worseOf (peak, std::abs (double (sample)));
        expectNear (peak, 0.0, 1e-7, "reactivated detector must not replay a frozen resonance");
        expectTrue (chain.liveDynamicEnvelopeDb (0) <= b.dynThresholdDb,
                    "silent reactivation starts at or below threshold");
    }

    {
        Band b = bellAt (1000.0, -18.0);
        b.dynOn = true;
        b.dynExternalSidechain = true;
        b.dynThresholdDb = -30.0;
        b.dynAttackMs = 5.0;
        b.dynReleaseMs = 50.0;

        BandChain<2, 2> chain;
        chain.setBand (0, b);
        chain.prepare (kSr, 1024);

        std::vector<float> l (1024), r (1024);
        for (int i = 0; i < 1024; ++i)
            l[size_t (i)] = r[size_t (i)] = float (std::sin (2.0 * 3.14159265358979323846 * 1000.0
                                                              * double (i) / kSr));
        float* p[2] = { l.data(), r.data() };

        std::vector<float> auditionL (1024, 999.0f), auditionR (1024, 999.0f);
        float* auditionP[2] = { auditionL.data(), auditionR.data() };

        auto run = [&] { chain.process (p, 2, 1024, nullptr, 0, 0, auditionP, 1024); };
        onPoisonedStack (run);

        expectTrue (peakAbs (auditionL) == 0.0 && peakAbs (auditionR) == 0.0,
                    "auditioning an external-sidechain band with nothing routed returns honest silence, not stack garbage");
    }

    {
        Band b = bellAt (1000.0, -18.0);
        b.dynOn = true;
        b.placement = Placement::side;

        BandChain<2, 2> chain;
        chain.setBand (0, b);
        chain.prepare (kSr, 1024);

        std::vector<float> mono (1024);
        for (int i = 0; i < 1024; ++i)
            mono[size_t (i)] = float (std::sin (2.0 * 3.14159265358979323846 * 1000.0 * double (i) / kSr));
        float* p[1] = { mono.data() };

        std::vector<float> auditionL (1024, 999.0f), auditionR (1024, 999.0f);
        float* auditionP[2] = { auditionL.data(), auditionR.data() };
        auto run = [&] { chain.process (p, 1, 1024, nullptr, 0, 0, auditionP, 1024); };
        onPoisonedStack (run);

        expectTrue (peakAbs (auditionL) == 0.0 && peakAbs (auditionR) == 0.0,
                    "auditioning a Side band on a mono host returns honest silence, not stack garbage");
    }

    {
        Band b;
        b.enabled = true;
        b.shape = Shape::bell;
        b.frequencyHz = 1000.0;
        b.gainDb = 6.0;
        b.q = 1.0;
        b.placement = Placement::stereo;
        b.dynOn = true;
        b.dynThresholdDb = -40.0;
        b.dynAttackMs = 5.0;
        b.dynReleaseMs = 50.0;

        const int prepared = 256;
        const int hostBlock = 512;

        BandChain<2, 2> chain;
        chain.setBand (0, b);
        chain.prepare (kSr, prepared);

        std::vector<float> l (size_t (hostBlock), 0.5f), r (size_t (hostBlock), 0.5f);
        float* p[2] = { l.data(), r.data() };

        std::vector<float> auditionL (size_t (prepared) + 64, -7.0f);
        std::vector<float> auditionR (size_t (prepared) + 64, -7.0f);
        float* auditionP[2] = { auditionL.data(), auditionR.data() };

        chain.process (p, 2, hostBlock, nullptr, 0, 0, auditionP, prepared);

        bool untouched = true;
        for (size_t i = 0; i < auditionL.size(); ++i)
            if (auditionL[i] != -7.0f || auditionR[i] != -7.0f)
                untouched = false;

        expectTrue (untouched,
                    "audition into a buffer smaller than the block writes nothing at all");
    }

    {
        Band b;
        b.enabled = true;
        b.shape = Shape::bell;
        b.frequencyHz = 1000.0;
        b.gainDb = 6.0;
        b.q = 1.0;
        b.placement = Placement::side;
        b.dynOn = true;
        b.dynThresholdDb = -40.0;
        b.dynAttackMs = 5.0;
        b.dynReleaseMs = 50.0;

        BandChain<2, 2> chain;
        chain.setBand (0, b);
        chain.prepare (kSr, 1024);

        std::vector<float> l (1024), r (1024);
        for (int i = 0; i < 1024; ++i)
        {
            l[size_t (i)] = 0.5f * float (std::sin (2.0 * 3.14159265358979323846 * 1000.0
                                                      * double (i) / kSr));
            r[size_t (i)] = -l[size_t (i)];
        }
        float* p[2] = { l.data(), r.data() };

        std::vector<float> auditionL (1024, 999.0f), auditionR (1024, 999.0f);
        float* auditionP[2] = { auditionL.data(), auditionR.data() };

        chain.process (p, 2, 1024, nullptr, 0, 0, auditionP, 1024);

        expectTrue (peakAbs (auditionL) > 0.01f,
                    "auditioning a SIDE-placed dynamic band returns the side signal, not the mid");
    }

    {
        const int blockN = 1024;
        Band b = bellAt (1000.0, -18.0);
        b.dynOn = true;
        b.dynExternalSidechain = false;
        b.dynThresholdDb = -30.0;
        b.dynAttackMs = 5.0;
        b.dynReleaseMs = 50.0;

        BandChain<2, 2> chain;
        chain.setBand (0, b);
        chain.prepare (kSr, blockN);

        std::vector<float> loud (size_t (blockN), 0.0f), silentSc (size_t (blockN), 0.0f);
        for (int i = 0; i < blockN; ++i)
            loud[size_t (i)] = float (0.9 * std::sin (2.0 * 3.14159265358979323846 * 1000.0
                                                       * double (i) / kSr));

        auto runOnce = [&] (bool feedSidechain) -> double
        {
            std::vector<float> l = loud, r = loud;
            float* p[2] = { l.data(), r.data() };
            if (feedSidechain)
            {
                std::vector<float> scl = loud, scr = loud;
                float* sc[2] = { scl.data(), scr.data() };
                chain.process (p, 2, blockN, sc, 2);
            }
            else
            {
                chain.process (p, 2, blockN, nullptr, 0);
            }
            return std::max (peakAbs (l), peakAbs (r));
        };

        for (int i = 0; i < 20; ++i) runOnce (false);
        const double peakIntEngaged = runOnce (false);
        expectTrue (peakIntEngaged < 0.9,
                    "Internal: a loud main signal with no sidechain still engages the detector");

        b.dynExternalSidechain = true;
        chain.setBand (0, b);
        for (int i = 0; i < 20; ++i)
        {
            std::vector<float> l = loud, r = loud;
            float* p[2] = { l.data(), r.data() };
            std::vector<float> scl = silentSc, scr = silentSc;
            float* sc[2] = { scl.data(), scr.data() };
            chain.process (p, 2, blockN, sc, 2);
        }
        std::vector<float> l = loud, r = loud;
        float* p[2] = { l.data(), r.data() };
        std::vector<float> scl = silentSc, scr = silentSc;
        float* sc[2] = { scl.data(), scr.data() };
        chain.process (p, 2, blockN, sc, 2);
        const double peakExtSilent = std::max (peakAbs (l), peakAbs (r));
        expectNear (20.0 * std::log10 (peakExtSilent / 0.9), 0.0, 0.5,
                    "switching to External with a silent sidechain stops reduction on the very next block, not stuck reading the old Internal signal");

        b.dynExternalSidechain = false;
        chain.setBand (0, b);
        for (int i = 0; i < 20; ++i) runOnce (false);
        const double peakIntAgain = runOnce (false);
        expectTrue (peakIntAgain < 0.9,
                    "switching back to Internal resumes engaging on real program material, not stuck reading External");
    }

    std::printf ("\n%d checks, %d failures\n", checks, failures);
    std::printf ("%s\n", failures == 0 ? "ALL BAND DYNAMICS WIRING CHECKS PASSED" : "BAND DYNAMICS WIRING CHECKS FAILED");
    return failures == 0 ? 0 : 1;
}
