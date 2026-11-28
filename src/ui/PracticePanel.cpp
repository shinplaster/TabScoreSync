// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "ui/PracticePanel.h"

#include "core/sync/SpeedTrainer.h"
#include "ui/DisplayModel.h"

#include <algorithm>
#include <cmath>
#include <array>
#include <utility>

namespace tss::ui
{

namespace
{

constexpr juce::uint32 kTextColour = 0xffc8c8d0;
constexpr juce::uint32 kDimTextColour = 0xff8a8a96;
constexpr juce::uint32 kPanelColour = 0xff23232a;
constexpr juce::uint32 kSectionColour = 0xff2a2a32;
constexpr juce::uint32 kSectionBorderColour = 0xff3a3a44;
constexpr juce::uint32 kOnColour = 0xff3d6fb5;
constexpr int kRangeRadioGroup = 0x7072; // "pr"
constexpr int kMaxBarDigits = 5;
constexpr int kSectionMargin = 8;
constexpr int kSectionPadding = 10;
constexpr int kRowHeight = 24;
constexpr int kRowGap = 4;
constexpr int kNoteHeight = 46;
constexpr juce::uint32 kWarningColour = 0xffe8c060;
constexpr int kAudioFormatHeight = 16;
constexpr int kAudioStateHeight = 30; // two lines of 11 px text

// Icon 3a / 3b of the practice design (approved 2026-11-27), 18 x 18: the audio track's waveform (alpha 100 %, 50 %
// while switched off) and the crossed-out waveform when the audio cannot play (35 %).
constexpr const char* kAudioIcon = "M 3 7 A 1 1 0 0 1 4 8 L 4 10 A 1 1 0 0 1 2 10 L 2 8 A 1 1 0 0 1 3 7 Z "
                                   "M 6 4 A 1 1 0 0 1 7 5 L 7 13 A 1 1 0 0 1 5 13 L 5 5 A 1 1 0 0 1 6 4 Z "
                                   "M 9 2 A 1 1 0 0 1 10 3 L 10 15 A 1 1 0 0 1 8 15 L 8 3 A 1 1 0 0 1 9 2 Z "
                                   "M 12 5 A 1 1 0 0 1 13 6 L 13 12 A 1 1 0 0 1 11 12 L 11 6 A 1 1 0 0 1 12 5 Z "
                                   "M 15 6 A 1 1 0 0 1 16 7 L 16 11 A 1 1 0 0 1 14 11 L 14 7 A 1 1 0 0 1 15 6 Z";
constexpr const char* kAudioUnavailableIcon =
    "M 3 7 A 1 1 0 0 1 4 8 L 4 10 A 1 1 0 0 1 2 10 L 2 8 A 1 1 0 0 1 3 7 Z "
    "M 5 8.1 L 7 10.1 L 7 13 A 1 1 0 0 1 5 13 Z "
    "M 9 2 A 1 1 0 0 1 10 3 L 10 6.9 L 8 4.9 L 8 3 A 1 1 0 0 1 9 2 Z "
    "M 8 11.1 L 10 13.1 L 10 15 A 1 1 0 0 1 8 15 Z "
    "M 12 5 A 1 1 0 0 1 13 6 L 13 9.9 L 11 7.9 L 11 6 A 1 1 0 0 1 12 5 Z "
    "M 15 6 A 1 1 0 0 1 16 7 L 16 11 A 1 1 0 0 1 14 11 L 14 7 A 1 1 0 0 1 15 6 Z "
    "M 2.9 1.8 L 16.2 15.1 A 0.8 0.8 0 0 1 15.1 16.2 L 1.8 2.9 A 0.8 0.8 0 0 1 2.9 1.8 Z";

// Icon 4a / 4b of the practice design (approved 2026-11-27): "[ cursor" and "cursor ]".
constexpr const char* kSetStartIcon = "M 1 1 L 5 1 L 5 2.6 L 2.6 2.6 L 2.6 9.4 L 5 9.4 L 5 11 L 1 11 Z M 6.5 1 L 11.5 1 "
                                      "L 11.5 2.7 L 9.8 4.6 L 9.8 11 L 8.2 11 L 8.2 4.6 L 6.5 2.7 Z";
constexpr const char* kSetEndIcon = "M 0.5 1 L 5.5 1 L 5.5 2.7 L 3.8 4.6 L 3.8 11 L 2.2 11 L 2.2 4.6 L 0.5 2.7 Z M 11 1 "
                                    "L 7 1 L 7 2.6 L 9.4 2.6 L 9.4 9.4 L 7 9.4 L 7 11 L 11 11 Z";

/** The number typed into a bar field, or the fallback when it is empty or not a number. */
int barNumberOf(const juce::String& text, int fallback)
{
    const auto trimmed = text.trim();
    if (trimmed.isEmpty() || !trimmed.containsOnly("0123456789"))
        return fallback;
    return std::clamp(trimmed.getIntValue(), 0, core::kMaxPracticeBarNumber);
}

/** A radio button drawn as a circle with a dot (the default toggle button draws a square tick box). */
class RadioToggle final : public juce::ToggleButton
{
public:
    explicit RadioToggle(const juce::String& text)
        : juce::ToggleButton(text)
    {
    }

    void paintButton(juce::Graphics& g, bool shouldDrawButtonAsHighlighted, bool) override
    {
        const float alpha = isEnabled() ? 1.0f : 0.5f;
        const auto circle = juce::Rectangle<float>(2.0f, (static_cast<float>(getHeight()) - 16.0f) * 0.5f, 16.0f, 16.0f);
        g.setColour(juce::Colour(kTextColour).withMultipliedAlpha(alpha * (shouldDrawButtonAsHighlighted ? 1.0f : 0.8f)));
        g.drawEllipse(circle.reduced(0.75f), 1.5f);
        if (getToggleState())
            g.fillEllipse(circle.reduced(4.5f));
        g.setColour(juce::Colour(kTextColour).withMultipliedAlpha(alpha));
        g.setFont(juce::FontOptions(15.0f));
        g.drawText(getButtonText(), getLocalBounds().withTrimmedLeft(24), juce::Justification::centredLeft, true);
    }
};

/** The icon left of the audio volume slider: the waveform, or the crossed-out one when the audio cannot play. */
class AudioTrackIcon final : public juce::Component
{
public:
    AudioTrackIcon()
        : waveform(juce::Drawable::parseSVGPath(kAudioIcon))
        , crossedOut(juce::Drawable::parseSVGPath(kAudioUnavailableIcon))
    {
        setInterceptsMouseClicks(false, false);
    }

