#pragma once

#include <juce_graphics/juce_graphics.h>

namespace rookeq
{
    enum class Icon
    {
        power,
        analyzer,
        reset,
        savePreset,
        listen,
        undo,
        redo,
        arrowLeft,
        arrowRight,
        settings
    };

    juce::Path iconGlyph (Icon) noexcept;

    inline constexpr float kDynamicsEchoAlpha[3] = { 1.0f, 0.55f, 0.30f };
    juce::Path dynamicsEchoLayer (int layer) noexcept;
}
