// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "ui/PracticePanel.h"

#include "ui/DisplayModel.h"

#include <algorithm>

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
        countInToggle.setTooltip("Count-in: clicks before playing starts, at the time signature and tempo of the bar it "
                                 "starts in (also with the click off)");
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
        countInField.setTooltip("Count-in bars (1-8)");
        fromField.setTooltip("First bar of the range (the bar number as printed)");
        toField.setTooltip("Last bar of the range (the bar number as printed)");
        setStartButton.setTooltip("Start the range at the bar of the cursor ([)");
        setEndButton.setTooltip("End the range at the bar of the cursor (])");
    }

    int preferredHeight() const
    {
        return kSectionMargin + sectionHeight() + kSectionMargin + countInSectionHeight() + kSectionMargin;
    }

    static int sectionHeight()
    {
        return kSectionPadding + 3 * kRowHeight + 3 * kRowGap + kNoteHeight + kSectionPadding;
    }

    static int countInSectionHeight()
    {
        return kSectionPadding + 2 * kRowHeight + kRowGap + kSectionPadding;
    }

    void paint(juce::Graphics& g) override
    {
        for (const auto& bounds : {sectionBounds(), countInSectionBounds()})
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

        auto area = sectionBounds().reduced(kSectionPadding);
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

    juce::Rectangle<int> sectionBounds() const
    {
        return getLocalBounds().reduced(kSectionMargin, 0).withTop(kSectionMargin).withHeight(sectionHeight());
    }

    juce::Rectangle<int> countInSectionBounds() const
    {
        return sectionBounds().withY(sectionBounds().getBottom() + kSectionMargin).withHeight(countInSectionHeight());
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
    // The values that the owner set last, and whether the user has typed into a field since (onTextChange is not sent
    // for setText(..., false)). Only an edited field is taken from its text; a field being edited is never rewritten.
    juce::String fromShown;
    juce::String toShown;
    bool fromEdited = false;
    bool toEdited = false;

    // The Count-in section.
    juce::ToggleButton countInToggle{"Count-in"};
    juce::Label countInBarsLabel;
    NumberField countInField;
    juce::ArrowButton countInMenuButton{"countInBars", 0.25f, juce::Colour(kTextColour)};
    juce::ToggleButton everyPassToggle{"Before every pass"};
    juce::String countInShown;
    bool countInEdited = false;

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
    for (auto* field : {&content->fromField, &content->toField, &content->countInField})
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