    void setState(bool playableNow, bool switchedOn)
    {
        if (playableNow == playable && switchedOn == on)
            return;
        playable = playableNow;
        on = switchedOn;
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat().withSizeKeepingCentre(18.0f, 18.0f);
        auto shape = playable ? waveform : crossedOut;
        shape.applyTransform(juce::AffineTransform::translation(area.getX(), area.getY()));
        g.setColour(juce::Colour(kTextColour).withMultipliedAlpha(!playable ? 0.35f : on ? 1.0f : 0.5f));
        g.fillPath(shape);
    }

private:
    juce::Path waveform;
    juce::Path crossedOut;
    bool playable = false;
    bool on = true;
};

} // namespace

// ------------------------------------------------------------------------------------------------
// PathIconButton
// ------------------------------------------------------------------------------------------------

PathIconButton::PathIconButton(const juce::String& svgPath)
    : juce::Button({})
    , icon(juce::Drawable::parseSVGPath(svgPath))
{
}

void PathIconButton::paintButton(juce::Graphics& g, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown)
{
    getLookAndFeel().drawButtonBackground(g, *this, findColour(juce::TextButton::buttonColourId),
                                          shouldDrawButtonAsHighlighted, shouldDrawButtonAsDown);
    const auto area = getLocalBounds().toFloat().withSizeKeepingCentre(12.0f, 12.0f);
    auto shape = icon;
    shape.applyTransform(juce::AffineTransform::translation(area.getX(), area.getY()));
    g.setColour(juce::Colour(kTextColour).withMultipliedAlpha(isEnabled() ? 1.0f : 0.5f));
    g.fillPath(shape);
}

// ------------------------------------------------------------------------------------------------
// Content: the sections inside the viewport
// ------------------------------------------------------------------------------------------------

class PracticePanel::Content final : public juce::Component
{
public:
    explicit Content(const ScoreFonts& fontsToUse)
        : fonts(fontsToUse)
    {
        makeNonFocusable(*this);
        for (juce::Component* component :
             {static_cast<juce::Component*>(&repeatToggle), static_cast<juce::Component*>(&keyLabel),
              static_cast<juce::Component*>(&wholeRadio), static_cast<juce::Component*>(&barsRadio),
              static_cast<juce::Component*>(&dashLabel), static_cast<juce::Component*>(&setStartButton),
              static_cast<juce::Component*>(&setEndButton), static_cast<juce::Component*>(&noteLabel),
              static_cast<juce::Component*>(&countInToggle), static_cast<juce::Component*>(&countInBarsLabel),
              static_cast<juce::Component*>(&countInMenuButton), static_cast<juce::Component*>(&everyPassToggle)})
        {
            makeNonFocusable(*component);
            addAndMakeVisible(*component);
        }
        for (auto* toggle : {static_cast<juce::ToggleButton*>(&repeatToggle), static_cast<juce::ToggleButton*>(&wholeRadio),
                             static_cast<juce::ToggleButton*>(&barsRadio), &countInToggle, &everyPassToggle})
        {
            toggle->setColour(juce::ToggleButton::textColourId, juce::Colour(kTextColour));
            toggle->setColour(juce::ToggleButton::tickColourId, juce::Colour(kTextColour));
            toggle->setColour(juce::ToggleButton::tickDisabledColourId, juce::Colour(kDimTextColour));
        }
        repeatToggle.setTooltip("Repeat: at the end of the range, play on from its start (L)");
        wholeRadio.setRadioGroupId(kRangeRadioGroup);
        barsRadio.setRadioGroupId(kRangeRadioGroup);
        wholeRadio.setClickingTogglesState(true);
        barsRadio.setClickingTogglesState(true);
        wholeRadio.setToggleState(true, juce::dontSendNotification);

        keyLabel.setText("(L)", juce::dontSendNotification);
        dashLabel.setText(juce::String::fromUTF8("\xe2\x80\x93"), juce::dontSendNotification); // en dash
        dashLabel.setJustificationType(juce::Justification::centred);
        noteLabel.setText("Drag across bars in the score or Shift+click to choose bars. [ and ] use the cursor bar.",
                          juce::dontSendNotification);
        noteLabel.setJustificationType(juce::Justification::topLeft);
        noteLabel.setMinimumHorizontalScale(1.0f);
        for (auto* label : {&keyLabel, &dashLabel, &noteLabel})
        {
            label->setColour(juce::Label::textColourId, juce::Colour(kDimTextColour));
            label->setInterceptsMouseClicks(false, false);
            label->setBorderSize({0, 2, 0, 2});
        }
        keyLabel.setFont(fonts.regular(12.0f));
        noteLabel.setFont(fonts.regular(12.0f));
        countInBarsLabel.setText("Bars", juce::dontSendNotification);
        countInBarsLabel.setColour(juce::Label::textColourId, juce::Colour(kDimTextColour));
        countInBarsLabel.setInterceptsMouseClicks(false, false);
        countInToggle.setTooltip("Count-in (C): clicks before playing starts, at the time signature and tempo of "
                                 "the bar it starts in (also with the click off)");
        countInMenuButton.setTooltip("Choose the number of count-in bars");
        everyPassToggle.setTooltip("Count in again before every pass of the repeat range");
        dashLabel.setColour(juce::Label::textColourId, juce::Colour(kTextColour));

        for (auto* field : {&fromField, &toField, &countInField})
        {
            field->setWantsKeyboardFocus(true);
            field->setMouseClickGrabsKeyboardFocus(true);
            field->setMultiLine(false);
            field->setJustification(juce::Justification::centredRight);
            field->setInputRestrictions(kMaxBarDigits, "0123456789");
            field->setSelectAllWhenFocused(true);
            // The look of the number fields of the toolbar.
            field->setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xff141418));
            field->setColour(juce::TextEditor::outlineColourId, juce::Colour(kSectionBorderColour));
            field->setColour(juce::TextEditor::textColourId, juce::Colour(kTextColour));
            addAndMakeVisible(*field);
        }
        countInField.setInputRestrictions(1, "12345678");

