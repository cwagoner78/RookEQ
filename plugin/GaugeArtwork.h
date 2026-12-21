#pragma once

#include <juce_graphics/juce_graphics.h>
#include "plugin/Theme.h"

namespace rookeq::gauge
{
constexpr int kDashboardHeight = 145;

inline juce::Rectangle<int> plotBounds (int width, int height)
{
    constexpr int inset = 8;
    return juce::Rectangle<int>::leftTopRightBottom (
        148, 62 + inset, width - 100 - inset, height - kDashboardHeight - 34);
}

inline juce::Colour material (juce::Colour colour, const Theme& theme)
{
    const auto channel = [] (int value) { return juce::uint8 (juce::jlimit (0, 255, value)); };
    return juce::Colour::fromRGB (channel (int (colour.getRed()) + int (theme.windowBg.getRed()) - 21),
                                  channel (int (colour.getGreen()) + int (theme.windowBg.getGreen()) - 24),
                                  channel (int (colour.getBlue()) + int (theme.windowBg.getBlue()) - 28));
}

inline juce::Image chassis (int width, int height, const Theme& theme)
{
    const auto plot = plotBounds (width, height);
    juce::Image image (juce::Image::RGB, width, height, false);
    juce::Image::BitmapData pixels (image, juce::Image::BitmapData::writeOnly);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
        {
            const float u = float (x) / float (width), v = float (y) / float (height);
            const unsigned hash = (unsigned (x) * 374761393u + unsigned (y) * 668265263u) ^ 0x6a09e667u;
            const float grain = float ((hash ^ (hash >> 13)) & 255u) / 255.0f - 0.5f;
            const float light = 3.5f * std::sin (u * 12.0f + v * 7.0f)
                              + 1.3f * std::sin (u * 29.0f - v * 17.0f);
            float value = 18.0f + light;
            if (y < 63)
                value = 23.5f + 1.5f * std::sin (u * 8.0f) - 4.5f * std::exp (-u * 15.0f);
            else if (y >= height - kDashboardHeight)
            {
                const float t = float (y - height + kDashboardHeight) / float (kDashboardHeight);
                const float centreLight = std::exp (-std::pow ((u - 0.52f) / 0.24f, 2.0f));
                value = 18.0f - 3.0f * t + 8.0f * centreLight * (1.0f - t) + 0.8f * std::cos (u * 9.0f);
            }
            else if (plot.contains (x, y))
            {
                const float gx = float (x - plot.getX()) / float (plot.getWidth());
                const float gy = float (y - plot.getY()) / float (plot.getHeight());
                value = 20.0f + 7.0f * std::pow (std::sin (gx * juce::MathConstants<float>::pi), 0.4f)
                              - 9.0f * gy;
            }
            const auto shade = juce::uint8 (juce::roundToInt (value + grain * 1.4f));
            pixels.setPixelColour (x, y, material (juce::Colour::fromRGB (shade, shade + 3, shade + 6), theme));
        }
    return image;
}

inline void well (juce::Graphics& g, juce::Rectangle<float> bounds, const Theme& theme, bool selected = false)
{
    const auto top = material (juce::Colour (0xff14181b), theme);
    const auto bottom = material (juce::Colour (0xff0d1012), theme);
    juce::ColourGradient surface (selected ? top.interpolatedWith (theme.accent, 0.30f) : top, bounds.getTopLeft(),
                                  selected ? bottom.interpolatedWith (theme.accent, 0.10f) : bottom, bounds.getBottomRight(), false);
    if (selected) surface.addColour (0.45, bottom.interpolatedWith (theme.accent, 0.20f));
    g.setGradientFill (surface);
    g.fillRoundedRectangle (bounds, 3.0f);
    g.setColour (selected ? theme.accent : material (juce::Colour (0xff2b3034), theme));
    g.drawRoundedRectangle (bounds.reduced (0.5f), 3.0f, 0.8f);
    g.setColour (juce::Colours::white.withAlpha (selected ? 0.07f : 0.025f));
    g.drawHorizontalLine (int (bounds.getY() + 1.0f), bounds.getX() + 3.0f, bounds.getRight() - 3.0f);
}

inline juce::Image knobBody (const Theme& theme)
{
    constexpr int size = 256;
    juce::Image image (juce::Image::ARGB, size, size, true);
    juce::Graphics g (image);
    const auto circle = [] (float radius) { return juce::Rectangle<float> (2 * radius, 2 * radius).withCentre ({128.0f, 128.0f}); };
    juce::Path shadow;
    shadow.addEllipse (circle (92));
    juce::DropShadow (juce::Colours::black.withAlpha (0.75f), 15, { 3, 10 }).drawForPath (g, shadow);
    g.setColour (juce::Colour (0xff0b0e10));
    g.fillEllipse (circle (110));
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff454a50), 128, 21,
                                            juce::Colour (0xff181c20), 128, 236, false));
    g.drawEllipse (circle (106), 7.0f);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff646a70), 96, 29,
                                            juce::Colour (0xff15191c), 148, 224, false));
    g.fillEllipse (circle (94));
    g.setColour (juce::Colour (0xff080b0e));
    g.fillEllipse (circle (87));
    juce::ColourGradient face (juce::Colour (0xff25292d), 92, 43,
                               juce::Colour (0xff0e1114), 148, 218, false);
    face.addColour (0.4, juce::Colour (0xff15181c));
    g.setGradientFill (face);
    g.fillEllipse (circle (85));
    g.setColour (juce::Colours::white.withAlpha (0.025f));
    for (float r = 10; r < 80; r += 1.4f) g.drawEllipse (circle (r), 0.4f);
    juce::Image::BitmapData pixels (image, juce::Image::BitmapData::readWrite);
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x)
        {
            const auto colour = pixels.getPixelColour (x, y);
            if (colour.getAlpha() != 0)
                pixels.setPixelColour (x, y, material (colour, theme).withAlpha (colour.getAlpha()));
        }
    return image;
}
}
