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

constexpr int kRowHeight = 28;
constexpr int kGap = 8;
constexpr int kMaxBarDigits = 7;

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
          static_cast<juce::Component*>(&barNumberLabel), static_cast<juce::Component*>(&feedbackLabel)})
    {
        makeNonFocusable(*component);
        addAndMakeVisible(*component);
    }

    barNumberLabel.setText("Score bar 1 = DAW bar", juce::dontSendNotification);
    barNumberLabel.setColour(juce::Label::textColourId, juce::Colour(0xffc8c8d0));
    barNumberLabel.setInterceptsMouseClicks(false, false);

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

    auto row1 = area.removeFromTop(kRowHeight);
    openButton.setBounds(row1.removeFromLeft(130));
    row1.removeFromLeft(kGap);
    setCurrentBarButton.setBounds(row1.removeFromLeft(250));
    row1.removeFromLeft(kGap);
    loadNetworkButton.setBounds(row1.removeFromLeft(160));

    area.removeFromTop(kGap);
    auto row2 = area.removeFromTop(kRowHeight);
    barNumberLabel.setBounds(row2.removeFromLeft(160));
    barNumberField.setBounds(row2.removeFromLeft(80));
    row2.removeFromLeft(kGap);
    applyButton.setBounds(row2.removeFromLeft(70));
    row2.removeFromLeft(kGap * 3);
    expandRepeatsToggle.setBounds(row2.removeFromLeft(150));
    followToggle.setBounds(row2.removeFromLeft(100));

    area.removeFromTop(kGap / 2);
    feedbackLabel.setBounds(area.removeFromTop(kRowHeight - 4));
}

} // namespace tss::ui