        // The Speed trainer section.
        for (juce::Component* component :
             {static_cast<juce::Component*>(&trainerToggle), static_cast<juce::Component*>(&fromLabel),
              static_cast<juce::Component*>(&toLabel), static_cast<juce::Component*>(&stepLabel),
              static_cast<juce::Component*>(&stepMenuButton), static_cast<juce::Component*>(&everyLabel),
              static_cast<juce::Component*>(&passLabel), static_cast<juce::Component*>(&endLabel),
              static_cast<juce::Component*>(&keepButton), static_cast<juce::Component*>(&stopButton),
              static_cast<juce::Component*>(&restartButton)})
        {
            makeNonFocusable(*component);
            addAndMakeVisible(*component);
        }
        trainerToggle.setColour(juce::ToggleButton::textColourId, juce::Colour(kTextColour));
        trainerToggle.setColour(juce::ToggleButton::tickColourId, juce::Colour(kTextColour));
        trainerToggle.setTooltip("Speed trainer (T): repeat and raise the speed step by step (turns repeat on)");
        const std::pair<juce::Label*, const char*> labels[] = {{&fromLabel, "From"}, {&toLabel, "to"},
                                                               {&stepLabel, "Step"}, {&everyLabel, "every"},
                                                               {&passLabel, "pass"}, {&endLabel, "At the end"}};
        for (const auto& [label, text] : labels)
        {
            label->setText(text, juce::dontSendNotification);
            label->setColour(juce::Label::textColourId, juce::Colour(kDimTextColour));
            label->setInterceptsMouseClicks(false, false);
            label->setJustificationType(juce::Justification::centredLeft);
        }
        toLabel.setJustificationType(juce::Justification::centred);
        everyLabel.setJustificationType(juce::Justification::centred);
        for (auto* entry : trainerFields())
        {
            auto& field = entry->field;
            field.setWantsKeyboardFocus(true);
            field.setMouseClickGrabsKeyboardFocus(true);
            field.setMultiLine(false);
            field.setJustification(juce::Justification::centredRight);
            field.setSelectAllWhenFocused(true);
            field.setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xff141418));
            field.setColour(juce::TextEditor::outlineColourId, juce::Colour(kSectionBorderColour));
            field.setColour(juce::TextEditor::textColourId, juce::Colour(kTextColour));
            addAndMakeVisible(field);
        }
        trainerFrom.field.setInputRestrictions(4, "0123456789%");
        trainerTo.field.setInputRestrictions(4, "0123456789%");
        trainerStep_.field.setInputRestrictions(3, "0123456789%");
        trainerEvery.field.setInputRestrictions(2, "0123456789");
        trainerFrom.field.setTooltip("The speed of the first pass, in percent (10-200)");
        trainerTo.field.setTooltip("The highest speed, in percent (10-200)");
        trainerStep_.field.setTooltip("How much the speed rises, in percent (1-10)");
        trainerEvery.field.setTooltip("The speed rises after this many passes (1-99)");
        stepMenuButton.setTooltip("Choose the step");
        for (auto* button : {&keepButton, &stopButton})
        {
            button->setRadioGroupId(0x7473); // "ts"
            button->setClickingTogglesState(true);
            button->setColour(juce::TextButton::buttonOnColourId, juce::Colour(kOnColour));
        }
        keepButton.setConnectedEdges(juce::Button::ConnectedOnRight);
        stopButton.setConnectedEdges(juce::Button::ConnectedOnLeft);
        keepButton.setToggleState(true, juce::dontSendNotification);
        keepButton.setTooltip("At the highest speed: keep repeating");
        stopButton.setTooltip("At the highest speed: stop after one pass");
        restartButton.setTooltip("Start again from the first speed");
        countInField.setTooltip("Count-in bars (1-8)");
        fromField.setTooltip("First bar of the range (the bar number as printed)");
        toField.setTooltip("Last bar of the range (the bar number as printed)");
        setStartButton.setTooltip("Start the range at the bar of the cursor ([)");
        setEndButton.setTooltip("End the range at the bar of the cursor (])");

        // The Audio track section. None of its controls takes the keyboard focus (NFR-8).
        for (juce::Component* component :
             {static_cast<juce::Component*>(&audioToggle), static_cast<juce::Component*>(&audioIcon),
              static_cast<juce::Component*>(&audioSlider), static_cast<juce::Component*>(&audioValueLabel),
              static_cast<juce::Component*>(&audioFormatLabel), static_cast<juce::Component*>(&audioStateLabel)})
        {
            makeNonFocusable(*component);
            addAndMakeVisible(*component);
        }
        audioToggle.setColour(juce::ToggleButton::textColourId, juce::Colour(kTextColour));
        audioToggle.setColour(juce::ToggleButton::tickColourId, juce::Colour(kTextColour));
        audioToggle.setColour(juce::ToggleButton::tickDisabledColourId, juce::Colour(kDimTextColour));
        audioToggle.setTooltip("Play the audio track of the file with the score");
        audioToggle.setToggleState(true, juce::dontSendNotification);
        // The look and the behaviour of the click volume of the toolbar.
        audioSlider.setRange(0.0, 1.0, 0.01);
        audioSlider.setValue(core::kDefaultAudioTrackVolume, juce::dontSendNotification);
        audioSlider.setDoubleClickReturnValue(true, core::kDefaultAudioTrackVolume);
        audioSlider.setColour(juce::Slider::backgroundColourId, juce::Colour(kSectionBorderColour));
        audioSlider.setColour(juce::Slider::trackColourId, juce::Colour(kOnColour));
        audioSlider.setColour(juce::Slider::thumbColourId, juce::Colour(kTextColour));
        audioSlider.setTooltip("Audio track volume (double-click for the default)");
        audioSlider.textFromValueFunction = [](double value)
        { return juce::String(juce::roundToInt(value * 100.0)) + "%"; };
        audioSlider.setPopupDisplayEnabled(true, false, this);
        audioSlider.setScrollWheelEnabled(false); // the wheel scrolls the panel, it does not change the volume
        audioValueLabel.setColour(juce::Label::textColourId, juce::Colour(kTextColour));
        audioValueLabel.setBorderSize({1, 2, 1, 1});
        audioFormatLabel.setColour(juce::Label::textColourId, juce::Colour(kDimTextColour));
        audioFormatLabel.setFont(fonts.regular(11.0f));
        audioStateLabel.setFont(fonts.regular(11.0f));
        audioStateLabel.setJustificationType(juce::Justification::topLeft);
        for (auto* label : {&audioValueLabel, &audioFormatLabel, &audioStateLabel})
        {
            label->setInterceptsMouseClicks(false, false);
            label->setMinimumHorizontalScale(1.0f);
        }
        audioFormatLabel.setBorderSize({0, 2, 0, 2});
        audioStateLabel.setBorderSize({0, 2, 0, 2});
        updateAudioValue();
    }

    void updateAudioValue()
    {
        audioValueLabel.setText(audioSlider.getTextFromValue(audioSlider.getValue()), juce::dontSendNotification);
    }

    int preferredHeight() const
    {
        return kSectionMargin + repeatSectionHeight() + kSectionMargin + countInSectionHeight() + kSectionMargin +
               trainerSectionHeight() + kSectionMargin + audioSectionHeight() + kSectionMargin;
    }

    static int trainerSectionHeight()
    {
        return kSectionPadding + 5 * kRowHeight + 4 * kRowGap + kSectionPadding;
    }

    static int countInSectionHeight()
    {
        return kSectionPadding + 2 * kRowHeight + kRowGap + kSectionPadding;
    }

    static int repeatSectionHeight()
    {
        return kSectionPadding + 3 * kRowHeight + 3 * kRowGap + kNoteHeight + kSectionPadding;
    }

    static int audioSectionHeight()
    {
        return kSectionPadding + 2 * kRowHeight + 2 * kRowGap + kAudioFormatHeight + kAudioStateHeight +
               kSectionPadding;
    }

    void paint(juce::Graphics& g) override
    {
        for (const auto& bounds : {repeatSectionBounds(), countInSectionBounds(), trainerSectionBounds(), audioSectionBounds()})
        {
            const auto box = bounds.toFloat();
            g.setColour(juce::Colour(kSectionColour));
            g.fillRoundedRectangle(box, 5.0f);
            g.setColour(juce::Colour(kSectionBorderColour));
            g.drawRoundedRectangle(box.reduced(0.5f), 5.0f, 1.0f);
        }

        // The progress of the trainer: "Pass 3 · 70%" and one segment per speed, the ones played so far filled.
        g.setColour(juce::Colour(trainerRunning ? kTextColour : kDimTextColour));
        g.setFont(fonts.regular(13.0f));
        g.drawText(progressText, progressTextBounds, juce::Justification::centredLeft, true);
        if (trainerSteps > 0 && !gaugeBounds.isEmpty())
        {
            const int shown = std::min(trainerSteps, 20);
            const float gap = 2.0f;
            const float width =
                (static_cast<float>(gaugeBounds.getWidth()) - gap * static_cast<float>(shown - 1)) / static_cast<float>(shown);
            // More than 20 speeds: each segment stands for several.
            const int filled = trainerRunning ? (trainerStep + 1) * shown / trainerSteps : 0;
            for (int i = 0; i < shown; ++i)
            {
                const juce::Rectangle<float> segment(static_cast<float>(gaugeBounds.getX()) + static_cast<float>(i) * (width + gap),
                                                     static_cast<float>(gaugeBounds.getCentreY()) - 4.0f, width, 8.0f);
                g.setColour(i < filled ? juce::Colour(kOnColour) : juce::Colour(0xff4a4a55));
                g.fillRect(segment);
            }
        }
    }

    void resized() override
    {
        layOutTrainer();
        layOutCountIn();
        layOutRepeat();
        layOutAudio();
    }

    void layOutTrainer()
    {
        auto trainerArea = trainerSectionBounds().reduced(kSectionPadding);
        trainerToggle.setBounds(trainerArea.removeFromTop(kRowHeight).removeFromLeft(150));
        trainerArea.removeFromTop(kRowGap);
        auto trainerRow = trainerArea.removeFromTop(kRowHeight);
        fromLabel.setBounds(trainerRow.removeFromLeft(44));
        trainerFrom.field.setBounds(trainerRow.removeFromLeft(52).reduced(0, 1));
        toLabel.setBounds(trainerRow.removeFromLeft(26));
        trainerTo.field.setBounds(trainerRow.removeFromLeft(52).reduced(0, 1));
        trainerArea.removeFromTop(kRowGap);
        trainerRow = trainerArea.removeFromTop(kRowHeight);
        stepLabel.setBounds(trainerRow.removeFromLeft(44));
        trainerStep_.field.setBounds(trainerRow.removeFromLeft(44).reduced(0, 1));
        trainerRow.removeFromLeft(2);
        stepMenuButton.setBounds(trainerRow.removeFromLeft(22).reduced(4, 6));
        everyLabel.setBounds(trainerRow.removeFromLeft(44));
        trainerEvery.field.setBounds(trainerRow.removeFromLeft(36).reduced(0, 1));
        passLabel.setBounds(trainerRow.removeFromLeft(40));
        trainerArea.removeFromTop(kRowGap);
        trainerRow = trainerArea.removeFromTop(kRowHeight);
        endLabel.setBounds(trainerRow.removeFromLeft(80));
        keepButton.setBounds(trainerRow.removeFromLeft(56).reduced(0, 1));
        stopButton.setBounds(trainerRow.removeFromLeft(56).reduced(0, 1));
        trainerArea.removeFromTop(kRowGap);
        trainerRow = trainerArea.removeFromTop(kRowHeight);
        restartButton.setBounds(trainerRow.removeFromRight(70).reduced(0, 1));
        trainerRow.removeFromRight(8);
        progressTextBounds = trainerRow.removeFromLeft(92);
        gaugeBounds = trainerRow.reduced(2, 0);
    }

    void layOutCountIn()
    {
        auto countArea = countInSectionBounds().reduced(kSectionPadding);
        countInToggle.setBounds(countArea.removeFromTop(kRowHeight).removeFromLeft(120));
        countArea.removeFromTop(kRowGap);
        auto countRow = countArea.removeFromTop(kRowHeight);
        countInBarsLabel.setBounds(countRow.removeFromLeft(40));
        countInField.setBounds(countRow.removeFromLeft(36).reduced(0, 1));
        countRow.removeFromLeft(2);
        countInMenuButton.setBounds(countRow.removeFromLeft(22).reduced(4, 6));
        countRow.removeFromLeft(12);
        everyPassToggle.setBounds(countRow.removeFromLeft(150));
    }

    void layOutAudio()
    {
        auto area = audioSectionBounds().reduced(kSectionPadding);
        audioToggle.setBounds(area.removeFromTop(kRowHeight).removeFromLeft(130));
        area.removeFromTop(kRowGap);
        auto row = area.removeFromTop(kRowHeight);
        audioIcon.setBounds(row.removeFromLeft(24));
        audioValueLabel.setBounds(row.removeFromRight(44));
        audioSlider.setBounds(row);
        area.removeFromTop(kRowGap);
        // Without a format line (no audio, loading, a failure) the state takes its place.
        if (audioShown.format.isNotEmpty())
            audioFormatLabel.setBounds(area.removeFromTop(kAudioFormatHeight));
        else
            audioFormatLabel.setBounds({});
        audioStateLabel.setBounds(area.removeFromTop(kAudioStateHeight));
    }

    void layOutRepeat()
    {
        auto area = repeatSectionBounds().reduced(kSectionPadding);
        auto row = area.removeFromTop(kRowHeight);
        repeatToggle.setBounds(row.removeFromLeft(84));
        keyLabel.setBounds(row.removeFromLeft(32));
        area.removeFromTop(kRowGap);
        wholeRadio.setBounds(area.removeFromTop(kRowHeight).removeFromLeft(130));
        area.removeFromTop(kRowGap);
        row = area.removeFromTop(kRowHeight);
        barsRadio.setBounds(row.removeFromLeft(64));
        fromField.setBounds(row.removeFromLeft(48).reduced(0, 1));
        dashLabel.setBounds(row.removeFromLeft(16));
        toField.setBounds(row.removeFromLeft(48).reduced(0, 1));
        row.removeFromLeft(8);
        setStartButton.setBounds(row.removeFromLeft(28).withSizeKeepingCentre(28, 22));
        row.removeFromLeft(4);
        setEndButton.setBounds(row.removeFromLeft(28).withSizeKeepingCentre(28, 22));
        area.removeFromTop(kRowGap);
        noteLabel.setBounds(area.removeFromTop(kNoteHeight));
    }

    juce::Rectangle<int> repeatSectionBounds() const
    {
        return getLocalBounds().reduced(kSectionMargin, 0).withTop(kSectionMargin).withHeight(repeatSectionHeight());
    }

    juce::Rectangle<int> countInSectionBounds() const
    {
        return repeatSectionBounds()
            .withY(repeatSectionBounds().getBottom() + kSectionMargin)
            .withHeight(countInSectionHeight());
    }

    juce::Rectangle<int> trainerSectionBounds() const
    {
        return countInSectionBounds()
            .withY(countInSectionBounds().getBottom() + kSectionMargin)
            .withHeight(trainerSectionHeight());
    }

    juce::Rectangle<int> audioSectionBounds() const
    {
        return trainerSectionBounds()
            .withY(trainerSectionBounds().getBottom() + kSectionMargin)
            .withHeight(audioSectionHeight());
    }

    const ScoreFonts& fonts;
    juce::ToggleButton repeatToggle{"Repeat"};
    juce::Label keyLabel;
    RadioToggle wholeRadio{"Whole song"};
    RadioToggle barsRadio{"Bars"};
    NumberField fromField;
    juce::Label dashLabel;
    NumberField toField;
    PathIconButton setStartButton{kSetStartIcon};
    PathIconButton setEndButton{kSetEndIcon};
    juce::Label noteLabel;
    juce::ToggleButton audioToggle{"Audio track"};
    AudioTrackIcon audioIcon;
    juce::Slider audioSlider{juce::Slider::LinearHorizontal, juce::Slider::NoTextBox};
    juce::Label audioValueLabel;
    juce::Label audioFormatLabel;
    juce::Label audioStateLabel;
    AudioTrackView audioShown;
    bool audioShownOnce = false;
    // The values that the owner set last, and whether the user has typed into a field since (onTextChange is not sent
    // for setText(..., false)). Only an edited field is taken from its text; a field being edited is never rewritten.
    juce::String fromShown;
    juce::String toShown;
    bool fromEdited = false;
    bool toEdited = false;

    // The Count-in section.
    juce::ToggleButton countInToggle{"Count-in (C)"};
    juce::Label countInBarsLabel;
    NumberField countInField;
    juce::ArrowButton countInMenuButton{"countInBars", 0.25f, juce::Colour(kTextColour)};
    juce::ToggleButton everyPassToggle{"Before every pass"};
    juce::String countInShown;
    bool countInEdited = false;

    // The Speed trainer section. A number field with the value that the owner set last and whether the user has typed
    // into it since (as for the bar fields).
    struct TrainerField
    {
        NumberField field;
        juce::String shown;
        bool edited = false;
    };
    juce::ToggleButton trainerToggle{"Speed trainer (T)"};
    juce::Label fromLabel;
    TrainerField trainerFrom;
    juce::Label toLabel;
    TrainerField trainerTo;
    juce::Label stepLabel;
    TrainerField trainerStep_;
    juce::ArrowButton stepMenuButton{"trainerStep", 0.25f, juce::Colour(kTextColour)};
    juce::Label everyLabel;
    TrainerField trainerEvery;
    juce::Label passLabel;
    juce::Label endLabel;
    juce::TextButton keepButton{"Keep"};
    juce::TextButton stopButton{"Stop"};
    juce::TextButton restartButton{"Restart"};
    bool stopAtEndShown = false; // the end of the settings last shown (what a change of a field commits with)
    juce::Rectangle<int> progressTextBounds;
    juce::Rectangle<int> gaugeBounds;
    juce::String progressText;
    bool trainerRunning = false;
    int trainerStep = 0;
    int trainerSteps = 0;

    std::array<TrainerField*, 4> trainerFields() noexcept
    {
        return {&trainerFrom, &trainerTo, &trainerStep_, &trainerEvery};
    }

    void mouseDown(const juce::MouseEvent&) override
    {
        releaseKeyboardFocus(); // a click on the blank part of a section ends editing of a field (NFR-8)
    }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Content)
};

