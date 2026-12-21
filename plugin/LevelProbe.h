#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>

namespace rookeq
{
struct LevelProbe
{
    static constexpr int maxChannels = 2;

    void push (const float* const* channels, int numChannels, int numSamples) noexcept
    {
        const int chans = std::min (numChannels, maxChannels);
        for (int ch = 0; ch < chans; ++ch)
        {
            const float* d = channels[ch];
            float pk = 0.0f;
            for (int i = 0; i < numSamples; ++i)
            {
                const float a = std::abs (d[i]);
                if (std::isfinite (a) && a > pk)
                    pk = a;
            }
            bump (ch, pk);
        }
    }

    void bump (int ch, float v) noexcept
    {
        auto& slot = peak[ch];
        float cur = slot.load (std::memory_order_relaxed);
        while (v > cur && ! slot.compare_exchange_weak (cur, v, std::memory_order_relaxed)) {}
    }

    float drain (int ch) noexcept
    {
        return peak[ch].exchange (0.0f, std::memory_order_relaxed);
    }

    void reset() noexcept
    {
        for (auto& p : peak)
            p.store (0.0f, std::memory_order_relaxed);
    }

private:
    std::atomic<float> peak[maxChannels] { { 0.0f }, { 0.0f } };
};
}
