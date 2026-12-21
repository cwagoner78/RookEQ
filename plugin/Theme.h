#pragma once

#include <array>
#include <juce_graphics/juce_graphics.h>

namespace rookeq
{
    enum class ThemeId
    {
        gauge = 0,
        dusk,
        abyss,
        ember,
        tide
    };

    inline constexpr int kNumThemes = 5;
    inline constexpr juce::uint32 kBrandRedArgb = 0xffc32c2c;

    struct Theme
    {
        const char* name;

        juce::Colour windowBg;
        juce::Colour panelBg;
        juce::Colour panelBorder;
        juce::Colour wellBg;
        juce::Colour stripBg;
        juce::Colour border;
        juce::Colour text;
        juce::Colour textDim;
        juce::Colour accent;
        juce::Colour onAccent;

        juce::Colour gridFaint;
        juce::Colour gridFreq;
        juce::Colour gridStrong;
        juce::Colour gridLabel;

        juce::Colour cardBg;

        // Indexed by Stereo, Mid, Side.
        std::array<juce::Colour, 3> placement;

        juce::Colour liveDynamics;

        juce::Colour bandGlow;

        juce::Colour fieldFrom, fieldMid, fieldTo;
        float fieldAngleDeg;
    };

    const Theme& currentTheme() noexcept;
    const Theme& themeById (int id) noexcept;
    const char* themeName (int id) noexcept;
    int themeIdForName (const juce::String& name) noexcept;
    int clampThemeId (int id) noexcept;
    void setCurrentTheme (int id) noexcept;
}
