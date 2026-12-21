#pragma once

#include <algorithm>
#include <cmath>

#include "dsp/Band.h"

namespace rookeq::curve
{
constexpr double kMinF = 20.0;
constexpr double kMaxF = 20000.0;

inline double logSpan() noexcept { return std::log (kMaxF / kMinF); }

constexpr double kAxisWarp = 0.15;
constexpr double kGaugeAxisWarp = 0.06;

inline double axisFraction (double f, double warp) noexcept
{
    const double lg = std::log (f / kMinF) / logSpan();
    if (! (warp > 0.0) || f <= kMinF || f >= kMaxF)
        return lg;

    const double linear = (f - kMinF) / (kMaxF - kMinF);
    return (1.0 - warp) * lg + warp * linear;
}

inline double fToX (double f, double x0, double width, double warp) noexcept
{
    return x0 + axisFraction (f, warp) * width;
}

inline double xToF (double x, double x0, double width, double warp) noexcept
{
    const double t = width > 0.0 ? (x - x0) / width : 0.0;
    if (! (warp > 0.0) || t <= 0.0 || t >= 1.0)
        return kMinF * std::exp (t * logSpan());

    // Invert the blended axis with Newton steps bounded by a bisection bracket.
    const double span = logSpan();
    const double den = kMaxF - kMinF;
    double lo = 0.0, hi = 1.0, z = t;
    for (int it = 0; it < 40; ++it)
    {
        const double expZ = std::exp (z * span);
        const double gz = (1.0 - warp) * z + warp * (kMinF * (expZ - 1.0)) / den - t;
        if (gz > 0.0) hi = z; else lo = z;
        if (std::abs (gz) < 1e-14 || hi - lo < 1e-15)
            break;

        const double dg = (1.0 - warp) + warp * kMinF * span * expZ / den;
        double next = dg > 0.0 ? z - gz / dg : 0.5 * (lo + hi);
        if (! (next > lo && next < hi))
            next = 0.5 * (lo + hi);
        z = next;
    }
    return kMinF * std::exp (z * span);
}

constexpr double kZeroDbBottomWeight = 2.0;

inline double dbToY (double db, double y0, double height, double rangeDb,
                     double bottomWeight = kZeroDbBottomWeight) noexcept
{
    if (! (rangeDb > 0.0))
        return y0 + height / (1.0 + bottomWeight);
    const double u = db / rangeDb;
    const double t = (1.0 - u) / ((1.0 - u) + bottomWeight * (1.0 + u));
    return y0 + t * height;
}

inline double yToDb (double y, double y0, double height, double rangeDb,
                     double bottomWeight = kZeroDbBottomWeight) noexcept
{
    if (! (height > 0.0))
        return 0.0;
    const double t = (y - y0) / height;
    const double oneMinusT = 1.0 - t;
    const double u = (oneMinusT - t * bottomWeight)
                    / (oneMinusT + t * bottomWeight);
    return u * rangeDb;
}

inline double nodeGainScale (Shape s) noexcept
{
    switch (s)
    {
        case Shape::bell:      return 1.0;
        case Shape::lowShelf:
        case Shape::highShelf:
        case Shape::tiltShelf: return 2.0;
        default:               return 0.0;
    }
}

inline double gainDbToNodeDb (Shape s, double gainDb) noexcept
{
    const double k = nodeGainScale (s);
    return k > 0.0 ? gainDb / k : 0.0;
}

inline double nodeDbToGainDb (Shape s, double nodeDb) noexcept
{
    return nodeDb * nodeGainScale (s);
}

inline constexpr double kCutCornerDb = -3.0102999566398120;

inline double cutQToCornerDb (double q) noexcept
{
    return 20.0 * std::log10 (q > 0.0 ? q : 1e-12) + kCutCornerDb;
}

inline double cutCornerDbToQ (double db) noexcept
{
    return std::pow (10.0, (db - kCutCornerDb) / 20.0);
}

inline double nodeDbFor (const Band& b) noexcept
{
    if (isCutShape (b.shape))
        return cutQToCornerDb (b.q);
    return gainDbToNodeDb (b.shape, b.gainDb);
}

constexpr double kRegionHpMaxF        = 30.0;
constexpr double kRegionLowShelfMaxF  = 100.0;
constexpr double kRegionBellMaxF      = 10000.0;
constexpr double kRegionHighShelfMaxF = 18000.0;

inline Shape regionShape (double f) noexcept
{
    if (f < kRegionHpMaxF)        return Shape::lowCut;
    if (f < kRegionLowShelfMaxF)  return Shape::lowShelf;
    if (f < kRegionBellMaxF)      return Shape::bell;
    if (f < kRegionHighShelfMaxF) return Shape::highShelf;
    return Shape::highCut;
}

constexpr double kYZoneTopFraction    = 0.06;   // Band Pass
constexpr double kYZoneBottomFraction = 0.15;   // Notch

enum class YZone { top, middle, bottom };

inline YZone yZoneFor (double y, double y0, double height) noexcept
{
    if (! (height > 0.0))
        return YZone::middle;

    const double t = (y - y0) / height;
    if (t < kYZoneTopFraction)          return YZone::top;
    if (t > 1.0 - kYZoneBottomFraction) return YZone::bottom;
    return YZone::middle;
}

inline Shape newBandShape (double f, double y, double y0, double height) noexcept
{
    const Shape s = regionShape (f);
    if (s != Shape::bell)
        return s;

    switch (yZoneFor (y, y0, height))
    {
        case YZone::top:    return Shape::bandPass;
        case YZone::bottom: return Shape::notch;
        default:            return Shape::bell;
    }
}

inline Band newBandAt (double f, double y,
                       double y0, double height, double rangeDb,
                       double gainMinDb, double gainMaxDb,
                       double bottomWeight = kZeroDbBottomWeight) noexcept
{
    Band b;
    b.enabled     = true;
    b.frequencyHz = std::min (kMaxF, std::max (kMinF, f));
    b.shape       = newBandShape (b.frequencyHz, y, y0, height);

    if (shapeUsesGain (b.shape))
    {
        const double wanted = nodeDbToGainDb (b.shape, yToDb (y, y0, height, rangeDb, bottomWeight));
        b.gainDb = std::min (gainMaxDb, std::max (gainMinDb, wanted));
    }

    return b;
}

inline bool nodeVerticalWritesQ (Shape s) noexcept
{
    return isCutShape (s);
}

inline constexpr double kWheelNotchNormalised = 1.0 / 32.0;

inline double wheelNudgeNormalised (double current, bool up) noexcept
{
    const double next = current + (up ? kWheelNotchNormalised : -kWheelNotchNormalised);
    return next < 0.0 ? 0.0 : (next > 1.0 ? 1.0 : next);
}

inline bool wheelMovesQ (Shape s) noexcept
{
    return ! shapeUsesSlope (s);
}

inline int glyphSide (double nodeX, double reach, double panelX, double panelWidth) noexcept
{
    auto fits = [&] (double x) { return x >= panelX && x < panelX + panelWidth; };
    return ! fits (nodeX + reach) && fits (nodeX - reach) ? -1 : 1;
}

struct TagPos { double x, y; };
inline TagPos tagPosition (double hx, double hy, double tagW, double tagH,
                           double px, double py, double pw, double ph,
                           double gap) noexcept
{
    const double left  = hx - gap - tagW;
    const double right = hx + gap;
    const double above = hy - gap - tagH;
    const double below = hy + gap;

    const double ys[2] = { above, below };
    const double xs[2] = { right, left };

    for (double y : ys)
        for (double x : xs)
            if (x >= px && x + tagW <= px + pw && y >= py && y + tagH <= py + ph)
                return { x, y };

    const double x = std::max (px, std::min (xs[0], px + pw - tagW));
    const double y = std::max (py, std::min (ys[0], py + ph - tagH));
    return { x, y };
}

constexpr double kAnalyzerPanelW = 220.0;
constexpr double kAnalyzerPanelH = 194.0;

constexpr double kGlyphOctaves = 3.0;    // either side of the centre frequency
constexpr double kGlyphRangeDb = 15.0;
constexpr double kGlyphGainDb  = 12.0;
constexpr double kGlyphQ       = 0.70;

inline Band glyphBandFor (Shape s) noexcept
{
    Band b;
    b.enabled       = true;
    b.shape         = s;
    b.frequencyHz   = 1000.0;
    b.q             = kGlyphQ;
    b.slopeDbPerOct = kDefaultSlopeDbPerOct;
    b.gainDb        = shapeUsesGain (s) ? kGlyphGainDb : 0.0;
    return b;
}

struct GlyphRange { double lo, hi; };

inline GlyphRange glyphRangeFor (double sampledLo, double sampledHi) noexcept
{
    return { std::min (sampledLo, 0.0), std::max (sampledHi, 0.0) };
}

constexpr double kHandleHitRadiusPx = 14.0;
constexpr double kNoCreateRadiusPx  = 45.0;

constexpr double kTagGapPx = 22.0;
static_assert (kTagGapPx > kHandleHitRadiusPx, "The tag must leave its node clickable");

inline bool clickMayCreate (double nearestNodePx) noexcept
{
    return nearestNodePx >= kNoCreateRadiusPx;
}

enum class ModeVisibility { active, dimmed, hidden };

inline ModeVisibility bandModeVisibility (int activeMode, int placement) noexcept
{
    if (placement == activeMode)
        return ModeVisibility::active;
    if (activeMode != 0 && placement != 0)
        return ModeVisibility::dimmed;
    return ModeVisibility::hidden;
}

enum class CurveTier { active, medium, dark };

inline CurveTier curveTierFor (int activeMode, int placementGroup) noexcept
{
    // Clamp restored state before indexing the placement palette.
    if (activeMode < 0 || activeMode > 2)
        activeMode = 0;

    if (placementGroup == activeMode)
        return CurveTier::active;

    static constexpr int kMediumPartner[3] = { 1, 2, 1 };
    return placementGroup == kMediumPartner[activeMode] ? CurveTier::medium : CurveTier::dark;
}

inline void curveDrawOrder (int activeMode, int order[3]) noexcept
{
    if (activeMode < 0 || activeMode > 2)
        activeMode = 0;
    static constexpr int kDefaultBottomToTop[3] = { 2, 1, 0 };   // Side, Mid, LR
    int w = 0;
    for (int g : kDefaultBottomToTop)
        if (g != activeMode)
            order[w++] = g;
    order[2] = activeMode;
}

enum class DynRangeArrow { none, up, down };

inline DynRangeArrow dynRangeArrowFor (bool dynOn, double ceilingGainDb) noexcept
{
    if (! dynOn || ceilingGainDb == 0.0)
        return DynRangeArrow::none;
    return ceilingGainDb > 0.0 ? DynRangeArrow::up : DynRangeArrow::down;
}

constexpr double kMeterFloorDb = -60.0;

inline float meterDivisions (float db) noexcept
{
    const float attenuation = -std::clamp (db, float (kMeterFloorDb), 0.0f);
    if (attenuation <= 24.0f)
        return attenuation / 6.0f;
    if (attenuation <= 36.0f)
        return 4.0f + (attenuation - 24.0f) / 12.0f;
    return 5.0f + (attenuation - 36.0f) / 24.0f;
}

constexpr double kManualRangeLadder[] = { 30.0, 12.0, 6.0, 3.0, 18.0 };
constexpr int kNumManualRanges = int (sizeof (kManualRangeLadder)
                                       / sizeof (kManualRangeLadder[0]));

static_assert (kNumManualRanges == 5
                   && kManualRangeLadder[0] == 30.0 && kManualRangeLadder[1] == 12.0
                   && kManualRangeLadder[2] == 6.0 && kManualRangeLadder[3] == 3.0
                   && kManualRangeLadder[4] == 18.0,
               "Keep saved zoom indices stable by appending 18 dB");

constexpr double kFadeInSeconds  = 0.10;
constexpr double kFadeOutSeconds = 0.15;

constexpr double kChromeHoverPx = 30.0;

constexpr double kTagFadeInSeconds  = 0.35;
constexpr double kTagFadeOutSeconds = 0.45;

inline double fadeStepPerTick (double seconds, double timerHz) noexcept
{
    const double ticks = std::max (1.0, std::floor (seconds * timerHz + 0.5));
    return 1.0 / ticks;
}

inline double fadeToward (double alpha, double target, double inStep, double outStep) noexcept
{
    if (! (alpha > 0.0))  alpha  = 0.0;
    if (alpha > 1.0)      alpha  = 1.0;
    if (! (target > 0.0)) target = 0.0;
    if (target > 1.0)     target = 1.0;

    if (alpha == target)
        return target;

    const bool rising = target > alpha;
    const double step = rising ? inStep : outStep;
    const double next = alpha + (rising ? step : -step);

    constexpr double kArrive = 1.0e-3;
    if (rising ? (next > target - kArrive * step)
               : (next < target + kArrive * step))
        return target;

    return std::min (1.0, std::max (0.0, next));
}

constexpr double kBandNumberFont1Px = 9.0;
constexpr double kBandNumberFont2Px = 7.5;

inline int bandNumberDigits (int displayedNumber) noexcept
{
    return displayedNumber >= 100 ? 3 : (displayedNumber >= 10 ? 2 : 1);
}

inline double bandNumberFontPx (int displayedNumber) noexcept
{
    return bandNumberDigits (displayedNumber) >= 2 ? kBandNumberFont2Px
                                                   : kBandNumberFont1Px;
}
}