// ------------------------------------------------------------------------------------------------
// PracticePanel
// ------------------------------------------------------------------------------------------------

PracticePanel::PracticePanel(const ScoreFonts& fontsToUse)
    : fonts(fontsToUse)
    , content(std::make_unique<Content>(fontsToUse))
{
    makeNonFocusable(*this);
    makeNonFocusable(viewport);
    viewport.setScrollBarsShown(true, false);
    viewport.setScrollBarThickness(8);
    viewport.setViewedComponent(content.get(), false);
    viewport.getVerticalScrollBar().addListener(this);
    addAndMakeVisible(viewport);

    auto& c = *content;
    c.repeatToggle.onClick = [this]
    {
        releaseKeyboardFocus();
        if (onRepeatToggled)
            onRepeatToggled(content->repeatToggle.getToggleState());
    };
    c.wholeRadio.onClick = [this]
    {
        releaseKeyboardFocus();
        if (content->wholeRadio.getToggleState() && onRangeModeChosen)
            onRangeModeChosen(core::RepeatRangeMode::WholeSong);
    };
    c.barsRadio.onClick = [this]
    {
        releaseKeyboardFocus();
        if (content->barsRadio.getToggleState() && onRangeModeChosen)
            onRangeModeChosen(core::RepeatRangeMode::Bars);
    };
    c.setStartButton.onClick = [this]
    {
        releaseKeyboardFocus();
        if (onSetStartAtCursor)
            onSetStartAtCursor();
    };
    c.setEndButton.onClick = [this]
    {
        releaseKeyboardFocus();
        if (onSetEndAtCursor)
            onSetEndAtCursor();
    };
    c.audioToggle.onClick = [this]
    {
        releaseKeyboardFocus();
        if (onAudioToggled)
            onAudioToggled(content->audioToggle.getToggleState());
    };
    c.audioSlider.onValueChange = [this]
    {
        content->updateAudioValue();
        if (onAudioVolumeChanged)
            onAudioVolumeChanged(content->audioSlider.getValue());
    };
    c.audioSlider.onDragEnd = [] { releaseKeyboardFocus(); };
    c.countInToggle.onClick = [this]
    {
        releaseKeyboardFocus();
        if (onCountInToggled)
            onCountInToggled(content->countInToggle.getToggleState());
    };
    c.everyPassToggle.onClick = [this]
    {
        releaseKeyboardFocus();
        if (onCountInEveryPassToggled)
            onCountInEveryPassToggled(content->everyPassToggle.getToggleState());
    };
    c.countInMenuButton.onClick = [this]
    {
        releaseKeyboardFocus();
        juce::PopupMenu menu;
        for (const int bars : {1, 2, 4})
            menu.addItem(bars, juce::String(bars) + (bars == 1 ? " bar" : " bars"));
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&content->countInMenuButton),
                           [safe = juce::Component::SafePointer<PracticePanel>(this)](int chosen)
                           {
                               if (safe != nullptr && chosen > 0 && safe->onCountInBarsChosen)
                                   safe->onCountInBarsChosen(chosen);
                           });
    };
    c.trainerToggle.onClick = [this]
    {
        releaseKeyboardFocus();
        if (onTrainerToggled)
            onTrainerToggled(content->trainerToggle.getToggleState());
    };
    c.restartButton.onClick = [this]
    {
        releaseKeyboardFocus();
        if (onTrainerRestart)
            onTrainerRestart();
    };
    for (auto* button : {&c.keepButton, &c.stopButton})
        button->onClick = [this, button]
        {
            releaseKeyboardFocus();
            // The click of the button that the radio pair turned off is ignored: it comes before the clicked one is
            // on, so reading the buttons there would choose the old end (and put it back on the screen).
            if (const auto stopAtEnd = core::trainerStopAtEndOfClick(button == &content->stopButton,
                                                                     button->getToggleState()))
                commitTrainer(*stopAtEnd);
        };
    c.stepMenuButton.onClick = [this]
    {
        releaseKeyboardFocus();
        juce::PopupMenu menu;
        for (int step = core::kMinTrainerStep; step <= core::kMaxTrainerStep; ++step)
            menu.addItem(step, juce::String(step) + "%");
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&content->stepMenuButton),
                           [safe = juce::Component::SafePointer<PracticePanel>(this)](int chosen)
                           {
                               if (safe == nullptr || chosen <= 0)
                                   return;
                               safe->content->trainerStep_.field.setText(juce::String(chosen), false);
                               safe->content->trainerStep_.edited = true;
                               safe->commitTrainer();
                           });
    };
    for (auto* entry : c.trainerFields())
    {
        entry->field.onTextChange = [entry] { entry->edited = true; };
        entry->field.onReturnKey = [this]
        {
            releaseKeyboardFocus();
            commitTrainer();
        };
        entry->field.onEscapeKey = [this]
        {
            for (auto* other : content->trainerFields())
            {
                other->edited = false;
                other->field.setText(other->shown, false);
            }
            releaseKeyboardFocus();
        };
        // Moving between the fields of the trainer is one edit: commit when none of them has the focus.
        entry->field.onFocusLost = [this]
        {
            for (auto* other : content->trainerFields())
                if (other->field.hasKeyboardFocus(false))
                    return;
            commitTrainer();
        };
    }
    c.countInField.onTextChange = [this] { content->countInEdited = true; };
    c.countInField.onReturnKey = [this]
    {
        releaseKeyboardFocus();
        commitCountInBars();
    };
    c.countInField.onEscapeKey = [this]
    {
        content->countInEdited = false;
        content->countInField.setText(content->countInShown, false);
        releaseKeyboardFocus();
    };
    c.countInField.onFocusLost = [this]
    {
        if (!content->countInField.hasKeyboardFocus(false))
            commitCountInBars();
    };
    c.fromField.onTextChange = [this] { content->fromEdited = true; };
    c.toField.onTextChange = [this] { content->toEdited = true; };
    for (auto* field : {&c.fromField, &c.toField})
    {
        field->onReturnKey = [this]
        {
            // The focus goes first, so that the values the owner takes are written back into the fields.
            releaseKeyboardFocus();
            commitBars();
        };
        field->onEscapeKey = [this]
        {
            content->fromEdited = false;
            content->toEdited = false;
            content->fromField.setText(content->fromShown, false);
            content->toField.setText(content->toShown, false);
            releaseKeyboardFocus();
        };
        // The loss of the focus is reported late (a queued message). Moving from one field to the other is part of the
        // same edit: commit only when neither field has the focus.
        field->onFocusLost = [this]
        {
            if (!content->fromField.hasKeyboardFocus(false) && !content->toField.hasKeyboardFocus(false))
                commitBars();
        };
    }
}

