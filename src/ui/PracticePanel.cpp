// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "ui/PracticePanel.h"

#include "ui/DisplayModel.h"

#include <algorithm>
#include <cmath>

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
              static_cast<juce::Component*>(&setEndButton), static_cast<juce::Component*>(&noteLabel)})
        {
            makeNonFocusable(*component);
            addAndMakeVisible(*component);
        }
        for (auto* toggle : {static_cast<juce::ToggleButton*>(&repeatToggle), static_cast<juce::ToggleButton*>(&wholeRadio),
                             static_cast<juce::ToggleButton*>(&barsRadio)})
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
        dashLabel.setColour(juce::Label::textColourId, juce::Colour(kTextColour));

        for (auto* field : {&fromField, &toField})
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
        return kSectionMargin + repeatSectionHeight() + kSectionMargin + audioSectionHeight() + kSectionMargin;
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
        for (const auto& bounds : {repeatSectionBounds(), audioSectionBounds()})
        {
            const auto box = bounds.toFloat();
            g.setColour(juce::Colour(kSectionColour));
            g.fillRoundedRectangle(box, 5.0f);
            g.setColour(juce::Colour(kSectionBorderColour));
            g.drawRoundedRectangle(box.reduced(0.5f), 5.0f, 1.0f);
        }
    }

    void resized() override
    {
        layOutRepeat();
        layOutAudio();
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

    juce::Rectangle<int> audioSectionBounds() const
    {
        const int top = repeatSectionBounds().getBottom() + kSectionMargin;
        return getLocalBounds().reduced(kSectionMargin, 0).withTop(top).withHeight(audioSectionHeight());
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
    for (auto* field : {&content->fromField, &content->toField})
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
