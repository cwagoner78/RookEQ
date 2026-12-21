#pragma once

namespace rookeq
{

enum class Shape
{
    bell,
    lowShelf,
    highShelf,
    tiltShelf,
    notch,
    bandPass,
    lowCut,
    highCut,
};

inline bool shapeUsesGain (Shape s) noexcept
{
    switch (s)
    {
        case Shape::bell:
        case Shape::lowShelf:
        case Shape::highShelf:
        case Shape::tiltShelf: return true;
        default:               return false;
    }
}

inline bool shapeUsesQ (Shape) noexcept
{
    return true;
}

inline bool isCutShape (Shape s) noexcept
{
    return s == Shape::lowCut || s == Shape::highCut;
}

inline bool shapeUsesSlope (Shape s) noexcept
{
    return isCutShape (s);
}

enum class Placement
{
    stereo,
    mid,
    side,
};

inline bool placementUsesChannel (Placement p, int channel) noexcept
{
    switch (p)
    {
        case Placement::mid:  return channel == 0;
        case Placement::side: return channel == 1;
        default:              return true;
    }
}

inline constexpr double kDefaultGainDb        = 0.0;
inline constexpr double kDefaultQ             = 1.0;
inline constexpr double kDefaultSlopeDbPerOct = 12.0;

inline constexpr double kDefaultDynThresholdDb = -12.0;
inline constexpr double kDefaultDynAttackMs    = 20.0;
inline constexpr double kDefaultDynReleaseMs   = 40.0;
// Older presets and automation still reference the knee parameter.
inline constexpr double kDefaultDynKneeDb      = 6.0;

struct Band
{
    Shape shape = Shape::bell;
    double frequencyHz = 1000.0;
    double gainDb = kDefaultGainDb;
    double q = kDefaultQ;
    double slopeDbPerOct = kDefaultSlopeDbPerOct;
    Placement placement = Placement::stereo;
    bool enabled = true;

    bool dynOn = false;
    double dynThresholdDb = kDefaultDynThresholdDb;
    double dynAttackMs    = kDefaultDynAttackMs;
    double dynReleaseMs   = kDefaultDynReleaseMs;
    double dynKneeDb      = kDefaultDynKneeDb;
    bool dynExternalSidechain = false;
};

}
