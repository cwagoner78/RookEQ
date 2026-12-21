#pragma once

#include <juce_graphics/juce_graphics.h>

namespace rookeq
{
    struct FontResources
    {
        FontResources();
        juce::Typeface::Ptr forged;
    };

    juce::Typeface::Ptr displayTypeface();
    juce::Typeface::Ptr numericTypeface();

    // FORGED covers display labels and numeric units only.
    juce::Font displayFont (float size);
    juce::Font numericFont (float size);
    juce::Font bodyFont (float size);
}