PracticePanel::~PracticePanel()
{
    viewport.getVerticalScrollBar().removeListener(this);
    viewport.setViewedComponent(nullptr, false);
}

void PracticePanel::scrollBarMoved(juce::ScrollBar*, double)
{
    repaint();
}

void PracticePanel::commitBars()
{
    auto& c = *content;
    if (!c.fromEdited && !c.toEdited)
        return;
    const int shownFrom = barNumberOf(c.fromShown, 1);
    const int from = c.fromEdited ? barNumberOf(c.fromField.getText(), shownFrom) : shownFrom;
    const int to = c.toEdited ? barNumberOf(c.toField.getText(), barNumberOf(c.toShown, from)) : barNumberOf(c.toShown, from);
    c.fromEdited = false;
    c.toEdited = false;
    // The owner answers with setPractice(), which writes the values as it took them (rounded to the score) into the
    // fields that are not being typed in.
    if (onBarsTyped)
        onBarsTyped(from, to);
    // Unchanged after rounding (no answer comes): show what is set.
    if (!c.fromField.hasKeyboardFocus(false) && !c.toField.hasKeyboardFocus(false))
    {
        c.fromField.setText(c.fromShown, false);
        c.toField.setText(c.toShown, false);
    }
}

void PracticePanel::commitCountInBars()
{
    auto& c = *content;
    if (!c.countInEdited)
        return;
    c.countInEdited = false;
    const int bars = barNumberOf(c.countInField.getText(), barNumberOf(c.countInShown, 1));
    if (onCountInBarsChosen)
        onCountInBarsChosen(std::clamp(bars, 1, 8));
    if (!c.countInField.hasKeyboardFocus(false))
        c.countInField.setText(c.countInShown, false); // what is set (the answer, if any, wrote it already)
}

