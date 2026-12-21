#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>

#include "dsp/BandChain.h"
#include "dsp/FilterDesign.h"

template <typename T>
static T worseOf (T a, T b) { return b != b ? b : std::max (a, b); }

namespace
{
int checks = 0;
int failures = 0;

void expectTrue (bool ok, const std::string& tag)
{
    ++checks;
    if (! ok)
    {
        ++failures;
        std::printf ("FAIL %s\n", tag.c_str());
    }
}

void expectLess (double got, double bound, const std::string& tag)
{
    ++checks;
    if (! (got < bound) || ! std::isfinite (got))
    {
        ++failures;
        std::printf ("FAIL %-56s %.6g >= %.6g\n", tag.c_str(), got, bound);
    }
}

struct Df1Section
{
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
    double x1 = 0.0, x2 = 0.0, y1 = 0.0, y2 = 0.0;

    double process (double x) noexcept
    {
        const double y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1; x1 = x;
        y2 = y1; y1 = y;
        return y;
    }
};

struct Tdf2Chain
{
    rookeq::Biquad s[rookeq::BandDesign::maxSections] {};
    int n = 0;
    void setDesign (const rookeq::BandDesign& d) noexcept
    {
        n = d.numSections;
        for (int k = 0; k < n; ++k)
        {
            s[k].b0 = d.sections[k].b0; s[k].b1 = d.sections[k].b1;
            s[k].b2 = d.sections[k].b2; s[k].a1 = d.sections[k].a1;
            s[k].a2 = d.sections[k].a2;
        }
    }
    double process (double x) noexcept
    {
        for (int k = 0; k < n; ++k)
            x = s[k].processSample (x);
        return x;
    }
    void resetState() noexcept { for (auto& b : s) b.reset(); }
    // Step refinement alone misses errors proportional to the coefficient change.
    void perturbState (double rel) noexcept
    {
        for (int k = 0; k < n; ++k) { s[k].z1 *= (1.0 + rel); s[k].z2 *= (1.0 + rel); }
    }
};

struct Df1Chain
{
    Df1Section s[rookeq::BandDesign::maxSections] {};
    int n = 0;
    void setDesign (const rookeq::BandDesign& d) noexcept
    {
        n = d.numSections;
        for (int k = 0; k < n; ++k)
        {
            s[k].b0 = d.sections[k].b0; s[k].b1 = d.sections[k].b1;
            s[k].b2 = d.sections[k].b2; s[k].a1 = d.sections[k].a1;
            s[k].a2 = d.sections[k].a2;
        }
    }
    double process (double x) noexcept
    {
        for (int k = 0; k < n; ++k)
            x = s[k].process (x);
        return x;
    }
};

constexpr int kInterval = 32;
constexpr double kPi = 3.14159265358979323846;

rookeq::BandDesign designOf (const rookeq::Band& b, double sr)
{
    rookeq::BandDesign d;
    d.build (b, sr);
    return d;
}

rookeq::Band lerpBand (const rookeq::Band& a, const rookeq::Band& b, double t)
{
    rookeq::Band r = a;
    auto lg = [t] (double x, double y) {
        return (x > 0.0 && y > 0.0) ? std::exp (std::log (x) + (std::log (y) - std::log (x)) * t) : y;
    };
    r.frequencyHz = lg (a.frequencyHz, b.frequencyHz);
    r.q           = lg (a.q, b.q);
    r.gainDb      = a.gainDb + (b.gainDb - a.gainDb) * t;
    return r;
}

struct SeamResult
{
    double before = 0.0;
    double after  = 0.0;
    double peak   = 0.0;
};

double coefficientDistance (const rookeq::BandDesign& a, const rookeq::BandDesign& b)
{
    if (a.numSections != b.numSections)
        return 0.0;
    double d = 0.0;
    for (int k = 0; k < a.numSections; ++k)
        d += std::abs (a.sections[k].b0 - b.sections[k].b0)
           + std::abs (a.sections[k].b1 - b.sections[k].b1)
           + std::abs (a.sections[k].b2 - b.sections[k].b2)
           + std::abs (a.sections[k].a1 - b.sections[k].a1)
           + std::abs (a.sections[k].a2 - b.sections[k].a2);
    return d;
}

SeamResult renderSeam (const rookeq::Band& a, const rookeq::Band& b,
                       double sr, double toneHz, double amp,
                       double plantRel = 0.0)
{
    SeamResult r;
    Tdf2Chain tdf2;
    Df1Chain  df1;
    const rookeq::BandDesign dA = designOf (a, sr);
    const rookeq::BandDesign dB = designOf (b, sr);
    const double w = 2.0 * kPi * toneHz / sr;
    long long n = 0;

    const int settle = 600 * kInterval;
    for (int i = 0; i < settle; ++i, ++n)
    {
        tdf2.setDesign (dA);
        df1.setDesign (dA);
        const double x = amp * std::sin (w * double (n));
        const double p = tdf2.process (x);
        const double q = df1.process (x);
        if (i > settle * 3 / 4)
        {
            r.before = std::max (r.before, std::abs (p - q));
            r.peak   = std::max (r.peak, std::abs (q));
        }
    }

    tdf2.setDesign (dB);
    df1.setDesign (dB);
    if (plantRel != 0.0)
        tdf2.perturbState (plantRel);

    const int after = 400 * kInterval;
    for (int i = 0; i < after; ++i, ++n)
    {
        const double x = amp * std::sin (w * double (n));
        const double p = tdf2.process (x);
        const double q = df1.process (x);
        r.after = std::max (r.after, std::abs (p - q));
        r.peak  = std::max (r.peak, std::abs (q));
    }
    return r;
}

struct SweepResult
{
    double floorDiff = 0.0;
    double worst = 0.0;
    double peak = 0.0;
};

SweepResult renderSweep (const rookeq::Band& from, const rookeq::Band& to,
                         double sr, double toneHz, double amp, int blocks,
                         bool wipeStateEachChange = false)
{
    SweepResult r;
    Tdf2Chain tdf2;
    Df1Chain  df1;
    const double w = 2.0 * kPi * toneHz / sr;
    long long n = 0;

    const rookeq::BandDesign d0 = designOf (from, sr);
    const int settle = 400 * kInterval;
    for (int i = 0; i < settle; ++i, ++n)
    {
        tdf2.setDesign (d0);
        df1.setDesign (d0);
        const double x = amp * std::sin (w * double (n));
        const double p = tdf2.process (x);
        const double q = df1.process (x);
        if (i > settle * 3 / 4)
        {
            r.floorDiff = std::max (r.floorDiff, std::abs (p - q));
            r.peak = std::max (r.peak, std::abs (q));
        }
    }

    for (int blk = 0; blk < blocks; ++blk)
    {
        const double t = blocks > 1 ? double (blk) / double (blocks - 1) : 0.0;
        const rookeq::BandDesign d = designOf (lerpBand (from, to, t), sr);
        tdf2.setDesign (d);
        df1.setDesign (d);
        if (wipeStateEachChange)
            tdf2.resetState();
        for (int i = 0; i < kInterval; ++i, ++n)
        {
            const double x = amp * std::sin (w * double (n));
            const double p = tdf2.process (x);
            const double q = df1.process (x);
            r.worst = std::max (r.worst, std::abs (p - q));
            r.peak  = std::max (r.peak, std::abs (q));
        }
    }
    return r;
}

rookeq::Band cutBand (rookeq::Shape s, double f, double q, double slope)
{
    rookeq::Band b;
    b.shape = s;
    b.frequencyHz = f;
    b.q = q;
    b.slopeDbPerOct = slope;
    b.gainDb = 0.0;
    return b;
}

rookeq::Band gainBand (rookeq::Shape s, double f, double g, double q)
{
    rookeq::Band b;
    b.shape = s;
    b.frequencyHz = f;
    b.gainDb = g;
    b.q = q;
    return b;
}
}

