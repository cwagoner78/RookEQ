#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <vector>

namespace rookeq
{
class PhaseSwitch
{
    static constexpr int releaseRatio = 3;

    struct Frame
    {
        float direct, linear;
    };

    struct Levels
    {
        double left = 0, right = 0, product = 0;

        void add (float a, float b) noexcept
        {
            left += double (a) * a;
            right += double (b) * b;
            product += double (a) * b;
        }

        float correlation() const noexcept
        {
            if (std::min (left, right) < 1e-12 || std::max (left, right) > 9 * std::min (left, right))
                return 1;
            return float (std::clamp (product / std::sqrt (left * right), -1.0, 1.0));
        }
    };

public:
    explicit PhaseSwitch (double rate)
        : attack (std::max (2, int (0.012 * rate))), length (attack * releaseRatio), recent (size_t (attack * 2)) {}

    int historyLength() const noexcept { return int (recent.size()); }
    bool isDirect() const noexcept { return position == 0; }
    bool settled (bool linear) const noexcept { return position == (linear ? length : 0); }

    void reset (bool linear) noexcept
    {
        std::fill (recent.begin(), recent.end(), Frame {});
        cursor = 0;
        pending = 0;
        position = linear ? length : 0;
    }

    float process (float direct, float linear, bool target) noexcept
    {
        if (target)
            pending = 0;
        const bool releasing = position == length && ! target;
        if (position == 0 && target)
            prepare (cursor);
        else if (releasing && pending == historyLength())
        {
            prepare ((cursor + attack) % recent.size());
            pending = 0;
        }
        else if (releasing)
            ++pending;

        recent[cursor] = { direct, linear };
        if (++cursor == recent.size())
            cursor = 0;

        if (pending > 0)
            return linear;
        position = std::clamp (position + (target ? releaseRatio : -1), 0, length);
        if (position == 0)
            return direct;
        if (position == length)
            return linear;

        const float f = float (position) / float (length);
        const float w = f * f * (3 - 2 * f);
        if (similarity >= -0.5f)
        {
            const float power = 1 - 2 * w * (1 - w) * (1 - similarity);
            return ((1 - w) * direct + w * linear) / std::sqrt (power);
        }

        const float angle = std::numbers::pi_v<float> * w;
        const float difference = (direct - linear) * 0.5f;
        const float rotation = std::sin (angle) * sign;
        const float y = (direct + linear) * 0.5f + difference * std::cos (angle) + rotation * quadrature (difference);
        return y / std::sqrt (1 + rotation * overlap);
    }

private:
    float quadrature (float x) noexcept
    {
        const float y = pole * x + state;
        state = pole * y - x;
        return y;
    }

    void prepare (size_t startIndex) noexcept
    {
        Levels paths;
        double older = 0, previous = 0, cross = 0, power = 0;
        int count = 0;
        size_t i = startIndex;
        do
        {
            const auto& frame = recent[i];
            paths.add (frame.direct, frame.linear);
            const double diff = double (frame.direct) - frame.linear;
            if (count++ >= 2)
            {
                cross += (diff + older) * previous;
                power += 2 * previous * previous;
            }
            older = previous;
            previous = diff;
            if (++i == recent.size())
                i = 0;
        }
        while (i != cursor);
        similarity = paths.correlation();
        if (similarity >= -0.5f)
            return;

        const double cosine = power > 0 ? std::clamp (cross / power, -1.0, 1.0) : 0;
        const double hi = std::sqrt (1 - cosine), lo = std::sqrt (1 + cosine);
        pole = float (std::clamp ((lo - hi) / (lo + hi), -0.9999, 0.9999));
        state = {};
        double product = 0;
        i = startIndex;
        do
        {
            const auto& frame = recent[i];
            const auto middle = quadrature ((frame.direct - frame.linear) * 0.5f);
            product += (double (frame.direct) + frame.linear) * middle;
            if (++i == recent.size())
                i = 0;
        }
        while (i != cursor);
        overlap = float (2 * product / (paths.left + paths.right));
        sign = overlap < -0.05f ? -1.0f : 1.0f;
    }

    const int attack, length;
    std::vector<Frame> recent;
    size_t cursor = 0;
    int position = 0, pending = 0;
    float pole = 0, sign = 1, similarity = 1, overlap = 0;
    float state = 0;
};
}