void PracticePanel::commitTrainer(std::optional<bool> chosenStopAtEnd)
{
    auto& c = *content;
    bool edited = chosenStopAtEnd.has_value(); // a choice of the end is a change of the settings
    for (auto* entry : c.trainerFields())
        edited = edited || entry->edited;
    if (!edited)
        return;
    const auto valueOf = [](const Content::TrainerField& entry, int fallback)
    {
        const int shown = barNumberOf(entry.shown.upToFirstOccurrenceOf("%", false, false), fallback);
        return entry.edited ? barNumberOf(entry.field.getText().upToFirstOccurrenceOf("%", false, false), shown) : shown;
    };
    const int from = valueOf(c.trainerFrom, 60);
    const int to = valueOf(c.trainerTo, 100);
    const int step = valueOf(c.trainerStep_, 5);
    const int every = valueOf(c.trainerEvery, 1);
    for (auto* entry : c.trainerFields())
        entry->edited = false;
    if (onTrainerSettingsChanged)
        onTrainerSettingsChanged(from, to, step, every, chosenStopAtEnd.value_or(c.stopAtEndShown));
    // Rounded or unchanged (no answer comes): show what is set in the fields that are not being typed in.
    for (auto* entry : c.trainerFields())
        if (!entry->field.hasKeyboardFocus(false))
            entry->field.setText(entry->shown, false);
}

