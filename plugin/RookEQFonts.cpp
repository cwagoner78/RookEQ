#include "plugin/RookEQFonts.h"

#include "plugin/fonts/ForgedBold.h"

namespace rookeq
{
    FontResources::FontResources()
        : forged (juce::Typeface::createSystemTypefaceFor (kForgedBold, sizeof (kForgedBold)))
    {
        jassert (forged != nullptr);
    }

    juce::Typeface::Ptr displayTypeface()
    {
        juce::SharedResourcePointer<FontResources> resources;
        return resources->forged;
    }

    juce::Typeface::Ptr numericTypeface() { return displayTypeface(); }

    namespace
    {
        juce::Font withEmbedded (float size, const juce::Typeface::Ptr& tf)
        {
            if (tf != nullptr)
                return juce::Font (juce::FontOptions (size).withTypeface (tf));
            return juce::Font (juce::FontOptions (size));
        }
    }

    juce::Font displayFont (float size) { return withEmbedded (size, displayTypeface()); }
    juce::Font numericFont (float size) { return withEmbedded (size, numericTypeface()); }
    juce::Font bodyFont (float size)
    {
       #if JUCE_WINDOWS
        return juce::Font (juce::FontOptions ("Segoe UI", size, juce::Font::plain));
       #else
        return juce::Font (juce::FontOptions (size));
       #endif
    }
}
