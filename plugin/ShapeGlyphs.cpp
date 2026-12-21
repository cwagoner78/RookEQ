#include "plugin/ShapeGlyphs.h"

namespace rookeq
{
    namespace
    {
        juce::Path bellGlyph()
        {
            juce::Path p;
            p.startNewSubPath (2.0f, 17.0f);
            p.lineTo (8.0f, 17.0f);
            p.quadraticTo (12.0f, 6.0f, 16.0f, 17.0f);
            p.lineTo (22.0f, 17.0f);
            return p;
        }

        juce::Path lowShelfGlyph()
        {
            juce::Path p;
            p.startNewSubPath (2.0f, 8.0f);
            p.lineTo (9.0f, 8.0f);
            p.quadraticTo (13.0f, 8.0f, 15.0f, 17.0f);
            p.lineTo (22.0f, 17.0f);
            return p;
        }

        juce::Path highShelfGlyph()
        {
            juce::Path p;
            p.startNewSubPath (2.0f, 17.0f);
            p.lineTo (9.0f, 17.0f);
            p.quadraticTo (11.0f, 17.0f, 15.0f, 8.0f);
            p.lineTo (22.0f, 8.0f);
            return p;
        }

        juce::Path tiltGlyph()
        {
            juce::Path p;
            p.startNewSubPath (2.0f, 18.0f);
            p.lineTo (22.0f, 6.0f);
            return p;
        }

        juce::Path notchGlyph()
        {
            juce::Path p;
            p.startNewSubPath (2.0f, 11.0f);
            p.lineTo (10.0f, 11.0f);
            p.lineTo (12.0f, 19.0f);
            p.lineTo (14.0f, 11.0f);
            p.lineTo (22.0f, 11.0f);
            return p;
        }

        juce::Path bandPassGlyph()
        {
            juce::Path p;
            p.startNewSubPath (2.0f, 17.0f);
            p.lineTo (9.0f, 17.0f);
            p.lineTo (12.0f, 6.0f);
            p.lineTo (15.0f, 17.0f);
            p.lineTo (22.0f, 17.0f);
            return p;
        }

        juce::Path lowCutGlyph()
        {
            juce::Path p;
            p.startNewSubPath (4.0f, 19.0f);
            p.quadraticTo (8.0f, 6.0f, 11.0f, 6.0f);
            p.lineTo (22.0f, 6.0f);
            return p;
        }

        juce::Path highCutGlyph()
        {
            juce::Path p;
            p.startNewSubPath (2.0f, 6.0f);
            p.lineTo (13.0f, 6.0f);
            p.quadraticTo (16.0f, 6.0f, 20.0f, 19.0f);
            return p;
        }
    }

    juce::Path shapeGlyph (Shape s) noexcept
    {
        switch (s)
        {
            case Shape::bell:      return bellGlyph();
            case Shape::lowShelf:  return lowShelfGlyph();
            case Shape::highShelf: return highShelfGlyph();
            case Shape::tiltShelf: return tiltGlyph();
            case Shape::notch:     return notchGlyph();
            case Shape::bandPass:  return bandPassGlyph();
            case Shape::lowCut:    return lowCutGlyph();
            case Shape::highCut:   return highCutGlyph();
        }
        jassertfalse;
        return {};
    }
}
