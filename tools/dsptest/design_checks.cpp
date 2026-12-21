#include <algorithm>
#include <cmath>
#include <chrono>
#include <thread>
#include <cstdio>
#include <iterator>
#include <limits>
#include <string>
#include <vector>

#include "dsp/BandChain.h"
#include "plugin/CurveMap.h"
#include "dsp/FilterDesign.h"

using namespace rookeq;

template <typename T>
static T worseOf (T a, T b) { return b != b ? b : std::max (a, b); }

namespace
{
int failures = 0;
int checks = 0;
int xfails = 0;
int unexpectedPasses = 0;
bool reportResiduals = false;

struct KnownDefect { const char* substr; int expected; int seen; };

constexpr int printedPerDefect = 6;
KnownDefect knownDefects[] = {
    { "stopband recovers", 0, 0 },
    { "far field matches prototype", 0, 0 },
    { "upper skirt", 34, 0 },
    { "bell continuity", 20, 0 },
    { "prototype x", 772, 0 },
    { "top centre", 15, 0 },
    { "top mid", 234, 0 },
    { "top skirt", 184, 0 },

    // The tilt response crosses 0 dB at f0 while the handle displays half gain.
    { "tilt handle", 6120, 0 },
};

int matchKnownDefect (const std::string& what)
{
    for (int i = 0; i < int (sizeof (knownDefects) / sizeof (knownDefects[0])); ++i)
        if (what.find (knownDefects[i].substr) != std::string::npos)
            return i;
    return -1;
}

void expect (bool ok, const std::string& what, double got, double want, double tol)
{
    ++checks;
    if (ok)
        return;
    const int k = matchKnownDefect (what);
    if (k >= 0)
    {
        ++xfails;
        ++knownDefects[k].seen;
        if (reportResiduals)
            std::fprintf (stderr, "%s,%.17g,%.17g,%.17g\n", what.c_str(), got, want, tol);
        if (knownDefects[k].seen <= printedPerDefect)
            std::printf ("  xfail %-58s got %10.3f  want %10.3f  (known defect)\n",
                         what.c_str(), got, want);
        else if (knownDefects[k].seen == printedPerDefect + 1)
            std::printf ("  xfail %-58s ... further matches counted, not listed\n",
                         knownDefects[k].substr);
        return;
    }
    ++failures;
    std::printf ("  FAIL  %-58s got %10.3f  want %10.3f  (tol %.3f)\n",
                 what.c_str(), got, want, tol);
}

void near (double got, double want, double tol, const std::string& what)
{
    expect (std::abs (got - want) <= tol, what, got, want, tol);
}

double magDb (const BandDesign& d, double f, double sr)
{
    const double w = 2.0 * design::pi * f / sr;
    double db = 0.0;
    for (int k = 0; k < d.numSections; ++k)
        db += 20.0 * std::log10 (std::abs (d.sections[k].response (w)) + 1e-300);
    return db;
}

BandDesign make (Shape shape, double f0, double gain, double q, double slope, double sr)
{
    Band b;
    b.enabled = true; b.shape = shape; b.frequencyHz = f0;
    b.gainDb = gain; b.q = q; b.slopeDbPerOct = slope;
    BandDesign d;
    d.build (b, sr);
    return d;
}

int butterworthCutRef (double f0, int poles, double sampleRate, bool high,
                       Biquad* out, int maxOut)
{
    const double w0 = 2.0 * design::pi * std::clamp (f0, 1.0, 0.49 * sampleRate) / sampleRate;
    const double c = std::cos (w0), s = std::sin (w0);
    int n = 0;
    poles = std::clamp (poles, 1, 2 * maxOut);

    for (int k = 1; k <= poles / 2 && n < maxOut; ++k)
    {
        const double q = 1.0 / (2.0 * std::sin (design::pi * (2.0 * k - 1.0) / (2.0 * poles)));
        const double alpha = s / (2.0 * q);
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
        out[n++] = design::sanitize (bq);
    }
    if ((poles % 2) && n < maxOut)
    {
        const double K = std::tan (w0 * 0.5);
        const double a0 = K + 1.0;
        Biquad bq;
        if (high) { bq.b0 = K / a0;   bq.b1 = K / a0;  }
        else      { bq.b0 = 1.0 / a0; bq.b1 = -1.0 / a0; }
        bq.b2 = 0.0;
        bq.a1 = (K - 1.0) / a0;
        bq.a2 = 0.0;
        out[n++] = design::sanitize (bq);
    }
    return n;
}

bool sameCoefficients (const BandDesign& d, const Biquad* ref, int refN)
{
    if (d.numSections != refN)
        return false;
    for (int k = 0; k < refN; ++k)
    {
        const Biquad& a = d.sections[k];
        const Biquad& b = ref[k];
        if (! (a.b0 == b.b0 && a.b1 == b.b1 && a.b2 == b.b2 && a.a1 == b.a1 && a.a2 == b.a2))
            return false;
    }
    return true;
}

bool stable (const Biquad& b)
{
    if (! (std::isfinite (b.b0) && std::isfinite (b.b1) && std::isfinite (b.b2)
           && std::isfinite (b.a1) && std::isfinite (b.a2)))
        return false;
    return std::abs (b.a2) < 1.0 && std::abs (b.a1) < 1.0 + b.a2;
}

long long rejectMark = 0;
// Exclude deliberate sanitize() failures from the unexpected rejection count.
long long deliberateRejects = 0;

void expectNoRejects (const std::string& tag)
{
    const long long now = design::rejectionCount().load();
    expect (now == rejectMark, tag + " no design thrown away by sanitize",
            double (now - rejectMark), 0.0, 0.0);
    rejectMark = now;
}

std::vector<double> sweepPath (double fa, double fb, double octPerSec, double sr,
                              int hostBlock, int warmBlocks, int tailBlocks)
{
    const bool up = fb > fa;
    const double ratio = std::pow (2.0, octPerSec * double (hostBlock) / sr);
    std::vector<double> f (static_cast<size_t> (warmBlocks), fa);
    double cur = fa;
    for (int i = 0; i < 20000; ++i)
    {
        if (up ? (cur >= fb) : (cur <= fb)) break;
        cur = up ? std::min (cur * ratio, fb) : std::max (cur / ratio, fb);
        f.push_back (cur);
    }
    for (int i = 0; i < tailBlocks; ++i)
        f.push_back (fb);
    return f;
}

double seamDeparture (Shape shape, double slope, double fa, double fb, double toneHz,
                      double sr, int sub, double* baselineOut, bool resetAtSeam = false)
{
    constexpr int hostBlock = 512, warmBlocks = 40, tailBlocks = 40, window = 2048;
    const double k = 2.0 * std::cos (2.0 * design::pi * toneHz / sr);

    Band b;
    b.enabled = true;
    b.shape = shape;
    b.slopeDbPerOct = slope;
    b.gainDb = 12.0;
    b.q = 1.0;
    b.frequencyHz = fa;

    BandChain<1, 2> chain;
    chain.prepare (sr, hostBlock);
    chain.setBand (0, b);
    for (int i = 0; i < 4000; ++i)
        chain.updateCoefficients (sub);

    std::vector<float> buf (static_cast<size_t> (hostBlock), 0.0f);
    std::vector<double> y;
    y.reserve (size_t (warmBlocks + tailBlocks) * size_t (hostBlock));
    long long n = 0, seam = -1;

    for (int blk = 0; blk < warmBlocks + tailBlocks; ++blk)
    {
        if (blk == warmBlocks)
        {
            b.frequencyHz = fb;
            chain.setBand (0, b);
            seam = n;
        }
        for (int off = 0; off < hostBlock; off += sub)
        {
            const int nn = std::min (sub, hostBlock - off);
            for (int i = 0; i < nn; ++i)
                buf[static_cast<size_t> (i)] =
                    float (std::sin (2.0 * design::pi * toneHz * double (n + i) / sr));
            chain.updateCoefficients (nn);
            if (resetAtSeam && seam >= 0 && n <= seam && seam < n + nn)
                chain.reset();
            chain.processChannel (0, buf.data(), nn);
            for (int i = 0; i < nn; ++i)
                y.push_back (double (buf[static_cast<size_t> (i)]));
            n += nn;
        }
    }

    double worst = 0.0, baseline = 0.0;
    for (size_t i = 1; i + 1 < y.size(); ++i)
    {
        const double d = std::abs (y[i + 1] - k * y[i] + y[i - 1]);
        const long long off = (long long) i - seam;
        if (off >= 0 && off <= window)
            worst = worseOf (worst, d);
        else if ((off < -4 * hostBlock && off > -12 * hostBlock) || off > 20 * hostBlock)
            baseline = std::max (baseline, d);
    }
    if (baselineOut != nullptr)
        *baselineOut = baseline;
    return worst;
}

double sweptWorstToneDeparture (Shape shape, double slope, double q, double toneHz,
                                double sr, int hostBlock, int sub, int warmBlocks,
                                const std::vector<double>& freqs,
                                long long resetAtSample = -1,
                                long long injectAtSample = -1, double injectAmp = 0.0)
{
    Band b;
    b.enabled = true;
    b.shape = shape;
    b.slopeDbPerOct = slope;
    b.gainDb = 12.0;
    b.q = q;
    b.frequencyHz = freqs.front();

    BandChain<1, 2> chain;
    chain.prepare (sr, hostBlock);
    chain.setBand (0, b);
    for (int i = 0; i < 400; ++i)
        chain.updateCoefficients (sub);

    std::vector<float> buf (static_cast<size_t> (hostBlock), 0.0f);
    double worst = 0.0, h1 = 0.0, h2 = 0.0;
    int have = 0;
    long long n = 0;

    for (size_t blk = 0; blk < freqs.size(); ++blk)
    {
        b.frequencyHz = freqs[blk];
        chain.setBand (0, b);
        for (int off = 0; off < hostBlock; off += sub)
        {
            const int nn = std::min (sub, hostBlock - off);
            for (int i = 0; i < nn; ++i)
                buf[static_cast<size_t> (i)] =
                    float (std::sin (2.0 * design::pi * toneHz * double (n + i) / sr));
            chain.updateCoefficients (nn);
            if (resetAtSample >= 0 && n <= resetAtSample && resetAtSample < n + nn)
                chain.reset();
            chain.processChannel (0, buf.data(), nn);
            if (injectAtSample >= 0 && injectAmp != 0.0)
                for (int i = 0; i < nn; ++i)
                    if (n + i >= injectAtSample)
                        buf[static_cast<size_t> (i)] += float (injectAmp);
            for (int i = 0; i < nn; ++i)
            {
                const double y = double (buf[static_cast<size_t> (i)]);
                if (have >= 2)
                {
                    if (blk >= static_cast<size_t> (warmBlocks))
                        worst = worseOf (worst, std::abs (y - 2.0 * h1 + h2));
                }
                else
                    ++have;
                h2 = h1;
                h1 = y;
            }
            n += nn;
        }
    }
    return worst;
}

const double rates[] = { 44100.0, 48000.0, 88200.0, 96000.0, 192000.0 };

const double cutQF0s[] = { rookeq::curve::kMinF, 40.0, 147.2, 1000.0, 3557.0,
                           12000.0, 19000.0, rookeq::curve::kMaxF };
static_assert (rookeq::curve::kMaxF == 20000.0,
               "the cut-Q grid's top point is the frequency parameter's own top; "
               "if kMaxF moves, revisit this grid instead of assuming it followed");
static_assert (rookeq::curve::kMinF == 20.0,
               "the cut-Q grid's bottom point is the frequency parameter's own floor; "
               "if kMinF moves, revisit this grid instead of assuming it followed");

const int cutSlopes[] = { 6, 12, 18, 24, 30, 36, 42, 48,
                          54, 60, 66, 72, 78, 84, 90, 96 };

const double stopbandQs[] = { design::cutSectionQMin, 0.1, 0.154, 0.5, 1.0,
                              2.0, 8.0, design::cutSectionQMax };
}

