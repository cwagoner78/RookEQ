#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "plugin/Theme.h"
#include "plugin/GaugeArtwork.h"
#include "plugin/RookEQFonts.h"

namespace rookeq
{
    inline constexpr float kChromeCornerRadius = 3.0f;

    class RookEQLookAndFeel : public juce::LookAndFeel_V4
    {
    public:
        std::unique_ptr<juce::FocusOutline> createFocusOutlineForComponent (juce::Component&) override
        {
            struct Outline final : juce::FocusOutline::OutlineWindowProperties
            {
                explicit Outline (juce::Colour c) : colour (c) {}
                juce::Rectangle<int> getOutlineBounds (juce::Component& c) override
                { return c.getScreenBounds().expanded (1); }
                void drawOutline (juce::Graphics& g, int width, int height) override
                {
                    g.setColour (colour);
                    g.drawRoundedRectangle (juce::Rectangle<float> (float (width), float (height)).reduced (1.0f),
                                             3.0f, 2.0f);
                }
                juce::Colour colour;
            };
            return std::make_unique<juce::FocusOutline> (std::make_unique<Outline> (th().text));
        }

        void setTheme (const Theme& t)
        {
            if (theme == &t) return;
            theme = &t;
            setColour (juce::PopupMenu::backgroundColourId, t.wellBg);
            setColour (juce::PopupMenu::textColourId, t.text);
            setColour (juce::PopupMenu::headerTextColourId, t.textDim);
            setColour (juce::PopupMenu::highlightedBackgroundColourId, t.wellBg.interpolatedWith (t.accent, 0.25f));
            setColour (juce::PopupMenu::highlightedTextColourId, t.text);
            setColour (juce::TextEditor::backgroundColourId, t.wellBg);
            setColour (juce::TextEditor::textColourId, t.text);
            setColour (juce::TextEditor::outlineColourId, t.border);
            setColour (juce::TextEditor::focusedOutlineColourId, t.accent);
            setColour (juce::TextEditor::highlightColourId, t.accent.withAlpha (0.3f));
            setColour (juce::TextEditor::highlightedTextColourId, t.text);
            setColour (juce::CaretComponent::caretColourId, t.accent);
            setColour (juce::AlertWindow::backgroundColourId, t.wellBg);
            setColour (juce::AlertWindow::textColourId, t.text);
            setColour (juce::AlertWindow::outlineColourId, t.border);
            setColour (juce::TextButton::textColourOffId, t.text);
            setColour (juce::Slider::textBoxTextColourId, t.text);
            setColour (juce::Slider::textBoxBackgroundColourId, t.wellBg);
            setColour (juce::Slider::textBoxOutlineColourId, t.border);
            setColour (juce::Slider::textBoxHighlightColourId, t.accent.withAlpha (0.3f));
            consoleKnob = gauge::knobBody (t);
            consoleKnobSmall = consoleKnob.rescaled (76, 76, juce::Graphics::highResamplingQuality);
        }
        const Theme& palette() const noexcept { return th(); }
        void drawLabel (juce::Graphics&, juce::Label&) override;
        juce::Slider::SliderLayout getSliderLayout (juce::Slider&) override;

        void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                               float sliderPosProportional, float rotaryStartAngle,
                               float rotaryEndAngle, juce::Slider& slider) override;

        void drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height,
                               float sliderPos, float minSliderPos, float maxSliderPos,
                               const juce::Slider::SliderStyle style, juce::Slider& slider) override;

        void drawButtonBackground (juce::Graphics& g, juce::Button& button,
                                   const juce::Colour& backgroundColour,
                                   bool isMouseOverButton, bool isButtonDown) override;

        void drawComboBox (juce::Graphics& g, int width, int height, bool isButtonDown,
                           int buttonX, int buttonY, int buttonW, int buttonH,
                           juce::ComboBox& box) override;

        juce::Label* createSliderTextBox (juce::Slider& slider) override;

        juce::Font getLabelFont (juce::Label& label) override;

        juce::Font getComboBoxFont (juce::ComboBox& box) override;

        juce::Font getTextButtonFont (juce::TextButton& button, int buttonHeight) override;
        juce::Font getAlertWindowTitleFont() override;
        juce::Font getAlertWindowMessageFont() override;
        juce::AlertWindow* createAlertWindow (const juce::String&, const juce::String&,
            const juce::String&, const juce::String&, const juce::String&,
            juce::MessageBoxIconType, int, juce::Component*) override;

    private:
        juce::SharedResourcePointer<FontResources> fonts;
        juce::Image consoleKnob;
        juce::Image consoleKnobSmall;
        const Theme* theme = nullptr;
        const Theme& th() const noexcept { return *theme; }
    };
}