int main()
{
    std::printf ("Direct-form-I reference render\n");
    std::printf ("  TDF2 (shipped) vs DF1 (correct state carry by construction),\n"
                 "  same designs, sample by sample.\n\n");

    expectTrue (kInterval == rookeq::BandChain<1, 2>::updateInterval,
                "the modelled sub-block rate is the one that ships");

    std::puts ("Settled noise floor");
    double worstFloor = 0.0;
    {
        struct F { rookeq::Band b; double tone; const char* name; };
        const F fs[] = {
            { cutBand (rookeq::Shape::lowCut, 1000.0, 1.0, 24.0),  300.0,  "HP 24  q1"     },
            { cutBand (rookeq::Shape::lowCut, 1000.0, 40.0, 96.0), 1000.0, "HP 96  q40"    },
            { cutBand (rookeq::Shape::highCut, 500.0, 0.125, 48.0), 200.0, "LP 48  q0.125" },
            { gainBand (rookeq::Shape::bell, 1000.0, -24.0, 4.0),  1000.0, "bell -24 Q4"   },
        };
        for (const auto& f : fs)
        {
            const SeamResult r = renderSeam (f.b, f.b, 48000.0, f.tone, 0.5);
            worstFloor = worseOf (worstFloor, std::max (r.before, r.after));
            std::printf ("  %-16s floor %.3e   (peak %.4f, %.0f dB below)\n",
                         f.name, std::max (r.before, r.after), r.peak,
                         20.0 * std::log10 ((r.peak + 1e-300)
                                            / (std::max (r.before, r.after) + 1e-300)));
        }
        expectLess (worstFloor, 1e-9, "settled floor stays at arithmetic rounding");
    }
    std::printf ("  worst floor %.3e  <- the noise floor of this instrument\n\n", worstFloor);

    std::puts ("Single coefficient change");
    std::printf ("  %-40s %10s %10s %8s %8s\n", "case", "seam", "coef step", "K", "dB");
    {
        struct S { rookeq::Band a, b; double tone; const char* name; };
        const S ss[] = {
            { cutBand (rookeq::Shape::lowCut, 1000.0, 1.0, 24.0),
              cutBand (rookeq::Shape::lowCut, 1010.0, 1.0, 24.0), 300.0, "HP 24 f0 1000->1010" },
            { cutBand (rookeq::Shape::lowCut, 2000.0, 1.0, 96.0),
              cutBand (rookeq::Shape::lowCut, 1000.0, 1.0, 96.0), 1500.0, "HP 96 f0 2000->1000" },
            { cutBand (rookeq::Shape::lowCut, 1000.0, 1.0, 24.0),
              cutBand (rookeq::Shape::lowCut, 1000.0, 1.1, 24.0), 1000.0, "HP 24 Q 1.0->1.1" },
            { cutBand (rookeq::Shape::lowCut, 1000.0, 39.0, 96.0),
              cutBand (rookeq::Shape::lowCut, 1000.0, 40.0, 96.0), 1000.0, "HP 96 Q 39->40 (strong res)" },
            { cutBand (rookeq::Shape::highCut, 500.0, 0.130, 48.0),
              cutBand (rookeq::Shape::highCut, 500.0, 0.125, 48.0), 2000.0, "LP 48 Q 0.13->0.125 (damped)" },
            { gainBand (rookeq::Shape::bell, 1000.0, -24.0, 4.0),
              gainBand (rookeq::Shape::bell, 1020.0, -24.0, 4.0), 1000.0, "bell -24 Q4 f0 1000->1020" },
            { gainBand (rookeq::Shape::highShelf, 12000.0, 12.0, 1.0),
              gainBand (rookeq::Shape::highShelf, 12200.0, 12.0, 1.0), 10000.0, "high shelf +12 f0 12k->12.2k" },
        };
        double worstK = 0.0;
        for (const auto& s : ss)
        {
            const SeamResult r = renderSeam (s.a, s.b, 48000.0, s.tone, 0.5);
            const double step = coefficientDistance (designOf (s.a, 48000.0),
                                                     designOf (s.b, 48000.0));
            const double K = r.after / ((step + 1e-300) * 0.5);
            worstK = worseOf (worstK, K);
            std::printf ("  %-40s %10.3e %10.3e %8.3f %7.1f\n", s.name, r.after, step, K,
                         20.0 * std::log10 ((r.after + 1e-300) / (r.peak + 1e-300)));
            expectTrue (std::isfinite (r.after), std::string ("seam is finite: ") + s.name);

            const rookeq::Band quarter = lerpBand (s.a, s.b, 0.25);
            const SeamResult rq = renderSeam (s.a, quarter, 48000.0, s.tone, 0.5);
            const double stepQ = coefficientDistance (designOf (s.a, 48000.0),
                                                      designOf (quarter, 48000.0));
            const double seamRatio = rq.after / (r.after + 1e-300);
            const double stepRatio = stepQ / (step + 1e-300);
            expectTrue (step > 0.0 && stepQ > 0.0,
                        std::string ("both steps are real coefficient moves, so the "
                                     "O(step) check cannot pass on a degenerate ratio: ")
                            + s.name);
            expectLess (seamRatio / (stepRatio + 1e-300), 2.0,
                        std::string ("seam transient is O(step): ") + s.name);
        }
        std::printf ("  worst K %.3f (informational)\n", worstK);

        {
            const rookeq::Band base = cutBand (rookeq::Shape::lowCut, 1000.0, 1.0, 24.0);
            std::printf ("  K against step size (must stay flat):");
            double kMin = 1e300, kMax = 0.0;
            for (double mul : { 1.10, 1.01, 1.001, 1.0001 })
            {
                const rookeq::Band to = cutBand (rookeq::Shape::lowCut, 1000.0 * mul, 1.0, 24.0);
                const SeamResult r = renderSeam (base, to, 48000.0, 1000.0, 0.5);
                const double step = coefficientDistance (designOf (base, 48000.0),
                                                         designOf (to, 48000.0));
                const double K = r.after / ((step + 1e-300) * 0.5);
                kMin = std::min (kMin, K); kMax = std::max (kMax, K);
                std::printf ("  %.4f", K);
            }
            std::printf ("\n");
            expectLess (kMax / (kMin + 1e-300), 3.0,
                        "K is flat in the step size, so the seam error really is O(step)");
        }
    }
    std::printf ("\n");

    std::puts ("Neutral snap at 6 dB/oct");
    {
        const double outside = 2e-6;
        const double inside  = 5e-7;
        struct E { double q0, q1; const char* name; };
        const E es[] = {
            { 1.0 - outside, 1.0 + inside,  "into the snap from below"     },
            { 1.0 + inside,  1.0 - outside, "out of the snap, downward"    },
            { 1.0 + outside, 1.0 - inside,  "into the snap from above"     },
            { 1.0 - inside,  1.0 + outside, "out of the snap, upward"      },
            { 1.0,           1.0 + outside, "leaving exact neutral"        },
            { 1.0 + outside, 1.0,           "landing on exact neutral"     },
        };
        const SeamResult control = renderSeam (
            cutBand (rookeq::Shape::lowCut, 1000.0, 1.5, 6.0),
            cutBand (rookeq::Shape::lowCut, 1000.0, 1.5 + 4.0 * 1e-6, 6.0),
            48000.0, 1000.0, 0.98);
        std::printf ("  control: a 4e-6 Q step at q=1.5, away from the edge: %.3e\n",
                     control.after);
        {
            const double swapStep = coefficientDistance (
                designOf (cutBand (rookeq::Shape::lowCut, 1000.0, 1.0 + outside, 6.0), 48000.0),
                designOf (cutBand (rookeq::Shape::lowCut, 1000.0, 1.0 - inside, 6.0), 48000.0));
            const double ctlStep = coefficientDistance (
                designOf (cutBand (rookeq::Shape::lowCut, 1000.0, 1.5, 6.0), 48000.0),
                designOf (cutBand (rookeq::Shape::lowCut, 1000.0, 1.5 + 4.0 * 1e-6, 6.0), 48000.0));
            std::printf ("  coefficient distance: swap rows %.3e vs control %.3e (%.2e x)\n",
                         swapStep, ctlStep, swapStep / (ctlStep + 1e-300));
            expectTrue (swapStep > 1000.0 * ctlStep,
                        "the snap rows really do take a huge coefficient step "
                        "(else they are not exercising the swap)");
        }

        for (const auto& e : es)
            for (double amp : { 0.5, 0.98 })
            {
                const SeamResult r = renderSeam (
                    cutBand (rookeq::Shape::lowCut, 1000.0, e.q0, 6.0),
                    cutBand (rookeq::Shape::lowCut, 1000.0, e.q1, 6.0),
                    48000.0, 1000.0, amp);
                std::printf ("  %-32s amp %.2f  seam %.3e  (%.1f dB below signal)\n",
                             e.name, amp, r.after,
                             20.0 * std::log10 ((r.after + 1e-300) / (r.peak + 1e-300)));
                expectLess (r.after * (0.98 / amp), 4.0 * control.after,
                            std::string ("the snap edge is no worse than the same step away "
                                         "from it, at amp ") + std::to_string (amp)
                                + ": " + e.name);
            }
        std::printf ("  -> the representation swap at q = 1 +- 1e-6 injects nothing of its own.\n");
    }
    std::printf ("\n");

    std::puts ("Sensitivity to proportional errors");
    {
        const rookeq::Band a = cutBand (rookeq::Shape::lowCut, 1000.0, 1.0, 24.0);
        double smallest = 0.0;
        for (double nudge : { 1000.1, 1000.001 })
        {
            const rookeq::Band b = cutBand (rookeq::Shape::lowCut, nudge, 1.0, 24.0);
            const SeamResult clean = renderSeam (a, b, 48000.0, 1000.0, 0.5);
            const double step = coefficientDistance (designOf (a, 48000.0), designOf (b, 48000.0));
            std::printf ("  f0 nudge to %.3f Hz: coef step %.3e, clean seam %.3e, floor %.3e\n",
                         nudge, step, clean.after, clean.before);
            smallest = 0.0;
            bool runIntact = true;
            for (double rel : { 1e-4, 1e-5, 1e-6, 1e-7, 1e-8, 1e-9, 1e-10 })
            {
                const SeamResult p = renderSeam (a, b, 48000.0, 1000.0, 0.5, rel);
                const bool seen = p.after > 2.0 * clean.after;
                std::printf ("    rel %.0e -> %.3e  %s%s\n", rel, p.after,
                             seen ? "CAUGHT" : "under the legitimate transient",
                             (seen && ! runIntact) ? "  (non-monotonic)" : "");
                if (seen && runIntact) smallest = rel;
                else if (! seen)       runIntact = false;
            }
            std::printf ("    -> %.0e at this step size\n", smallest);
            expectTrue (smallest > 0.0,
                        std::string ("sensitivity is established at the ")
                            + std::to_string (nudge) + " Hz nudge");
        }
        expectTrue (smallest > 0.0 && smallest <= 1e-6,
                    "sensitivity reaches at least 1e-6 relative state error");
    }
    std::printf ("\n");

    std::puts ("Sweep refinement");
    std::printf ("  %-38s %10s %10s %8s\n", "case", "240 blk", "480 blk", "ratio");
    {
        struct W { rookeq::Band from, to; double tone; const char* name; };
        const W ws[] = {
            { cutBand (rookeq::Shape::lowCut, 200.0, 1.0, 24.0),
              cutBand (rookeq::Shape::lowCut, 4000.0, 1.0, 24.0), 300.0, "HP 24 freq 200->4k" },
            { cutBand (rookeq::Shape::lowCut, 4000.0, 1.0, 96.0),
              cutBand (rookeq::Shape::lowCut, 200.0, 1.0, 96.0), 1000.0, "HP 96 freq 4k->200" },
            { cutBand (rookeq::Shape::lowCut, 1000.0, 1.0, 24.0),
              cutBand (rookeq::Shape::lowCut, 1000.0, 40.0, 24.0), 1000.0, "HP 24 Q 1->40" },
            { cutBand (rookeq::Shape::lowCut, 1000.0, 40.0, 96.0),
              cutBand (rookeq::Shape::lowCut, 1000.0, 1.0, 96.0), 1000.0, "HP 96 Q 40->1" },
            { cutBand (rookeq::Shape::highCut, 1000.0, 1.0, 48.0),
              cutBand (rookeq::Shape::highCut, 1000.0, 0.025, 48.0), 4000.0, "LP 48 Q 1->0.025 stopband" },
            { cutBand (rookeq::Shape::lowCut, 800.0, 40.0, 96.0),
              cutBand (rookeq::Shape::lowCut, 1200.0, 40.0, 96.0), 1000.0, "HP 96 q40 freq 800->1200" },
            { cutBand (rookeq::Shape::highCut, 500.0, 0.125, 48.0),
              cutBand (rookeq::Shape::highCut, 700.0, 0.125, 48.0), 3000.0, "LP 48 q0.125 freq stopband" },
            { gainBand (rookeq::Shape::bell, 1000.0, -24.0, 4.0),
              gainBand (rookeq::Shape::bell, 6000.0, -24.0, 4.0), 2000.0, "bell -24 Q4 freq 1k->6k" },
        };
        double worstRatio = 0.0;
        for (const auto& s : ws)
        {
            const SweepResult a = renderSweep (s.from, s.to, 48000.0, s.tone, 0.5, 240);
            const SweepResult b = renderSweep (s.from, s.to, 48000.0, s.tone, 0.5, 480);
            const double ratio = b.worst / (a.worst + 1e-300);
            worstRatio = worseOf (worstRatio, ratio);
            std::printf ("  %-38s %10.3e %10.3e %8.3f  %7.3f%% out %7.3f%% in\n",
                         s.name, a.worst, b.worst, ratio,
                         100.0 * a.worst / (a.peak + 1e-300),
                         100.0 * a.worst / 0.5);
            expectTrue (std::isfinite (a.worst) && std::isfinite (b.worst),
                        std::string ("sweep is finite: ") + s.name);
            expectLess (ratio, 0.75, std::string ("sweep disagreement halves with the step: ")
                                         + s.name);
        }
        std::printf ("  worst refinement ratio %.3f against a 0.75 bound\n", worstRatio);
    }
    std::printf ("\n");

    std::puts ("Positive controls");
    {
        const rookeq::Band from = cutBand (rookeq::Shape::lowCut, 4000.0, 1.0, 96.0);
        const rookeq::Band to   = cutBand (rookeq::Shape::lowCut, 200.0, 1.0, 96.0);
        const SweepResult clean = renderSweep (from, to, 48000.0, 1000.0, 0.5, 240);
        const SweepResult wiped = renderSweep (from, to, 48000.0, 1000.0, 0.5, 240, true);
        std::printf ("  delay lines cleared at every change: %.3e vs clean %.3e (%.0fx)\n",
                     wiped.worst, clean.worst, wiped.worst / (clean.worst + 1e-300));
        expectTrue (wiped.worst > 10.0 * clean.worst,
                    "a wiped-state plant is caught on the sweep");

        const SweepResult wipedFine = renderSweep (from, to, 48000.0, 1000.0, 0.5, 480, true);
        const double wipeRatio = wipedFine.worst / (wiped.worst + 1e-300);
        std::printf ("  wiped-state refinement ratio %.3f (clean rows are < 0.75)\n", wipeRatio);
        expectTrue (wipeRatio > 0.75,
                    "the O(step) property REJECTS a defect that is not O(step)");
    }

    {
        std::puts ("Biquad state guard boundaries");

        // Zero coefficients expose z2 to the guard after a single sample.
        struct Case { double z; bool cleared; const char* what; };
        const Case cases[] = {
            { std::numeric_limits<double>::quiet_NaN(),  true,  "NaN" },
            { std::numeric_limits<double>::infinity(),   true,  "+inf" },
            { -std::numeric_limits<double>::infinity(),  true,  "-inf" },
            { 0.0,     true,  "zero" },
            { 1e-25,   true,  "exactly the low bound" },
            { -1e-25,  true,  "exactly the negative low bound" },
            { 1e30,    true,  "exactly the high bound" },
            { -1e30,   true,  "exactly the negative high bound" },
            { 1e-24,   false, "inside the low bound" },
            { -1e-24,  false, "inside the negative low bound" },
            { 1e29,    false, "inside the high bound" },
            { -1e29,   false, "inside the negative high bound" },
            { 1.0,     false, "unity" },
        };

        int cleared = 0, kept = 0;
        for (const Case& c : cases)
        {
            rookeq::Biquad bq;
            bq.b0 = bq.b1 = bq.b2 = bq.a1 = bq.a2 = 0.0;
            bq.z1 = 0.0;
            bq.z2 = c.z;
            bq.processSample (0.0);

            const bool wasCleared = (bq.z1 == 0.0);
            wasCleared ? ++cleared : ++kept;
            ++checks;
            if (wasCleared != c.cleared)
            {
                std::printf ("  FAIL %s: z1 %s, wanted %s\n", c.what,
                             wasCleared ? "cleared" : "kept",
                             c.cleared ? "cleared" : "kept");
                ++failures;
            }
        }

        ++checks;
        if (cleared != 8 || kept != 5)
        {
            std::printf ("  FAIL guard split %d cleared / %d kept, wanted 8 / 5\n",
                         cleared, kept);
            ++failures;
        }
        std::printf ("  %d cleared, %d kept, every boundary pinned on both sides\n",
                     cleared, kept);
    }

    std::printf ("\n%d checks, %d failures\n", checks, failures);
    std::printf ("%s\n", failures == 0 ? "ALL DF1 REFERENCE CHECKS PASSED"
                                       : "DF1 REFERENCE CHECKS FAILED");
    return failures == 0 ? 0 : 1;
}
