#include "plugin/RookEQLookAndFeel.h"
#include "plugin/RookEQFonts.h"

namespace rookeq
{
    juce::Slider::SliderLayout RookEQLookAndFeel::getSliderLayout (juce::Slider& slider)
    {
        if (bool (slider.getProperties()["rk_consoleKnob"]))
        {
            juce::Slider::SliderLayout layout;
            const int cx = slider.getWidth() / 2;
            layout.sliderBounds = { cx - 38, 0, 76, 76 };
            layout.textBoxBounds = { cx - 36, 77, 72, 25 };
            return layout;
        }
        if (bool (slider.getProperties()["rk_rail"]))
        {
            juce::Slider::SliderLayout layout;
            layout.sliderBounds = { 0, 7, slider.getWidth(), slider.getHeight() - 37 };
            layout.textBoxBounds = { 0, slider.getHeight() - 25, slider.getWidth(), 23 };
            return layout;
        }
        return LookAndFeel_V4::getSliderLayout (slider);
    }

    void RookEQLookAndFeel::drawLabel (juce::Graphics& g, juce::Label& label)
    {
        auto* slider = dynamic_cast<juce::Slider*> (label.getParentComponent());
        if (slider != nullptr && ! label.isBeingEdited())
        {
            if (! bool (slider->getProperties()["rk_rail"]))
                gauge::well (g, label.getLocalBounds().toFloat(), th());
            g.setColour (th().text.withMultipliedAlpha (slider->isEnabled() ? 1.0f : 0.32f));
            g.setFont (bool (slider->getProperties()["rk_compactDyn"]) ? getLabelFont (label)
                : bodyFont (bool (slider->getProperties()["rk_rail"]) ? 14.0f : 17.0f));
            g.drawText (label.getText(), label.getLocalBounds(), juce::Justification::centred);
            return;
        }
        LookAndFeel_V4::drawLabel (g, label);
    }
    namespace
    {
        constexpr float kCaptionKerning = 0.06f;
    }

    juce::Label* RookEQLookAndFeel::createSliderTextBox (juce::Slider& slider)
    {
        auto* l = LookAndFeel_V4::createSliderTextBox (slider);
        if (bool (slider.getProperties()["rk_compactDyn"]))
            l->setFont (bodyFont (15.0f));
        l->getProperties().set ("rk_numericFont", true);
        l->setTitle (slider.getTitle());
        l->setHasFocusOutline (true);
        return l;
    }

    juce::Font RookEQLookAndFeel::getLabelFont (juce::Label& label)
    {
        return bodyFont (label.getFont().getHeight());
    }

    juce::Font RookEQLookAndFeel::getComboBoxFont (juce::ComboBox&)
    {
        return bodyFont (14.0f);
    }

    juce::Font RookEQLookAndFeel::getTextButtonFont (juce::TextButton& button, int buttonHeight)
    {
        auto font = LookAndFeel_V4::getTextButtonFont (button, buttonHeight);
        if (button.getProperties().contains ("rk_numericFont"))
        {
            if (auto tf = numericTypeface())
                font = juce::Font (juce::FontOptions (tf)).withHeight (font.getHeight());
        }
        else if (button.getProperties().contains ("rk_displayFont"))
        {
            if (auto tf = displayTypeface())
                font = juce::Font (juce::FontOptions (tf)).withHeight (font.getHeight());
        }
        else
        {
            font = font.withExtraKerningFactor (kCaptionKerning);
        }
        return font;
    }

