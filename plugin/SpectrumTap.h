#pragma once

#include <atomic>
#include <cmath>
#include <cstdint>

namespace rookeq
{
struct SpectrumTap
{
    static constexpr int kCapacity = 32768;
    static constexpr int kMask     = kCapacity - 1;

    static constexpr int kPublishChunk = 4096;
    static_assert ((kPublishChunk & (kPublishChunk - 1)) == 0, "a power of two");
    static_assert (kCapacity - kPublishChunk >= 8192, "room for the largest analysis block");

    void push (const float* const* channels, int numChannels, int numSamples) noexcept
    {
        if (numChannels <= 0 || numSamples <= 0)
            return;

        const std::uint64_t w = writePos.load (std::memory_order_relaxed);
        for (int i = 0; i < numSamples; ++i)
        {
            // Publish before reusing slots so a large host block cannot overwrite an unread frame undetected.
            if ((i & (kPublishChunk - 1)) == 0)
            {
                if (i > 0)
                    writePos.store (w + std::uint64_t (i), std::memory_order_release);
                std::atomic_thread_fence (std::memory_order_release);
            }

            const float l = channels[0][i];
            const float r = numChannels >= 2 ? channels[1][i] : l;
            const auto slot = (w + std::uint64_t (i)) & kMask;
            left[slot].store (std::isfinite (l) ? l : 0.0f, std::memory_order_relaxed);
            right[slot].store (std::isfinite (r) ? r : 0.0f, std::memory_order_relaxed);
        }

        writePos.store (w + std::uint64_t (numSamples), std::memory_order_release);
    }

    bool readLatest (float* dstLeft, float* dstRight, int numSamples) const noexcept
    {
        if (numSamples <= 0 || numSamples > kCapacity - kPublishChunk)
            return false;

        const std::uint64_t w = writePos.load (std::memory_order_acquire);
        if (w < std::uint64_t (numSamples))
            return false;

        const std::uint64_t start = w - std::uint64_t (numSamples);
        for (int i = 0; i < numSamples; ++i)
        {
            const auto slot = (start + std::uint64_t (i)) & kMask;
            dstLeft[i] = left[slot].load (std::memory_order_relaxed);
            dstRight[i] = right[slot].load (std::memory_order_relaxed);
        }

        // Keep the copy before this recheck. The writer may be kPublishChunk samples ahead.
        std::atomic_thread_fence (std::memory_order_acquire);
        const std::uint64_t after = writePos.load (std::memory_order_relaxed);
        return after - start <= std::uint64_t (kCapacity - kPublishChunk);
    }

    bool hasData() const noexcept
    {
        return writePos.load (std::memory_order_relaxed) > 0;
    }

    std::uint64_t writePosition() const noexcept
    {
        return writePos.load (std::memory_order_relaxed);
    }

private:
    std::atomic<float> left[kCapacity] {};
    std::atomic<float> right[kCapacity] {};
    std::atomic<std::uint64_t> writePos { 0 };
};
}
