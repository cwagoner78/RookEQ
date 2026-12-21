#include "plugin/Theme.h"

#include <atomic>

namespace rookeq
{
    namespace
    {
        Theme consoleTheme (const char* name, juce::uint32 background, juce::uint32 accent,
                            std::array<juce::Colour, 3> placement)
        {
            const juce::Colour base (background), colour (accent);
            return {
                name, base, base, base.brighter (0.22f),
                base.darker (0.18f), base.darker (0.12f), base.brighter (0.13f),
                juce::Colour (0xffc7cbd0), juce::Colour (0xffa2a8ad), colour, colour,
                juce::Colour (0xffc0c8d0).withAlpha (0.075f),
                juce::Colour (0xffc0c8d0).withAlpha (0.09f),
                juce::Colour (0xffc0c8d0).withAlpha (0.18f),
                juce::Colour (0xffaeb5bb), base,
                placement, juce::Colour (0xffc4c6cb), juce::Colour (0xffaeb3bd),
                base, base, base, 140.0f
            };
        }

        const Theme kGauge = consoleTheme ("Gauge", 0xff15181c, kBrandRedArgb,
            { juce::Colour (0xff9aa8b5), juce::Colour (kBrandRedArgb), juce::Colour (0xff8993a5) });
        const Theme kThemeDusk = consoleTheme ("Dusk", 0xff14131e, 0xffb56af0,
            { juce::Colour (0xffaaa3b5), juce::Colour (0xffb56af0), juce::Colour (0xffd8a0d9) });
        const Theme kThemeAbyss = consoleTheme ("Abyss", 0xff101a20, 0xff26c6ee,
            { juce::Colour (0xff99aeb8), juce::Colour (0xff26c6ee), juce::Colour (0xff8fb6ff) });
        const Theme kThemeEmber = consoleTheme ("Ember", 0xff1b1717, 0xffef614c,
            { juce::Colour (0xffb1a5a0), juce::Colour (0xffef614c), juce::Colour (0xffe6b58c) });
        const Theme kThemeTide = consoleTheme ("Tide", 0xff101c1a, 0xff22d6a5,
            { juce::Colour (0xff98b1aa), juce::Colour (0xff22d6a5), juce::Colour (0xff9fd7d5) });

        const Theme* const kThemes[kNumThemes] = { &kGauge, &kThemeDusk, &kThemeAbyss, &kThemeEmber, &kThemeTide };
        std::atomic<int> gCurrent { 0 };
    }

    int clampThemeId (int id) noexcept { return id >= 0 && id < kNumThemes ? id : 0; }

    const Theme& themeById (int id) noexcept { return *kThemes[clampThemeId (id)]; }

    const char* themeName (int id) noexcept { return themeById (id).name; }

    int themeIdForName (const juce::String& name) noexcept
    {
        for (int i = 0; i < kNumThemes; ++i)
            if (name == kThemes[i]->name)
                return i;
        return 0;
    }

    void setCurrentTheme (int id) noexcept { gCurrent.store (clampThemeId (id), std::memory_order_relaxed); }

    const Theme& currentTheme() noexcept
    {
        return themeById (gCurrent.load (std::memory_order_relaxed));
    }
}