void PracticePanel::setTrainerProgress(bool running, int pass, double rate, int step, int steps, const juce::String& text)
{
    auto& c = *content;
    const auto progress = running ? "Pass " + juce::String(pass) + juce::String::fromUTF8(" \xc2\xb7 ") +
                                        juce::String(juce::roundToInt(rate * 100.0)) + "%"
                                  : text;
    if (c.progressText == progress && c.trainerRunning == running && c.trainerStep == step && c.trainerSteps == steps)
        return;
    c.progressText = progress;
    c.trainerRunning = running;
    c.trainerStep = step;
    c.trainerSteps = steps;
    c.repaint();
}

void PracticePanel::setPractice(const core::PracticeSettings& settings, bool hasScore, const juce::String& rangeTooltip)
{
    auto& c = *content;
    c.repeatToggle.setToggleState(settings.repeat, juce::dontSendNotification);
    (settings.repeatsBars() ? c.barsRadio : c.wholeRadio).setToggleState(true, juce::dontSendNotification);
    for (juce::Component* component :
         {static_cast<juce::Component*>(&c.wholeRadio), static_cast<juce::Component*>(&c.barsRadio),
          static_cast<juce::Component*>(&c.fromField), static_cast<juce::Component*>(&c.toField),
          static_cast<juce::Component*>(&c.setStartButton), static_cast<juce::Component*>(&c.setEndButton)})
        component->setEnabled(hasScore);
    c.barsRadio.setTooltip(rangeTooltip);

    c.fromShown = settings.hasBars ? juce::String(settings.fromBar) : juce::String();
    c.toShown = settings.hasBars ? juce::String(settings.toBar) : juce::String();
    c.trainerToggle.setToggleState(settings.trainer, juce::dontSendNotification);
    // The settings are the one source of the end: exactly one of the radio pair is on.
    c.stopAtEndShown = settings.trainerStopAtEnd;
    c.keepButton.setToggleState(!settings.trainerStopAtEnd, juce::dontSendNotification);
    c.stopButton.setToggleState(settings.trainerStopAtEnd, juce::dontSendNotification);
    c.trainerFrom.shown = juce::String(settings.trainerFrom) + "%";
    c.trainerTo.shown = juce::String(settings.trainerTo) + "%";
    c.trainerStep_.shown = juce::String(settings.trainerStep) + "%";
    c.trainerEvery.shown = juce::String(settings.trainerEvery);
    for (auto* entry : c.trainerFields())
        if (!entry->edited && !entry->field.hasKeyboardFocus(false))
            entry->field.setText(entry->shown, false);
    c.countInToggle.setToggleState(settings.countIn, juce::dontSendNotification);
    c.everyPassToggle.setToggleState(settings.countInEveryPass, juce::dontSendNotification);
    c.countInShown = juce::String(settings.countInBars);
    if (!c.countInEdited && !c.countInField.hasKeyboardFocus(false))
        c.countInField.setText(c.countInShown, false);
    if (!c.fromEdited && !c.fromField.hasKeyboardFocus(false))
        c.fromField.setText(c.fromShown, false);
    if (!c.toEdited && !c.toField.hasKeyboardFocus(false))
        c.toField.setText(c.toShown, false);
}

