#include <cstdio>
#include <cmath>
#include <vector>
#include <random>
#include <algorithm>
#include "dsp/BandChain.h"
using namespace rookeq;

static int failures = 0;

static void run (BandChain<8,2>& ch, std::vector<float>& l, std::vector<float>& r)
{
    float* p[2] = { l.data(), r.data() };
    ch.process (p, 2, int (l.size()));
}

static BandChain<8,2>* makeChain (Shape shape, Placement place, double sr, int n)
{
    static BandChain<8,2> ch;
    Band off; off.enabled = false;
    for (int i = 0; i < 8; ++i) ch.setBand (i, off);
    Band b; b.enabled = true; b.shape = shape; b.frequencyHz = 1000.0;
    b.gainDb = 12.0; b.q = 1.0; b.slopeDbPerOct = 24.0; b.placement = place;
    ch.setBand (0, b);
    ch.prepare (sr, n);
    ch.reset();
    for (int i = 0; i < 400; ++i) ch.updateCoefficients (n);
    ch.reset();
    return &ch;
}

static double maxAbsDiff (const std::vector<float>& a, const std::vector<float>& b)
{
    double d = 0.0;
    for (size_t i = 0; i < a.size(); ++i) d = std::max (d, std::abs (double (a[i]) - double (b[i])));
    return d;
}

static double peak (const std::vector<float>& a)
{
    double d = 0.0;
    for (float v : a) d = std::max (d, std::abs (double (v)));
    return d;
}

static void check (const char* what, bool ok, double got)
{
    if (! ok) { ++failures; std::printf ("  FAIL %-52s (%.3e)\n", what, got); }
    else        std::printf ("  ok   %-52s (%.3e)\n", what, got);
}

int main()
{
    const double sr = 48000.0;
    const int n = 8192;
    std::mt19937 rng (99);
    std::uniform_real_distribution<float> u (-0.5f, 0.5f);

    std::vector<float> srcL (static_cast<size_t> (n), 0.0f), srcR (static_cast<size_t> (n), 0.0f);
    for (int i = 0; i < n; ++i) { srcL[size_t (i)] = u (rng); srcR[size_t (i)] = u (rng); }

    {
        auto* ch = makeChain (Shape::bell, Placement::stereo, sr, n);
        std::vector<float> l = srcL, r = srcR;
        run (*ch, l, r);

        BandChain<8,1> mono;
        Band off; off.enabled = false;
        for (int i = 0; i < 8; ++i) mono.setBand (i, off);
        Band b; b.enabled = true; b.shape = Shape::bell; b.frequencyHz = 1000.0;
        b.gainDb = 12.0; b.q = 1.0;
        mono.setBand (0, b);
        std::vector<float> refL = srcL, refR = srcR;
        mono.prepare (sr, n); mono.reset();
        for (int i = 0; i < 400; ++i) mono.updateCoefficients (n);
        mono.reset();
        { float* p[1] = { refL.data() }; mono.process (p, 1, n); }
        mono.reset();
        { float* p[1] = { refR.data() }; mono.process (p, 1, n); }

        const double d = std::max (maxAbsDiff (l, refL), maxAbsDiff (r, refR));
        check ("stereo band via M/S == direct L/R filtering", d < 1e-5, d);
    }

    {
        auto* ch = makeChain (Shape::bell, Placement::mid, sr, n);
        std::vector<float> l = srcL, r (static_cast<size_t> (n), 0.0f);
        for (int i = 0; i < n; ++i) r[size_t (i)] = -srcL[size_t (i)];
        const std::vector<float> inL = l, inR = r;
        run (*ch, l, r);
        const double d = std::max (maxAbsDiff (l, inL), maxAbsDiff (r, inR));
        check ("mid band leaves a pure-side signal untouched", d < 1e-5, d);
    }

    {
        auto* ch = makeChain (Shape::bell, Placement::side, sr, n);
        std::vector<float> l = srcL, r = srcL;
        const std::vector<float> inL = l, inR = r;
        run (*ch, l, r);
        const double d = std::max (maxAbsDiff (l, inL), maxAbsDiff (r, inR));
        check ("side band leaves a centred signal untouched", d < 1e-5, d);
    }

    {
        auto* ch = makeChain (Shape::bell, Placement::mid, sr, n);
        std::vector<float> l = srcL, r = srcL;
        const std::vector<float> inL = l;
        run (*ch, l, r);
        const double d = maxAbsDiff (l, inL);
        check ("mid band DOES act on a centred signal", d > 0.01, d);
    }

    {
        auto* ch = makeChain (Shape::bell, Placement::stereo, sr, n);
        Band off; off.enabled = false;
        for (int i = 0; i < 8; ++i) ch->setBand (i, off);
        for (int i = 0; i < 400; ++i) ch->updateCoefficients (n);
        std::vector<float> l = srcL, r = srcR;
        run (*ch, l, r);
        const double d = std::max (maxAbsDiff (l, srcL), maxAbsDiff (r, srcR));
        check ("M/S encode+decode is transparent with no bands", d < 1e-6, d);
    }

    {
        auto* ch = makeChain (Shape::bell, Placement::mid, sr, n);
        std::vector<float> l (size_t (n), 0.0f), r (size_t (n), 0.0f);
        for (int i = 0; i < n; ++i)
            l[size_t (i)] = r[size_t (i)]
                = 0.25f * float (std::sin (2.0 * 3.14159265358979323846
                                             * 1000.0 * double (i) / sr));
        const double inPeak = peak (l);
        run (*ch, l, r);

        const double want = design::dbToGain (12.0);

        const std::vector<float> tail (l.begin() + n / 2, l.end());
        const double got = peak (tail) / inPeak;
        check ("a mid band delivers the gain it was asked for, at f0",
               std::abs (got - want) < 0.02 * want, std::abs (got - want) / want);
    }

    std::printf ("\n%s\n", failures == 0 ? "M/S CHECKS PASSED" : "M/S CHECKS FAILED");
    return failures == 0 ? 0 : 1;
}
