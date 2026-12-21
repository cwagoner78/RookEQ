#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>

#include "plugin/CurveMap.h"
#include "dsp/FilterDesign.h"

template <typename T>
static T worseOf (T a, T b) { return b != b ? b : std::max (a, b); }

namespace
{
int checks = 0;
int failures = 0;

void expectNear (double got, double want, double tol, const std::string& tag)
{
    ++checks;
    const double err = std::abs (got - want);
    if (! (err <= tol) || ! std::isfinite (got))
    {
        ++failures;
        std::printf ("FAIL %-52s got %.17g, want %.17g (err %.3g > %.3g)\n",
                     tag.c_str(), got, want, err, tol);
    }
}

void expectTrue (bool ok, const std::string& tag)
{
    ++checks;
    if (! ok)
    {
        ++failures;
        std::printf ("FAIL %s\n", tag.c_str());
    }
}

struct Rect { double x, y, w, h; const char* name; };
const Rect kRects[] = {
    {   0.0,   0.0,  800.0, 300.0, "origin"   },
    {   2.0,  46.0, 1176.0, 268.0, "typical"  },
    { 137.0, 511.0,  901.0, 173.0, "offset"   },
    {   0.0,   0.0,    3.0,   2.0, "tiny"     },
};

const auto& kLadder = rookeq::curve::kManualRangeLadder;

constexpr double kDigitCapFraction = 0.72;
constexpr double kDigitAdvanceFraction = 0.60;

double glyphHalfChordPx (double radius, double capHeight)
{
    return std::sqrt (std::max (0.0, radius * radius - capHeight * capHeight * 0.25));
}

bool bandNumberFits (int number, double radius)
{
    const double font = rookeq::curve::bandNumberFontPx (number);
    const double width = rookeq::curve::bandNumberDigits (number) * kDigitAdvanceFraction * font;
    return width <= 2.0 * glyphHalfChordPx (radius, kDigitCapFraction * font);
}
}