void PracticePanel::setAudioTrack(const AudioTrackView& view)
{
    auto& c = *content;
    // The slider follows the settings unless the user is dragging it (the settings echo the drag a moment later). It
    // snaps to steps of 1 %, a restored volume need not: compare within half a step.
    if (!c.audioSlider.isMouseButtonDown() && std::abs(c.audioSlider.getValue() - view.settings.volume) > 0.005)
    {
        c.audioSlider.setValue(view.settings.volume, juce::dontSendNotification);
        c.updateAudioValue();
    }
    if (c.audioShownOnce && view == c.audioShown)
        return;
    c.audioShown = view;
    c.audioShownOnce = true;
    c.audioToggle.setToggleState(view.settings.enabled, juce::dontSendNotification);
    // No audio: the section is dimmed (the slider does not draw itself disabled).
    for (juce::Component* component :
         {static_cast<juce::Component*>(&c.audioToggle), static_cast<juce::Component*>(&c.audioSlider),
          static_cast<juce::Component*>(&c.audioValueLabel)})
    {
        component->setEnabled(view.available);
        component->setAlpha(view.available ? 1.0f : 0.45f);
    }
    c.layOutAudio();
    c.audioIcon.setState(view.available && view.playable, view.settings.enabled);
    c.audioFormatLabel.setText(view.format, juce::dontSendNotification);
    c.audioStateLabel.setText(view.state, juce::dontSendNotification);
    c.audioStateLabel.setColour(juce::Label::textColourId,
                                juce::Colour(view.warning ? kWarningColour : kDimTextColour));
}

void PracticePanel::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(kPanelColour));
    g.setColour(juce::Colour(kSectionBorderColour));
    g.fillRect(0, 0, 1, getHeight()); // the edge towards the score

    auto heading = getLocalBounds().removeFromTop(kHeadingHeight).reduced(kSectionMargin + 2, 0);
    g.setColour(juce::Colour(kTextColour));
    g.setFont(fonts.bold(14.0f));
    g.drawText("Practice", heading, juce::Justification::centredLeft, true);
    g.setColour(juce::Colour(kDimTextColour));
    g.setFont(fonts.regular(11.0f));
    g.drawText("P to show / hide", heading, juce::Justification::centredRight, true);
}

void PracticePanel::paintOverChildren(juce::Graphics& g)
{
    // A thin gradient at the bottom while part of the sections is below the visible part.
    const auto viewArea = viewport.getBounds();
    const int hidden = content->getHeight() - viewport.getViewHeight() - viewport.getViewPositionY();
    if (hidden <= 0 || viewArea.getHeight() <= 0)
        return;
    const auto strip = viewArea.withTop(viewArea.getBottom() - 16).toFloat();
    g.setGradientFill(juce::ColourGradient(juce::Colour(kPanelColour).withAlpha(0.0f), strip.getX(), strip.getY(),
                                           juce::Colour(kPanelColour), strip.getX(), strip.getBottom(), false));
    g.fillRect(strip);
}

void PracticePanel::resized()
{
    auto area = getLocalBounds();
    area.removeFromTop(kHeadingHeight);
    area.removeFromLeft(1);
    viewport.setBounds(area);
    const int width = std::max(1, area.getWidth() - viewport.getScrollBarThickness());
    content->setSize(width, content->preferredHeight());
    // A field being typed in stays in view when the panel gets shorter (the Info drawer opens).
    for (auto* field : {&content->fromField, &content->toField, &content->countInField, &content->trainerFrom.field,
                        &content->trainerTo.field, &content->trainerStep_.field, &content->trainerEvery.field})
        if (field->hasKeyboardFocus(false))
        {
            const auto bounds = field->getBounds();
            const int top = viewport.getViewPositionY();
            if (bounds.getBottom() > top + viewport.getViewHeight() || bounds.getY() < top)
                viewport.setViewPosition(0, std::max(0, bounds.getBottom() - viewport.getViewHeight() + 4));
        }
    repaint();
}

void PracticePanel::mouseDown(const juce::MouseEvent&)
{
    releaseKeyboardFocus(); // a click on the blank part ends editing of a field (NFR-8)
}

} // namespace tss::ui
