// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "ui/ControlPanel.h"

#include "ui/DisplayModel.h"

#include "core/text/ParseInteger.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <string_view>

namespace tss::ui
{

namespace
{

constexpr int kRowHeight = ControlPanel::kRowHeight;
constexpr int kGap = 8;
constexpr int kMaxBarDigits = 7;
constexpr int kScrollRadioGroup = 4711;

/** Ends keyboard focus anywhere in the editor so that the host gets its shortcuts back. */
void releaseKeyboardFocus()
{
    juce::Component::unfocusAllComponents();
}

} // namespace

ControlPanel::ControlPanel()
{
    makeNonFocusable(*this);

    for (juce::Component* component :
         {static_cast<juce::Component*>(&openButton), static_cast<juce::Component*>(&setCurrentBarButton),
          static_cast<juce::Component*>(&loadNetworkButton), static_cast<juce::Component*>(&applyButton),
          static_cast<juce::Component*>(&expandRepeatsToggle), static_cast<juce::Component*>(&followToggle),
          static_cast<juce::Component*>(&barNumberLabel), static_cast<juce::Component*>(&feedbackLabel),
          static_cast<juce::Component*>(&scrollLabel), static_cast<juce::Component*>(&pageScrollButton),
          static_cast<juce::Component*>(&smoothScrollButton), static_cast<juce::Component*>(&backToCursorButton),
          static_cast<juce::Component*>(&infoButton)})
    {
        makeNonFocusable(*component);
        addAndMakeVisible(*component);
    }

    barNumberLabel.setText("Score bar 1 = DAW bar", juce::dontSendNotification);
    barNumberLabel.setColour(juce::Label::textColourId, juce::Colour(0xffc8c8d0));
    barNumberLabel.setInterceptsMouseClicks(false, false);

    scrollLabel.setText("Auto-scroll", juce::dontSendNotification);
    scrollLabel.setColour(juce::Label::textColourId, juce::Colour(0xffc8c8d0));
    scrollLabel.setInterceptsMouseClicks(false, false);

    // Page and Smooth behave like radio buttons (plain buttons: no combo box, whose pop-up menu would
    // take the keyboard focus).
    for (auto* button : {&pageScrollButton, &smoothScrollButton})
    {
        button->setRadioGroupId(kScrollRadioGroup);
        button->setClickingTogglesState(true);
        button->setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff3d6fb5));
    }
    pageScrollButton.setConnectedEdges(juce::Button::ConnectedOnRight);
    smoothScrollButton.setConnectedEdges(juce::Button::ConnectedOnLeft);
    pageScrollButton.setToggleState(true, juce::dontSendNotification);
    pageScrollButton.setTooltip("Jump so that the cursor's line is at the top when it reaches the bottom");
    smoothScrollButton.setTooltip("Keep the cursor's line near the middle of the view");

    infoButton.setClickingTogglesState(true);
    infoButton.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff3d6fb5));
    infoButton.setTooltip("Show or hide the diagnostics");

    backToCursorButton.setVisible(false);
    backToCursorButton.setTooltip("Scroll back to the cursor and follow it again");

    feedbackLabel.setInterceptsMouseClicks(false, false);
    feedbackLabel.setColour(juce::Label::textColourId, toneColour(Tone::Neutral));

    // The one component that needs the keyboard: it takes focus when clicked and releases it again.
    barNumberField.setWantsKeyboardFocus(true);
    barNumberField.setMouseClickGrabsKeyboardFocus(true);
    barNumberField.setMultiLine(false);
    barNumberField.setInputRestrictions(kMaxBarDigits, "-0123456789");
    barNumberField.setSelectAllWhenFocused(true);
    barNumberField.setText("1", false);
    barNumberField.onReturnKey = [this] { applyBarNumber(); };
    barNumberField.onEscapeKey = [this] { barNumberField.giveAwayKeyboardFocus(); };
    addAndMakeVisible(barNumberField);

    loadNetworkButton.setVisible(false);
    loadNetworkButton.setTooltip("Opens the score file that the saved project points to, on a network location");

    openButton.onClick = [this]
    {
        releaseKeyboardFocus();
        if (onOpenRequested)
            onOpenRequested();
    };
    setCurrentBarButton.onClick = [this]
    {
        releaseKeyboardFocus();
        if (onSetCurrentBarAsOne)
            onSetCurrentBarAsOne();
    };
    loadNetworkButton.onClick = [this]
    {
        releaseKeyboardFocus();
        if (onLoadFromNetwork)
            onLoadFromNetwork();
    };
    applyButton.onClick = [this] { applyBarNumber(); };
    expandRepeatsToggle.onClick = [this]
    {
        releaseKeyboardFocus();
        if (onExpandRepeatsChanged)
            onExpandRepeatsChanged(expandRepeatsToggle.getToggleState());
    };
    followToggle.onClick = [this]
    {
        releaseKeyboardFocus();
        if (onFollowChanged)
            onFollowChanged(followToggle.getToggleState());
    };
    pageScrollButton.onClick = [this]
    {
        releaseKeyboardFocus();
        if (pageScrollButton.getToggleState() && onScrollModeChanged)
            onScrollModeChanged(core::AutoScrollMode::Page);
    };
    smoothScrollButton.onClick = [this]
    {
        releaseKeyboardFocus();
        if (smoothScrollButton.getToggleState() && onScrollModeChanged)
            onScrollModeChanged(core::AutoScrollMode::Smooth);
    };
    backToCursorButton.onClick = [this]
    {
        releaseKeyboardFocus();
        if (onBackToCursor)
            onBackToCursor();
    };
    infoButton.onClick = [this]
    {
        releaseKeyboardFocus();
        if (onInfoToggled)
            onInfoToggled(infoButton.getToggleState());
    };
}