    void RookEQLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                              float sliderPos, float rotaryStartAngle,
                                              float rotaryEndAngle, juce::Slider& slider)
    {
        if (theme == nullptr)
        {
            LookAndFeel_V4::drawRotarySlider (g, x, y, width, height, sliderPos,
                                              rotaryStartAngle, rotaryEndAngle, slider);
            return;
        }

        const auto& t = th();
        auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat();
        const float size = juce::jmin (bounds.getWidth(), bounds.getHeight());
        bounds = bounds.withSizeKeepingCentre (size, size);
        const auto centre = bounds.getCentre();
        const float radius = size * 0.415f;
        const auto parameter = slider.getProperties()["rk_parameter"].toString();
        double position = sliderPos;
        if (parameter == "freq" || parameter == "q")
        {
            const double logarithmic = std::log (slider.getValue() / slider.getMinimum())
                                         / std::log (slider.getMaximum() / slider.getMinimum());
            position = std::pow (juce::jlimit (0.0, 1.0, logarithmic), parameter == "freq" ? 0.604 : 1.78);
        }
        else if (parameter == "gain")
        {
            const double bipolar = slider.getValue() / slider.getMaximum();
            position = 0.5 + 0.5 * std::copysign (std::pow (std::abs (bipolar), 0.65), bipolar);
        }
        const float angle = rotaryStartAngle + float (position) * (rotaryEndAngle - rotaryStartAngle);
        if (bool (slider.getProperties()["rk_consoleKnob"])
            && g.getInternalContext().getPhysicalPixelScaleFactor() <= 1.01f)
            g.drawImageAt (consoleKnobSmall, juce::roundToInt (bounds.getX()), juce::roundToInt (bounds.getY()));
        else
            g.drawImage (consoleKnob, bounds);
        juce::Path track, value;
        track.addCentredArc (centre.x, centre.y, radius, radius, 0, rotaryStartAngle, rotaryEndAngle, true);
        value.addCentredArc (centre.x, centre.y, radius, radius, 0, rotaryStartAngle, angle, true);
        g.setColour (juce::Colour (0xff33393e));
        g.strokePath (track, juce::PathStrokeType (2.2f));
        g.setColour (t.accent.withMultipliedAlpha (slider.isEnabled() ? 1.0f : 0.22f));
        if (parameter != "q") g.strokePath (value, juce::PathStrokeType (2.2f));
        const auto point = [&] (float r) { return juce::Point<float> (centre.x + r * std::sin (angle), centre.y - r * std::cos (angle)); };
        g.drawLine ({ point (size * 0.11f), point (size * 0.34f) }, 1.8f);
    }

    void RookEQLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height,
                                              float sliderPos, float minSliderPos, float maxSliderPos,
                                              const juce::Slider::SliderStyle style, juce::Slider& slider)
    {
        if (theme == nullptr || style != juce::Slider::LinearVertical)
        {
            LookAndFeel_V4::drawLinearSlider (g, x, y, width, height, sliderPos,
                                              minSliderPos, maxSliderPos, style, slider);
            return;
        }

        const auto& t = th();
        if (bool (slider.getProperties()["rk_rail"]))
        {
            const juce::Rectangle<float> cap (float (x + 3), sliderPos - 5.5f, 32.0f, 11.0f);
            const bool active = slider.isMouseOverOrDragging() || slider.hasKeyboardFocus (true);
            g.setColour (juce::Colours::black.withAlpha (0.65f));
            g.fillRoundedRectangle (cap.translated (0.0f, 2.0f).expanded (1.0f, 0.5f), 2.0f);

            juce::ColourGradient face (juce::Colour (0xff747c83), cap.getTopLeft(),
                                      juce::Colour (0xff30363b), cap.getBottomLeft(), false);
            face.addColour (0.20, juce::Colour (0xff535b62));
            face.addColour (0.65, juce::Colour (0xff40474d));
            g.setGradientFill (face);
            g.fillRoundedRectangle (cap, 1.5f);
            g.setColour (juce::Colour (0xff0b0e11));
            g.drawRoundedRectangle (cap, 1.5f, 1.0f);
            g.setColour (juce::Colour (active ? 0xffc0c8ce : 0xff969fa6));
            g.drawLine (cap.getX() + 2.0f, cap.getY() + 1.0f,
                        cap.getRight() - 2.0f, cap.getY() + 1.0f, 0.8f);
            g.setColour (juce::Colour (0xff1a2025));
            g.drawLine (cap.getX() + 3.0f, sliderPos, cap.getRight() - 3.0f, sliderPos, 1.2f);
            g.setColour (t.accent);
            g.drawLine (cap.getX() + 3.0f, sliderPos + 1.0f,
                        cap.getRight() - 3.0f, sliderPos + 1.0f, 0.7f);
            return;
        }
        const float cx = float (x) + float (width) * 0.5f;
        const float trackW = 2.0f;
        juce::Rectangle<float> track (cx - trackW * 0.5f, float (y), trackW, float (height));

        g.setColour (t.panelBg);
        g.fillRoundedRectangle (track, 1.0f);

        const float unityProp = (float) slider.valueToProportionOfLength (0.0);
        const float unityY = juce::jmap (unityProp, 0.0f, 1.0f, maxSliderPos, minSliderPos);
        g.setColour (t.textDim.withAlpha (0.55f));
        g.drawLine (track.getX() - 2.5f, unityY, track.getRight() + 2.5f, unityY, 1.0f);

        const float capW = juce::jmin (float (width) - 4.0f, 26.0f);
        const float capH = 11.0f;
        juce::Rectangle<float> cap (cx - capW * 0.5f, sliderPos - capH * 0.5f, capW, capH);

        g.setColour (t.wellBg.brighter (0.10f));
        g.fillRoundedRectangle (cap, 1.0f);
        g.setColour (t.border);
        g.drawRoundedRectangle (cap, 1.0f, 1.0f);
        g.setColour (t.accent);
        g.drawLine (cap.getX() + 3.0f, cap.getCentreY(), cap.getRight() - 3.0f, cap.getCentreY(), 1.0f);
    }

    void RookEQLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button,
                                                  const juce::Colour& backgroundColour,
                                                  bool isMouseOverButton, bool isButtonDown)
    {
        if (theme == nullptr)
        {
            LookAndFeel_V4::drawButtonBackground (g, button, backgroundColour,
                                                  isMouseOverButton, isButtonDown);
            return;
        }

        auto bounds = button.getLocalBounds().toFloat().reduced (0.5f);
        gauge::well (g, bounds, th(), button.isEnabled() && button.getToggleState());
        if (isMouseOverButton && button.isEnabled())
        {
            g.setColour (juce::Colours::white.withAlpha (isButtonDown ? 0.08f : 0.035f));
            g.fillRoundedRectangle (bounds, 3.0f);
        }
    }

    void RookEQLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool isButtonDown,
                                          int, int, int, int, juce::ComboBox& box)
    {
        if (theme == nullptr)
        {
            LookAndFeel_V4::drawComboBox (g, width, height, isButtonDown, 0, 0, 0, 0, box);
            return;
        }

        auto bounds = juce::Rectangle<int> (0, 0, width, height).toFloat().reduced (0.5f);
        gauge::well (g, bounds, th());
        juce::Path arrow;
        arrow.startNewSubPath (float (width - 16), float (height) * 0.5f - 2);
        arrow.lineTo (float (width - 12), float (height) * 0.5f + 2);
        arrow.lineTo (float (width - 8), float (height) * 0.5f - 2);
        g.setColour (th().text.withMultipliedAlpha (box.isEnabled() ? 0.85f : 0.2f));
        g.strokePath (arrow, juce::PathStrokeType (1.0f));
    }
}
namespace
{
class ThemedAlert final : public juce::AlertWindow
{
public:
    ThemedAlert (const juce::String& title, const juce::String& message, juce::MessageBoxIconType icon,
                juce::Component* associated, const rookeq::Theme& theme)
        : AlertWindow (title, message, icon, associated)
    {
        style.setTheme (theme);
        setLookAndFeel (&style);
    }
    ~ThemedAlert() override { setLookAndFeel (nullptr); }
private:
    rookeq::RookEQLookAndFeel style;
};
}

juce::AlertWindow* rookeq::RookEQLookAndFeel::createAlertWindow (
    const juce::String& title, const juce::String& message,
    const juce::String& first, const juce::String& second, const juce::String& third,
    juce::MessageBoxIconType icon, int buttons, juce::Component* associated)
{
    auto* alert = new ThemedAlert (title, message, icon, associated, th());
    alert->addButton (first, buttons == 1 ? 0 : 1, juce::KeyPress (juce::KeyPress::returnKey));
    if (buttons >= 2) alert->addButton (second, buttons == 2 ? 0 : 2);
    if (buttons >= 3) alert->addButton (third, 0);
    return alert;
}

juce::Font rookeq::RookEQLookAndFeel::getAlertWindowTitleFont() { return bodyFont (18.0f).boldened(); }
juce::Font rookeq::RookEQLookAndFeel::getAlertWindowMessageFont() { return bodyFont (15.0f); }
