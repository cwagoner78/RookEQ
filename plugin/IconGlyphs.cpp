#include "plugin/IconGlyphs.h"

namespace rookeq
{
    namespace
    {
        juce::Path powerGlyph()
        {
            juce::Path p;
            p.addCentredArc (12.0f, 13.0f, 7.0f, 7.0f, 0.0f,
                             juce::degreesToRadians (35.0f), juce::degreesToRadians (325.0f), true);
            p.startNewSubPath (12.0f, 4.0f);
            p.lineTo (12.0f, 12.0f);
            return p;
        }

        juce::Path analyzerGlyph()
        {
            juce::Path p;
            p.startNewSubPath (5.0f, 19.0f);  p.lineTo (5.0f, 12.0f);
            p.startNewSubPath (10.0f, 19.0f); p.lineTo (10.0f, 6.0f);
            p.startNewSubPath (15.0f, 19.0f); p.lineTo (15.0f, 14.0f);
            p.startNewSubPath (19.0f, 19.0f); p.lineTo (19.0f, 9.0f);
            return p;
        }

        juce::Path resetGlyph()
        {
            juce::Path p;
            p.addCentredArc (12.0f, 13.0f, 8.0f, 8.0f, 0.0f,
                             juce::degreesToRadians (250.5f), juce::degreesToRadians (-45.0f), true);
            p.lineTo (2.22f, 11.22f);
            p.startNewSubPath (2.22f, 5.89f);
            p.lineTo (2.22f, 11.22f);
            p.lineTo (7.56f, 11.22f);
            return p;
        }

        juce::Path trayGlyph()
        {
            juce::Path p;
            p.startNewSubPath (5.0f, 14.5f);
            p.lineTo (5.0f, 19.0f);
            p.lineTo (19.0f, 19.0f);
            p.lineTo (19.0f, 14.5f);

            p.startNewSubPath (12.0f, 4.0f);
            p.lineTo (12.0f, 14.0f);
            p.startNewSubPath (7.8f, 9.8f);
            p.lineTo (12.0f, 14.0f);
            p.lineTo (16.2f, 9.8f);
            return p;
        }

        juce::Path undoGlyph()
        {
            juce::Path p;
            p.startNewSubPath (4.0f, 10.0f);
            p.lineTo (9.0f, 5.0f);
            p.startNewSubPath (4.0f, 10.0f);
            p.lineTo (9.0f, 15.0f);
            p.startNewSubPath (4.0f, 10.0f);
            p.lineTo (13.0f, 10.0f);
            p.cubicTo (18.0f, 10.0f, 20.0f, 13.0f, 20.0f, 19.0f);
            return p;
        }

        juce::Path redoGlyph()
        {
            auto p = undoGlyph();
            p.applyTransform (juce::AffineTransform::scale (-1.0f, 1.0f).translated (24.0f, 0.0f));
            return p;
        }

        juce::Path arrowRightGlyph()
        {
            juce::Path p;
            p.startNewSubPath (4.0f, 12.0f);
            p.lineTo (20.0f, 12.0f);
            p.startNewSubPath (14.0f, 6.0f);
            p.lineTo (20.0f, 12.0f);
            p.lineTo (14.0f, 18.0f);
            return p;
        }

        juce::Path settingsGlyph()
        {
            juce::Path p;
            p.addEllipse (8.5f, 8.5f, 7.0f, 7.0f);
            for (int i = 0; i < 8; ++i)
            {
                const float angle = juce::MathConstants<float>::twoPi * float (i) / 8.0f;
                const auto radial = juce::Point<float> (std::cos (angle), std::sin (angle));
                p.startNewSubPath (juce::Point<float> (12.0f, 12.0f) + radial * 6.0f);
                p.lineTo (juce::Point<float> (12.0f, 12.0f) + radial * 9.0f);
            }
            return p;
        }
    }

    namespace
    {
        juce::Path headphonesGlyph()
        {
            juce::Path p;
            p.startNewSubPath (5.0f, 17.0f);
            p.lineTo (5.0f, 12.0f);
            p.addCentredArc (12.0f, 12.0f, 7.0f, 7.0f, 0.0f,
                             juce::degreesToRadians (-90.0f), juce::degreesToRadians (90.0f), false);
            p.lineTo (19.0f, 17.0f);
            p.addRectangle (5.0f, 14.0f, 2.5f, 6.0f);
            p.addRectangle (16.5f, 14.0f, 2.5f, 6.0f);
            return p;
        }
    }

    juce::Path dynamicsEchoLayer (int layer) noexcept
    {
        struct Dip { float x0, x1, y, depth, x2, x3; };
        static constexpr Dip dips[3] = { { 2.0f, 8.0f, 6.0f, 6.0f, 16.0f, 22.0f },
                                         { 4.0f, 8.5f, 11.0f, 6.0f, 15.5f, 20.0f },
                                         { 6.0f, 9.0f, 16.0f, 6.0f, 15.0f, 18.0f } };
        const Dip& d = dips[juce::jlimit (0, 2, layer)];
        juce::Path p;
        p.startNewSubPath (d.x0, d.y);
        p.lineTo (d.x1, d.y);
        p.quadraticTo (12.0f, d.y + d.depth, d.x2, d.y);
        p.lineTo (d.x3, d.y);
        return p;
    }

    juce::Path iconGlyph (Icon icon) noexcept
    {
        switch (icon)
        {
            case Icon::power:      return powerGlyph();
            case Icon::analyzer:   return analyzerGlyph();
            case Icon::reset:      return resetGlyph();
            case Icon::savePreset: return trayGlyph();
            case Icon::listen:     return headphonesGlyph();
            case Icon::undo:       return undoGlyph();
            case Icon::redo:       return redoGlyph();
            case Icon::arrowLeft:
            {
                auto p = arrowRightGlyph();
                p.applyTransform (juce::AffineTransform::scale (-1.0f, 1.0f).translated (24.0f, 0.0f));
                return p;
            }
            case Icon::arrowRight: return arrowRightGlyph();
            case Icon::settings:   return settingsGlyph();
        }
        jassertfalse;
        return {};
    }
}
