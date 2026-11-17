// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "ui/ControlPanel.h"

#include "ui/DisplayModel.h"

#include "core/layout/ViewZoom.h"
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
constexpr int kGap = ControlPanel::kGap;
constexpr int kMaxBarDigits = 7;
constexpr int kScrollRadioGroup = 4711;

// Items of the zoom list and the track menu carry these ids (a PopupMenu id must not be 0).
constexpr int kMenuIdBase = 1;

/** Ends keyboard focus anywhere in the editor so that the host gets its shortcuts back. */
void releaseKeyboardFocus()
{
    juce::Component::unfocusAllComponents();
}

} // namespace

// ------------------------------------------------------------------------------------------------
// DropDownButton
// ------------------------------------------------------------------------------------------------

DropDownButton::DropDownButton(const ScoreFonts& fontsToUse)
    : juce::TextButton()
    , fonts(fontsToUse)
{
}

void DropDownButton::paintButton(juce::Graphics& g, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown)
{
    auto& laf = getLookAndFeel();
    laf.drawButtonBackground(g, *this,
                             findColour(getToggleState() ? juce::TextButton::buttonOnColourId
                                                         : juce::TextButton::buttonColourId),
                             shouldDrawButtonAsHighlighted, shouldDrawButtonAsDown);

    constexpr int kArrowWidth = 18;
    const auto bounds = getLocalBounds();
    const float alpha = isEnabled() ? 1.0f : 0.5f;
    g.setColour(findColour(getToggleState() ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId)
                    .withMultipliedAlpha(alpha));

    // One line, shaped once and cut with an ellipsis (drawFittedText would try several sizes and wrap).
    g.setFont(fonts.regular(13.0f));
    g.drawText(getButtonText(), bounds.withTrimmedLeft(8).withTrimmedRight(kArrowWidth), juce::Justification::centredLeft,
               true);

    // The arrow of a drop-down.
    const float cx = static_cast<float>(bounds.getRight() - kArrowWidth / 2 - 2);
    const float cy = static_cast<float>(bounds.getCentreY());
    juce::Path arrow;
    arrow.addTriangle(cx - 4.0f, cy - 2.0f, cx + 4.0f, cy - 2.0f, cx, cy + 3.0f);
    g.fillPath(arrow);
}

// ------------------------------------------------------------------------------------------------
// ControlPanel
// ------------------------------------------------------------------------------------------------

ControlPanel::ControlPanel(const ScoreFonts& fonts)
    : trackButton(fonts)
{
    makeNonFocusable(*this);

    for (juce::Component* component :
         {static_cast<juce::Component*>(&openButton), static_cast<juce::Component*>(&trackButton),
          static_cast<juce::Component*>(&zoomOutButton), static_cast<juce::Component*>(&zoomValueButton),
          static_cast<juce::Component*>(&zoomInButton), static_cast<juce::Component*>(&setCurrentBarButton),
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

    barNumberLabel.setText("DAW bar", juce::dontSendNotification);
    barNumberLabel.setColour(juce::Label::textColourId, juce::Colour(0xffc8c8d0));
    barNumberLabel.setInterceptsMouseClicks(false, false);
    barNumberLabel.setMinimumHorizontalScale(1.0f);

    scrollLabel.setText("Scroll", juce::dontSendNotification);
    scrollLabel.setColour(juce::Label::textColourId, juce::Colour(0xffc8c8d0));
    scrollLabel.setInterceptsMouseClicks(false, false);

    trackButton.setEnabled(false);
    trackButton.setButtonText("No score");
    trackButton.setTooltip("Choose the track to show");
    zoomOutButton.setTooltip("Zoom out");
    zoomInButton.setTooltip("Zoom in");
    zoomOutButton.setConnectedEdges(juce::Button::ConnectedOnRight);
    zoomValueButton.setConnectedEdges(juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnRight);
    zoomInButton.setConnectedEdges(juce::Button::ConnectedOnLeft);
    zoomValueButton.setTooltip("Choose a zoom (Ctrl + mouse wheel over the score also zooms)");

    // Page and Smooth behave like radio buttons. (Two plain buttons are simpler than a combo box here; a JUCE
    // PopupMenu window would not take the keyboard focus either: it does not want it and ignores key presses.)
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
    trackButton.onClick = [this]
    {
        releaseKeyboardFocus();
        showTrackMenu();
    };
    zoomOutButton.onClick = [this]
    {
        releaseKeyboardFocus();
        stepZoom(-1);
    };
    zoomInButton.onClick = [this]
    {
        releaseKeyboardFocus();
        stepZoom(1);
    };
    zoomValueButton.onClick = [this]
    {
        releaseKeyboardFocus();
        showZoomMenu();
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

    setZoom(zoom);
}

void ControlPanel::showTrackMenu()
{
    if (tracks.empty())
        return;

    juce::PopupMenu menu;
    for (std::size_t i = 0; i < tracks.size(); ++i)
    {
        const auto& choice = tracks[i];
        const juce::String text = choice.selectable ? choice.label : choice.label + " (not supported)";
        menu.addItem(juce::PopupMenu::Item(text)
                         .setID(kMenuIdBase + static_cast<int>(i))
                         .setEnabled(choice.selectable)
                         .setTicked(static_cast<int>(i) == currentTrack));
    }

    // The menu is a window of its own, but JUCE keeps it from taking the keyboard focus.
    trackMenuOpen = true;
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&trackButton).withMinimumWidth(trackButton.getWidth()),
                       [safeThis = juce::Component::SafePointer<ControlPanel>(this),
                        generation = trackListGeneration](int result)
                       {
                           if (safeThis == nullptr)
                               return;
                           safeThis->trackMenuOpen = false;
                           // The list changed while the menu was open (another score): the number means nothing now.
                           if (generation != safeThis->trackListGeneration || result < kMenuIdBase)
                               return;
                           const int index = result - kMenuIdBase;
                           if (static_cast<std::size_t>(index) < safeThis->tracks.size() &&
                               safeThis->tracks[static_cast<std::size_t>(index)].selectable && safeThis->onTrackSelected)
                               safeThis->onTrackSelected(index);
                       });
}

void ControlPanel::showZoomMenu()
{
    juce::PopupMenu menu;
    const auto exact = core::exactZoomStep(zoom);
    for (std::size_t i = 0; i < core::kZoomPercentSteps.size(); ++i)
        menu.addItem(juce::PopupMenu::Item(juce::String(core::kZoomPercentSteps[i]) + "%")
                         .setID(kMenuIdBase + static_cast<int>(i))
                         .setTicked(exact && *exact == i));

    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&zoomValueButton),
                       [safeThis = juce::Component::SafePointer<ControlPanel>(this)](int result)
                       {
                           if (safeThis == nullptr || result < kMenuIdBase)
                               return;
                           const auto index = static_cast<std::size_t>(result - kMenuIdBase);
                           if (index < core::kZoomPercentSteps.size() && safeThis->onZoomSelected)
                               safeThis->onZoomSelected(core::zoomOfStep(index));
                       });
}

