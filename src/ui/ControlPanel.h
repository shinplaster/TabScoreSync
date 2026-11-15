// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/layout/ScrollPolicy.h"

#include <functional>

#include <juce_gui_basics/juce_gui_basics.h>

namespace tss::ui
{

/**
 * The toolbar, two compact rows.
 *  - Row 1: Open, Expand repeats, Follow, the auto-scroll mode (Page / Smooth), Back to cursor (only
 *    while auto-scroll is suspended), and the Info toggle that shows the diagnostics panel.
 *  - Row 2: the sync anchor (button and bar number field), a message about the last action, and the
 *    "Load from network" button (only for a saved score on a network path).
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
    static constexpr int kRowHeight = 28;
    static constexpr int kRowGap = 8;
    static constexpr int kPreferredHeight = 2 * kRowHeight + kRowGap;
    /** The narrowest width at which both rows fit. */
    static constexpr int kMinWidth = 760;

    ControlPanel();

    std::function<void()> onOpenRequested;
    /** The user asked to load the score named by a restored network path. */
    std::function<void()> onLoadFromNetwork;
    std::function<void()> onSetCurrentBarAsOne;
    /** Called with the DAW bar number the user typed. */
    std::function<void(int)> onApplyBarNumber;
    std::function<void(bool)> onExpandRepeatsChanged;
    std::function<void(bool)> onFollowChanged;
    std::function<void(core::AutoScrollMode)> onScrollModeChanged;
    std::function<void()> onBackToCursor;
    std::function<void(bool)> onInfoToggled;

    /** Programmatic updates; they never call the callbacks. */
    void setExpandRepeats(bool enabled);
    void setFollow(bool enabled);
    void setScrollMode(core::AutoScrollMode mode);
    /** Shows the "Back to cursor" button while auto-scroll is suspended. */
    void setBackToCursorVisible(bool visible);
    void setInfoShown(bool shown);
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

    juce::TextButton openButton{"Open..."};
    juce::TextButton setCurrentBarButton{"Set current DAW bar as bar 1"};
    juce::TextButton loadNetworkButton{"Load from network"};
    juce::Label barNumberLabel;
    juce::TextEditor barNumberField;
    juce::TextButton applyButton{"Apply"};
    juce::ToggleButton expandRepeatsToggle{"Expand repeats"};
    juce::ToggleButton followToggle{"Follow"};
    juce::Label scrollLabel;
    juce::TextButton pageScrollButton{"Page"};
    juce::TextButton smoothScrollButton{"Smooth"};
    juce::TextButton backToCursorButton{"Back to cursor"};
    juce::TextButton infoButton{"Info"};
    juce::Label feedbackLabel;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ControlPanel)
};

} // namespace tss::ui
