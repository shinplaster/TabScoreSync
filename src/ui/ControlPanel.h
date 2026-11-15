// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <functional>

#include <juce_gui_basics/juce_gui_basics.h>

namespace tss::ui
{

/**
 * Buttons and inputs: open a score, set the anchor (two ways), expand repeats, follow.
 *
 * None of the buttons or toggles takes keyboard focus. The bar number field has to, while the user
 * types; it gives the focus away again on Return, Escape and Apply. Because a click on a
 * non-focusable component does not move the focus, every button and toggle releases the focus in its
 * onClick, and a click on the blank part of the panel does the same (NFR-8).
 *
 * The panel owns no state: the editor sets the values and reacts to the callbacks.
 */
class ControlPanel final : public juce::Component
{
public:
    ControlPanel();

    std::function<void()> onOpenRequested;
    /** The user asked to load the score named by a restored network path. */
    std::function<void()> onLoadFromNetwork;
    std::function<void()> onSetCurrentBarAsOne;
    /** Called with the DAW bar number the user typed. */
    std::function<void(int)> onApplyBarNumber;
    std::function<void(bool)> onExpandRepeatsChanged;
    std::function<void(bool)> onFollowChanged;

    /** Programmatic updates; they never call the callbacks. */
    void setExpandRepeats(bool enabled);
    void setFollow(bool enabled);
    /** Sets the number field unless the user is editing it right now. */
    void setBarNumberText(const juce::String& text);
    /** Shows or hides the "Load from network" button. */
    void setNetworkLoadVisible(bool visible);
    /** A short message about the last action (e.g. "Score bar 1 = DAW bar 5"). */
    void setFeedback(const juce::String& text, bool isError);

    void resized() override;
    void mouseDown(const juce::MouseEvent& event) override;

private:
    void applyBarNumber();

    juce::TextButton openButton{"Open .gp..."};
    juce::TextButton setCurrentBarButton{"Set current DAW bar as bar 1"};
    juce::TextButton loadNetworkButton{"Load from network"};
    juce::Label barNumberLabel;
    juce::TextEditor barNumberField;
    juce::TextButton applyButton{"Apply"};
    juce::ToggleButton expandRepeatsToggle{"Expand repeats"};
    juce::ToggleButton followToggle{"Follow"};
    juce::Label feedbackLabel;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ControlPanel)
};

} // namespace tss::ui
