#pragma once

#include <cmath>
#include <ios>
#include <locale>
#include <sstream>
#include <string>

namespace rookeq::format
{
inline std::string fixed (double v, int decimals)
{
    std::ostringstream o;
    o.imbue (std::locale::classic());
    o << std::fixed;
    o.precision (decimals);
    o << v;
    return o.str();
}

inline int frequencyDecimals (double hz) noexcept
{
    return hz >= 10000.0 ? 0
         : hz >=  1000.0 ? 1
         : hz >=   100.0 ? 2
                         : 3;
}

inline std::string frequency (double hz)
{
    if (! std::isfinite (hz))
        return "-";

    const double f = hz > 0.0 ? hz : 0.0;

    // Rounding can cross a decade. Recount digits to keep the display at five.
    int d = frequencyDecimals (f);
    const double scale = std::pow (10.0, double (d));
    const double r = std::round (f * scale) / scale;
    d = frequencyDecimals (r);

    return d == 0 ? std::to_string ((long long) std::llround (r))
                  : fixed (r, d);
}

inline std::string decibels (double db)
{
    if (! std::isfinite (db))
        return "-";

    const double r = std::round (db * 10.0) / 10.0;
    return fixed (r == 0.0 ? 0.0 : r, 1);
}

inline std::string signedDecibels (double db)
{
    const auto text = decibels (db);
    if (text == "-")
        return text;
    return text != "0.0" && ! text.empty() && text.front() != '-' ? "+" + text : text;
}

inline std::string q (double v)
{
    if (! std::isfinite (v))
        return "-";

    const int d = std::abs (v) < 1.0 ? 3 : 2;
    const double scale = std::pow (10.0, double (d));
    const double r = std::round (v * scale) / scale;
    return fixed (r == 0.0 ? 0.0 : r, std::abs (r) < 1.0 ? 3 : 2);
}

inline int millisecondsDecimals (double ms) noexcept
{
    return ms >= 100.0 ? 0
         : ms >=  10.0 ? 1
                       : 2;
}

inline std::string milliseconds (double ms)
{
    if (! std::isfinite (ms))
        return "-";

    const double m = ms > 0.0 ? ms : 0.0;

    int d = millisecondsDecimals (m);
    const double scale = std::pow (10.0, double (d));
    const double r = std::round (m * scale) / scale;
    d = millisecondsDecimals (r);

    return d == 0 ? std::to_string ((long long) std::llround (r))
                  : fixed (r, d);
}
}