int main()
{
    using namespace rookeq::curve;
    using namespace rookeq;
    constexpr double kYZoneMiddleFraction = 1.0 - kYZoneTopFraction - kYZoneBottomFraction;

    for (double db : { -18.0, -6.0, 0.0, 6.0, 18.0 })
    {
        const double expected = 252.5 - db * (329.0 / 36.0);
        expectNear (dbToY (db, 88, 329, 18, 1), expected, 1e-12,
                    "unit bottom weight gives equal pixel distances for equal dB intervals");
        expectNear (yToDb (expected, 88, 329, 18, 1), db, 1e-12,
                    "unit bottom weight inverts the linear dB scale");
    }

    for (const auto& r : kRects)
    {
        for (int i = 0; i <= 400; ++i)
        {
            const double t = double (i) / 400.0;
            const double f = kMinF * std::pow (kMaxF / kMinF, t);
            const double back = xToF (fToX (f, r.x, r.w, 0.0), r.x, r.w, 0.0);
            expectNear (back / f, 1.0, 1e-12,
                        std::string ("f->x->f ") + r.name + " f=" + std::to_string (f));
        }

        for (int i = 0; i <= 200; ++i)
        {
            const double x = r.x + r.w * double (i) / 200.0;
            const double back = fToX (xToF (x, r.x, r.w, 0.0), r.x, r.w, 0.0);
            expectNear (back, x, 1e-9 * (std::abs (x) + r.w),
                        std::string ("x->f->x ") + r.name + " x=" + std::to_string (x));
        }

        expectNear (fToX (kMinF, r.x, r.w, 0.0), r.x, 0.0,
                    std::string ("kMinF lands exactly on the left edge, ") + r.name);
        expectNear (fToX (kMaxF, r.x, r.w, 0.0), r.x + r.w, 0.0,
                    std::string ("kMaxF lands exactly on the right edge, ") + r.name);
        expectNear (xToF (r.x, r.x, r.w, 0.0) / kMinF, 1.0, 1e-15,
                    std::string ("left edge inverts to kMinF, ") + r.name);
        expectNear (xToF (r.x + r.w, r.x, r.w, 0.0) / kMaxF, 1.0, 1e-15,
                    std::string ("right edge inverts to kMaxF, ") + r.name);

        const double warps[] = { 0.0, rookeq::curve::kGaugeAxisWarp, rookeq::curve::kAxisWarp, 0.30, 0.50 };
        for (int sc = 0; sc < int (std::size (warps)); ++sc)
        {
            const double w = warps[sc];
            const std::string tag = std::string (" warp=") + std::to_string (w)
                                  + " " + r.name;

            for (int i = 0; i <= 400; ++i)
            {
                const double t = double (i) / 400.0;
                const double f = kMinF * std::pow (kMaxF / kMinF, t);
                const double back = xToF (fToX (f, r.x, r.w, w), r.x, r.w, w);
                expectNear (back / f, 1.0, 1e-9,
                            std::string ("f->x->f") + tag + " f=" + std::to_string (f));
            }
            for (int i = 0; i <= 200; ++i)
            {
                const double x = r.x + r.w * double (i) / 200.0;
                const double back = fToX (xToF (x, r.x, r.w, w), r.x, r.w, w);
                expectNear (back, x, 1e-6 * (std::abs (x) + r.w),
                            std::string ("x->f->x") + tag + " x=" + std::to_string (x));
            }

            expectNear (fToX (kMinF, r.x, r.w, w), fToX (kMinF, r.x, r.w, 0.0), 1e-9,
                        std::string ("20 Hz is pinned at") + tag);
            expectNear (fToX (kMaxF, r.x, r.w, w), fToX (kMaxF, r.x, r.w, 0.0), 1e-9,
                        std::string ("20 kHz is pinned at") + tag);

            expectNear (fToX (kMinF, r.x, r.w, w), r.x, 1e-9,
                        std::string ("kMinF still lands on the left edge at") + tag);
            expectNear (fToX (kMaxF, r.x, r.w, w), r.x + r.w, 1e-9,
                        std::string ("kMaxF still lands on the right edge at") + tag);

            bool mono = true;
            double prev = -1e300;
            for (int i = 0; i <= 3000; ++i)
            {
                const double f = kMinF * std::pow (kMaxF / kMinF, double (i) / 3000.0);
                const double x = fToX (f, r.x, r.w, w);
                if (! (x > prev)) mono = false;
                prev = x;
            }
            expectTrue (mono, std::string ("the axis is strictly increasing at") + tag);
        }
    }

    {
        double prevX = -1e300;
        bool mono = true;
        for (int i = 0; i <= 5000; ++i)
        {
            const double f = kMinF * std::pow (kMaxF / kMinF, double (i) / 5000.0);
            const double x = fToX (f, 2.0, 1176.0, 0.0);
            if (! (x > prevX))
                mono = false;
            prevX = x;
        }
        expectTrue (mono, "fToX is strictly increasing in frequency");
    }

    for (const auto& r : kRects)
        for (double range : kLadder)
        {
            for (int i = 0; i <= 200; ++i)
            {
                const double db = -range + 2.0 * range * double (i) / 200.0;
                const double back = yToDb (dbToY (db, r.y, r.h, range), r.y, r.h, range);
                expectNear (back, db, 1e-12 * range,
                            std::string ("db->y->db ") + r.name + " range="
                                + std::to_string (range) + " db=" + std::to_string (db));
            }

            expectNear (dbToY (range, r.y, r.h, range), r.y, 0.0,
                        std::string ("+range lands exactly on the top edge, ") + r.name);
            expectNear (dbToY (-range, r.y, r.h, range), r.y + r.h, 0.0,
                        std::string ("-range lands exactly on the bottom edge, ") + r.name);

            expectNear (dbToY (0.0, r.y, r.h, range), r.y + r.h / 3.0, 1e-9 * r.h,
                        std::string ("0 dB lands a third down from the top, ") + r.name);
            expectNear (yToDb (r.y + r.h / 3.0, r.y, r.h, range), 0.0, 1e-9 * range,
                        std::string ("a third down from the top inverts to 0 dB, ") + r.name);

            auto refT = [] (double u)
            {
                return (1.0 - u) / ((1.0 - u) + 2.0 * (1.0 + u));
            };
            for (double u : { -0.9, -0.5, -0.25, 0.25, 0.5, 0.9 })
            {
                const double db = u * range;
                const double expectedY = r.y + refT (u) * r.h;
                expectNear (dbToY (db, r.y, r.h, range), expectedY, 1e-9 * r.h,
                            std::string ("dbToY matches the reference blend at u=")
                                + std::to_string (u) + ", " + r.name);
            }
        }

    {
        bool mono = true;
        double prevY = 1e300;
        for (int i = 0; i <= 2000; ++i)
        {
            const double db = -24.0 + 48.0 * double (i) / 2000.0;
            const double y = dbToY (db, 46.0, 268.0, 24.0);
            if (! (y < prevY))
                mono = false;
            prevY = y;
        }
        expectTrue (mono, "dbToY is strictly decreasing in dB (up is louder)");
    }

    for (double w : { 0.0, -5.0 })
    {
        expectTrue (std::isfinite (xToF (10.0, 0.0, w, 0.0)),
                    "xToF stays finite at width " + std::to_string (w));
        expectTrue (std::isfinite (fToX (1000.0, 0.0, w, 0.0)),
                    "fToX stays finite at width " + std::to_string (w));
    }
    for (double h : { 0.0, -5.0 })
        expectTrue (std::isfinite (yToDb (10.0, 0.0, h, 24.0)),
                    "yToDb stays finite at height " + std::to_string (h));

    for (auto s : { rookeq::Shape::bell, rookeq::Shape::lowShelf,
                    rookeq::Shape::highShelf, rookeq::Shape::tiltShelf })
        for (double g : { -30.0, -12.5, -0.01, 0.0, 0.01, 6.0, 29.99, 30.0 })
            expectNear (nodeDbToGainDb (s, gainDbToNodeDb (s, g)), g, 1e-13,
                        "gain->node->gain shape=" + std::to_string (int (s))
                            + " g=" + std::to_string (g));

    expectNear (nodeGainScale (rookeq::Shape::bell), 1.0, 0.0, "bell node = full gain");
    expectNear (nodeGainScale (rookeq::Shape::lowShelf), 2.0, 0.0, "low shelf node = half gain");
    expectNear (nodeGainScale (rookeq::Shape::highShelf), 2.0, 0.0, "high shelf node = half gain");
    expectNear (nodeGainScale (rookeq::Shape::tiltShelf), 2.0, 0.0, "tilt node = half gain");

    for (auto s : { rookeq::Shape::notch, rookeq::Shape::bandPass,
                    rookeq::Shape::lowCut, rookeq::Shape::highCut })
    {
        expectNear (nodeGainScale (s), 0.0, 0.0,
                    "no gain control, node pinned to 0 dB: shape " + std::to_string (int (s)));
        expectNear (gainDbToNodeDb (s, 12.0), 0.0, 0.0,
                    "gainless shape ignores gain entirely: shape " + std::to_string (int (s)));
    }

    {
        for (double q : { 0.025, 0.05, 0.125, 0.25, 0.5, 0.7071, 1.0,
                          1.4142, 2.0, 4.0, 8.0, 16.0, 40.0 })
        {
            const double db = cutQToCornerDb (q);
            expectNear (cutCornerDbToQ (db), q, q * 1e-12,
                        "cut Q round trip at q=" + std::to_string (q));
        }
        expectNear (cutQToCornerDb (1.0), kCutCornerDb, 0.0,
                    "q=1.0 is exactly the Butterworth corner");
        expectNear (cutCornerDbToQ (kCutCornerDb), 1.0, 1e-15,
                    "the Butterworth corner is exactly q=1.0");
        expectTrue (cutQToCornerDb (4.0) > cutQToCornerDb (1.0),
                    "dragging a cut handle UP raises Q");
        expectTrue (cutQToCornerDb (0.125) < 0.0 && cutQToCornerDb (2.0) > 0.0,
                    "increasing cut Q moves the corner from attenuation to boost");

        rookeq::Band b;
        b.shape = rookeq::Shape::lowCut;
        b.slopeDbPerOct = 24.0;
        b.q = 2.0;
        expectNear (nodeDbFor (b), cutQToCornerDb (2.0), 0.0,
                    "nodeDbFor follows the corner law on a 24 dB/oct cut");
        b.slopeDbPerOct = 6.0;
        expectNear (nodeDbFor (b), cutQToCornerDb (2.0), 0.0,
                    "nodeDbFor follows the same law at 6 dB/oct");
        b.shape = rookeq::Shape::highShelf;
        b.gainDb = 12.0;
        expectNear (nodeDbFor (b), 6.0, 0.0, "nodeDbFor is still half gain on a shelf");
    }
    for (int i = 0; i < 8; ++i)
    {
        const auto s = static_cast<rookeq::Shape> (i);
        expectTrue ((nodeGainScale (s) > 0.0) == rookeq::shapeUsesGain (s),
                    "node scale agrees with shapeUsesGain for shape " + std::to_string (i));
    }

    expectTrue (std::isfinite (kTagGapPx) && kTagGapPx > 0.0, "tag clearance is positive");

    for (double gap : { 12.0, double (kTagGapPx) })
    {
        const struct { double w, h; } sizes[] = { { 150.0, 96.0 }, { 190.0, 128.0 } };

        for (const auto& r : kRects)
            for (const auto sz : sizes)
            {
                if (sz.w > r.w || sz.h > r.h)
                {
                    const auto p = tagPosition (r.x + r.w / 2.0, r.y + r.h / 2.0,
                                                sz.w, sz.h, r.x, r.y, r.w, r.h, gap);
                    expectTrue (std::isfinite (p.x) && std::isfinite (p.y),
                                std::string ("tag stays finite when it cannot fit, ") + r.name);
                    expectNear (p.x, r.x, 0.0,
                                std::string ("unfittable tag pins to the panel's left edge, ") + r.name);
                    expectNear (p.y, r.y, 0.0,
                                std::string ("unfittable tag pins to the panel's top edge, ") + r.name);
                    continue;
                }

                for (int ix = 0; ix <= 40; ++ix)
                    for (int iy = 0; iy <= 20; ++iy)
                    {
                        const double hx = r.x - 30.0 + (r.w + 60.0) * double (ix) / 40.0;
                        const double hy = r.y - 30.0 + (r.h + 60.0) * double (iy) / 20.0;
                        const auto p = tagPosition (hx, hy, sz.w, sz.h,
                                                    r.x, r.y, r.w, r.h, gap);

                        const std::string at = std::string (r.name) + " tag "
                            + std::to_string (int (sz.w)) + "x" + std::to_string (int (sz.h))
                            + " h=(" + std::to_string (hx) + "," + std::to_string (hy) + ")";

                        expectTrue (p.x >= r.x && p.x + sz.w <= r.x + r.w
                                    && p.y >= r.y && p.y + sz.h <= r.y + r.h,
                                    "tag fully inside the panel, " + at);

                        const bool handleInside = hx >= r.x && hx <= r.x + r.w
                                               && hy >= r.y && hy <= r.y + r.h;

                        if (handleInside && r.h >= 2.0 * (sz.h + gap))
                            expectTrue (p.y + sz.h <= hy - gap + 1e-9 || p.y >= hy + gap - 1e-9,
                                        "tag clears the handle's own y by a full gap, " + at);

                        if (handleInside
                            && hx + gap + sz.w <= r.x + r.w
                            && hy - gap - sz.h >= r.y)
                        {
                            expectNear (p.x, hx + gap, 0.0,
                                        "preferred x is to the RIGHT of the handle, " + at);
                            expectNear (p.y, hy - gap - sz.h, 0.0,
                                        "preferred y is above the handle, " + at);
                        }

                        if (handleInside
                            && hx + gap + sz.w > r.x + r.w
                            && hx - gap - sz.w >= r.x
                            && hy - gap - sz.h >= r.y)
                        {
                            expectNear (p.x, hx - gap - sz.w, 0.0,
                                        "falls to LEFT when right does not fit, still above, " + at);
                            expectNear (p.y, hy - gap - sz.h, 0.0,
                                        "still above when only the horizontal side changed, " + at);
                        }

                        if (handleInside
                            && hy - gap - sz.h < r.y
                            && hy + gap + sz.h <= r.y + r.h)
                            expectTrue (p.y >= hy + gap - 1e-9,
                                        "drops below when neither above quadrant fits, " + at);
                    }
            }

        for (double d : { 0.0, -5.0 })
        {
            const auto p = tagPosition (100.0, 100.0, 150.0, 96.0, 0.0, 0.0, d, d, 12.0);
            expectTrue (std::isfinite (p.x) && std::isfinite (p.y),
                        "tagPosition stays finite at panel size " + std::to_string (d));
        }
    }

    expectNear (kAnalyzerPanelW, 220.0, 0.0, "analyzer panel width is 220 px");
    expectNear (kAnalyzerPanelH, 194.0, 0.0, "analyzer panel height is 194 px");
    {
        auto bitEqual = [] (const Biquad& x, const Biquad& y)
        {
            return x.b0 == y.b0 && x.b1 == y.b1 && x.b2 == y.b2
                && x.a1 == y.a1 && x.a2 == y.a2;
        };

        for (double sr : { 44100.0, 48000.0, 96000.0 })
            for (double f0 : { 40.0, 400.0, 2500.0, 12000.0 })
                for (double qNom : { 0.025, 0.4, 1.0, 3.5, 12.0, 40.0 })
                {
                    const double gain = 6.0;
                    for (Shape s : { Shape::bell, Shape::notch, Shape::bandPass,
                                     Shape::lowShelf, Shape::highShelf })
                    {
                        Band b {};
                        b.enabled = true;
                        b.shape = s;
                        b.frequencyHz = f0;
                        b.gainDb = gain;
                        b.q = qNom;

                        BandDesign built;
                        built.build (b, sr);

                        const bool shelf = s == Shape::lowShelf || s == Shape::highShelf;
                        const double qEff = shelf ? qNom : qNom * 0.7071067811865476;
                        Biquad want {};
                        switch (s)
                        {
                            case Shape::bell:      want = design::peaking (f0, gain, qEff, sr); break;
                            case Shape::notch:     want = design::notch (f0, qEff, sr); break;
                            case Shape::bandPass:  want = design::bandPass (f0, qEff, sr); break;
                            case Shape::lowShelf:  want = design::shelf (f0, gain, qEff, sr, false); break;
                            case Shape::highShelf: want = design::shelf (f0, gain, qEff, sr, true); break;
                            default: break;
                        }

                        expectTrue (built.numSections == 1 && bitEqual (built.sections[0], want),
                                    "Q convention matches the design, shape "
                                    + std::to_string (int (s)) + " f0 " + std::to_string (f0)
                                    + " Q " + std::to_string (qNom)
                                    + " sr " + std::to_string (sr));
                    }

                    {
                        Band tb {};
                        tb.enabled = true;
                        tb.shape = Shape::tiltShelf;
                        tb.frequencyHz = f0;
                        tb.gainDb = gain;
                        tb.q = qNom;

                        BandDesign built;
                        built.build (tb, sr);

                        const Biquad wantLo = design::shelf (f0, -gain * 0.5, qNom, sr, false);
                        const Biquad wantHi = design::shelf (f0,  gain * 0.5, qNom, sr, true);

                        expectTrue (built.numSections == 2
                                    && bitEqual (built.sections[0], wantLo)
                                    && bitEqual (built.sections[1], wantHi),
                                    "Q convention matches the design, tilt f0 "
                                    + std::to_string (f0) + " Q " + std::to_string (qNom)
                                    + " sr " + std::to_string (sr));
                    }
                }
    }

    {
        for (double width : { 32.0, 220.0, 760.0, 1172.0 })
        {
            const double left = 148.0, right = left + width;
            for (double reach : { 0.0, 58.0, 75.0 })
                for (double x = left; x < right; x += 1.0)
                {
                    const bool fitsRight = x + reach < right;
                    const bool fitsLeft = x - reach >= left;
                    const int side = glyphSide (x, reach, left, width);
                    expectTrue (side == (fitsRight || ! fitsLeft ? 1 : -1),
                                "the shape glyph moves left only when needed and possible");
                }
        }

        for (Shape s : { Shape::bell, Shape::lowShelf, Shape::highShelf, Shape::tiltShelf,
                         Shape::notch, Shape::bandPass, Shape::lowCut, Shape::highCut })
            expectTrue (nodeVerticalWritesQ (s) == (s == Shape::lowCut || s == Shape::highCut),
                        "vertical node drags adjust Q only for cut filters");
    }

    {
        struct Region { double lo, hi; Shape shape; const char* name; };
        const Region kRegions[] = {
            { kMinF,                 kRegionHpMaxF,        Shape::lowCut,    "HP"          },
            { kRegionHpMaxF,         kRegionLowShelfMaxF,  Shape::lowShelf,  "low shelf"   },
            { kRegionLowShelfMaxF,   kRegionBellMaxF,      Shape::bell,      "bell"        },
            { kRegionBellMaxF,       kRegionHighShelfMaxF, Shape::highShelf, "high shelf"  },
            { kRegionHighShelfMaxF,  kMaxF,                Shape::highCut,   "LP"          },
        };

        expectNear (kRegionHpMaxF,        30.0,    0.0, "region boundary: HP ends at 30 Hz");
        expectNear (kRegionLowShelfMaxF,  100.0,   0.0, "region boundary: low shelf ends at 100 Hz");
        expectNear (kRegionBellMaxF,      10000.0, 0.0, "region boundary: bell ends at 10 kHz");
        expectNear (kRegionHighShelfMaxF, 18000.0, 0.0, "region boundary: high shelf ends at 18 kHz");

        expectNear (kMinF, 20.0,    0.0, "the axis floor is 20 Hz");
        expectNear (kMaxF, 20000.0, 0.0, "the axis ceiling is 20 kHz");

        expectNear (double (float (kMinF)), kMinF, 0.0,
                    "the axis floor survives makeLayout's narrowing to float");
        expectNear (double (float (kMaxF)), kMaxF, 0.0,
                    "the axis ceiling survives makeLayout's narrowing to float");

        for (const auto& r : kRects)
        {
            if (! (r.w > 0.0))
                continue;

            struct Sit { double f, t; };
            for (const Sit& s : { Sit { 20.0,    0.0 },
                                  Sit { 100.0,   0.2329900014453396 },
                                  Sit { 1000.0,  0.5663233347786729 },
                                  Sit { 10000.0, 0.8996566681120063 },
                                  Sit { 20000.0, 1.0 } })
                expectNear ((fToX (s.f, r.x, r.w, 0.0) - r.x) / r.w, s.t, 1e-14,
                            std::string ("axis interval: ") + std::to_string (int (s.f))
                            + " Hz sits at a fixed fraction of the width, " + r.name);
        }

        expectTrue (regionShape (20.0)    == Shape::lowCut,    "20 Hz makes an HP");
        expectTrue (regionShape (30.0)    == Shape::lowShelf,  "30 Hz makes a low shelf");
        expectTrue (regionShape (60.0)    == Shape::lowShelf,  "60 Hz makes a low shelf");
        expectTrue (regionShape (200.0)   == Shape::bell,      "200 Hz makes a bell");
        expectTrue (regionShape (1000.0)  == Shape::bell,      "1 kHz makes a bell");
        expectTrue (regionShape (5000.0)  == Shape::bell,      "5 kHz makes a bell");
        expectTrue (regionShape (12000.0) == Shape::highShelf, "12 kHz makes a high shelf");
        expectTrue (regionShape (20000.0) == Shape::highCut,   "20 kHz makes an LP");

        expectTrue (regionShape (29.0)    == Shape::lowCut,    "29 Hz is still an HP");
        expectTrue (regionShape (31.0)    == Shape::lowShelf,  "31 Hz is already a low shelf");
        expectTrue (regionShape (99.0)    == Shape::lowShelf,  "99 Hz is still a low shelf");
        expectTrue (regionShape (101.0)   == Shape::bell,      "101 Hz is already a bell");
        expectTrue (regionShape (9900.0)  == Shape::bell,      "9.9 kHz is still a bell");
        expectTrue (regionShape (10100.0) == Shape::highShelf, "10.1 kHz is already a high shelf");
        expectTrue (regionShape (17900.0) == Shape::highShelf, "17.9 kHz is still a high shelf");
        expectTrue (regionShape (18100.0) == Shape::highCut,   "18.1 kHz is already an LP");

        for (Shape s : { Shape::bell, Shape::lowShelf, Shape::highShelf, Shape::tiltShelf,
                         Shape::notch, Shape::bandPass, Shape::lowCut, Shape::highCut })
            expectTrue (shapeUsesGain (s) == (nodeGainScale (s) > 0.0),
                        "a shape has a gain iff its node has a gain scale, shape "
                            + std::to_string (int (s)));

        expectTrue (newBandShape (1000.0, 0.0,   0.0, 100.0) == Shape::bandPass,
                    "the top of the window makes a band pass");
        expectTrue (newBandShape (1000.0, 100.0, 0.0, 100.0) == Shape::notch,
                    "the bottom of the window makes a notch");

        for (const auto& r : kRegions)
        {
            expectTrue (regionShape (r.lo) == r.shape,
                        std::string ("region ") + r.name + " owns its own lower boundary exactly");

            if (r.lo > kMinF)
                expectTrue (regionShape (std::nextafter (r.lo, 0.0)) != r.shape,
                            std::string ("region ") + r.name
                                + " does NOT own the float below its boundary");

            expectTrue (regionShape (std::sqrt (r.lo * r.hi)) == r.shape,
                        std::string ("region ") + r.name + " owns its own interior");
        }

        expectTrue (regionShape (std::nextafter (kRegionHpMaxF, 0.0)) == Shape::lowCut,
                    "just under " + std::to_string (kRegionHpMaxF) + " Hz is still HP");
        expectTrue (regionShape (std::nextafter (kRegionLowShelfMaxF, 0.0)) == Shape::lowShelf,
                    "just under " + std::to_string (kRegionLowShelfMaxF) + " Hz is still a low shelf");
        expectTrue (regionShape (std::nextafter (kRegionBellMaxF, 0.0)) == Shape::bell,
                    "just under " + std::to_string (kRegionBellMaxF) + " Hz is still a bell");
        expectTrue (regionShape (std::nextafter (kRegionHighShelfMaxF, 0.0)) == Shape::highShelf,
                    "just under " + std::to_string (kRegionHighShelfMaxF) + " Hz is still a high shelf");

        {
            int idx = 0;
            int seen[5] = { 0, 0, 0, 0, 0 };
            const int steps = 40000;
            for (int i = 0; i <= steps; ++i)
            {
                const double f = kMinF * std::pow (kMaxF / kMinF, double (i) / double (steps));
                const Shape s = regionShape (f);

                while (idx < 4 && s != kRegions[idx].shape)
                    ++idx;
                expectTrue (s == kRegions[idx].shape,
                            "region sweep stays in table order at f=" + std::to_string (f));
                ++seen[idx];
            }
            for (int i = 0; i < 5; ++i)
                expectTrue (seen[i] > 10,
                            std::string ("region ") + kRegions[i].name
                                + " is actually visited by the sweep");
        }

        for (const auto& r : kRects)
        {
            for (const auto& reg : kRegions)
            {
                if (reg.shape == Shape::bell)
                    continue;

                const double f = std::sqrt (reg.lo * reg.hi);
                for (int i = 0; i <= 40; ++i)
                {
                    const double y = r.y + r.h * double (i) / 40.0;
                    expectTrue (newBandShape (f, y, r.y, r.h) == reg.shape,
                                std::string ("Y does not reach the ") + reg.name
                                    + " region, " + r.name + " i=" + std::to_string (i));
                }
            }
        }

        expectTrue (yZoneFor (kYZoneTopFraction, 0.0, 1.0) == YZone::middle,
                    "the top threshold ratio itself is the middle zone");
        expectTrue (yZoneFor (1.0 - kYZoneBottomFraction, 0.0, 1.0) == YZone::middle,
                    "the bottom threshold ratio itself is the middle zone");
        expectTrue (yZoneFor (std::nextafter (kYZoneTopFraction, 0.0), 0.0, 1.0) == YZone::top,
                    "one float above the top threshold ratio is the top zone");
        expectTrue (yZoneFor (std::nextafter (1.0 - kYZoneBottomFraction, 1.0), 0.0, 1.0) == YZone::bottom,
                    "one float below the bottom threshold ratio is the bottom zone");

        int pixelProbedRects = 0, pixelSkippedRects = 0;

        for (const auto& r : kRects)
        {
            if (! (r.h > 0.0))
                continue;

            const double fBell = 1000.0;
            const double topY  = r.y + r.h * kYZoneTopFraction;
            const double botY  = r.y + r.h * (1.0 - kYZoneBottomFraction);

            const bool onePixelIsSmallHere =
                r.h * std::min (kYZoneTopFraction, kYZoneBottomFraction) > 1.0
                && r.h * kYZoneMiddleFraction > 2.0;

            if (onePixelIsSmallHere)
            {
                ++pixelProbedRects;
                expectTrue (newBandShape (fBell, topY + 1.0, r.y, r.h) == Shape::bell,
                            std::string ("one pixel inside the top threshold is a bell, ") + r.name);
                expectTrue (newBandShape (fBell, botY - 1.0, r.y, r.h) == Shape::bell,
                            std::string ("one pixel inside the bottom threshold is a bell, ") + r.name);
                expectTrue (newBandShape (fBell, topY - 1.0, r.y, r.h) == Shape::bandPass,
                            std::string ("one pixel above the top threshold is a band pass, ") + r.name);
                expectTrue (newBandShape (fBell, botY + 1.0, r.y, r.h) == Shape::notch,
                            std::string ("one pixel below the bottom threshold is a notch, ") + r.name);
            }
            else
            {
                ++pixelSkippedRects;
                std::printf ("  (skipped the one-pixel zone probes on %s: %.0f px tall, "
                             "end zone %.2f px, middle %.2f px)\n",
                             r.name, r.h, r.h * std::min (kYZoneTopFraction, kYZoneBottomFraction),
                             r.h * kYZoneMiddleFraction);
            }

            {
                int stage = 0;
                int visited[3] = { 0, 0, 0 };
                const int steps = 4000;
                for (int i = 0; i <= steps; ++i)
                {
                    const double y = r.y + r.h * double (i) / double (steps);
                    const int z = int (yZoneFor (y, r.y, r.h));
                    const int want = z == int (YZone::top) ? 0 : z == int (YZone::middle) ? 1 : 2;
                    expectTrue (want >= stage,
                                std::string ("Y zones never go backwards, ") + r.name
                                    + " i=" + std::to_string (i));
                    stage = want > stage ? want : stage;
                    ++visited[want];
                }
                for (int z = 0; z < 3; ++z)
                    expectTrue (visited[z] > 10,
                                std::string ("Y zone ") + std::to_string (z)
                                    + " is actually visited, " + r.name);
            }

            for (int i = 1; i < 8; ++i)
            {
                const double tTop = kYZoneTopFraction * double (i) / 8.0;
                const double tBot = 1.0 - kYZoneBottomFraction * double (i) / 8.0;
                expectTrue (newBandShape (fBell, r.y + r.h * tTop, r.y, r.h) == Shape::bandPass,
                            std::string ("inside the top zone is a band pass, ") + r.name
                                + " i=" + std::to_string (i));
                expectTrue (newBandShape (fBell, r.y + r.h * tBot, r.y, r.h) == Shape::notch,
                            std::string ("inside the bottom zone is a notch, ") + r.name
                                + " i=" + std::to_string (i));
            }

            expectTrue (newBandShape (fBell, r.y, r.y, r.h) == Shape::bandPass,
                        std::string ("the very top of the panel is a band pass, ") + r.name);
            expectTrue (newBandShape (fBell, r.y + r.h, r.y, r.h) == Shape::notch,
                        std::string ("the very bottom of the panel is a notch, ") + r.name);
        }

        expectTrue (pixelProbedRects >= 3,
                    "the one-pixel zone probes still run on the realistic panels");
        std::printf ("\nY-zone one-pixel probes: ran on %d rects, skipped %d as too short "
                     "(top %.2f, bottom %.2f)\n",
                     pixelProbedRects, pixelSkippedRects,
                     kYZoneTopFraction, kYZoneBottomFraction);

        for (double h : { 0.0, -4.0 })
            expectTrue (newBandShape (1000.0, 5.0, 0.0, h) == Shape::bell,
                        "a zero-height panel makes a bell, not a NaN, h="
                            + std::to_string (h));

        const double kGainMin = -30.0, kGainMax = 30.0;

        expectNear (rookeq::kDefaultQ, 1.0, 0.0,
                    "the default Q is 1.0");
        expectNear (rookeq::kDefaultSlopeDbPerOct, 12.0, 0.0,
                    "the default slope is 12 dB/oct");
        expectNear (Band {}.gainDb, 0.0, 0.0,
                    "a fresh band is at 0 dB gain");
        expectTrue (Band {}.placement == Placement::stereo,
                    "a fresh band is Stereo");
        expectTrue (Band {}.q == rookeq::kDefaultQ && Band {}.slopeDbPerOct == rookeq::kDefaultSlopeDbPerOct,
                    "a fresh band actually takes those defaults");
        expectNear (cutQToCornerDb (rookeq::kDefaultQ), -3.010299956639812, 1e-15,
                    "a cut's corner at the default Q is -3.0102999566 dB");

        int ghostClamped = 0, ghostExact = 0, ghostPinned = 0, ghostCorner = 0;

        for (const auto& r : kRects)
        {
            if (! (r.h > 0.0))
                continue;

            for (double rangeDb : kLadder)
            {
                for (int fi = 0; fi <= 60; ++fi)
                {
                    const double f = kMinF * std::pow (kMaxF / kMinF, double (fi) / 60.0);
                    for (int yi = 0; yi <= 24; ++yi)
                    {
                        const double y = r.y + r.h * double (yi) / 24.0;
                        const Band b = newBandAt (f, y, r.y, r.h, rangeDb, kGainMin, kGainMax);
                        const double node = nodeDbFor (b);
                        const std::string tag = std::string ("ghost ") + r.name
                            + " range=" + std::to_string (rangeDb)
                            + " f=" + std::to_string (f) + " y=" + std::to_string (yi);

                        const Shape region = regionShape (b.frequencyHz);
                        const YZone zone   = yZoneFor (y, r.y, r.h);
                        const Shape wantShape =
                            region != Shape::bell   ? region
                          : zone == YZone::top      ? Shape::bandPass
                          : zone == YZone::bottom   ? Shape::notch
                                                    : Shape::bell;
                        expectTrue (b.shape == wantShape,
                                    "created shape is the region's, or the Y zone's on a bell, " + tag);
                        expectTrue (b.enabled, "created band is enabled, " + tag);

                        expectNear (b.q, rookeq::kDefaultQ, 0.0, "created Q is the default, " + tag);
                        expectNear (b.slopeDbPerOct, rookeq::kDefaultSlopeDbPerOct, 0.0,
                                    "created slope is the default, " + tag);
                        expectTrue (b.placement == Placement::stereo,
                                    "created band is Stereo, " + tag);

                        if (shapeUsesGain (b.shape))
                        {
                            const double k = nodeGainScale (b.shape);
                            const double cursorDb = yToDb (y, r.y, r.h, rangeDb);
                            const double want = std::min (kGainMax / k,
                                                          std::max (kGainMin / k, cursorDb));
                            expectNear (node, want, 1e-12,
                                        "gain shape's ghost node is the cursor, clamped, " + tag);

                            if (std::abs (want - cursorDb) > 1e-9) ++ghostClamped;
                            else                                   ++ghostExact;
                        }
                        else if (isCutShape (b.shape))
                        {
                            expectNear (node, cutQToCornerDb (rookeq::kDefaultQ), 0.0,
                                        "a cut's ghost node is its corner at the default Q, " + tag);
                            ++ghostCorner;
                        }
                        else
                        {
                            expectNear (node, 0.0, 0.0,
                                        "a gainless ghost node pins to 0 dB, " + tag);
                            expectNear (b.gainDb, 0.0, 0.0,
                                        "a gainless shape is created at 0 dB gain, " + tag);
                            ++ghostPinned;
                        }

                        expectTrue (b.frequencyHz >= kMinF && b.frequencyHz <= kMaxF,
                                    "created frequency is on the axis, " + tag);
                    }
                }
            }
        }

        expectTrue (ghostExact   == 21920, "the ghost grid reaches unclamped gain shapes, and how often");
        expectTrue (ghostClamped ==  1280, "the ghost grid reaches CLAMPED gain shapes, and how often");
        expectTrue (ghostPinned  ==  4800, "the ghost grid reaches notch/band pass, and how often");
        expectTrue (ghostCorner  ==  2500, "the ghost grid reaches HP/LP, and how often");
        std::printf ("\nghost grid: %d exact, %d clamped, %d pinned at 0 dB, %d at a cut corner\n",
                     ghostExact, ghostClamped, ghostPinned, ghostCorner);

        for (double f : { -1.0, 0.0, 1.0, 9.999, 19.999, 20000.1, 1e6 })
        {
            const Band b = newBandAt (f, 100.0, 0.0, 200.0, 24.0, kGainMin, kGainMax);
            expectTrue (b.frequencyHz >= kMinF && b.frequencyHz <= kMaxF,
                        "off-axis click clamps onto the axis, f=" + std::to_string (f));
            expectTrue (std::isfinite (nodeDbFor (b)),
                        "off-axis click still has a finite node, f=" + std::to_string (f));
        }

        constexpr double kNoNode = 1.0e9;
        expectNear (kHandleHitRadiusPx, 14.0, 0.0, "the grab radius is 14 px");
        expectNear (kNoCreateRadiusPx,  45.0, 0.0, "the no-create radius is 45 px");
        expectNear (kYZoneTopFraction,    0.06, 0.0, "the Band Pass strip is the top 6% of the panel");
        expectNear (kYZoneBottomFraction, 0.15, 0.0, "the Notch strip is the bottom 15% of the panel");
        expectNear (kYZoneMiddleFraction, 0.79, 1.0e-12, "the bell keeps the remaining 79%");
        expectNear (kGaugeAxisWarp, 0.06, 0.0, "the editor uses the 0.06 axis warp");
        expectTrue (kNoCreateRadiusPx > kHandleHitRadiusPx,
                    "the dead zone exists at all: no-create radius exceeds the grab radius");
        expectTrue (kNoCreateRadiusPx >= 2.0 * kHandleHitRadiusPx,
                    "the dead zone is wider than the grab target it protects");

        {
            int grabZone = 0, deadZone = 0, createZone = 0;
            for (int px = 0; px <= 200; ++px)
            {
                const double d = double (px);
                const bool mayCreate = clickMayCreate (d);
                const bool wouldGrab = d < kHandleHitRadiusPx;

                expectTrue (! (wouldGrab && mayCreate),
                            "grab and create never overlap at " + std::to_string (px) + " px");

                if (wouldGrab)       ++grabZone;
                else if (mayCreate)  ++createZone;
                else                 ++deadZone;
            }
            expectTrue (grabZone   > 0, "the grab zone is reachable");
            expectTrue (deadZone   > 0, "THE DEAD ZONE IS REACHABLE - the feature exists");
            expectTrue (createZone > 0, "the create zone is reachable");
            std::printf ("\nno-create buffer: grab 0-%d px, dead %d px wide, create from %d px\n",
                         grabZone - 1, deadZone, grabZone + deadZone);
        }

        {
            bool seenCreate = false;
            for (int px = 0; px <= 4000; ++px)
            {
                const bool c = clickMayCreate (double (px));
                if (c) seenCreate = true;
                expectTrue (! (seenCreate && ! c),
                            "creation never turns off again past " + std::to_string (px) + " px");
            }
        }

        expectTrue (clickMayCreate (kNoCreateRadiusPx),
                    "exactly at the no-create radius, a click DOES create");
        expectTrue (! clickMayCreate (std::nextafter (kNoCreateRadiusPx, 0.0)),
                    "one float inside the no-create radius, it does not");

        expectTrue (clickMayCreate (kNoNode), "an empty curve always creates");
        expectTrue (! clickMayCreate (std::numeric_limits<double>::quiet_NaN()),
                    "an invalid node distance prevents band creation");

        for (int si = 0; si < 8; ++si)
        {
            const Shape s = static_cast<Shape> (si);
            const Band gb = glyphBandFor (s);
            const std::string tag = "glyph shape " + std::to_string (si);

            expectTrue (gb.shape == s, "the glyph is built from the shape it names, " + tag);
            expectTrue (gb.enabled, "the glyph band is enabled, " + tag);

            expectNear (gb.q, 0.70, 0.0, "the glyph Q is the canonical 0.70, " + tag);
            expectNear (gb.frequencyHz, 1000.0, 0.0, "the glyph sits at 1 kHz, " + tag);
            expectNear (gb.gainDb, shapeUsesGain (s) ? 12.0 : 0.0, 0.0,
                        "the glyph gain is canonical for its shape, " + tag);

            expectTrue (shapeUsesGain (s) ? std::abs (gb.gainDb) > 6.0
                                          : (isCutShape (s) || s == Shape::notch
                                             || s == Shape::bandPass),
                        "the glyph has something to draw, " + tag);
        }
        expectTrue (rookeq::curve::kGlyphQ < rookeq::kDefaultQ,
                    "the glyph Q is wider than the band default, so the shape reads");
        expectTrue (rookeq::curve::kGlyphOctaves >= 2.0,
                    "the glyph spans enough octaves to show a skirt");

        {
            for (int i = -30; i <= 30; ++i)
                for (int j = i; j <= 30; ++j)
                {
                    const double sl = 0.5 * double (i), sh = 0.5 * double (j);
                    const auto r = glyphRangeFor (sl, sh);
                    expectTrue (r.lo <= 0.0 && r.hi >= 0.0,
                                "0 dB is inside the glyph range by construction");
                    expectTrue (r.lo <= sl && r.hi >= sh,
                                "folding zero in never DROPS any of the response");
                    expectTrue (r.hi >= r.lo, "the glyph range stays ordered");
                }

            const int n = 40;
            double bellZeroAt = -1.0, bandPassZeroAt = -1.0;
            for (int si = 0; si < 8; ++si)
            {
                const Shape s = static_cast<Shape> (si);
                BandDesign d;
                d.build (glyphBandFor (s), 48000.0);

                double lo = 1e30, hi = -1e30;
                for (int i = 0; i < n; ++i)
                {
                    const double t = double (i) / double (n - 1);
                    const double oct = (t * 2.0 - 1.0) * rookeq::curve::kGlyphOctaves;
                    const double f = 1000.0 * std::pow (2.0, oct);
                    const double w = 2.0 * 3.14159265358979323846 * f / 48000.0;
                    double v = 0.0;
                    for (int k = 0; k < d.numSections; ++k)
                        v += 20.0 * std::log10 (std::abs (d.sections[k].response (w)) + 1e-300);
                    v = std::max (-rookeq::curve::kGlyphRangeDb,
                                  std::min (rookeq::curve::kGlyphRangeDb, v));
                    lo = std::min (lo, v);
                    hi = std::max (hi, v);
                }

                const auto r = glyphRangeFor (lo, hi);
                const double span = std::max (1.0e-6, r.hi - r.lo);
                const double zeroAt = (0.0 - r.lo) / span;

                expectTrue (zeroAt >= 0.0 && zeroAt <= 1.0,
                            "the glyph's 0 dB line is inside its own box, shape "
                                + std::to_string (si));
                if (lo > 0.0 || hi < 0.0)
                    expectTrue (r.lo <= 0.0 && r.hi >= 0.0,
                                "a one-sided glyph gets its reference back, shape "
                                    + std::to_string (si));

                if (s == Shape::bell)     bellZeroAt = zeroAt;
                if (s == Shape::bandPass) bandPassZeroAt = zeroAt;
            }

            expectTrue (bellZeroAt < 0.25,
                        "a bell's 0 dB line sits at the BOTTOM of its glyph");
            expectTrue (bandPassZeroAt > 0.75,
                        "a band pass's 0 dB line sits at the TOP of its glyph");
            expectTrue (std::abs (bandPassZeroAt - bellZeroAt) > 0.5,
                        "bell and band-pass baselines differ by over half a glyph");
            std::printf ("glyph 0 dB reference: bell at %.1f%% of its box, "
                         "band pass at %.1f%%\n",
                         100.0 * bellZeroAt, 100.0 * bandPassZeroAt);
        }

        {
            int openF = 0, openY = 0;
            double worstX = 0.0, worstY = 0.0;

            for (const auto& r : kRects)
            {
                if (! (r.w > 0.0) || ! (r.h > 0.0))
                    continue;

                for (double rangeDb : kLadder)
                {
                    for (int xi = 0; xi <= 200; ++xi)
                    {
                        const double clickX = r.x + r.w * double (xi) / 200.0;
                        const double clickF = xToF (clickX, r.x, r.w, 0.0);

                        for (int yi = 0; yi <= 12; ++yi)
                        {
                            const double clickY = r.y + r.h * double (yi) / 12.0;
                            const Band b = newBandAt (clickF, clickY, r.y, r.h,
                                                      rangeDb, kGainMin, kGainMax);
                            const std::string tag = std::string ("F1 ") + r.name
                                + " range=" + std::to_string (rangeDb)
                                + " x=" + std::to_string (xi) + " y=" + std::to_string (yi);

                            const double openX = fToX (std::min (kMaxF, std::max (kMinF, b.frequencyHz)),
                                                       r.x, r.w, 0.0);
                            worstX = worseOf (worstX, std::abs (openX - clickX));
                            expectNear (openX, clickX, 1e-9 * (std::abs (clickX) + r.w),
                                        "the created node opens at the click's x, " + tag);
                            ++openF;

                            if (shapeUsesGain (b.shape))
                            {
                                const double node = nodeDbFor (b);
                                const double cursorDb = yToDb (clickY, r.y, r.h, rangeDb);
                                if (std::abs (node - cursorDb) < 1e-9)
                                {
                                    const double nodeY = dbToY (node, r.y, r.h, rangeDb);
                                    worstY = worseOf (worstY, std::abs (nodeY - clickY));
                                    expectNear (nodeY, clickY, 1e-9 * (std::abs (clickY) + r.h),
                                                "the created node opens at the click's y, " + tag);
                                    ++openY;
                                }
                            }
                        }
                    }
                }
            }

            expectTrue (openF > 1000, "the F1 grid reaches the frequency claim");
            expectTrue (openY > 1000, "the F1 grid reaches the UNCLAMPED vertical claim");
            std::printf ("\nopening offset: worst |x| %.3g px over %d positions, "
                         "worst |y| %.3g px over %d unclamped gain shapes\n",
                         worstX, openF, worstY, openY);

            {
                const double x0 = 2.0, w = 1176.0;
                for (double stale : { -50.0, -16.0, -3.0, 3.0, 16.0, 50.0 })
                {
                    const double clickX = x0 + 0.5 * w;
                    const double staleX = clickX + stale;
                    const Band b = newBandAt (xToF (staleX, x0, w, 0.0), 100.0, 0.0, 200.0,
                                              24.0, kGainMin, kGainMax);
                    const double grabFreq = b.frequencyHz;

                    for (double moved : { 0.0, 37.0, -211.0 })
                    {
                        const double cursorX = clickX + moved;
                        const double nodeX = fToX (grabFreq, x0, w, 0.0) + (cursorX - clickX);
                        expectNear (nodeX - cursorX, stale, 1e-9 * w,
                                    "a stale-x creation offsets the drag by exactly that, "
                                    "stale=" + std::to_string (stale)
                                    + " moved=" + std::to_string (moved));
                    }
                }
            }
        }
    }

    {
        const float ticks[] = { 0.0f, -6.0f, -12.0f, -18.0f, -24.0f, -36.0f, -60.0f };
        for (int i = 0; i <= 6; ++i)
        {
            expectNear (meterDivisions (ticks[i]), i, 0.0, "meter tick position");
            if (i < 6)
                expectNear (meterDivisions ((ticks[i] + ticks[i + 1]) * 0.5f),
                            i + 0.5, 0.0, "meter segment midpoint");
        }
        expectNear (meterDivisions (-std::numeric_limits<float>::infinity()), 6.0, 0.0,
                    "silence reaches the meter floor");
        expectNear (meterDivisions (std::numeric_limits<float>::infinity()), 0.0, 0.0,
                    "overload reaches the meter ceiling");
        for (float db = -100.0f; db < 10.0f; db += 0.5f)
            expectTrue (meterDivisions (db + 0.5f) <= meterDivisions (db),
                        "rising levels never move down the meter");
    }

    {
        const double hz = 60.0;
        const double inStep  = fadeStepPerTick (kFadeInSeconds,  hz);
        const double outStep = fadeStepPerTick (kFadeOutSeconds, hz);

        expectNear (inStep,  1.0 / 6.0, 1e-15, "fade in step is 1/6 at 60 Hz");
        expectNear (outStep, 1.0 / 9.0, 1e-15, "fade out step is 1/9 at 60 Hz");
        expectNear (kFadeInSeconds  * hz, 6.0, 1e-12, "fade in is a whole number of ticks");
        expectNear (kFadeOutSeconds * hz, 9.0, 1e-12, "fade out is a whole number of ticks");
        expectTrue (kFadeOutSeconds > kFadeInSeconds, "leaving is slower than arriving");

        for (double rate : { 30.0, 50.0, 60.0, 90.0, 120.0, 144.0 })
        {
            for (double secs : { kFadeInSeconds, kFadeOutSeconds })
            {
                const double step  = fadeStepPerTick (secs, rate);
                const double ticks = 1.0 / step;
                expectTrue (std::abs (ticks / rate - secs) <= 0.5 / rate + 1e-12,
                            "fade duration survives the tick rate " + std::to_string (rate)
                                + " s=" + std::to_string (secs));
            }
        }

        expectNear (fadeStepPerTick (0.0,  hz), 1.0, 1e-15, "a zero-second fade is one tick");
        expectNear (fadeStepPerTick (-5.0, hz), 1.0, 1e-15, "a negative fade is one tick");
        expectTrue (std::isfinite (fadeStepPerTick (1.0e-9, hz)), "a tiny fade is still finite");

        for (double rate : { 30.0, 60.0, 120.0, 1000.0 })
        {
            const double s = fadeStepPerTick (kFadeInSeconds, rate);
            expectTrue (fadeToward (0.0, 1.0, s, s) > 0.0,
                        "one tick of wanting is visible at " + std::to_string (rate) + " Hz");
        }

        {
            double a = 0.0;
            for (int t = 0; t < 5; ++t) a = fadeToward (a, 1.0, inStep, outStep);
            expectTrue (a < 1.0, "fade in has not arrived at tick 5");
            a = fadeToward (a, 1.0, inStep, outStep);
            expectNear (a, 1.0, 0.0, "fade in is EXACTLY 1.0 at tick 6");

            for (int t = 0; t < 8; ++t) a = fadeToward (a, 0.0, inStep, outStep);
            expectTrue (a > 0.0, "fade out has not arrived at tick 8");
            a = fadeToward (a, 0.0, inStep, outStep);
            expectNear (a, 0.0, 0.0, "fade out is EXACTLY 0.0 at tick 9");
        }

        for (int i = 1; i <= 60; ++i)
        {
            const double a0 = double (i) / 60.0;
            const int wantOut = int (std::ceil (a0 / outStep - 1.0e-9));
            const int wantIn  = int (std::ceil ((1.0 - a0) / inStep - 1.0e-9));

            double a = a0; int t = 0;
            while (a > 0.0 && t < 100) { a = fadeToward (a, 0.0, inStep, outStep); ++t; }
            expectTrue (t == wantOut, "fade out from " + std::to_string (a0)
                                          + " takes " + std::to_string (wantOut) + " ticks");

            a = a0; t = 0;
            while (a < 1.0 && t < 100) { a = fadeToward (a, 1.0, inStep, outStep); ++t; }
            expectTrue (t == wantIn, "fade in from " + std::to_string (a0)
                                         + " takes " + std::to_string (wantIn) + " ticks");
        }

        for (double rate : { 30.0, 60.0, 120.0 })
        {
            const double s = fadeStepPerTick (kFadeOutSeconds, rate);
            const int limit = int (std::ceil (kFadeOutSeconds * rate + 0.5));
            double a = 1.0;
            int t = 0;
            for (; t < limit + 4 && a > 0.0; ++t) a = fadeToward (a, 0.0, s, s);
            expectTrue (a == 0.0 && t <= limit,
                        "the fade-out tail is bounded at " + std::to_string (rate) + " Hz");
        }

        {
            double a = 0.0;
            for (int t = 0; t < 3; ++t) a = fadeToward (a, 1.0, inStep, outStep);
            expectNear (a, 0.5, 1e-15, "three ticks in is half");
            expectNear (fadeToward (a, 0.0, inStep, outStep), 0.5 - 1.0 / 9.0, 1e-15,
                        "a reversal continues from where it was");
        }

        {
            double a = 0.0;
            const double biggest = std::max (inStep, outStep);
            for (int t = 0; t < 400; ++t)
            {
                const double want = ((t / (1 + t / 100)) % 2) == 0 ? 1.0 : 0.0;
                const double before = a;
                a = fadeToward (a, want, inStep, outStep);
                expectTrue (std::abs (a - before) <= biggest + 1e-15,
                            "flicker moves at most one step, tick " + std::to_string (t));
                expectTrue (a >= 0.0 && a <= 1.0,
                            "flicker stays in range, tick " + std::to_string (t));
            }
        }

        for (int i = 0; i <= 20; ++i)
        {
            const double a0 = double (i) / 20.0;
            expectTrue (fadeToward (a0, 1.0, inStep, outStep) >= a0,
                        "fading in never falls, a0=" + std::to_string (a0));
            expectTrue (fadeToward (a0, 0.0, inStep, outStep) <= a0,
                        "fading out never rises, a0=" + std::to_string (a0));
        }

        {
            const double dim = 0.35;
            double a = 1.0; int t = 0;
            while (a != dim && t < 100) { a = fadeToward (a, dim, inStep, outStep); ++t; }
            expectNear (a, dim, 0.0, "dimming arrives at EXACTLY 0.35");
            expectTrue (t == int (std::ceil ((1.0 - dim) / outStep - 1.0e-9)),
                        "dimming out takes the out-step");

            t = 0;
            while (a != 1.0 && t < 100) { a = fadeToward (a, 1.0, inStep, outStep); ++t; }
            expectNear (a, 1.0, 0.0, "undimming arrives at exactly 1");
            expectTrue (t == int (std::ceil ((1.0 - dim) / inStep - 1.0e-9)),
                        "brightening back takes the IN-step");

            a = dim; t = 0;
            while (a > 0.0 && t < 100) { a = fadeToward (a, 0.0, inStep, outStep); ++t; }
            expectNear (a, 0.0, 0.0, "a dimmed band still fades all the way out");
            expectTrue (t == int (std::ceil (dim / outStep - 1.0e-9)),
                        "and takes only the distance it had left");
        }

        {
            double hiA = 1.0, loA = 0.0;
            for (int t = 0; t < 1000; ++t)
            {
                hiA = fadeToward (hiA, 1.0, inStep, outStep);
                loA = fadeToward (loA, 0.0, inStep, outStep);
            }
            expectNear (hiA, 1.0, 0.0, "held wanted saturates at exactly 1");
            expectNear (loA, 0.0, 0.0, "held unwanted saturates at exactly 0");
        }

        {
            const double nan = std::numeric_limits<double>::quiet_NaN();
            const double inf = std::numeric_limits<double>::infinity();
            expectTrue (std::isfinite (fadeToward (nan, 1.0, inStep, outStep)),
                        "a NaN alpha does not propagate (wanted)");
            expectNear (fadeToward (nan, 0.0, inStep, outStep), 0.0, 0.0,
                        "a NaN alpha resolves to invisible");
            expectNear (fadeToward (nan, 1.0, inStep, outStep), inStep, 1e-15,
                        "a NaN alpha restarts from nothing");
            expectNear (fadeToward (2.0, 0.0, inStep, outStep), 1.0 - outStep, 1e-15,
                        "an over-range alpha is clamped before it is stepped");
            expectNear (fadeToward (-1.0, 1.0, inStep, outStep), inStep, 1e-15,
                        "an under-range alpha is clamped before it is stepped");
            expectNear (fadeToward (0.5, 1.0, nan, nan), 0.0, 0.0,
                        "a NaN step lands on invisible, not on NaN");
            expectNear (fadeToward (0.5, 1.0, inf, outStep), 1.0, 0.0,
                        "an infinite in-step is just an instant fade");
            expectNear (fadeToward (0.5, 0.0, inStep, inf), 0.0, 0.0,
                        "an infinite out-step is just an instant fade");
        }
    }

    {
        expectNear (bandNumberFontPx (1), 9.0, 0.0,
                    "single-digit band labels are 9 px");
        for (int n = 1; n <= 9; ++n)
            expectNear (bandNumberFontPx (n), bandNumberFontPx (1), 0.0,
                        "every single-digit band gets the same size");

        expectTrue (bandNumberDigits (1)   == 1, "1 is one digit");
        expectTrue (bandNumberDigits (9)   == 1, "9 is one digit");
        expectTrue (bandNumberDigits (10)  == 2, "10 is two digits");
        expectTrue (bandNumberDigits (12)  == 2, "12 is two digits");
        expectTrue (bandNumberDigits (99)  == 2, "99 is two digits");
        expectTrue (bandNumberDigits (100) == 3, "100 is three digits");

        for (int n = 1; n < 120; ++n)
            expectTrue (bandNumberFontPx (n + 1) <= bandNumberFontPx (n)
                            || bandNumberDigits (n + 1) == bandNumberDigits (n),
                        "font size never grows when the digit count does");

        for (int n = 1; n <= 12; ++n)
            expectTrue (bandNumberFits (n, 6.0),
                        "band " + std::to_string (n) + " fits the resting dot");

        for (int n = 1; n <= 12; ++n)
            expectTrue (bandNumberFits (n, 7.5),
                        "band " + std::to_string (n) + " fits the hot dot");

        {
            const double oldFont  = 11.0;
            const double oldWidth = 2.0 * kDigitAdvanceFraction * oldFont;
            const double chord    = 2.0 * glyphHalfChordPx (7.5, kDigitCapFraction * oldFont);
            expectTrue (oldWidth > chord,
                        "two digits overflow the highlighted dot at 1.5 times its radius");
        }

        expectNear (glyphHalfChordPx (6.0, 100.0), 0.0, 0.0,
                    "an over-tall cap gives a zero chord, not a NaN");
        expectNear (glyphHalfChordPx (6.0, 0.0), 6.0, 1e-12,
                    "a zero cap gives the full radius");
    }

    {
        using rookeq::curve::ModeVisibility;
        auto expectVis = [&] (int mode, int placement, ModeVisibility want, const char* tag)
        {
            expectTrue (bandModeVisibility (mode, placement) == want, tag);
        };

        expectVis (0, 0, ModeVisibility::active, "LR mode, stereo band: active");
        expectVis (0, 1, ModeVisibility::hidden, "LR mode, mid band: hidden, not dimmed");
        expectVis (0, 2, ModeVisibility::hidden, "LR mode, side band: hidden, not dimmed");

        expectVis (1, 0, ModeVisibility::hidden, "Mid mode, stereo band: hidden");
        expectVis (1, 1, ModeVisibility::active, "Mid mode, mid band: active");
        expectVis (1, 2, ModeVisibility::dimmed, "Mid mode, side band: dimmed");

        expectVis (2, 0, ModeVisibility::hidden, "Side mode, stereo band: hidden");
        expectVis (2, 1, ModeVisibility::dimmed, "Side mode, mid band: dimmed");
        expectVis (2, 2, ModeVisibility::active, "Side mode, side band: active");
    }

    {
        using rookeq::curve::CurveTier;
        auto expectTier = [&] (int mode, int group, CurveTier want, const char* tag)
        {
            expectTrue (curveTierFor (mode, group) == want, tag);
        };

        expectTier (0, 0, CurveTier::active, "LR mode: LR curve active");
        expectTier (0, 1, CurveTier::medium, "LR mode: Mid curve medium");
        expectTier (0, 2, CurveTier::dark,   "LR mode: Side curve dark");

        expectTier (1, 0, CurveTier::dark,   "Mid mode: LR curve dark");
        expectTier (1, 1, CurveTier::active, "Mid mode: Mid curve active");
        expectTier (1, 2, CurveTier::medium, "Mid mode: Side curve medium");

        expectTier (2, 0, CurveTier::dark,   "Side mode: LR curve dark");
        expectTier (2, 1, CurveTier::medium, "Side mode: Mid curve medium");
        expectTier (2, 2, CurveTier::active, "Side mode: Side curve active");

        auto expectOrder = [&] (int mode, int b, int m, int t, const char* tag)
        {
            int order[3];
            curveDrawOrder (mode, order);
            expectTrue (order[0] == b && order[1] == m && order[2] == t, tag);
        };
        expectOrder (0, 2, 1, 0, "LR active: default order unchanged (Side, Mid, LR)");
        expectOrder (1, 2, 0, 1, "Mid active: promoted to top (Side, LR, Mid)");
        expectOrder (2, 1, 0, 2, "Side active: promoted to top (Mid, LR, Side)");

        for (int bad : { -1, 3, 7, -2147483647 })
        {
            for (int g = 0; g < 3; ++g)
                expectTier (bad, g, curveTierFor (0, g), "an out-of-range mode reads as LR");
            expectOrder (bad, 2, 1, 0, "an out-of-range mode draws in LR order");
        }
    }

    {
        using rookeq::curve::DynRangeArrow;
        expectTrue (dynRangeArrowFor (false, 12.0)  == DynRangeArrow::none, "dynamics off -> no arrow regardless of range");
        expectTrue (dynRangeArrowFor (false, -12.0) == DynRangeArrow::none, "dynamics off -> no arrow, negative range too");
        expectTrue (dynRangeArrowFor (true, 0.0)    == DynRangeArrow::none, "dynamics on but range exactly 0 -> no arrow");
        expectTrue (dynRangeArrowFor (true, 0.001)  == DynRangeArrow::up,   "dynamics on, a hair positive -> up");
        expectTrue (dynRangeArrowFor (true, -0.001) == DynRangeArrow::down, "dynamics on, a hair negative -> down");
        expectTrue (dynRangeArrowFor (true, 30.0)   == DynRangeArrow::up,   "dynamics on, large positive -> up");
        expectTrue (dynRangeArrowFor (true, -30.0)  == DynRangeArrow::down, "dynamics on, large negative -> down");
    }

    {
        using rookeq::curve::wheelMovesQ;
        using rookeq::curve::wheelNudgeNormalised;
        using rookeq::curve::kWheelNotchNormalised;
        using rookeq::Shape;

        for (Shape sh : { Shape::bell, Shape::lowShelf, Shape::highShelf,
                          Shape::tiltShelf, Shape::notch, Shape::bandPass,
                          Shape::lowCut, Shape::highCut })
            expectTrue (wheelMovesQ (sh) == ! rookeq::shapeUsesSlope (sh),
                        std::string ("wheel drives Q iff the shape has no slope, shape ")
                            + std::to_string (int (sh)));

        expectTrue (! wheelMovesQ (Shape::lowCut),  "lowCut wheel is the slope, not Q");
        expectTrue (! wheelMovesQ (Shape::highCut), "highCut wheel is the slope, not Q");
        expectTrue (wheelMovesQ (Shape::bell),      "bell wheel is Q");
        expectTrue (wheelMovesQ (Shape::notch),     "notch wheel is Q");
        expectTrue (wheelMovesQ (Shape::bandPass),  "bandPass wheel is Q");

        for (int i = 1; i < 32; ++i)
        {
            const double at = double (i) / 32.0;
            expectNear (wheelNudgeNormalised (at, true) - at, kWheelNotchNormalised,
                        1e-12, "one notch up is exactly one notch, at " + std::to_string (at));
            expectNear (at - wheelNudgeNormalised (at, false), kWheelNotchNormalised,
                        1e-12, "one notch down is exactly one notch, at " + std::to_string (at));
        }

        for (int i = 2; i < 30; ++i)
        {
            const double at = double (i) / 32.0;
            expectNear (wheelNudgeNormalised (wheelNudgeNormalised (at, true), false),
                        at, 1e-12, "up then down is a round trip, at " + std::to_string (at));
        }

        expectNear (wheelNudgeNormalised (1.0, true),   1.0, 0.0, "at the top, up stays at the top");
        expectNear (wheelNudgeNormalised (0.0, false),  0.0, 0.0, "at the bottom, down stays at the bottom");
        expectNear (wheelNudgeNormalised (0.99, true),  1.0, 0.0, "near the top, up lands ON the top");
        expectNear (wheelNudgeNormalised (0.01, false), 0.0, 0.0, "near the bottom, down lands ON the bottom");

        for (int i = 0; i <= 64; ++i)
        {
            const double at = double (i) / 64.0;
            expectTrue (wheelNudgeNormalised (at, true)  >= at, "up never goes down");
            expectTrue (wheelNudgeNormalised (at, false) <= at, "down never goes up");
        }

        expectTrue (kWheelNotchNormalised > 1.0 / 128.0 && kWheelNotchNormalised < 1.0 / 8.0,
                    "a wheel notch crosses the range in between 8 and 128 steps");
    }

    std::printf ("\n%d checks, %d failures\n", checks, failures);
    std::printf ("%s\n", failures == 0 ? "ALL CURVE MAP CHECKS PASSED"
                                       : "CURVE MAP CHECKS FAILED");
    return failures == 0 ? 0 : 1;
}
