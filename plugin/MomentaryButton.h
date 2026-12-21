#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>

namespace rookeq
{
template <typename Base>
class MomentaryButton : public Base
{
public:
    using Base::Base;
    std::function<void (bool)> onKeyboardHold;

    bool keyPressed (const juce::KeyPress& key) override
    {
        if (key.isKeyCode (juce::KeyPress::escapeKey) && held)
        {
            releaseKeyboardHold();
            return true;
        }
        if (! this->isEnabled() || (key.getModifiers().isAnyModifierKeyDown())
            || (! key.isKeyCode (juce::KeyPress::spaceKey) && ! key.isKeyCode (juce::KeyPress::returnKey)))
            return false;
        heldKey = key.getKeyCode();
        setHeld (true);
        return true;
    }

    bool keyStateChanged (bool) override
    {
        const bool wasHeld = held;
        if (heldKey != 0 && ! juce::KeyPress::isKeyCurrentlyDown (heldKey))
            releaseKeyboardHold();
        return wasHeld;
    }

    void focusLost (juce::Component::FocusChangeType type) override
    {
        releaseKeyboardHold();
        Base::focusLost (type);
    }

    void enablementChanged() override
    {
        if (! this->isEnabled()) releaseKeyboardHold();
        Base::enablementChanged();
    }

    void visibilityChanged() override
    {
        if (! this->isShowing()) releaseKeyboardHold();
        Base::visibilityChanged();
    }

    void releaseKeyboardHold()
    {
        heldKey = 0;
        setHeld (false);
    }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        struct Handler final : juce::AccessibilityHandler
        {
            explicit Handler (MomentaryButton& b)
                : AccessibilityHandler (b, juce::AccessibilityRole::button,
                    juce::AccessibilityActions().addAction (juce::AccessibilityActionType::press, [&b]
                    {
                        if (b.isEnabled()) b.setHeld (! b.held);
                    })), button (b) {}

            juce::String getHelp() const override
            { return button.getTooltip() + " Activate to start or stop; leaving the control stops listening."; }

            juce::AccessibleState getCurrentState() const override
            {
                auto state = AccessibilityHandler::getCurrentState().withCheckable();
                return button.held || button.getToggleState() ? state.withChecked() : state;
            }

            MomentaryButton& button;
        };
        return std::make_unique<Handler> (*this);
    }

private:
    void setHeld (bool next)
    {
        if (held == next) return;
        held = next;
        if (onKeyboardHold) onKeyboardHold (held);
    }

    bool held = false;
    int heldKey = 0;
};
}