void ControlPanel::stepZoom(int direction)
{
    if (const auto next = core::steppedZoom(zoom, direction))
        if (onZoomSelected)
            onZoomSelected(*next);
}

void ControlPanel::setTracks(std::vector<TrackChoice> choices, int current, bool scoreLoaded)
{
    hasScore = scoreLoaded;
    if (choices != tracks)
    {
        // What an open menu offers is out of date: close it, and ignore a pick that is already on its way.
        ++trackListGeneration;
        if (trackMenuOpen)
            juce::PopupMenu::dismissAllActiveMenus();
    }
    tracks = std::move(choices);
    currentTrack = (current >= 0 && static_cast<std::size_t>(current) < tracks.size()) ? current : -1;
    updateTrackButton();
}

void ControlPanel::updateTrackButton()
{
    if (tracks.empty())
    {
        trackButton.setEnabled(false);
        trackButton.setButtonText(hasScore ? "No tracks" : "No score");
        return;
    }

    trackButton.setEnabled(true);
    if (currentTrack < 0)
    {
        trackButton.setButtonText("Track: -");
        return;
    }
    const auto& choice = tracks[static_cast<std::size_t>(currentTrack)];
    trackButton.setButtonText("Track: " + choice.label + (choice.selectable ? "" : " (not supported)"));
}

void ControlPanel::setZoom(double newZoom)
{
    zoom = core::clampViewZoom(newZoom);
    zoomValueButton.setButtonText(juce::String(core::zoomPercent(zoom)) + "%");
    zoomOutButton.setEnabled(core::steppedZoom(zoom, -1).has_value());
    zoomInButton.setEnabled(core::steppedZoom(zoom, 1).has_value());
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
    using CP = ControlPanel;
    auto area = getLocalBounds();

    // Row 1 (view): file, track, zoom, auto-scroll, info.
    auto row1 = area.removeFromTop(kRowHeight);
    openButton.setBounds(row1.removeFromLeft(CP::kOpenWidth));
    row1.removeFromLeft(kGap);
    trackButton.setBounds(row1.removeFromLeft(CP::kTrackWidth));
    row1.removeFromLeft(kGap);
    zoomOutButton.setBounds(row1.removeFromLeft(CP::kZoomStepWidth));
    zoomValueButton.setBounds(row1.removeFromLeft(CP::kZoomValueWidth));
    zoomInButton.setBounds(row1.removeFromLeft(CP::kZoomStepWidth));
    row1.removeFromLeft(kGap);
    scrollLabel.setBounds(row1.removeFromLeft(CP::kScrollLabelWidth));
    pageScrollButton.setBounds(row1.removeFromLeft(CP::kPageWidth));
    smoothScrollButton.setBounds(row1.removeFromLeft(CP::kSmoothWidth));
    row1.removeFromLeft(kGap);
    infoButton.setBounds(row1.removeFromRight(CP::kInfoWidth));
    row1.removeFromRight(kGap);
    // The slot of this button stays reserved so that nothing shifts when it appears.
    backToCursorButton.setBounds(row1.removeFromLeft(CP::kBackToCursorWidth));

    // Row 2 (sync): playback options, anchor, message, network button.
    area.removeFromTop(kRowGap);
    auto row2 = area.removeFromTop(kRowHeight);
    expandRepeatsToggle.setBounds(row2.removeFromLeft(CP::kExpandWidth));
    followToggle.setBounds(row2.removeFromLeft(CP::kFollowWidth));
    row2.removeFromLeft(kGap);
    setCurrentBarButton.setBounds(row2.removeFromLeft(CP::kSetBarWidth));
    row2.removeFromLeft(kGap);
    barNumberLabel.setBounds(row2.removeFromLeft(CP::kBarLabelWidth));
    barNumberField.setBounds(row2.removeFromLeft(CP::kBarFieldWidth));
    row2.removeFromLeft(kGap);
    applyButton.setBounds(row2.removeFromLeft(CP::kApplyWidth));
    row2.removeFromLeft(kGap);
    if (loadNetworkButton.isVisible())
    {
        loadNetworkButton.setBounds(row2.removeFromRight(CP::kNetworkWidth));
        row2.removeFromRight(kGap);
    }
    feedbackLabel.setBounds(row2);
    // At the narrowest width the network button leaves the message too little room to read: hide it then.
    feedbackLabel.setVisible(row2.getWidth() >= CP::kMessageShownMinWidth);
}

} // namespace tss::ui