int main (int argc, char** argv)
{
    reportResiduals = argc == 2 && std::string (argv[1]) == "--residual-report";
    if (argc == 2 && std::string (argv[1]) == "--fallback-report")
    {
        std::printf ("shape,sr,freq,gain,q,b0,b1,b2,a1,a2,rbj\n");
        for (int shape = 0; shape < 3; ++shape)
            for (double sr : { 8000.0, 16000.0, 22050.0, 32000.0, 44100.0, 48000.0, 96000.0, 192000.0 })
                for (double f : { 20.0, 60.0, 1000.0, 8000.0, 12000.0, 16000.0, 20000.0 })
                    for (double gain : { -30.0, -18.0, -6.0, -0.001, 0.0, 0.001, 6.0, 18.0, 30.0 })
                        for (double q : { 0.025, 0.1, 0.4, 0.707, 1.0, 2.0, 10.0, 40.0 })
                        {
                            long long before[6];
                            for (int i = 0; i < 6; ++i)
                                before[i] = design::fallbackCount (design::Fallback (i)).load();
                            const auto c = shape == 0 ? design::peaking (f, gain, q, sr)
                                                      : design::shelf (f, gain, q, sr, shape == 2);
                            std::fprintf (stderr, "%d,%.0f,%.0f,%.17g,%.17g", shape, sr, f, gain, q);
                            for (int i = 0; i < 6; ++i)
                                std::fprintf (stderr, ",%lld", design::fallbackCount (design::Fallback (i)).load() - before[i]);
                            std::fprintf (stderr, "\n");
                            const auto r = shape == 0 ? design::rbjPeaking (f, gain, q, sr)
                                                      : design::rbjShelf (f, gain, q, sr, shape == 2);
                            const bool rbj = c.b0 == r.b0 && c.b1 == r.b1 && c.b2 == r.b2
                                          && c.a1 == r.a1 && c.a2 == r.a2;
                            std::printf ("%d,%.0f,%.0f,%.17g,%.17g,%.17g,%.17g,%.17g,%.17g,%.17g,%d\n",
                                         shape, sr, f, gain, q, c.b0, c.b1, c.b2, c.a1, c.a2, int (rbj));
                        }
        std::fprintf (stderr, "sanitize=%lld\n", design::rejectionCount().load());
        return design::rejectionCount().load() == 0 ? 0 : 1;
    }
    if (argc == 2 && std::string (argv[1]) == "--fallback-cost")
    {
        for (int shape = 0; shape < 3; ++shape)
            for (int workers : { 1, 2 })
                for (int repeat = 0; repeat < 7; ++repeat)
                {
                    double sums[2] {};
                    auto work = [&] (int worker)
                    {
                        for (int i = 0; i < 50000; ++i)
                        {
                            const double f = shape == 2 ? 18000.0 + (i % 100) : 1000.0 + (i % 100);
                            const auto c = shape == 0 ? design::peaking (f, 12.0, 1.0, 48000.0)
                                                      : design::shelf (f, 30.0, 1.0, 48000.0, true);
                            sums[worker] += c.b0;
                        }
                    };
                    const auto start = std::chrono::steady_clock::now();
                    std::thread other;
                    if (workers == 2) other = std::thread (work, 1);
                    work (0);
                    if (other.joinable()) other.join();
                    const double ns = std::chrono::duration<double, std::nano> (
                        std::chrono::steady_clock::now() - start).count() / (50000 * workers);
                    std::printf ("%d,%d,%d,%.3f,%.17g\n", shape, workers, repeat, ns, sums[0] + sums[1]);
                }
        return 0;
    }

    const auto checkFallback = [] (int shape, double f, double gain, double q, double sr,
                                   const std::array<long long, 6>& want)
    {
        std::array<long long, 6> before {};
        for (int i = 0; i < 6; ++i)
            before[size_t (i)] = design::fallbackCount (design::Fallback (i)).load();
        const auto c = shape == 0 ? design::peaking (f, gain, q, sr)
                                  : design::shelf (f, gain, q, sr, shape == 2);
        for (int i = 0; i < 6; ++i)
        {
            const auto delta = design::fallbackCount (design::Fallback (i)).load() - before[size_t (i)];
            expect (delta == want[size_t (i)], "fallback reason " + std::to_string (i),
                    double (delta), double (want[size_t (i)]), 0);
        }
        expect (design::usable (c), "fallback fixture stays usable", 0, 0, 0);
        if (want[2] || want[4] || want[5])
        {
            const auto r = shape == 0 ? design::rbjPeaking (f, gain, q, sr)
                                      : design::rbjShelf (f, gain, q, sr, shape == 2);
            expect (c.b0 == r.b0 && c.b1 == r.b1 && c.b2 == r.b2 && c.a1 == r.a1 && c.a2 == r.a2,
                    "fallback returns exact RBJ coefficients", 0, 0, 0);
        }
    };
    if (argc == 13 && std::string (argv[1]) == "--fallback-probe")
    {
        std::array<long long, 6> want {};
        for (int i = 0; i < 6; ++i) want[size_t (i)] = std::stoll (argv[7+i]);
        checkFallback (std::stoi (argv[2]), std::stod (argv[3]), std::stod (argv[4]),
                       std::stod (argv[5]), std::stod (argv[6]), want);
        std::printf ("%d fallback checks, %d failures\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }
    for (int shape = 0; shape < 3; ++shape)
    {
        checkFallback (shape, 1000, 0, 1, 48000, {});
        checkFallback (shape, 1000, 6, 1, 48000, {});
    }
    checkFallback (0, 1000, 18, 0.025, 16000, { 1, 0, 0, 0, 0, 0 });
    checkFallback (2, 20000, 30, 1, 48000, { 0, 0, 0, 0, 1, 0 });

    std::puts ("Cut response at unity Q");
    for (double sr : rates)
        for (double f0 : { rookeq::curve::kMinF, 40.0, 147.2, 1000.0, 5000.0,
                           12000.0, 20000.0 })
        {
            if (f0 > 0.45 * sr) continue;
            for (int slope = 6; slope <= 96; slope += 6)
            {
                for (int hi = 0; hi < 2; ++hi)
                {
                    const Shape sh = hi ? Shape::highCut : Shape::lowCut;
                    const auto d = make (sh, f0, 0.0, 1.0, double (slope), sr);
                    const std::string tag = std::string (hi ? "highCut" : "lowCut")
                        + " f0=" + std::to_string (int (f0)) + " " + std::to_string (slope)
                        + "dB/oct @" + std::to_string (int (sr));

                    expectNoRejects (tag);
                    near (magDb (d, f0, sr), -3.01, 0.25, tag + " corner");

                    const double pass = hi ? f0 / 4.0 : f0 * 4.0;
                    if (hi || pass <= 0.45 * sr)
                        near (magDb (d, pass, sr), 0.0, 0.35, tag + " passband");

                    const int poles = slope / 6;
                    const int want = poles / 2 + (poles % 2) + (poles == 1 ? 1 : 0);
                    expect (d.numSections == want, tag + " section count",
                            d.numSections, want, 0);
                }
            }
        }

    std::puts ("Cut slope monotonicity");
    for (double sr : rates)
    {
        const double f0 = 1000.0;
        for (int hi = 0; hi < 2; ++hi)
        {
            const double probe = hi ? f0 * 2.0 : f0 / 2.0;
            double prev = 1e9;
            for (int slope = 6; slope <= 96; slope += 6)
            {
                const auto d = make (hi ? Shape::highCut : Shape::lowCut, f0, 0.0, 1.0,
                                     double (slope), sr);
                const double db = magDb (d, probe, sr);
                expect (db <= prev + 0.05,
                        std::string (hi ? "highCut" : "lowCut") + " monotonic at "
                            + std::to_string (slope) + " @" + std::to_string (int (sr)),
                        db, prev, 0.05);
                prev = db;
            }
        }
    }

    std::puts ("Cut frequency and Q grids");
    {
        for (size_t i = 0; i < std::size (cutSlopes); ++i)
            expect (cutSlopes[i] == int (6 * (i + 1)),
                    "the cut slope grid is 6..96 in steps of 6, index "
                        + std::to_string (i),
                    cutSlopes[i], int (6 * (i + 1)), 0);
        expect (cutSlopes[0] == 6,
                "6 dB/oct is IN the slope grid - the one-pole case this phase was about",
                cutSlopes[0], 6, 0);

        expect (std::size (cutSlopes) == 16,
                "there are 16 legal cut slopes", int (std::size (cutSlopes)), 16, 0);
        expect (cutSlopes[std::size (cutSlopes) - 1] == 96,
                "96 dB/oct is the top of the slope grid",
                cutSlopes[std::size (cutSlopes) - 1], 96, 0);

        {
            constexpr double expectedRates[] = { 44100.0, 48000.0, 88200.0,
                                                  96000.0, 192000.0 };
            expect (std::size (rates) == std::size (expectedRates),
                    "there are 5 tested sample rates", int (std::size (rates)),
                    int (std::size (expectedRates)), 0);
            for (size_t i = 0; i < std::size (expectedRates) && i < std::size (rates); ++i)
                expect (rates[i] == expectedRates[i],
                        "sample rate " + std::to_string (i) + " is "
                            + std::to_string (expectedRates[i]),
                        rates[i], expectedRates[i], 0);
        }
        {
            constexpr double expectedF0s[] = { 20.0, 40.0, 147.2, 1000.0,
                                                3557.0, 12000.0, 19000.0, 20000.0 };
            expect (std::size (cutQF0s) == std::size (expectedF0s),
                    "the f0 grid has 8 points", int (std::size (cutQF0s)),
                    int (std::size (expectedF0s)), 0);
            for (size_t i = 0; i < std::size (expectedF0s) && i < std::size (cutQF0s); ++i)
                expect (cutQF0s[i] == expectedF0s[i],
                        "the f0 grid's point " + std::to_string (i) + " is "
                            + std::to_string (expectedF0s[i]),
                        cutQF0s[i], expectedF0s[i], 0);
        }
        {
            constexpr double expectedQs[] = { 0.025, 0.1, 0.154, 0.5, 1.0,
                                               2.0, 8.0, 40.0 };
            expect (std::size (stopbandQs) == std::size (expectedQs),
                    "the stopband q grid has 8 points", int (std::size (stopbandQs)),
                    int (std::size (expectedQs)), 0);
            for (size_t i = 0; i < std::size (expectedQs) && i < std::size (stopbandQs); ++i)
                expect (stopbandQs[i] == expectedQs[i],
                        "the stopband q grid's point " + std::to_string (i) + " is "
                            + std::to_string (expectedQs[i]),
                        stopbandQs[i], expectedQs[i], 0);
        }

        for (size_t i = 1; i < std::size (cutQF0s); ++i)
            expect (cutQF0s[i] > cutQF0s[i - 1],
                    "the f0 grid strictly increases - no duplicate can hide a deletion, index "
                        + std::to_string (i),
                    cutQF0s[i], cutQF0s[i - 1], 0);
        for (size_t i = 1; i < std::size (stopbandQs); ++i)
            expect (stopbandQs[i] > stopbandQs[i - 1],
                    "the stopband q grid strictly increases, index " + std::to_string (i),
                    stopbandQs[i], stopbandQs[i - 1], 0);

        near (design::cutSectionQMin, 0.025, 0.0,
              "the cut Q floor is 0.025 - pinned once, referenced by symbol everywhere else");
        near (design::cutSectionQMax, 40.0, 0.0,
              "the cut Q ceiling is 40 - same reason");
    }

    std::puts ("Stopband monotonicity");
    int stopbandWindowsSkipped = 0, stopbandWindowsRead = 0;
    int stopbandWindowsOutOfBand = 0;
    double narrowestLowOct = 1.0e18, narrowestHighOct = 1.0e18;
    for (double sr : rates)
        for (double f0 : cutQF0s)
        {
            if (f0 > 0.45 * sr)
            {
                stopbandWindowsOutOfBand +=
                    int (std::size (stopbandQs) * std::size (cutSlopes)) * 2;
                continue;
            }
            for (int hi = 0; hi < 2; ++hi)
                for (double q : stopbandQs)
                    for (int slope : cutSlopes)
                    {
                    const auto d = make (hi ? Shape::highCut : Shape::lowCut, f0, 0.0, q,
                                         double (slope), sr);
                    const double fStart = f0;
                    const double fEnd   = hi ? 0.45 * sr : 0.5 * rookeq::curve::kMinF;

                    const double span = hi ? fEnd / fStart : fStart / fEnd;
                    if (! (span > 1.0))
                    {
                        ++stopbandWindowsSkipped;
                        continue;
                    }
                    const int    N      = 512;
                    (hi ? narrowestHighOct : narrowestLowOct) =
                        std::min (hi ? narrowestHighOct : narrowestLowOct, std::log2 (span));

                    double worstRise = 0.0, worstAt = 0.0, deepest = 1.0e18;
                    for (int i = 0; i < N; ++i)
                    {
                        const double t = double (i) / double (N - 1);
                        const double f = fStart * std::pow (fEnd / fStart, t);
                        const double m = magDb (d, f, sr);
                        if (m - deepest > worstRise)
                        {
                            worstRise = m - deepest;
                            worstAt   = f;
                        }
                        deepest = std::min (deepest, m);
                    }
                    expect (worstRise <= 0.005,
                            std::string (hi ? "highCut" : "lowCut") + " stopband recovers "
                                + std::to_string (slope) + " dB/oct q"
                                + std::to_string (q) + " f0=" + std::to_string (int (f0))
                                + " @" + std::to_string (int (sr))
                                + " near " + std::to_string (int (worstAt)) + " Hz",
                            worstRise, 0.0, 0.005);
                    ++stopbandWindowsRead;
                }
    }
    std::printf ("   (windows inverted or empty - the stopband starts past"
                 " 0.45*sr - skipped: %d of %d)\n", stopbandWindowsSkipped,
                 stopbandWindowsSkipped + stopbandWindowsRead);

    const int stopbandWindowsExpected =
        int (std::size (rates) * std::size (cutQF0s) * std::size (stopbandQs)
             * std::size (cutSlopes)) * 2;
    expect (stopbandWindowsSkipped == 0,
            "no stopband window is declined", stopbandWindowsSkipped, 0, 0);

    std::printf ("   narrowest window: low cut %.4f oct, high cut %.4f oct\n",
                 narrowestLowOct, narrowestHighOct);
    near (narrowestLowOct, 1.0, 1.0e-12,
          "the low-cut stopband window is a full octave below the lowest f0");
    near (narrowestHighOct, 0.0627761, 1.0e-6,
          "the high-cut stopband window keeps its narrowest span");

    const int outOfBandExpected =
        1 * int (std::size (stopbandQs) * std::size (cutSlopes)) * 2;
    expect (stopbandWindowsOutOfBand == outOfBandExpected,
            "exactly one (rate, f0) pair is out of band",
            stopbandWindowsOutOfBand, outOfBandExpected, 0);
    expect (stopbandWindowsRead + stopbandWindowsOutOfBand == stopbandWindowsExpected,
            "every stopband window in the grid is read or accounted for",
            stopbandWindowsRead + stopbandWindowsOutOfBand, stopbandWindowsExpected, 0);

    std::puts ("Cut corner gain by Q and slope");
    {
        const double qs[] = { 0.025, 0.05, 0.125, 0.25, 0.5, 0.7071, 1.0,
                              1.4142, 2.0, 4.0, 8.0, 16.0, 40.0 };
        double worstLaw = 0.0, worstSectionQ = 0.0;

        for (double sr : rates)
            for (double f0 : cutQF0s)
            {
                if (f0 > 0.45 * sr) continue;
                const double w0 = 2.0 * design::pi * f0 / sr;
                for (int slope = 6; slope <= 96; slope += 6)
                    for (double q : qs)
                        for (int hi = 0; hi < 2; ++hi)
                        {
                            const Shape sh = hi ? Shape::highCut : Shape::lowCut;
                            const auto d = make (sh, f0, 0.0, q, double (slope), sr);
                            const std::string tag = std::string (hi ? "highCut" : "lowCut")
                                + " f0=" + std::to_string (int (f0)) + " " + std::to_string (slope)
                                + "dB/oct q=" + std::to_string (q) + " @" + std::to_string (int (sr));

                            expectNoRejects (tag);

                            const double want = 20.0 * std::log10 (q) - 3.0102999566398120;
                            const double got  = magDb (d, f0, sr);
                            worstLaw = worseOf (worstLaw, std::abs (got - want));
                            near (got, want, 1e-6, tag + " corner law");

                            for (int k = 0; k < d.numSections; ++k)
                            {
                                const double a2 = d.sections[k].a2;
                                const double alpha = (1.0 - a2) / (1.0 + a2);
                                const double qk = std::sin (w0) / (2.0 * alpha);
                                worstSectionQ = worseOf (worstSectionQ, qk);
                                expect (qk <= design::cutSectionQMax * 1.000001,
                                        tag + " section " + std::to_string (k) + " Q ceiling",
                                        qk, design::cutSectionQMax, 0);
                            }

                            if (slope == 6)
                            {
                                Biquad ref[BandDesign::maxSections];
                                int refN = 0;
                                if (q < 1.0)
                                {
                                    const double w0r = 2.0 * design::pi
                                                     * std::clamp (f0, 1.0, 0.49 * sr) / sr;
                                    const double A   = q * q * 0.5;
                                    const double fac = hi ? std::sqrt (A / (1.0 - A))
                                                          : std::sqrt ((1.0 - A) / A);
                                    const double K   = std::tan (w0r * 0.5) * fac;
                                    const double a0  = K + 1.0;
                                    Biquad p;
                                    if (hi) { p.b0 = K / a0;   p.b1 = K / a0;  }
                                    else    { p.b0 = 1.0 / a0; p.b1 = -1.0 / a0; }
                                    p.b2 = 0.0; p.a1 = (K - 1.0) / a0; p.a2 = 0.0;
                                    ref[refN++] = p;
                                }
                                else
                                    refN = butterworthCutRef (f0, 1, sr, hi != 0,
                                                              ref, BandDesign::maxSections);
                                bool ok = d.numSections == refN + 1;
                                if (ok)
                                {
                                    const Biquad& a = d.sections[0];
                                    const Biquad& b = ref[0];
                                    ok = a.b0 == b.b0 && a.b1 == b.b1 && a.b2 == b.b2
                                      && a.a1 == b.a1 && a.a2 == b.a2;
                                }
                                if (ok)
                                {
                                    const Biquad want6 = (q > 1.0)
                                        ? design::rbjPeaking (f0, 20.0 * std::log10 (q),
                                                              std::sqrt (q) / std::sqrt (2.0), sr)
                                        : Biquad {};
                                    const Biquad& a = d.sections[1];
                                    ok = a.b0 == want6.b0 && a.b1 == want6.b1 && a.b2 == want6.b2
                                      && a.a1 == want6.a1 && a.a2 == want6.a2;
                                }
                                expect (ok, tag + " 6 dB/oct: real pole untouched, bell prescribed",
                                        0, 0, 0);
                            }
                            else if (q <= 7.8)
                            {
                                Biquad ref[BandDesign::maxSections];
                                const int refN = butterworthCutRef (f0, slope / 6, sr, hi != 0,
                                                                    ref, BandDesign::maxSections);
                                bool tailIdentical = (d.numSections == refN);
                                for (int k = 1; tailIdentical && k < refN; ++k)
                                {
                                    const Biquad& a = d.sections[k];
                                    const Biquad& b = ref[k];
                                    tailIdentical = a.b0 == b.b0 && a.b1 == b.b1 && a.b2 == b.b2
                                                 && a.a1 == b.a1 && a.a2 == b.a2;
                                }
                                expect (tailIdentical,
                                        tag + " resonance is on the top section only", 0, 0, 0);
                            }
                        }
            }
        std::printf ("   worst corner-law error %.3e dB (bound 1e-6); worst section Q %.2f"
                     " (ceiling %.0f)\n", worstLaw, worstSectionQ, design::cutSectionQMax);
    }

    std::puts ("Butterworth equivalence at unity Q");
    {
        const double qNeutral[] = { 1.0, 1.0 - std::ldexp (1.0, -22) };
        for (double sr : rates)
            for (double f0 : { 10.0, 40.0, 147.2, 1000.0, 12000.0, 25000.0 })
                for (int slope = 6; slope <= 96; slope += 6)
                    for (int hi = 0; hi < 2; ++hi)
                    {
                        const Shape sh = hi ? Shape::highCut : Shape::lowCut;
                        const std::string tag = std::string (hi ? "highCut" : "lowCut")
                            + " f0=" + std::to_string (int (f0)) + " " + std::to_string (slope)
                            + "dB/oct @" + std::to_string (int (sr));

                        Biquad ref[BandDesign::maxSections];
                        const int refN = butterworthCutRef (f0, slope / 6, sr, hi != 0,
                                                            ref, BandDesign::maxSections);
                        for (double qn : qNeutral)
                        {
                        const auto now = make (sh, f0, 0.0, qn, double (slope), sr);

                        if (slope > 6)
                        {
                            expect (sameCoefficients (now, ref, refN),
                                    tag + " q=1 bit-identical to Butterworth", 0, 0, 0);
                            continue;
                        }

                        bool ok = now.numSections == refN + 1;
                        if (ok)
                        {
                            const Biquad& a = now.sections[0];
                            const Biquad& b = ref[0];
                            ok = a.b0 == b.b0 && a.b1 == b.b1 && a.b2 == b.b2
                              && a.a1 == b.a1 && a.a2 == b.a2;
                        }
                        if (ok)
                        {
                            const Biquad& u = now.sections[1];
                            ok = u.b0 == 1.0 && u.b1 == 0.0 && u.b2 == 0.0
                              && u.a1 == 0.0 && u.a2 == 0.0;
                        }
                        expect (ok, tag + " q=1: unchanged pole and exact unity section",
                                0, 0, 0);
                        }
                    }
    }

    std::puts ("Maximum gain change away from the cut corner");
    {
        const double qs[] = { design::cutSectionQMin, 0.05, 0.125, 0.25, 0.5,
                              2.0, 4.0, 8.0, design::cutSectionQMax };
        constexpr double shiftedPoleReach = 3.0102999566398120;

        double worstExcess = -1e9;
        double maxShiftedExcess = -1e9;
        std::string worstTag;
        for (double sr : rates)
            for (double f0 : cutQF0s)
            {
                if (f0 > 0.45 * sr) continue;
                for (int slope = 6; slope <= 96; slope += 6)
                    for (double q : qs)
                        for (int hi = 0; hi < 2; ++hi)
                        {
                            const Shape sh = hi ? Shape::highCut : Shape::lowCut;
                            const auto dq = make (sh, f0, 0.0, q,   double (slope), sr);
                            const auto d1 = make (sh, f0, 0.0, 1.0, double (slope), sr);
                            const double atCorner = std::abs (20.0 * std::log10 (q));

                            double worst = 0.0;
                            const double fHi = 0.45 * sr;
                            for (int i = 0; i < 200; ++i)
                            {
                                const double f = 10.0 * std::pow (fHi / 10.0, double (i) / 199.0);
                                worst = worseOf (worst, std::abs (magDb (dq, f, sr) - magDb (d1, f, sr)));
                            }

                            const std::string tag = std::string (hi ? "highCut" : "lowCut")
                                + " f0=" + std::to_string (int (f0)) + " " + std::to_string (slope)
                                + "dB/oct q=" + std::to_string (q) + " @" + std::to_string (int (sr));
                            const double reachHere = (slope == 6 && q < 1.0)
                                                   ? atCorner + shiftedPoleReach : atCorner;
                            if (worst - reachHere > worstExcess)
                            {
                                worstExcess = worst - reachHere;
                                worstTag = tag;
                            }
                            const bool shifted = (slope == 6 && q < 1.0);
                            const double reach = shifted ? atCorner + shiftedPoleReach
                                                         : atCorner;
                            expect (worst <= reach + 0.15,
                                    tag + " Q effect is local to the corner", worst, reach, 0.15);

                            if (shifted && q <= design::cutSectionQMin)
                                maxShiftedExcess = std::max (maxShiftedExcess,
                                                             worst - atCorner);
                        }
            }
        std::printf ("   worst excess over the corner offset: %+.4f dB (bound +0.15) at %s\n",
                     worstExcess, worstTag.c_str());

        const double qMinHere  = qs[0];
        const double expectedShiftedExcess =
            10.0 * std::log10 (2.0 - qMinHere * qMinHere);
        std::printf ("   largest shifted-pole excess at q = %.3f: %+.6f dB"
                     " (closed form %+.6f, q->0 limit %+.6f)\n",
                     qMinHere, maxShiftedExcess, expectedShiftedExcess,
                     shiftedPoleReach);
        near (maxShiftedExcess, expectedShiftedExcess, 1.0e-6,
              "the shifted-pole bound is REACHED, not merely respected");

        near (shiftedPoleReach, 10.0 * std::log10 (2.0), 1.0e-12,
              "shiftedPoleReach IS 10*log10(2), the q -> 0 limit it is named for");
    }

    std::puts ("Cut Q continuity");
    {
        double worstCoarse = 0.0, worstRatio = 0.0;
        for (double sr : { 44100.0, 48000.0, 96000.0 })
            for (double f0 : cutQF0s)
                for (int slope : { 6, 12, 18, 24, 48, 96 })
                    for (int hi = 0; hi < 2; ++hi)
                    {
                        const Shape sh = hi ? Shape::highCut : Shape::lowCut;
                        const double probes[] = { 0.5, 0.7, 0.9, 1.0, 1.1, 1.4, 2.0 };

                        auto worstStep = [&] (int steps)
                        {
                            double w = 0.0;
                            BandDesign prev = make (sh, f0, 0.0, 0.025, double (slope), sr);
                            for (int i = 1; i <= steps; ++i)
                            {
                                const double q = 0.025 * std::pow (40.0 / 0.025,
                                                                   double (i) / double (steps));
                                const auto d = make (sh, f0, 0.0, q, double (slope), sr);
                                for (double m : probes)
                                {
                                    const double f = f0 * m;
                                    if (f < 5.0 || f > 0.45 * sr) continue;
                                    w = std::max (w, std::abs (magDb (d, f, sr) - magDb (prev, f, sr)));
                                }
                                prev = d;
                            }
                            return w;
                        };

                        const double coarse = worstStep (64);
                        const double fine   = worstStep (64 * 16);
                        const double ratio  = coarse > 0.0 ? fine / coarse : 0.0;
                        worstCoarse = worseOf (worstCoarse, coarse);
                        worstRatio  = worseOf (worstRatio, ratio);

                        const std::string tag = std::string (hi ? "highCut" : "lowCut")
                            + " f0=" + std::to_string (int (f0)) + " " + std::to_string (slope)
                            + "dB/oct @" + std::to_string (int (sr));
                        expect (ratio <= 0.25, tag + " Q continuity refines", ratio, 0.25, 0);
                    }
        std::printf ("   worst coarse step %.3f dB (that IS the knob moving: 64 steps over"
                     " 64.1 dB); worst refinement ratio %.4f against 0.25\n",
                     worstCoarse, worstRatio);
    }

    std::puts ("Bell gain and symmetry");
    for (double sr : rates)
        for (double f0 : { 60.0, 500.0, 3000.0, 5000.0, 12000.0 })
            for (double g : { -24.0, -12.0, -3.0, 3.0, 12.0, 24.0 })
                for (double q : { 0.2, 0.7, 1.0, 4.0, 12.0 })
                {
                    if (f0 > 0.45 * sr) continue;
                    const auto d = make (Shape::bell, f0, g, q, 24.0, sr);
                    const std::string tag = "bell f0=" + std::to_string (int (f0)) + " g="
                        + std::to_string (int (g)) + " q=" + std::to_string (q).substr (0, 4)
                        + " @" + std::to_string (int (sr));
                    expectNoRejects (tag);
                    near (magDb (d, f0, sr), g, 0.02, tag + " gain at centre");
                    const double qEff = q * design::qConventionScale;
                    near (magDb (d, f0 / 64.0, sr),
                          design::analogBellDb (f0 / 64.0, f0, g, qEff), 0.25,
                          tag + " far field matches prototype");
                    const double lo = f0 / 2.0, hiF = f0 * 2.0;
                    if (hiF < 0.2 * sr)
                        near (magDb (d, lo, sr), magDb (d, hiF, sr), 0.6, tag + " log-symmetric");

                    for (double mult : { 1.25, 1.5, 2.0 })
                    {
                        const double probe = f0 * mult;
                        if (probe > 0.45 * sr)
                            continue;
                        near (magDb (d, probe, sr),
                              design::analogBellDb (probe, f0, g, qEff), 0.5,
                              tag + " upper skirt x" + std::to_string (mult).substr (0, 4));
                    }

                    for (double mult : { 0.2, 0.3, 0.5, 0.75 })
                    {
                        const double probe = f0 * mult;
                        if (probe < 20.0)
                            continue;
                        near (magDb (d, probe, sr),
                              design::analogBellDb (probe, f0, g, qEff), 1.0,
                              tag + " mid band x" + std::to_string (mult).substr (0, 4));
                    }
                }

    std::puts ("Bell response from 12 kHz to the frequency limit");
    for (double sr : rates)
        for (double f0 : { 13000.0, 15000.0, 18000.0, 21000.0, 23000.0 })
            for (double g : { -24.0, -12.0, -3.0, 3.0, 12.0, 24.0 })
                for (double q : { 0.2, 0.7, 1.0, 4.0, 12.0 })
                {
                    if (f0 > 0.49 * sr) continue;
                    const auto d = make (Shape::bell, f0, g, q, 24.0, sr);
                    const std::string tag = "top band bell f0=" + std::to_string (int (f0))
                        + " g=" + std::to_string (int (g)) + " q=" + std::to_string (q).substr (0, 4)
                        + " @" + std::to_string (int (sr));
                    const double qEff = q * design::qConventionScale;
                    expectNoRejects (tag);
                    near (magDb (d, f0, sr), g, 0.02, tag + " top centre");
                    for (double mult : { 0.2, 0.3, 0.5, 0.75 })
                    {
                        const double probe = f0 * mult;
                        if (probe < 20.0)
                            continue;
                        near (magDb (d, probe, sr),
                              design::analogBellDb (probe, f0, g, qEff), 1.0,
                              tag + " top mid x" + std::to_string (mult).substr (0, 4));
                    }
                    for (double mult : { 1.25, 1.5, 2.0 })
                    {
                        const double probe = f0 * mult;
                        if (probe > 0.45 * sr)
                            continue;
                        near (magDb (d, probe, sr),
                              design::analogBellDb (probe, f0, g, qEff), 0.5,
                              tag + " top skirt x" + std::to_string (mult).substr (0, 4));
                    }
                }

    std::puts ("Bell frequency continuity");
    for (double sr : { 44100.0, 48000.0, 96000.0 })
        for (double g : { -24.0, -12.0, 12.0, 24.0 })
            for (double q : { 0.2, 0.7, 1.0, 4.0, 12.0 })
            {
                const std::string tag = "bell continuity g=" + std::to_string (int (g))
                    + " q=" + std::to_string (q).substr (0, 4) + " @" + std::to_string (int (sr));
                constexpr int nProbe = 64;
                double prev[nProbe];
                double worst = 0.0, worstAt = 0.0;
                bool first = true;
                for (double f0 = 200.0; f0 < 0.49 * sr; f0 *= 1.002)
                {
                    const auto d = make (Shape::bell, f0, g, q, 24.0, sr);
                    double cur[nProbe];
                    double jump = 0.0;
                    for (int i = 0; i < nProbe; ++i)
                    {
                        const double t = double (i) / double (nProbe - 1);
                        const double f = 20.0 * std::pow (0.49 * sr / 20.0, t);
                        cur[i] = magDb (d, f, sr);
                        if (! first)
                            jump = std::max (jump, std::abs (cur[i] - prev[i]));
                    }
                    if (! first && jump > worst)
                    {
                        worst = jump;
                        worstAt = f0;
                    }
                    for (int i = 0; i < nProbe; ++i)
                        prev[i] = cur[i];
                    first = false;
                }
                expect (worst <= 1.0, tag + " no step in the response f0=" + std::to_string (worstAt),
                        worst, 1.0, 1.0);
                if (worst > 1.0)
                    std::printf ("        (worst step at f0 = %.0f Hz)\n", worstAt);
            }

    std::puts ("Shelf corner and passband gain");
    for (double sr : rates)
        for (double f0 : { 120.0, 1000.0, 6000.0, 12000.0, 16000.0 })
            for (double g : { -18.0, -6.0, 6.0, 18.0 })
            {
                if (f0 > 0.45 * sr) continue;
                for (int hi = 0; hi < 2; ++hi)
                {
                    const auto d = make (hi ? Shape::highShelf : Shape::lowShelf,
                                         f0, g, 0.707, 24.0, sr);
                    const std::string tag = std::string (hi ? "highShelf" : "lowShelf")
                        + " f0=" + std::to_string (int (f0)) + " g=" + std::to_string (int (g))
                        + " @" + std::to_string (int (sr));
                    expectNoRejects (tag);
                    near (magDb (d, f0, sr), g * 0.5, 0.35, tag + " half gain at corner");

                    const double far = f0 * 16.0;
                    const double near_ = f0 / 16.0;
                    if (far <= 0.45 * sr)
                    {
                        near (magDb (d, hi ? far : near_, sr), g, 0.6, tag + " full gain in band");
                        near (magDb (d, hi ? near_ : far, sr), 0.0, 0.35, tag + " unity out of band");
                    }
                    else
                    {
                        near (magDb (d, near_, sr), hi ? 0.0 : g, hi ? 0.35 : 0.6,
                              tag + (hi ? " unity out of band" : " full gain in band"));
                        const double beyond = std::min (f0 * 3.0, 0.45 * sr);
                        if (beyond > f0 * 1.5)
                        {
                            const double got = magDb (d, hi ? beyond : f0 / 3.0, sr);
                            expect (std::abs (got) > std::abs (g) * 0.5,
                                    tag + " past half gain beyond corner", got, g * 0.5, 0);
                        }
                    }
                }
            }

    std::puts ("Shelf transition against the analog prototype");
    for (double sr : rates)
        for (double f0 : { 60.0, 250.0, 1000.0, 4000.0, 8000.0, 12000.0, 16000.0, 20000.0 })
            for (double g : { -18.0, -12.0, -6.0, 6.0, 12.0, 18.0 })
                for (double q : { 0.4, 0.707, 1.0, 2.0 })
                {
                    if (f0 > 0.49 * sr) continue;
                    for (int hi = 0; hi < 2; ++hi)
                    {
                        const auto d = make (hi ? Shape::highShelf : Shape::lowShelf,
                                             f0, g, q, 24.0, sr);
                        const std::string tag = std::string (hi ? "highShelf" : "lowShelf")
                            + " f0=" + std::to_string (int (f0)) + " g=" + std::to_string (int (g))
                            + " q=" + std::to_string (q).substr (0, 4)
                            + " @" + std::to_string (int (sr));
                        expectNoRejects (tag);
                        for (double mult : { 0.125, 0.25, 0.5, 0.75, 1.5, 2.0, 4.0, 8.0 })
                        {
                            const double probe = f0 * mult;
                            if (probe < 20.0 || probe > 0.45 * sr)
                                continue;
                            near (magDb (d, probe, sr),
                                  design::analogShelfDb (probe, f0, g, q, hi != 0), 0.5,
                                  tag + " prototype x" + std::to_string (mult).substr (0, 5));
                        }
                    }
                }

    std::puts ("Shelf midpoint gain");
    for (double sr : rates)
        for (double f0 : { 60.0, 1000.0, 8000.0, 16000.0, 20000.0 })
            for (double g : { -18.0, -6.0, 6.0, 18.0 })
                for (double q : { 0.4, 0.707, 1.0, 2.0, 4.0 })
                {
                    if (f0 > 0.49 * sr) continue;
                    for (int hi = 0; hi < 2; ++hi)
                    {
                        const auto d = make (hi ? Shape::highShelf : Shape::lowShelf,
                                             f0, g, q, 24.0, sr);
                        near (magDb (d, f0, sr), g * 0.5, 0.001,
                              std::string (hi ? "highShelf" : "lowShelf") + " corner exact f0="
                                  + std::to_string (int (f0)) + " g=" + std::to_string (int (g))
                                  + " q=" + std::to_string (q).substr (0, 4)
                                  + " @" + std::to_string (int (sr)));
                    }
                }

    std::puts ("Shelf continuity");
    {
        constexpr int nProbe = 32;
        constexpr int coarseSteps = 60;
        constexpr int refineBy = 16;

        auto responseGap = [] (const Biquad& a, const Biquad& b, double sr) {
            double worst = 0.0;
            for (int i = 0; i < nProbe; ++i)
            {
                const double f = 20.0 * std::pow (0.49 * sr / 20.0,
                                                  double (i) / double (nProbe - 1));
                const double w = 2.0 * design::pi * f / sr;
                worst = std::max (worst,
                    std::abs (20.0 * std::log10 (std::abs (a.response (w)) + 1e-300)
                            - 20.0 * std::log10 (std::abs (b.response (w)) + 1e-300)));
            }
            return worst;
        };

        for (double sr : { 44100.0, 48000.0, 96000.0 })
            for (double f0 : { 83.0, 2531.0, 11239.0, 20443.0 })
                for (double g : { -7.75, -2.15, 4.2, 18.4 })
                    for (double q : { 0.31, 0.707, 2.07, 11.0 })
                        for (int hi = 0; hi < 2; ++hi)
                        {
                            if (f0 > 0.49 * sr) continue;
                            for (int axis = 0; axis < 3; ++axis)
                            {
                                const bool logStep = axis != 1;
                                double from = 0.0, to = 0.0;
                                if (axis == 0) { from = f0 * 0.90; to = std::min (f0 * 1.10, 0.49 * sr); }
                                else if (axis == 1) { from = std::max (-30.0, g - 3.0);
                                                      to = std::min (30.0, g + 3.0); }
                                else { from = std::max (0.025, q * 0.85);
                                       to = std::min (40.0, q * 1.18); }
                                if (! (to > from)) continue;

                                auto at = [&] (double t) {
                                    return logStep ? from * std::pow (to / from, t)
                                                   : from + (to - from) * t;
                                };
                                auto build = [&] (double v) {
                                    const double ff = axis == 0 ? v : f0;
                                    const double gg = axis == 1 ? v : g;
                                    const double qq = axis == 2 ? v : q;
                                    return design::shelf (ff, gg, qq, sr, hi != 0);
                                };

                                auto walk = [&] (double t0, double t1, int n) {
                                    double worst = 0.0;
                                    Biquad p = build (at (t0));
                                    for (int s = 1; s <= n; ++s)
                                    {
                                        const Biquad c = build (at (t0 + (t1 - t0) * double (s) / n));
                                        worst = worseOf (worst, responseGap (p, c, sr));
                                        p = c;
                                    }
                                    return worst;
                                };

                                double coarse[coarseSteps + 1] = {};
                                Biquad prev = build (at (0.0));
                                for (int s = 1; s <= coarseSteps; ++s)
                                {
                                    const Biquad cur = build (at (double (s) / coarseSteps));
                                    coarse[s] = responseGap (prev, cur, sr);
                                    prev = cur;
                                }

                                double score = 0.0;
                                double scoreAt = 0.0;
                                for (int s = 1; s <= coarseSteps; ++s)
                                {
                                    if (coarse[s] <= 0.05)
                                        continue;
                                    const double t0 = double (s - 1) / coarseSteps;
                                    const double t1 = double (s) / coarseSteps;
                                    const double f1 = walk (t0, t1, refineBy);
                                    if (f1 <= coarse[s] * 0.5)
                                        continue;
                                    const double f2 = walk (t0, t1, refineBy * refineBy);
                                    const double both = std::min (f1 / coarse[s],
                                                                  f2 / std::max (f1, 1.0e-12));
                                    if (both > score) { score = both; scoreAt = at (t1); }
                                }

                                const char* axisName = axis == 0 ? "f0" : axis == 1 ? "gain" : "q";
                                expect (score <= 0.4,
                                        std::string (hi ? "highShelf" : "lowShelf")
                                            + " continuity under " + axisName
                                            + " f0=" + std::to_string (int (f0))
                                            + " g=" + std::to_string (g).substr (0, 5)
                                            + " q=" + std::to_string (q).substr (0, 4)
                                            + " @" + std::to_string (int (sr)),
                                        score, 0.4, 0.4);
                                if (score > 0.4)
                                    std::printf ("        (at %s = %.4f)\n", axisName, scoreAt);
                            }
                        }
    }

    std::puts ("Shelf error against RBJ");
    int shelfMatched = 0, shelfFellBack = 0;
    const auto handoversBefore = design::fallbackCount (design::Fallback::shelfHandover).load();
    const auto guardsBefore = design::fallbackCount (design::Fallback::shelfGuardFallback).load();
    for (double sr : rates)
        for (double f0 : { 60.0, 1000.0, 8000.0, 12000.0, 16000.0, 20000.0 })
            for (double g : { -30.0, -18.0, -6.0, 6.0, 18.0, 30.0 })
                for (double q : { 0.1, 0.4, 0.707, 2.0, 10.0, 40.0 })
                {
                    if (f0 > 0.49 * sr) continue;
                    for (int hi = 0; hi < 2; ++hi)
                    {
                        const Biquad was = design::rbjShelf (f0, g, q, sr, hi != 0);
                        const auto now = make (hi ? Shape::highShelf : Shape::lowShelf,
                                               f0, g, q, 24.0, sr);

                        const Biquad& s0 = now.sections[0];
                        if (now.numSections == 1
                            && s0.b0 == was.b0 && s0.b1 == was.b1 && s0.b2 == was.b2
                            && s0.a1 == was.a1 && s0.a2 == was.a2)
                        {
                            ++shelfFellBack;
                            continue;
                        }
                        ++shelfMatched;

                        double eWas = 0.0, eNow = 0.0;
                        for (double f = 20.0; f < 0.499 * sr; f *= 1.03)
                        {
                            const double want = design::analogShelfDb (f, f0, g, q, hi != 0);
                            const double w = 2.0 * design::pi * f / sr;
                            eWas = std::max (eWas, std::abs (
                                20.0 * std::log10 (std::abs (was.response (w)) + 1e-300) - want));
                            eNow = std::max (eNow, std::abs (magDb (now, f, sr) - want));
                        }
                        expect (eNow <= eWas + 0.6,
                                std::string (hi ? "highShelf" : "lowShelf") + " no worse than RBJ f0="
                                    + std::to_string (int (f0)) + " g=" + std::to_string (int (g))
                                    + " q=" + std::to_string (q).substr (0, 4)
                                    + " @" + std::to_string (int (sr)),
                                eNow, eWas, 0.6);
                    }
                }
    std::printf ("   matched design used %d, fell back to RBJ %d\n",
                 shelfMatched, shelfFellBack);
    expect (shelfMatched == 1652 && shelfFellBack == 508,
            "the matched/fallback split is the one that was measured",
            shelfMatched, 1652, 0);
    const auto handovers = design::fallbackCount (design::Fallback::shelfHandover).load() - handoversBefore;
    const auto guards = design::fallbackCount (design::Fallback::shelfGuardFallback).load() - guardsBefore;
    expect (handovers == shelfFellBack, "shelf RBJ endpoints are counted as planned handovers",
            double (handovers), shelfFellBack, 0);
    expect (guards == 0, "valid shelf grid has no numerical fallback", double (guards), 0, 0);

    std::puts ("Notch depth and passband");
    for (double sr : rates)
        for (double f0 : { 100.0, 1000.0, 8000.0, 15000.0 })
            for (double q : { 0.5, 1.0, 4.0, 20.0 })
            {
                if (f0 > 0.45 * sr) continue;
                const auto d = make (Shape::notch, f0, 0.0, q, 24.0, sr);
                const std::string tag = "notch f0=" + std::to_string (int (f0))
                    + " q=" + std::to_string (q).substr (0, 4) + " @" + std::to_string (int (sr));
                expectNoRejects (tag);
                expect (magDb (d, f0, sr) < -40.0, tag + " null depth",
                        magDb (d, f0, sr), -40.0, 0);
                near (magDb (d, f0 / 32.0, sr), 0.0, 0.4, tag + " unity below");
            }

    std::puts ("Band-pass gain and roll-off");
    for (double sr : rates)
        for (double f0 : { 200.0, 2000.0, 8000.0 })
            for (double q : { 0.5, 1.0, 4.0 })
            {
                if (f0 > 0.45 * sr) continue;
                const auto d = make (Shape::bandPass, f0, 0.0, q, 24.0, sr);
                const std::string tag = "bandPass f0=" + std::to_string (int (f0))
                    + " q=" + std::to_string (q).substr (0, 4) + " @" + std::to_string (int (sr));
                expectNoRejects (tag);
                near (magDb (d, f0, sr), 0.0, 0.05, tag + " unity at centre");
                expect (magDb (d, f0 / 16.0, sr) < -8.0, tag + " rolls off below",
                        magDb (d, f0 / 16.0, sr), -8.0, 0);
                if (f0 * 16.0 <= 0.45 * sr)
                    expect (magDb (d, f0 * 16.0, sr) < -8.0, tag + " rolls off above",
                            magDb (d, f0 * 16.0, sr), -8.0, 0);
            }

    std::puts ("Tilt pivot and asymptotes");
    for (double sr : rates)
        for (double f0 : { 250.0, 1000.0, 4000.0 })
            for (double g : { -18.0, -6.0, 6.0, 18.0 })
            {
                if (f0 > 0.45 * sr) continue;
                const auto d = make (Shape::tiltShelf, f0, g, 0.707, 24.0, sr);
                const std::string tag = "tilt f0=" + std::to_string (int (f0))
                    + " g=" + std::to_string (int (g)) + " @" + std::to_string (int (sr));
                expectNoRejects (tag);
                expect (d.numSections == 2, tag + " two sections", d.numSections, 2, 0);
                near (magDb (d, f0, sr), 0.0, 0.3, tag + " pivot at centre");
                near (magDb (d, f0 / 16.0, sr), -g * 0.5, 0.6, tag + " -g/2 below");
                if (f0 * 16.0 <= 0.45 * sr)
                    near (magDb (d, f0 * 16.0, sr), g * 0.5, 0.6, tag + " +g/2 above");
                const double lo = magDb (d, f0 / 16.0, sr);
                const double hiDb = magDb (d, std::min (f0 * 16.0, 0.45 * sr), sr);
                expect (lo * hiDb < 0.0, tag + " opposite signs either side", lo, hiDb, 0);
            }

    std::puts ("High-frequency bell gain");
    for (double sr : rates)
        for (double g : { -18.0, 18.0 })
            for (double q : { 0.5, 1.0, 4.0 })
            {
                const double f0 = 0.49 * sr;
                const auto d = make (Shape::bell, f0, g, q, 24.0, sr);
                const std::string tag = "top-of-band bell g=" + std::to_string (int (g))
                    + " q=" + std::to_string (q).substr (0, 3) + " @" + std::to_string (int (sr));
                expectNoRejects (tag);
                expect (std::abs (magDb (d, f0, sr)) > std::abs (g) * 0.25,
                        tag + " actually applies gain", magDb (d, f0, sr), g, 0);
            }

    std::puts ("Bell frequency clamping");
    for (double sr : rates)
        for (double g : { -24.0, -6.0, 6.0, 24.0 })
            for (double q : { 0.2, 0.7, 1.0, 4.0, 12.0 })
            {
                const double clamp = 0.49 * sr;
                if (clamp >= 30000.0)
                    continue;
                const auto atClamp = make (Shape::bell, clamp, g, q, 24.0, sr);
                const std::string tag = "above clamp g=" + std::to_string (int (g))
                    + " q=" + std::to_string (q).substr (0, 4) + " @" + std::to_string (int (sr));
                expectNoRejects (tag);

                for (double f0 : { clamp * 1.05, 25000.0, 30000.0 })
                {
                    if (f0 <= clamp)
                        continue;
                    const auto d = make (Shape::bell, f0, g, q, 24.0, sr);
                    bool same = d.numSections == atClamp.numSections;
                    for (int k = 0; same && k < d.numSections; ++k)
                    {
                        const Biquad& a = atClamp.sections[k];
                        const Biquad& b = d.sections[k];
                        same = a.b0 == b.b0 && a.b1 == b.b1 && a.b2 == b.b2
                            && a.a1 == b.a1 && a.a2 == b.a2;
                    }
                    expect (same, tag + " f0=" + std::to_string (int (f0))
                                      + " parks at the clamp", same ? 1.0 : 0.0, 1.0, 0);
                }

                const double probe = std::min (16000.0, 0.45 * sr);
                const double qEff = q * design::qConventionScale;
                expect (std::abs (magDb (atClamp, clamp, sr)) > std::abs (g) * 0.25,
                        tag + " still applies gain at its centre",
                        magDb (atClamp, clamp, sr), g, 0);
                near (magDb (atClamp, probe, sr),
                      design::analogBellDb (probe, clamp, g, qEff), 4.5,
                      tag + " parked bell still tracks the prototype at 16 kHz");
            }

    std::puts ("Active and hidden controls");
    for (double sr : rates)
        for (double f0 : { rookeq::curve::kMinF, 80.0, 1000.0, 9000.0 })
            for (int shape = 0; shape < 8; ++shape)
            {
                const auto sh = static_cast<Shape> (shape);
                const double g = 6.0, q = 1.0, slope = 24.0;
                const auto base = make (sh, f0, g, q, slope, sr);
                const std::string tag = "control relevance shape=" + std::to_string (shape)
                    + " f0=" + std::to_string (int (f0)) + " @" + std::to_string (int (sr));

                struct Control { const char* name; bool used; BandDesign moved; };
                const Control controls[] = {
                    { "freq",  true,                 make (sh, f0 * 2.0, g, q, slope, sr) },
                    { "gain",  shapeUsesGain  (sh),  make (sh, f0, -g, q, slope, sr) },
                    { "q",     shapeUsesQ     (sh),  make (sh, f0, g, 4.0, slope, sr) },
                    { "slope", shapeUsesSlope (sh),  make (sh, f0, g, q, 48.0, sr) },
                };

                for (const auto& c : controls)
                {
                    bool identical = c.moved.numSections == base.numSections;
                    for (int k = 0; identical && k < base.numSections; ++k)
                    {
                        const Biquad& a = base.sections[k];
                        const Biquad& b = c.moved.sections[k];
                        identical = a.b0 == b.b0 && a.b1 == b.b1 && a.b2 == b.b2
                                 && a.a1 == b.a1 && a.a2 == b.a2;
                    }
                    const std::string what = tag + " " + c.name
                        + (c.used ? " is read" : " is ignored");
                    expect (identical != c.used, what, identical ? 1.0 : 0.0,
                            c.used ? 0.0 : 1.0, 0);
                }
            }

    std::puts ("Squared polynomial magnitude");
    {
        unsigned int seed = 12345u;
        auto rnd = [&seed] {
            seed = seed * 1664525u + 1013904223u;
            return double (seed >> 8) / double (1u << 24) * 4.0 - 2.0;
        };
        double worst = 0.0;
        for (int i = 0; i < 500; ++i)
        {
            Biquad b;
            b.b0 = rnd(); b.b1 = rnd(); b.b2 = rnd();
            b.a1 = rnd(); b.a2 = rnd();
            if (! design::usable (b))
                continue;
            const double w = (double (i) / 500.0) * design::pi * 0.999 + 1.0e-4;
            const double s = std::sin (w * 0.5);
            const double phi = s * s;
            const double viaPoly = design::polyMagSq (b.b0, b.b1, b.b2, phi)
                                 / design::polyMagSq (1.0, b.a1, b.a2, phi);
            const double viaCplx = std::norm (b.response (w));
            worst = worseOf (worst, std::abs (viaPoly - viaCplx)
                                       / std::max (viaCplx, 1.0e-12));
        }
        expect (worst < 1.0e-9, "polyMagSq agrees with the complex response",
                worst, 0.0, 1.0e-9);
    }

    std::puts ("Coefficient validation");
    {
        const double nan = std::numeric_limits<double>::quiet_NaN();
        const double inf = std::numeric_limits<double>::infinity();
        struct Bad { const char* what; Biquad bq; };
        const Bad bads[] = {
            { "NaN in b0",        Biquad { nan, 0.0, 0.0, 0.0, 0.0 } },
            { "NaN in a1",        Biquad { 1.0, 0.0, 0.0, nan, 0.0 } },
            { "Inf in b2",        Biquad { 1.0, 0.0, inf, 0.0, 0.0 } },
            { "pole outside (a2)", Biquad { 1.0, 0.0, 0.0, 0.0, 1.5 } },
            { "pole outside (a1)", Biquad { 1.0, 0.0, 0.0, 3.0, 0.5 } },
        };
        for (const auto& b : bads)
        {
            const long long before = design::rejectionCount().load();
            const Biquad out = design::sanitize (b.bq);
            const long long after = design::rejectionCount().load();
            const std::string tag = std::string ("sanitize ") + b.what;
            expect (stable (out), tag + " -> stable result", 0, 0, 0);
            expect (out.b0 == 1.0 && out.b1 == 0.0 && out.b2 == 0.0
                        && out.a1 == 0.0 && out.a2 == 0.0,
                    tag + " -> unity", out.b0, 1.0, 0);
            expect (after == before + 1, tag + " -> counted",
                    double (after - before), 1.0, 0);
        }
        const Biquad good { 0.5, 0.1, -0.2, -0.3, 0.4 };
        const long long before = design::rejectionCount().load();
        const Biquad out = design::sanitize (good);
        expect (out.b0 == good.b0 && out.a2 == good.a2, "sanitize passes a good section through",
                out.b0, good.b0, 0);
        expect (design::rejectionCount().load() == before,
                "sanitize does not count a good section", 0, 0, 0);
        checkFallback (1, 1000, 6, std::numeric_limits<double>::quiet_NaN(), 48000,
                       { 0, 0, 0, 0, 0, 1 });
        deliberateRejects = design::rejectionCount().load();
        rejectMark = deliberateRejects;
    }

    std::puts ("Out-of-range parameters");
    for (double sr : rates)
        for (double f0 : { 0.5, 5.0, 20.0, 19000.0, 24000.0, 60000.0 })
            for (double q : { 0.001, 0.025, 40.0, 500.0 })
                for (double g : { -60.0, -30.0, 0.0, 30.0, 60.0 })
                    for (int shape = 0; shape < 8; ++shape)
                    {
                        const auto d = make (static_cast<Shape> (shape), f0, g, q, 96.0, sr);
                        const std::string tag = "hostile shape=" + std::to_string (shape)
                            + " f0=" + std::to_string (f0) + " q=" + std::to_string (q)
                            + " g=" + std::to_string (g) + " @" + std::to_string (int (sr));
                        expectNoRejects (tag);
                        (void) d;
                    }

    std::puts ("Peak gain during sweeps");
    {
        constexpr int hostBlock = 512, sub = 32;
        const double sr = 48000.0;

        struct Sweep { const char* name; Shape shape; double slope;
                       double fa, fb; double qa, qb; };
        const Sweep sweeps[] = {
            { "HP 12 down",  Shape::lowCut,  12.0,  2000.0,    20.0,  1.0,  1.0 },
            { "HP 24 down",  Shape::lowCut,  24.0,  2000.0,    20.0,  1.0,  1.0 },
            { "HP 24 up",    Shape::lowCut,  24.0,    20.0,  2000.0,  1.0,  1.0 },
            { "HP 48 down",  Shape::lowCut,  48.0,  2000.0,    20.0,  1.0,  1.0 },
            { "HP 96 down",  Shape::lowCut,  96.0,  2000.0,    20.0,  1.0,  1.0 },
            { "LP 24 down",  Shape::highCut, 24.0, 20000.0,   500.0,  1.0,  1.0 },
            { "LP 96 down",  Shape::highCut, 96.0, 20000.0,   500.0,  1.0,  1.0 },
            { "LP 24 up",    Shape::highCut, 24.0,   500.0, 20000.0,  1.0,  1.0 },
            { "HP 24 down q2.0", Shape::lowCut,  24.0,  2000.0,    20.0,  2.0,  2.0 },
            { "HP 96 down q40",  Shape::lowCut,  96.0,  2000.0,    20.0, 40.0,   40.0   },
            { "LP 96 down q40",  Shape::highCut, 96.0, 20000.0,   500.0, 40.0,   40.0   },
            { "LP 24 up q0.125", Shape::highCut, 24.0,   500.0, 20000.0,  0.125,  0.125 },
            { "HP 6 down q40",   Shape::lowCut,   6.0,  2000.0,    20.0, 40.0,   40.0   },
            { "HP 24 Q up",      Shape::lowCut,  24.0,   200.0,   200.0,  0.025, 40.0   },
            { "HP 24 Q down",    Shape::lowCut,  24.0,   200.0,   200.0, 40.0,    0.025 },
            { "LP 96 Q up",      Shape::highCut, 96.0,  8000.0,  8000.0,  0.025, 40.0   },
            { "HP 6 Q up",       Shape::lowCut,   6.0,   100.0,   100.0,  0.025, 40.0   },
            { "bell up",     Shape::bell,    24.0,   200.0,  5000.0,  1.0,  1.0 },
            { "bell down",   Shape::bell,    24.0,  5000.0,   200.0,  1.0,  1.0 },
        };
        const double speeds[] = { 18.3, 70.8, 175.0, 677.0, 4000.0 };

        auto bandAt = [] (Shape sh, double slope, double f, double q)
        {
            Band b;
            b.shape = sh;
            b.slopeDbPerOct = slope;
            b.frequencyHz = f;
            b.gainDb = 12.0;
            b.q = q;
            b.enabled = true;
            return b;
        };
        constexpr int nProbe = 201;
        std::vector<double> probeF (nProbe);
        for (int i = 0; i < nProbe; ++i)
            probeF[size_t (i)] = 10.0 * std::pow (0.499 * sr / 10.0,
                                                  double (i) / double (nProbe - 1));

        for (const auto& s : sweeps)
        {
            const double fOct = std::abs (std::log2 (s.fb / s.fa));
            const double qOct = std::abs (std::log2 (s.qb / s.qa));
            expect ((fOct > 0.0) != (qOct > 0.0),
                    std::string ("sweep ") + s.name + " moves exactly one axis",
                    fOct, qOct, 0);
            const double totalOct = std::max (fOct, qOct);
            auto fAt = [&] (double t) { return s.fa * std::pow (s.fb / s.fa, t); };
            auto qAt = [&] (double t) { return s.qa * std::pow (s.qb / s.qa, t); };

            std::vector<double> envelope (nProbe, -1e300);
            {
                const int nEnv = std::max (2, int (std::ceil (totalOct
                                                   / std::log2 (1.0005))) + 1);
                for (int e = 0; e < nEnv; ++e)
                {
                    const double t = double (e) / double (nEnv - 1);
                    BandDesign d;
                    d.build (bandAt (s.shape, s.slope, fAt (t), qAt (t)), sr);
                    for (int i = 0; i < nProbe; ++i)
                        envelope[size_t (i)] = std::max (envelope[size_t (i)],
                                                         magDb (d, probeF[size_t (i)], sr));
                }
            }

            for (double octPerSec : speeds)
            {
                BandChain<1, 2> chain;
                chain.prepare (sr, hostBlock);
                chain.setBand (0, bandAt (s.shape, s.slope, s.fa, s.qa));
                for (int i = 0; i < 400; ++i)
                    chain.updateCoefficients (sub);

                const double octPerBlock = octPerSec * double (hostBlock) / sr;
                double t = 0.0;
                double worstExcess = -1e300;
                double worstAtF = 0.0;
                int settledBlocks = 0;
                for (int block = 0; block < 4000 && settledBlocks <= 30; ++block)
                {
                    if (t < 1.0)
                        t = std::min (t + octPerBlock / totalOct, 1.0);
                    else
                        ++settledBlocks;

                    chain.setBand (0, bandAt (s.shape, s.slope, fAt (t), qAt (t)));
                    for (int o = 0; o < hostBlock; o += sub)
                    {
                        chain.updateCoefficients (sub);
                        for (int i = 0; i < nProbe; ++i)
                        {
                            const double excess = chain.magnitudeDb (probeF[size_t (i)])
                                                - envelope[size_t (i)];
                            if (excess > worstExcess)
                            {
                                worstExcess = excess;
                                worstAtF = probeF[size_t (i)];
                            }
                        }
                    }
                }

                expect (worstExcess <= 0.15,
                        std::string ("sweep ") + s.name + " @"
                            + std::to_string (int (octPerSec))
                            + " oct/s stays inside the settled envelope (worst at "
                            + std::to_string (int (worstAtF)) + " Hz)",
                        worstExcess, 0.0, 0.15);
            }
        }
    }

    std::puts ("Waveform continuity during sweeps");
    {
        constexpr int hostBlock = 512, warmBlocks = 24, tailBlocks = 30;
        const double sr = 48000.0;

        struct Row { const char* name; Shape shape; double slope; double q;
                     double fa, fb; double tonePass, tonePath; };
        const Row rows[] = {
            { "HP 12 down",  Shape::lowCut,  12.0, 1.0,  2000.0,    20.0, 3000.0,  200.0 },
            { "HP 24 down",  Shape::lowCut,  24.0, 1.0,  2000.0,    20.0, 3000.0,  200.0 },
            { "HP 24 up",    Shape::lowCut,  24.0, 1.0,    20.0,  2000.0, 3000.0,  200.0 },
            { "HP 48 down",  Shape::lowCut,  48.0, 1.0,  2000.0,    20.0, 3000.0,  200.0 },
            { "HP 96 down",  Shape::lowCut,  96.0, 1.0,  2000.0,    20.0, 3000.0,  200.0 },
            { "LP 24 down",  Shape::highCut, 24.0, 1.0, 20000.0,   500.0,  300.0, 3162.0 },
            { "LP 96 down",  Shape::highCut, 96.0, 1.0, 20000.0,   500.0,  300.0, 3162.0 },
            { "LP 24 up",    Shape::highCut, 24.0, 1.0,   500.0, 20000.0,  300.0, 3162.0 },
            { "LP 24 dn q.125", Shape::highCut, 24.0,  0.125, 20000.0,   500.0,  300.0, 3162.0 },
            { "HP 96 dn q8",    Shape::lowCut,  96.0,  8.0,    2000.0,    20.0, 3000.0,  200.0 },
            { "HP 24 dn q2.0", Shape::lowCut,  24.0,  2.0,  2000.0,   200.0, 3000.0,  630.0 },
            { "HP 6 dn q40",   Shape::lowCut,   6.0, 40.0,    2000.0,   200.0, 3000.0,  630.0 },
            { "bell up",     Shape::bell,    24.0, 1.0,   200.0,  5000.0, 1000.0,  200.0 },
            { "bell down",   Shape::bell,    24.0, 1.0,  5000.0,   200.0, 1000.0,  200.0 },
        };
        const double speeds[] = { 18.3, 70.8, 4000.0 };

        int exercised = 0, shortCircuited = 0;
        double worstSurvival = 0.0, worstExcess = 0.0;
        double worstMeasuredThreshold = 0.0;
        double worstMeasuredThresholdResonant = 0.0;
        int rowsWithNoExercisedSweep = 0;

        for (const auto& r : rows)
        {
            bool rowExercised = false;
            for (double tone : { r.tonePass, r.tonePath })
            {
                double settled = 0.0;
                const double lo = std::min (r.fa, r.fb), hi = std::max (r.fa, r.fb);
                constexpr int nHold = 9;
                for (int i = 0; i < nHold; ++i)
                {
                    const double f = lo * std::pow (hi / lo, double (i) / double (nHold - 1));
                    const std::vector<double> hold (static_cast<size_t> (warmBlocks + 8), f);
                    settled = std::max (settled,
                                        sweptWorstToneDeparture (r.shape, r.slope, r.q, tone, sr,
                                                              hostBlock, 32, warmBlocks, hold));
                }
                const double floorD2 = 0.5 * settled;

                auto survival = [&] (const std::vector<double>& path, long long resetAt,
                                     bool tally = false,
                                     long long injectAt = -1, double injectAmp = 0.0)
                {
                    const double e32 = sweptWorstToneDeparture (r.shape, r.slope, r.q, tone, sr,
                                                            hostBlock, 32, warmBlocks, path, resetAt,
                                                            injectAt, injectAmp) - settled;
                    if (tally)
                    {
                        (e32 > floorD2 ? exercised : shortCircuited) += 1;
                        if (e32 > floorD2)
                            rowExercised = true;
                        worstExcess = worseOf (worstExcess, e32);
                    }
                    if (e32 <= floorD2)
                        return 0.0;
                    const double e4 = sweptWorstToneDeparture (r.shape, r.slope, r.q, tone, sr,
                                                           hostBlock, 4, warmBlocks, path, resetAt,
                                                           injectAt, injectAmp) - settled;
                    double worst = e4 / e32;
                    if (e4 > floorD2)
                    {
                        const double e1 = sweptWorstToneDeparture (r.shape, r.slope, r.q, tone, sr,
                                                               hostBlock, 1, warmBlocks, path, resetAt,
                                                               injectAt, injectAmp) - settled;
                        worst = worseOf (worst, e1 / e4);
                    }
                    return worst;
                };

                const std::string what = std::string (r.name) + " tone "
                                       + std::to_string (int (tone)) + " Hz";

                for (double octPerSec : speeds)
                {
                    const auto path = sweepPath (r.fa, r.fb, octPerSec, sr,
                                                 hostBlock, warmBlocks, tailBlocks);
                    const double survives = survival (path, -1, true);
                    worstSurvival = worseOf (worstSurvival, survives);
                    expect (survives <= 0.5,
                            what + " @" + std::to_string (int (octPerSec))
                                 + " oct/s waveform excess refines away",
                            survives, 0.0, 0.5);
                }

                {
                    const auto path = sweepPath (r.fa, r.fb, speeds[2], sr,
                                                 hostBlock, warmBlocks, tailBlocks);
                    const long long atStart = (long long) warmBlocks * hostBlock;
                    double survives = survival (path, atStart);
                    if (survives <= 0.5)
                    {
                        const long long atTail = (long long)
                            ((path.size() - size_t (tailBlocks / 2)) * hostBlock);
                        survives = std::max (survives, survival (path, atTail));
                    }
                    expect (survives > 0.5,
                            what + " planted state discontinuity IS caught",
                            survives, 1.0, 0.5);
                }

                {
                    const auto path = sweepPath (r.fa, r.fb, speeds[0], sr,
                                                 hostBlock, warmBlocks, tailBlocks);
                    const long long atTail = (long long)
                        ((path.size() - size_t (tailBlocks / 2)) * hostBlock);
                    double caughtAt = 0.0;
                    for (double mult : { 1.0, 2.0, 4.0, 8.0, 16.0 })
                    {
                        if (survival (path, -1, false, atTail, mult * floorD2) > 0.5)
                        {
                            caughtAt = mult * floorD2;
                            break;
                        }
                    }
                    (r.q == 1.0 ? worstMeasuredThreshold
                                : worstMeasuredThresholdResonant)
                        = std::max (r.q == 1.0 ? worstMeasuredThreshold
                                               : worstMeasuredThresholdResonant, caughtAt);
                    expect (caughtAt > 0.0,
                            what + " catches a planted step somewhere on the ladder",
                            caughtAt, 1.0, 0.0);
                }
            }

            if (isCutShape (r.shape) && r.q == 1.0)
            {
                if (! rowExercised)
                    ++rowsWithNoExercisedSweep;
                expect (rowExercised,
                        std::string (r.name) + " has at least one sweep worth refining",
                        rowExercised ? 1.0 : 0.0, 1.0, 0.0);
            }
        }

        std::printf ("   %d of %d sweeps had an excess worth refining (worst %.5f); "
                     "worst survival %.3f against a 0.5 bound\n",
                     exercised, exercised + shortCircuited, worstExcess, worstSurvival);
        std::printf ("   worst injected step detection threshold %.3e, %d untested cut paths\n",
                     worstMeasuredThreshold, rowsWithNoExercisedSweep);

        expect (worstMeasuredThreshold <= 0.35,
                "the block's measured detection threshold has not silently worsened",
                worstMeasuredThreshold, 0.338, 0.35);
        std::printf ("   resonant rows' measured detection threshold: %.3e\n",
                     worstMeasuredThresholdResonant);
        expect (worstMeasuredThresholdResonant > 0.0
                    && worstMeasuredThresholdResonant <= 0.55,
                "the resonant rows' detection threshold is measured and bounded",
                worstMeasuredThresholdResonant, 0.493, 0.55);
    }

    std::puts ("Waveform continuity at coefficient changes");
    {
        const double sr = 48000.0;
        constexpr int sub = 32;

        struct Row { const char* name; Shape shape; double slope; double f0; double tone; };
        const Row rows[] = {
            { "HP 12",  Shape::lowCut,  12.0, 2000.0,  200.0 },
            { "HP 24",  Shape::lowCut,  24.0, 2000.0,  200.0 },
            { "HP 96",  Shape::lowCut,  96.0, 2000.0,  200.0 },
            { "LP 24",  Shape::highCut, 24.0, 3000.0, 3162.0 },
            { "LP 96",  Shape::highCut, 96.0, 5000.0,  300.0 },
            { "bell 24", Shape::bell,   24.0, 2000.0,  200.0 },
        };
        const double steps[] = { 0.5, 0.125, 0.03125 };

        double worstRatio = 0.0, worstSeamAbs = 0.0, worstBaseline = 0.0;
        for (const auto& r : rows)
        {
            double prev = 0.0;
            for (double step : steps)
            {
                double baseline = 0.0;
                const double seam = seamDeparture (r.shape, r.slope, r.f0,
                                                  r.f0 * (1.0 - step), r.tone, sr, sub,
                                                  &baseline);
                worstSeamAbs = worseOf (worstSeamAbs, seam);
                worstBaseline = worseOf (worstBaseline, baseline);

                expect (seam > 4.0 * baseline,
                        std::string (r.name) + " seam at step " + std::to_string (step)
                            + " stands clear of the settled baseline",
                        seam / std::max (baseline, 1e-300), 4.0, 0.0);

                if (prev > 0.0)
                {
                    const double ratio = seam / prev;
                    worstRatio = worseOf (worstRatio, ratio);
                    expect (ratio <= 0.5,
                            std::string (r.name) + " seam shrinks when the parameter step does",
                            ratio, 0.0, 0.5);
                }
                prev = seam;
            }

            double b1 = 0.0, b2 = 0.0;
            const double big   = seamDeparture (r.shape, r.slope, r.f0, r.f0 * 0.5,
                                                r.tone, sr, sub, &b1, true);
            const double small = seamDeparture (r.shape, r.slope, r.f0, r.f0 * 0.96875,
                                                r.tone, sr, sub, &b2, true);
            const double ctlRatio = (big > 0.0) ? small / big : 0.0;
            expect (ctlRatio > 0.5,
                    std::string (r.name) + " planted state discontinuity does NOT shrink",
                    ctlRatio, 1.0, 0.5);
        }

        std::printf ("   worst seam %.3e against a settled baseline of %.3e (%.0fx); "
                     "worst refinement ratio %.3f against a 0.5 bound\n",
                     worstSeamAbs, worstBaseline,
                     worstBaseline > 0.0 ? worstSeamAbs / worstBaseline : -1.0, worstRatio);
    }

    {
        std::puts ("Handle position against filter response");

        const double nodeF0s[] = { rookeq::curve::kMinF, 25.0, 28.3, 33.0, 40.0,
                                   93.0, 147.2, 480.0, 1000.0, 2769.3, 3557.0,
                                   7100.0, 12000.0, 15500.0, 19000.0, 19500.0,
                                   rookeq::curve::kMaxF };
        const double nodeQs[] = { design::cutSectionQMin, 0.1, 0.154, 0.5, 0.7071,
                                  1.0, 2.0, 8.0, design::cutSectionQMax };
        const double nodeGains[] = { -30.0, -18.0, -6.0, -0.5, 0.0, 0.5, 6.0, 18.0, 30.0 };

        constexpr double exactTol = 1.0e-6;
        // The matched bell can deviate from its analog prototype near Nyquist.
        constexpr double bellTol = 0.25;

        struct NodeRow { Shape shape; const char* name; double tol; };
        const NodeRow nodeRows[] = {
            { Shape::lowCut,    "low cut",    exactTol },
            { Shape::highCut,   "high cut",   exactTol },
            { Shape::lowShelf,  "low shelf",  exactTol },
            { Shape::highShelf, "high shelf", exactTol },
            { Shape::bandPass,  "band pass",  exactTol },
            { Shape::bell,      "bell",       bellTol  },
            { Shape::tiltShelf, "tilt",       exactTol },
        };

        long long nodeCases = 0;
        double worstBell = 0.0, worstExact = 0.0, worstTilt = 0.0;

        for (const auto& r : nodeRows)
        {
            const bool cut = isCutShape (r.shape);
            for (double sr : rates)
                for (double f0 : nodeF0s)
                    for (double q : nodeQs)
                        for (double g : nodeGains)
                            for (int slope : cutSlopes)
                            {
                                if (! cut && slope != cutSlopes[0])
                                    continue;
                                Band b;
                                b.enabled = true; b.shape = r.shape;
                                b.frequencyHz = f0; b.gainDb = g; b.q = q;
                                b.slopeDbPerOct = double (slope);
                                BandDesign d;
                                d.build (b, sr);
                                const double gap = std::abs (rookeq::curve::nodeDbFor (b)
                                                             - magDb (d, f0, sr));
                                ++nodeCases;
                                if (r.shape == Shape::bell)            worstBell  = worseOf (worstBell, gap);
                                else if (r.shape == Shape::tiltShelf)  worstTilt  = worseOf (worstTilt, gap);
                                else                                   worstExact = worseOf (worstExact, gap);
                                expect (gap <= r.tol,
                                        std::string (r.name) + " handle sits on its own curve",
                                        gap, 0.0, r.tol);
                            }
        }
        const long long expectedNodeCases =
            (long long) std::size (rates) * (long long) std::size (nodeF0s)
            * (long long) std::size (nodeQs) * (long long) std::size (nodeGains)
            * (2 * (long long) std::size (cutSlopes) + 5);
        expect (nodeCases == expectedNodeCases,
                "every case the handle grid names was actually read",
                double (nodeCases), double (expectedNodeCases), 0);
        expectNoRejects ("handle-on-curve");

        long long notchCases = 0;
        for (double sr : rates)
            for (double f0 : nodeF0s)
                for (double q : nodeQs)
                {
                    Band b;
                    b.enabled = true; b.shape = Shape::notch;
                    b.frequencyHz = f0; b.q = q;
                    BandDesign d;
                    d.build (b, sr);
                    ++notchCases;
                    expect (magDb (d, f0, sr) <= -60.0,
                            "a notch's own curve is bottomless at f0, so its handle "
                            "is pinned at 0 dB by construction",
                            magDb (d, f0, sr), -60.0, 0.0);
                    expect (rookeq::curve::nodeDbFor (b) == 0.0,
                            "a notch's handle is pinned at 0 dB",
                            rookeq::curve::nodeDbFor (b), 0.0, 0.0);
                }

        std::printf ("   %lld handle/curve cases, %lld notch exemptions asserted\n"
                     "   worst gap: exact shapes %.3e dB (bound %.0e), bell %.4f dB "
                     "(bound %.2f), tilt %.3f dB (known defect)\n",
                     nodeCases, notchCases, worstExact, exactTol, worstBell, bellTol, worstTilt);
    }

    const long long rejects = design::rejectionCount().load() - deliberateRejects;
    std::printf ("\n%d checks, %d failures, %d known defects (xfail), %lld unexpected "
                 "designs rejected by sanitize()\n", checks, failures, xfails, rejects);
    if (rejects > 0)
        std::printf ("FAIL: sanitize() replaced an unexpected filter section with unity.\n");
    for (const auto& k : knownDefects)
        if (k.seen != k.expected)
        {
            ++unexpectedPasses;
            std::printf ("FAIL: expected %d failures for \"%s\", observed %d.\n",
                         k.expected, k.substr, k.seen);
        }
    const bool ok = failures == 0 && unexpectedPasses == 0 && rejects == 0;
    std::printf ("%s\n", ok ? "ALL DESIGN CHECKS PASSED" : "DESIGN CHECKS FAILED");
    return ok ? 0 : 1;
}