void ControlPanel::applyBarNumber()
{
    const auto text = barNumberField.getText().trim();
    barNumberField.giveAwayKeyboardFocus();

    if (text.isEmpty())
    {
        setFeedback("Enter a DAW bar number.", true);
        return;
    }

    // Strict whole-number parse: "5-3", "1e3" and a lone "-" are refused (String::getIntValue
    // accepts garbage prefixes and overflows for -2147483648, which is undefined behaviour).
    const auto value = core::parseDecimalInteger(std::string_view(text.toRawUTF8(), text.getNumBytesAsUTF8()), 16);
    if (!value)
    {
        setFeedback("Enter a whole number, e.g. 5 or -2.", true);
        return;
    }
    if (onApplyBarNumber)
    {
        constexpr std::int64_t kLimit = std::numeric_limits<int>::max();
        onApplyBarNumber(static_cast<int>(std::clamp<std::int64_t>(*value, -kLimit, kLimit)));
    }
}

void ControlPanel::setNetworkLoadVisible(bool visible)
{
    if (loadNetworkButton.isVisible() != visible)
    {
        loadNetworkButton.setVisible(visible);
        resized();
    }
}

void ControlPanel::mouseDown(const juce::MouseEvent&)
{
    // A click on the blank part of the panel ends editing of the bar number field.
    releaseKeyboardFocus();
}

void ControlPanel::setExpandRepeats(bool enabled)
{
    expandRepeatsToggle.setToggleState(enabled, juce::dontSendNotification);
}

void ControlPanel::setFollow(bool enabled)
{
    followToggle.setToggleState(enabled, juce::dontSendNotification);
}

void ControlPanel::setScrollMode(core::AutoScrollMode mode)
{
    (mode == core::AutoScrollMode::Page ? pageScrollButton : smoothScrollButton)
        .setToggleState(true, juce::dontSendNotification);
}

void ControlPanel::setBackToCursorVisible(bool visible)
{
    backToCursorButton.setVisible(visible);
}

void ControlPanel::setInfoShown(bool shown)
{
    infoButton.setToggleState(shown, juce::dontSendNotification);
}

void ControlPanel::setBarNumberText(const juce::String& text)
{
    if (!barNumberField.hasKeyboardFocus(false) && barNumberField.getText() != text)
        barNumberField.setText(text, false);
}

void ControlPanel::setFeedback(const juce::String& text, bool isError)
{
    feedbackLabel.setText(text, juce::dontSendNotification);
    feedbackLabel.setColour(juce::Label::textColourId, toneColour(isError ? Tone::Error : Tone::Neutral));
}

void ControlPanel::resized()
{
    auto area = getLocalBounds();

    // Row 1: file, playback options, auto-scroll, info.
    auto row1 = area.removeFromTop(kRowHeight);
    openButton.setBounds(row1.removeFromLeft(90));
    row1.removeFromLeft(kGap * 2);
    expandRepeatsToggle.setBounds(row1.removeFromLeft(130));
    followToggle.setBounds(row1.removeFromLeft(80));
    row1.removeFromLeft(kGap);
    scrollLabel.setBounds(row1.removeFromLeft(82));
    pageScrollButton.setBounds(row1.removeFromLeft(62));
    smoothScrollButton.setBounds(row1.removeFromLeft(72));
    row1.removeFromLeft(kGap);
    infoButton.setBounds(row1.removeFromRight(70));
    row1.removeFromRight(kGap);
    // The slot of this button stays reserved so that nothing shifts when it appears.
    backToCursorButton.setBounds(row1.removeFromLeft(130));

    // Row 2: anchor, message, network button.
    area.removeFromTop(kRowGap);
    auto row2 = area.removeFromTop(kRowHeight);
    setCurrentBarButton.setBounds(row2.removeFromLeft(250));
    row2.removeFromLeft(kGap);
    barNumberLabel.setBounds(row2.removeFromLeft(150));
    barNumberField.setBounds(row2.removeFromLeft(70));
    row2.removeFromLeft(kGap);
    applyButton.setBounds(row2.removeFromLeft(64));
    row2.removeFromLeft(kGap);
    if (loadNetworkButton.isVisible())
    {
        loadNetworkButton.setBounds(row2.removeFromRight(150));
        row2.removeFromRight(kGap);
    }
    feedbackLabel.setBounds(row2);
}

} // namespace tss::ui
