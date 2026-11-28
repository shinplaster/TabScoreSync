// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "ui/ControlPanel.h"

#include "ui/DisplayModel.h"

#include "core/layout/NotationDefaults.h"
#include "core/layout/TrackSelection.h"
#include "core/layout/ViewZoom.h"
#include "core/license/PracticeLock.h"
#include "core/state/PluginState.h"
#include "core/text/ParseInteger.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string_view>
#include <vector>

namespace tss::ui
{

namespace
{

/** The tooltips of the practice controls while the trial or a license lets them work. */
constexpr const char* kRepeatTooltip = "Repeat: at the end, play on from the start (L)";
constexpr const char* kPracticeTooltip = "Show or hide the practice panel: repeat a range of bars (P)";
constexpr const char* kCountInTooltip = "Count-in before playing (C). Bars and options: Practice panel";

/** The tooltips of the notation toggles (toolbar and track menu). */
constexpr const char* kTabTooltip = "Show tablature";
constexpr const char* kStaffTooltip = "Show standard notation";
constexpr const char* kMixedNotationTooltip = "Mixed: set per track in the track list";

constexpr int kRowHeight = ControlPanel::kRowHeight;
constexpr int kGap = ControlPanel::kGap;
constexpr int kMaxBarDigits = 7;
// Radio group ids must be distinct: JUCE treats buttons with the same id under one parent as one group.
constexpr int kScrollRadioGroup = 4711;
constexpr int kViewRadioGroup = 4712;
constexpr int kTempoRadioGroup = 4713;
static_assert(kScrollRadioGroup != kViewRadioGroup && kScrollRadioGroup != kTempoRadioGroup &&
                  kViewRadioGroup != kTempoRadioGroup,
              "radio group ids must be distinct");

// Items of the zoom list and the track menu carry these ids (a PopupMenu id must not be 0).
constexpr int kMenuIdBase = 1;
constexpr int kMaxTempoChars = 7;

/** The width in pixels that `text` takes in `font` (rounded up). */
int textWidthOf(const juce::Font& font, const juce::String& text)
{
    juce::GlyphArrangement glyphs;
    glyphs.addLineOfText(font, text, 0.0f, 0.0f);
    return static_cast<int>(std::ceil(glyphs.getBoundingBox(0, -1, true).getWidth()));
}

/** "120" for a whole number, "87.5" otherwise (one decimal at most). */
juce::String formatNumber(double value)
{
    const auto text = juce::String(value, 1);
    return text.endsWith(".0") ? text.dropLastCharacters(2) : text;
}

juce::String formatRateText(double rate)
{
    return formatNumber(rate * 100.0) + "%";
}

constexpr int kMaxOffsetChars = 6; // "+2000" and a little room

/**
 * Every number field of the panel shows its text the same way: right aligned, like numbers in a column, and centred
 * vertically (a TextEditor puts its text at the top by default, which looked higher than in a centred field).
 */
void setUpNumberField(juce::TextEditor& field)
{
    field.setJustification(juce::Justification::centredRight);
}
constexpr double kMaxOffsetMs = core::kMaxStateDisplayOffsetMs;

/** The offset forced into +-kMaxOffsetMs and rounded to a whole number of milliseconds (NaN counts as 0). */
double wholeOffsetMs(double milliseconds)
{
    if (!std::isfinite(milliseconds))
        return 0.0;
    return std::round(std::clamp(milliseconds, -kMaxOffsetMs, kMaxOffsetMs));
}

/** "+40", "-40" and "0". */
juce::String formatOffsetText(double milliseconds)
{
    const auto whole = static_cast<int>(wholeOffsetMs(milliseconds));
    return whole > 0 ? "+" + juce::String(whole) : juce::String(whole);
}

} // namespace

// ------------------------------------------------------------------------------------------------
// DropDownButton
// ------------------------------------------------------------------------------------------------

void NumberField::focusGained(FocusChangeType cause)
{
    if (cause == focusChangedDirectly)
    {
        // Not the user's doing: the window was activated (see the class comment). Hand the focus back.
        releaseKeyboardFocus();
        return;
    }
    juce::TextEditor::focusGained(cause);
}

void NumberField::setDrawsOutlineWhenDisabled(bool shouldDraw)
{
    if (outlineWhenDisabled == shouldDraw)
        return;
    outlineWhenDisabled = shouldDraw;
    repaint();
}

void NumberField::paintOverChildren(juce::Graphics& g)
{
    juce::TextEditor::paintOverChildren(g);
    // LookAndFeel_V4::drawTextEditorOutline draws nothing for a disabled field; this is its frame for the enabled,
    // unfocused state, in whatever colour the owner set.
    if (outlineWhenDisabled && !isEnabled())
    {
        g.setColour(findColour(juce::TextEditor::outlineColourId));
        g.drawRect(getLocalBounds());
    }
}

DropDownButton::DropDownButton(const ScoreFonts& fontsToUse)
    : juce::TextButton()
    , fonts(fontsToUse)
{
}

void DropDownButton::setSuffix(const juce::String& newSuffix)
{
    if (suffix == newSuffix)
        return;
    suffix = newSuffix;
    repaint();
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
    const juce::Font font = fonts.regular(13.0f);
    g.setFont(font);
    auto textArea = bounds.withTrimmedLeft(8).withTrimmedRight(kArrowWidth);
    if (suffix.isNotEmpty())
    {
        // The suffix keeps its width and follows the text; it is the text that gives way to it.
        if (measuredText != getButtonText() || measuredSuffix != suffix)
        {
            measuredText = getButtonText();
            measuredSuffix = suffix;
            measuredTextWidth = textWidthOf(font, measuredText) + 2;
            measuredSuffixWidth = textWidthOf(font, measuredSuffix);
        }
        const int suffixWidth = measuredSuffixWidth;
        const int textWidth = measuredTextWidth;
        const int room = std::max(0, textArea.getWidth() - suffixWidth);
        const int used = std::min(textWidth, room);
        g.drawText(getButtonText(), textArea.removeFromLeft(used), juce::Justification::centredLeft, true);
        g.drawText(suffix, textArea.withWidth(suffixWidth), juce::Justification::centredLeft, false);
    }
    else
    {
        g.drawText(getButtonText(), textArea, juce::Justification::centredLeft, true);
    }

    // The arrow of a drop-down.
    const float cx = static_cast<float>(bounds.getRight() - kArrowWidth / 2 - 2);
    const float cy = static_cast<float>(bounds.getCentreY());
    juce::Path arrow;
    arrow.addTriangle(cx - 4.0f, cy - 2.0f, cx + 4.0f, cy - 2.0f, cx, cy + 3.0f);
    g.fillPath(arrow);
}

namespace
{
/** Fills the paths of `icon` in the 14 x 14 box in the middle of `bounds` (on whole pixels), in the current colour. */
void fillToolbarIcon(juce::Graphics& g, ToolbarIconButton::Icon icon, juce::Rectangle<int> bounds);
} // namespace

// ------------------------------------------------------------------------------------------------
// GlyphToggleButton
// ------------------------------------------------------------------------------------------------

GlyphToggleButton::GlyphToggleButton(Face faceToDraw)
    : juce::Button({})
    , face(faceToDraw)
{
    const char* accessibleName =
        face == Face::Tab ? "Tablature" : face == Face::Staff ? "Standard notation" : "Pin header";
    setName(accessibleName);
    setTitle(accessibleName);
    setClickingTogglesState(true);
    setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff3d6fb5));
}

void GlyphToggleButton::setIndeterminate(bool shouldBeIndeterminate)
{
    if (indeterminate == shouldBeIndeterminate)
        return;
    indeterminate = shouldBeIndeterminate;
    repaint();
}

void GlyphToggleButton::paintButton(juce::Graphics& g, bool shouldDrawButtonAsHighlighted,
                                    bool shouldDrawButtonAsDown)
{
    const bool on = getToggleState() && !indeterminate;
    getLookAndFeel().drawButtonBackground(
        g, *this, findColour(on ? juce::TextButton::buttonOnColourId : juce::TextButton::buttonColourId),
        shouldDrawButtonAsHighlighted, shouldDrawButtonAsDown);

    const auto ink = findColour(on ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId)
                         .withMultipliedAlpha(isEnabled() ? (indeterminate ? 0.6f : 1.0f) : 0.5f);
    g.setColour(ink);
    const auto bounds = getLocalBounds().toFloat();
    if (indeterminate)
    {
        g.setColour(findColour(juce::TextButton::buttonOnColourId).withAlpha(0.8f));
        g.drawRoundedRectangle(bounds.reduced(1.5f), 3.0f, 1.5f);
        g.setColour(ink);
    }

    switch (face)
    {
    case Face::Tab:
        fillToolbarIcon(g, ToolbarIconButton::Icon::Tab, getLocalBounds());
        break;
    case Face::Staff:
        fillToolbarIcon(g, ToolbarIconButton::Icon::Staff, getLocalBounds());
        break;
    case Face::Pin:
    {
        // A push pin: head, body, flange and needle, tilted.
        juce::Path pin;
        pin.addRectangle(4.5f, 0.0f, 5.0f, 2.0f);
        pin.addRectangle(5.5f, 2.0f, 3.0f, 5.0f);
        pin.addRectangle(3.0f, 7.0f, 8.0f, 1.8f);
        pin.addRectangle(6.5f, 8.8f, 1.0f, 5.0f);
        pin.applyTransform(juce::AffineTransform::rotation(juce::degreesToRadians(35.0f), 7.0f, 7.0f)
                               .translated(bounds.getCentreX() - 7.0f, bounds.getCentreY() - 7.0f));
        g.fillPath(pin);
        break;
    }
    }
}

// ------------------------------------------------------------------------------------------------
// TransportIconButton
// ------------------------------------------------------------------------------------------------

TransportIconButton::TransportIconButton(Icon initialIcon)
    : juce::Button({})
    , icon(initialIcon)
{
}

void TransportIconButton::setIcon(Icon newIcon)
{
    if (icon == newIcon)
        return;
    icon = newIcon;
    repaint();
}

void TransportIconButton::paintButton(juce::Graphics& g, bool shouldDrawButtonAsHighlighted,
                                      bool shouldDrawButtonAsDown)
{
    const bool on = getToggleState();
    getLookAndFeel().drawButtonBackground(
        g, *this, findColour(on ? juce::TextButton::buttonOnColourId : juce::TextButton::buttonColourId),
        shouldDrawButtonAsHighlighted, shouldDrawButtonAsDown);

    const auto area = getLocalBounds().toFloat().withSizeKeepingCentre(14.0f, 14.0f);
    g.setColour((on ? juce::Colours::white : findColour(juce::TextButton::textColourOffId))
                    .withMultipliedAlpha(isEnabled() ? 1.0f : 0.5f));

    juce::Path path;
    switch (icon)
    {
    case Icon::Play:
        path.addTriangle(area.getX() + 2.0f, area.getY(), area.getX() + 2.0f, area.getBottom(),
                         area.getRight() - 1.0f, area.getCentreY());
        break;
    case Icon::Pause:
        path.addRectangle(area.getX() + 1.5f, area.getY(), 4.0f, area.getHeight());
        path.addRectangle(area.getRight() - 5.5f, area.getY(), 4.0f, area.getHeight());
        break;
    case Icon::Start:
        path.addRectangle(area.getX() + 1.0f, area.getY(), 2.5f, area.getHeight());
        path.addTriangle(area.getRight() - 1.0f, area.getY(), area.getRight() - 1.0f, area.getBottom(),
                         area.getX() + 4.5f, area.getCentreY());
        break;
    case Icon::Repeat:
        // Icon 1 of the practice design (01-repeat-14x14.svg, approved 2026-11-27): two arrows that form a loop, in a
        // 14 x 14 box. The path data is the SVG's, parsed in code (no image file).
        path = juce::Drawable::parseSVGPath("M 1 6.5 L 1 4.5 A 2.5 2.5 0 0 1 3.5 2 L 9.5 2 L 9.5 0.5 L 13.5 3 L 9.5 5.5 "
                                            "L 9.5 4 L 3.5 4 A 0.5 0.5 0 0 0 3 4.5 L 3 6.5 Z M 13 7.5 L 13 9.5 "
                                            "A 2.5 2.5 0 0 1 10.5 12 L 4.5 12 L 4.5 13.5 L 0.5 11 L 4.5 8.5 L 4.5 10 "
                                            "L 10.5 10 A 0.5 0.5 0 0 0 11 9.5 L 11 7.5 Z");
        path.applyTransform(juce::AffineTransform::translation(area.getX(), area.getY()));
        break;
    }
    g.fillPath(path);
}

// ------------------------------------------------------------------------------------------------
// ToolbarIconButton
// ------------------------------------------------------------------------------------------------

namespace
{

/** One <path> element of an icon's SVG: its path data and whether its fill rule is evenodd (else nonzero). */
struct IconPathData
{
    const char* data;
    bool evenOdd;
};

/**
 * The path elements of each toolbar icon, copied from the approved SVG files (viewBox 0 0 14 14; otoshigo's
 * designs/toolbar-icons/ and, for the count-in, designs/polish-review/count-in-sticks-spark-14x14.svg). Each element
 * keeps its own fill rule, as a browser draws it.
 */
std::vector<IconPathData> iconPathData(ToolbarIconButton::Icon icon)
{
    using Icon = ToolbarIconButton::Icon;
    switch (icon)
    {
    case Icon::Open: // 03-open-14x14.svg
        return {{"M 1.0 3.0 Q 1.0 2.0 2.0 2.0 L 5.4 2.0 L 6.8 3.6 L 11.2 3.6 Q 12.2 3.6 12.2 4.6 L 12.2 5.4 L 3.4 5.4 "
                 "Q 2.4 5.4 2.1 6.4 L 1.0 10.2 Z M 2.7 6.6 L 13.0 6.6 Q 13.6 6.6 13.4 7.3 L 12.1 11.6 "
                 "Q 11.8 12.4 11.0 12.4 L 1.6 12.4 Q 1.0 12.4 1.2 11.7 Z",
                 false}};
    case Icon::ZoomOut: // 05a-zoom-out-14x14.svg
        return {{"M 2.5 6 L 11.5 6 L 11.5 8 L 2.5 8 Z", false}};
    case Icon::ZoomIn: // 05b-zoom-in-14x14.svg
        return {{"M 6 2.5 L 8 2.5 L 8 6 L 11.5 6 L 11.5 8 L 8 8 L 8 11.5 L 6 11.5 L 6 8 L 2.5 8 L 2.5 6 L 6 6 Z", false}};
    case Icon::ViewPage: // 06a-view-page-14x14.svg
        return {{"M 2 2 Q 2 1 3 1 L 11 1 Q 12 1 12 2 L 12 12 Q 12 13 11 13 L 3 13 Q 2 13 2 12 Z M 3.5 2.5 L 3.5 11.5 "
                 "L 10.5 11.5 L 10.5 2.5 Z M 4.5 4.2 L 9.5 4.2 L 9.5 5.8 L 4.5 5.8 Z M 4.5 8.2 L 9.5 8.2 L 9.5 9.8 "
                 "L 4.5 9.8 Z",
                 true}};
    case Icon::ViewRow: // 06b-view-row-14x14.svg
        return {{"M 1 4 Q 1 3 2 3 L 12 3 Q 13 3 13 4 L 13 10 Q 13 11 12 11 L 2 11 Q 1 11 1 10 Z M 2.5 4.5 L 2.5 9.5 "
                 "L 4.6 9.5 L 4.6 4.5 Z M 6.0 4.5 L 6.0 9.5 L 8.0 9.5 L 8.0 4.5 Z M 9.4 4.5 L 9.4 9.5 L 11.5 9.5 "
                 "L 11.5 4.5 Z",
                 true}};
    case Icon::Info: // 12-info-14x14.svg
        return {{"M 7 0.8 A 6.2 6.2 0 1 1 6.99 0.8 Z M 7 2.3 A 4.7 4.7 0 1 0 7.01 2.3 Z M 6.1 3.6 L 7.9 3.6 L 7.9 5.3 "
                 "L 6.1 5.3 Z M 6.1 6.3 L 7.9 6.3 L 7.9 10.5 L 6.1 10.5 Z",
                 true}};
    case Icon::Click: // 01-click-metronome-14x14.svg: the body (evenodd), then the pendulum with its weight (one outline)
        return {{"M 5.2 1.2 Q 5.4 0.8 5.9 0.8 L 8.1 0.8 Q 8.6 0.8 8.8 1.2 L 12.2 12.2 Q 12.4 13.0 11.6 13.0 L 2.4 13.0 "
                 "Q 1.6 13.0 1.8 12.2 Z M 6.2 2.6 L 3.8 10.2 L 10.2 10.2 L 7.8 2.6 Z",
                 true},
                {"M 6.3 10.3 L 9.71 5.00 A 1.6 1.6 0 0 1 11.25 2.61 L 11.9 1.6 L 13.2 2.4 L 12.52 3.46 "
                 "A 1.6 1.6 0 0 1 11.01 5.80 L 7.6 11.1 Z",
                 false}};
    case Icon::CountIn: // count-in-sticks-spark-14x14.svg: two crossed drumsticks and the click spark
        return {{"M 2.21 13.05 L 10.98 6.23 L 10.22 5.17 L 0.99 11.35 A 1.05 1.05 0 0 0 2.21 13.05 Z "
                 "M 10.15 4.90 A 1.55 1.55 0 1 0 13.25 4.90 A 1.55 1.55 0 1 0 10.15 4.90 Z "
                 "M 13.01 11.35 L 9.06 8.71 L 8.03 10.13 L 11.79 13.05 A 1.05 1.05 0 0 0 13.01 11.35 Z "
                 "M 5.92 6.61 L 3.78 5.17 L 3.02 6.23 L 5.05 7.81 Z "
                 "M 0.75 4.90 A 1.55 1.55 0 1 0 3.85 4.90 A 1.55 1.55 0 1 0 0.75 4.90 Z "
                 "M 6.34 1.20 L 6.34 3.70 A 0.66 0.66 0 0 0 7.66 3.70 L 7.66 1.20 A 0.66 0.66 0 0 0 6.34 1.20 Z "
                 "M 3.96 2.36 L 4.86 4.26 A 0.60 0.60 0 0 0 5.94 3.74 L 5.04 1.84 A 0.60 0.60 0 0 0 3.96 2.36 Z "
                 "M 8.96 1.84 L 8.06 3.74 A 0.60 0.60 0 0 0 9.14 4.26 L 10.04 2.36 A 0.60 0.60 0 0 0 8.96 1.84 Z",
                 false}};
    // The icons of 2026-11-29 (designs/toolbar-icons-v4/, snapped to the pixel grid: the long straight edges on whole
    // pixels, lines 1 or 2 px wide): each one path element with the nonzero fill rule (its outlines run clockwise, the
    // holes counter-clockwise).
    case Icon::Tab: // tab-a-rails-14x14.svg: a bold TAB between two string lines
        return {{"M 1 1 L 13 1 L 13 2 L 1 2 Z M 1 12 L 13 12 L 13 13 L 1 13 Z"
                  " M 0 3 L 4 3 L 4 4.5 L 3 4.5 L 3 11 L 1 11 L 1 4.5 L 0 4.5 Z"
                  " M 6 3 L 8 3 L 9.5 11 L 8 11 L 7.6 9.5 L 6.4 9.5 L 6 11 L 4.5 11 Z M 7 5 L 6.5 8 L 7.5 8 Z"
                  " M 10 3 L 12.2 3 A 1.8 1.8 0 0 1 12.2 6.8 L 12.0 6.8 L 12.4 6.8 A 2.1 2.1 0 0 1 12.4 11 L 10 11 Z"
                  " M 11.2 4.1 L 11.2 5.7 L 12.6 5.7 L 12.6 4.1 Z M 11.2 7.8 L 11.2 9.7 L 12.7 9.7 L 12.7 7.8 Z",
                 false}};
    case Icon::Staff: // staff-a-clef-staff-14x14.svg: a bold treble clef on a broken staff
        return {{"M 0 4 L 3 4 L 3 5 L 0 5 Z M 11 4 L 14 4 L 14 5 L 11 5 Z M 0 7 L 2.5 7 L 2.5 8 L 0 8 Z"
                  " M 11.5 7 L 14 7 L 14 8 L 11.5 8 Z M 0 10 L 3 10 L 3 11 L 0 11 Z"
                  " M 11 10 L 14 10 L 14 11 L 11 11 Z"
                  " M 6.99 9.18 L 6.45 8.96 L 5.99 8.41 L 5.81 7.73 L 5.91 7.02 L 6.29 6.35 L 7.00 5.84 L 7.98 5.69 "
                  "L 8.83 5.93 L 9.48 6.48 L 9.88 7.22 L 10.05 8.04 L 10.02 8.90 L 9.80 9.78 L 9.32 10.69 "
                  "L 8.57 11.31 L 7.77 11.66 L 6.92 11.79 L 6.08 11.69 L 5.28 11.37 L 4.58 10.84 L 4.03 10.10 "
                  "L 3.68 9.19 L 3.56 8.11 L 3.77 7.08 L 4.28 6.17 L 4.95 5.41 L 5.68 4.74 L 6.40 4.12 L 7.05 3.54 "
                  "L 7.56 3.01 L 7.86 2.53 L 7.94 2.09 L 7.87 1.93 L 7.83 1.92 L 7.84 1.95 L 7.87 1.96 L 7.85 1.95 "
                  "L 7.77 1.98 L 7.63 2.13 L 7.47 2.47 L 7.44 3.00 L 7.47 3.66 L 7.55 4.42 "
                  "L 7.66 5.23 A 0.77 0.77 0 0 1 6.14 5.44 L 6.03 4.60 L 5.94 3.78 L 5.91 2.99 L 5.96 2.23 "
                  "L 6.08 1.47 L 6.46 0.79 L 7.04 0.31 L 7.75 0.10 L 8.49 0.21 L 9.12 0.64 L 9.51 1.31 L 9.60 2.13 "
                  "L 9.39 3.12 L 8.90 3.99 L 8.26 4.73 L 7.54 5.40 L 6.84 6.03 L 6.21 6.62 L 5.73 7.19 L 5.45 7.69 "
                  "L 5.36 8.18 L 5.44 8.76 L 5.62 9.22 L 5.87 9.56 L 6.18 9.79 L 6.52 9.93 L 6.90 9.98 L 7.28 9.93 "
                  "L 7.64 9.78 L 7.94 9.56 L 8.15 9.14 L 8.30 8.63 L 8.33 8.16 L 8.27 7.78 L 8.15 7.52 L 8.02 7.38 "
                  "L 7.85 7.32 L 7.58 7.33 L 7.43 7.42 L 7.33 7.55 L 7.28 7.69 L 7.28 7.80 L 7.29 7.86 "
                  "L 7.49 7.94 A 0.67 0.67 0 0 1 6.99 9.18 Z"
                  " M 7.62 1.82 L 7.59 2.78 L 7.62 3.88 L 7.70 5.11 L 7.82 6.43 L 7.96 7.79 L 8.12 9.13 L 8.26 10.42 "
                  "L 8.39 11.67 L 8.31 12.60 L 7.84 13.38 L 7.11 13.84 L 6.26 13.92 L 5.46 13.56 "
                  "L 5.00 12.97 A 0.77 0.77 0 0 1 6.23 12.06 L 6.42 12.36 L 6.51 12.40 L 6.62 12.39 L 6.74 12.32 "
                  "L 6.84 12.14 L 6.86 11.70 L 6.74 10.59 L 6.59 9.30 L 6.44 7.95 L 6.30 6.58 L 6.18 5.23 "
                  "L 6.09 3.95 L 6.06 2.77 L 6.09 1.77 A 0.77 0.77 0 0 1 7.62 1.82 Z"
                  " M 4.69 12.21 A 1.02 1.02 0 1 1 6.72 12.21 A 1.02 1.02 0 1 1 4.69 12.21 Z",
                 false}};
    case Icon::Practice: // practice-a-centered-14x14.svg: a gauge with its needle
        return {{"M 1.52 11.44 A 6 6 0 1 1 12.48 11.44 L 10.65 10.63 A 4 4 0 1 0 3.35 10.63 Z"
                  " M 7.40 7.40 L 9.32 6.27 A 0.48 0.48 0 0 1 9.96 6.98 L 8.63 8.77 A 1.65 1.65 0 1 1 7.40 7.40 Z",
                 false}};
    case Icon::ExpandRepeats: // expand-a-pair-14x14.svg: an opening and a closing repeat barline, |: :|
        return {{"M 0 1 L 2 1 L 2 13 L 0 13 Z M 3 1 L 4 1 L 4 13 L 3 13 Z"
                  " M 4.50 5.00 A 1.00 1.00 0 1 1 6.50 5.00 A 1.00 1.00 0 1 1 4.50 5.00 Z"
                  " M 4.50 9.00 A 1.00 1.00 0 1 1 6.50 9.00 A 1.00 1.00 0 1 1 4.50 9.00 Z"
                  " M 7.50 5.00 A 1.00 1.00 0 1 1 9.50 5.00 A 1.00 1.00 0 1 1 7.50 5.00 Z"
                  " M 7.50 9.00 A 1.00 1.00 0 1 1 9.50 9.00 A 1.00 1.00 0 1 1 7.50 9.00 Z"
                  " M 10 1 L 11 1 L 11 13 L 10 13 Z M 12 1 L 14 1 L 14 13 L 12 13 Z",
                 false}};
    // The same, for Scroll and Tempo.
    case Icon::ScrollPage: // scroll-a-page-14x14.svg: two screens and an arrow that jumps from one to the other
        return {{"M 0 5 L 6 5 L 6 13 L 0 13 Z M 2 7 L 2 11 L 4 11 L 4 7 Z M 8 5 L 14 5 L 14 13 L 8 13 Z"
                  " M 10 7 L 10 11 L 12 11 L 12 7 Z"
                  " M 2.40 3.60 L 3.08 2.91 L 3.79 2.30 L 4.51 1.79 L 5.23 1.39 L 5.97 1.09 L 6.72 0.91 L 7.47 0.85 "
                  "L 8.21 0.92 L 8.94 1.11 L 9.65 1.42 L 10.32 1.84 L 10.94 2.34 L 9.86 3.66 L 9.33 3.23 L 8.85 2.92 "
                  "L 8.38 2.71 L 7.92 2.59 L 7.46 2.55 L 6.98 2.59 L 6.49 2.71 L 5.97 2.92 L 5.42 3.23 L 4.84 3.64 "
                  "L 4.24 4.16 L 3.60 4.80 A 0.85 0.85 0 0 1 2.40 3.60 Z"
                  " M 11.80 1.40 L 12.00 4.40 L 9.00 3.90 Z",
                 false}};
    case Icon::ScrollSmooth: // scroll-a-smooth-14x14.svg: a cursor that stays in the middle, the score gliding by
        return {{"M 4 0 L 10 0 L 8 3 L 8 14 L 6 14 L 6 3 Z M 0 4 L 5 4 L 5 6 L 0 6 Z M 9 4 L 14 4 L 14 6 L 9 6 Z"
                  " M 0 12 L 5 12 L 5 14 L 0 14 Z M 9 12 L 14 12 L 14 14 L 9 14 Z M 0 8 L 5 8 L 5 10 L 0 10 Z"
                  " M 9 8 L 10.5 8 L 10.5 6.5 L 14 9 L 10.5 11.5 L 10.5 10 L 9 10 Z",
                 false}};
    case Icon::TempoScore: // tempo-a-score-14x14.svg: a sheet with a quarter note
        return {{"M 1 0 L 8 0 L 13 5 L 13 14 L 1 14 Z M 3 2 L 3 12 L 11 12 L 11 5 L 8 5 L 8 2 Z"
                  " M 6.25 3.00 L 8.00 3.00 L 8.00 9.50 A 2.00 1.50 0 1 1 6.25 8.01 Z",
                 false}};
    case Icon::TempoManual: // tempo-a-manual-14x14.svg: a field and a pencil
        return {{"M 1 3 L 7 3 L 7 5 L 3 5 L 3 11 L 9 11 L 9 7 L 11 7 L 11 13 L 1 13 Z"
                  " M 10.1 1.6 L 12.4 3.9 L 7.6 8.7 L 4.7 9.3 L 5.3 6.4 Z"
                  " M 11.3 0.4 L 13.6 2.7 L 12.8 3.5 L 10.5 1.2 Z",
                 false}};
    // The plugin row 2 (designs/toolbar-icons-v4/, the same rule). Offset [-] and [+] use the zoom icons.
    case Icon::Follow: // plugin-follow-a-pin-arrow-14x14.svg: a playhead pin and an arrow that chases it
        return {{"M 1 1 L 7 1 L 7 3 L 5 5.5 L 5 13 L 3 13 L 3 5.5 L 1 3 Z"
                  " M 7 7 L 10 7 L 10 5 L 14 8 L 10 11 L 10 9 L 7 9 Z",
                 false}};
    case Icon::Embed: // plugin-embed-a-inbox-14x14.svg: an arrow into a box
        return {{"M 1 7 L 3 7 L 3 11 L 11 11 L 11 7 L 13 7 L 13 13 L 1 13 Z"
                  " M 6 1 L 8 1 L 8 6 L 10.5 6 L 7 9.8 L 3.5 6 L 6 6 Z",
                 false}};
    case Icon::SetBar1: // plugin-set-bar1-14x14.svg: a start flag and the digit 1
        return {{"M 1 1 L 3 1 L 3 5 L 6 7 L 3 9 L 3 13 L 1 13 Z"
                  " M 9 2 L 11 2 L 11 11 L 13 11 L 13 13 L 7 13 L 7 11 L 9 11 L 9 4.5 L 7.2 5.5 L 7.2 3.5 Z",
                 false}};
    case Icon::Apply: // plugin-apply-a-check-14x14.svg: a check mark
        return {{"M 2.24 6.76 L 5.45 10.45 L 11.69 2.33 A 1.05 1.05 0 0 1 13.31 3.67 L 5.55 12.55 L 0.76 8.24 "
                  "A 1.05 1.05 0 0 1 2.24 6.76 Z",
                 false}};
    case Icon::DarkScore: // 13a-dark-mode-moon-14x14.svg: a crescent
        return {{"M 6.73 1.21 A 5.8 5.8 0 1 0 12.67 8.23 A 4.6 4.6 0 1 1 6.73 1.21 Z", false}};
    }
    return {};
}

/** The parsed paths of an icon in its 14 x 14 box, parsed once per icon. */
const std::vector<juce::Path>& iconPaths(ToolbarIconButton::Icon icon)
{
    static const auto parsed = []
    {
        std::array<std::vector<juce::Path>, static_cast<std::size_t>(ToolbarIconButton::Icon::DarkScore) + 1> all;
        for (std::size_t i = 0; i < all.size(); ++i)
            for (const auto& element : iconPathData(static_cast<ToolbarIconButton::Icon>(i)))
            {
                auto path = juce::Drawable::parseSVGPath(element.data);
                path.setUsingNonZeroWinding(!element.evenOdd);
                all[i].push_back(std::move(path));
            }
        return all;
    }();
    return parsed[static_cast<std::size_t>(icon)];
}

void fillToolbarIcon(juce::Graphics& g, ToolbarIconButton::Icon icon, juce::Rectangle<int> bounds)
{
    // On whole pixels so that the straight edges of the icons stay sharp.
    const auto box = bounds.withSizeKeepingCentre(14, 14).toFloat();
    const auto toBox = juce::AffineTransform::translation(box.getX(), box.getY());
    for (const auto& path : iconPaths(icon))
        g.fillPath(path, toBox);
}

} // namespace

ToolbarIconButton::ToolbarIconButton(Icon iconToDraw, const juce::String& accessibleName)
    : juce::Button(accessibleName)
    , icon(iconToDraw)
{
    setTitle(accessibleName);
    setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff3d6fb5));
}

void ToolbarIconButton::paintButton(juce::Graphics& g, bool shouldDrawButtonAsHighlighted,
                                    bool shouldDrawButtonAsDown)
{
    const bool on = getToggleState();
    getLookAndFeel().drawButtonBackground(
        g, *this, findColour(on ? juce::TextButton::buttonOnColourId : juce::TextButton::buttonColourId),
        shouldDrawButtonAsHighlighted, shouldDrawButtonAsDown);

    // The 14 x 14 box in the middle of the button.
    g.setColour((on ? juce::Colours::white : findColour(juce::TextButton::textColourOffId))
                    .withMultipliedAlpha(isEnabled() ? 1.0f : 0.5f));
    fillToolbarIcon(g, icon, getLocalBounds());
}

// ------------------------------------------------------------------------------------------------
// IconTextButton
// ------------------------------------------------------------------------------------------------

IconTextButton::IconTextButton(ToolbarIconButton::Icon iconToDraw, const juce::String& text)
    : juce::TextButton(text)
    , icon(iconToDraw)
{
    setTitle(text);
    setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff3d6fb5));
}

void IconTextButton::paintButton(juce::Graphics& g, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown)
{
    auto& look = getLookAndFeel();
    const bool on = getToggleState();
    look.drawButtonBackground(
        g, *this, findColour(on ? juce::TextButton::buttonOnColourId : juce::TextButton::buttonColourId),
        shouldDrawButtonAsHighlighted, shouldDrawButtonAsDown);

    const auto font = look.getTextButtonFont(*this, getHeight());
    const auto buttonText = getButtonText();
    if (buttonText != measuredText || !juce::approximatelyEqual(font.getHeight(), measuredFontHeight))
    {
        measuredText = buttonText;
        measuredFontHeight = font.getHeight();
        measuredTextWidth = textWidthOf(font, buttonText);
    }

    // The icon and the text, centred together; a text too long for the button is cut with an ellipsis.
    const int contentWidth = kIconSize + kIconTextGap + measuredTextWidth;
    auto area = getLocalBounds().reduced(kPadding, 0);
    area = area.withSizeKeepingCentre(std::min(contentWidth, area.getWidth()), area.getHeight());
    g.setColour(findColour(on ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId)
                    .withMultipliedAlpha(isEnabled() ? 1.0f : 0.5f));
    fillToolbarIcon(g, icon, area.removeFromLeft(kIconSize));
    area.removeFromLeft(kIconTextGap);
    g.setFont(font);
    g.drawText(buttonText, area, juce::Justification::centredLeft, true);
}

// ------------------------------------------------------------------------------------------------
// VolumeIcon
// ------------------------------------------------------------------------------------------------

VolumeIcon::VolumeIcon()
{
    makeNonFocusable(*this);
    setInterceptsMouseClicks(false, false);
}

void VolumeIcon::setState(double level, bool isActive)
{
    // The slider steps by 0.01: 1% to 33% one wave, 34% to 66% two, the rest three.
    const int newWaves = level <= 0.0 ? 0 : (level <= 0.335 ? 1 : (level <= 0.665 ? 2 : 3));
    if (newWaves == waves && isActive == active)
        return;
    waves = newWaves;
    active = isActive;
    repaint();
}

void VolumeIcon::paint(juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat().withSizeKeepingCentre(16.0f, 14.0f);
    g.setColour(juce::Colour(0xffc8c8d0).withMultipliedAlpha(active ? 1.0f : 0.5f));

    // The speaker: a small box and a cone opening to the right, in the left half.
    const float x = area.getX();
    const float cy = area.getCentreY();
    juce::Path speaker;
    speaker.startNewSubPath(x, cy - 2.5f);
    speaker.lineTo(x + 3.0f, cy - 2.5f);
    speaker.lineTo(x + 7.0f, cy - 6.0f);
    speaker.lineTo(x + 7.0f, cy + 6.0f);
    speaker.lineTo(x + 3.0f, cy + 2.5f);
    speaker.lineTo(x, cy + 2.5f);
    speaker.closeSubPath();
    g.fillPath(speaker);

    const juce::PathStrokeType stroke(1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    if (waves == 0)
    {
        // Silent: a cross where the waves would be.
        juce::Path cross;
        cross.startNewSubPath(x + 10.0f, cy - 3.0f);
        cross.lineTo(x + 16.0f, cy + 3.0f);
        cross.startNewSubPath(x + 16.0f, cy - 3.0f);
        cross.lineTo(x + 10.0f, cy + 3.0f);
        g.strokePath(cross, stroke);
        return;
    }

    // Sound waves: arcs around the cone's mouth, growing outwards.
    for (int i = 0; i < waves; ++i)
    {
        const float radius = 3.0f + 3.0f * static_cast<float>(i);
        juce::Path arc;
        arc.addCentredArc(x + 7.0f, cy, radius, radius, 0.0f, juce::MathConstants<float>::pi * 0.25f,
                          juce::MathConstants<float>::pi * 0.75f, true);
        g.strokePath(arc, stroke);
    }
}

// ------------------------------------------------------------------------------------------------
// ControlPanel
// ------------------------------------------------------------------------------------------------

ControlPanel::ControlPanel(const ScoreFonts& fontsToUse, bool standalone)
    : trackButton(fontsToUse)
    , tabNotationButton(GlyphToggleButton::Face::Tab)
    , staffNotationButton(GlyphToggleButton::Face::Staff)
    , pinHeaderToggle(GlyphToggleButton::Face::Pin)
    , standaloneMode(standalone)
    , fonts(fontsToUse)
{
    makeNonFocusable(*this);

    for (juce::Component* component :
         {static_cast<juce::Component*>(&openButton), static_cast<juce::Component*>(&trackButton),
          static_cast<juce::Component*>(&tabNotationButton), static_cast<juce::Component*>(&staffNotationButton),
          static_cast<juce::Component*>(&zoomOutButton), static_cast<juce::Component*>(&zoomValueButton),
          static_cast<juce::Component*>(&zoomInButton), static_cast<juce::Component*>(&setCurrentBarButton),
          static_cast<juce::Component*>(&loadNetworkButton), static_cast<juce::Component*>(&saveVersionButton), static_cast<juce::Component*>(&applyButton),
          static_cast<juce::Component*>(&expandRepeatsButton), static_cast<juce::Component*>(&followToggle),
          static_cast<juce::Component*>(&embedToggle), static_cast<juce::Component*>(&offsetLabel),
          static_cast<juce::Component*>(&offsetUnitLabel), static_cast<juce::Component*>(&offsetMinusButton),
          static_cast<juce::Component*>(&offsetPlusButton),
          static_cast<juce::Component*>(&barNumberLabel), static_cast<juce::Component*>(&feedbackLabel),
          static_cast<juce::Component*>(&pageViewButton),
          static_cast<juce::Component*>(&rowViewButton), static_cast<juce::Component*>(&pinHeaderToggle),
          static_cast<juce::Component*>(&scrollLabel), static_cast<juce::Component*>(&pageScrollButton),
          static_cast<juce::Component*>(&smoothScrollButton), static_cast<juce::Component*>(&backToCursorButton),
          static_cast<juce::Component*>(&infoButton), static_cast<juce::Component*>(&darkScoreButton)})
    {
        makeNonFocusable(*component);
        addAndMakeVisible(*component);
    }

    for (juce::Component* component :
         {static_cast<juce::Component*>(&startButton), static_cast<juce::Component*>(&playPauseButton),
          static_cast<juce::Component*>(&repeatButton), static_cast<juce::Component*>(&tempoLabel),
          static_cast<juce::Component*>(&scoreTempoButton), static_cast<juce::Component*>(&manualTempoButton),
          static_cast<juce::Component*>(&bpmUnitLabel), static_cast<juce::Component*>(&rateLabel),
          static_cast<juce::Component*>(&rateMenuButton)})
    {
        makeNonFocusable(*component);
        addAndMakeVisible(*component);
    }

    barNumberLabel.setText("DAW bar", juce::dontSendNotification);
    barNumberLabel.setColour(juce::Label::textColourId, juce::Colour(0xffc8c8d0));
    barNumberLabel.setInterceptsMouseClicks(false, false);
    barNumberLabel.setMinimumHorizontalScale(1.0f);

    for (auto* label : {&offsetLabel, &offsetUnitLabel})
    {
        label->setColour(juce::Label::textColourId, juce::Colour(0xffc8c8d0));
        label->setInterceptsMouseClicks(false, false);
        label->setMinimumHorizontalScale(1.0f);
    }
    // Little room: a thin border leaves the texts their width (the default border would cut them to "Off...").
    offsetLabel.setBorderSize(juce::BorderSize<int>(1, 2, 1, 2));
    offsetUnitLabel.setBorderSize(juce::BorderSize<int>(1, 1, 1, 1));
    offsetLabel.setText("Offset", juce::dontSendNotification);
    offsetUnitLabel.setText("ms", juce::dontSendNotification);

    scrollLabel.setText("Scroll", juce::dontSendNotification);
    scrollLabel.setColour(juce::Label::textColourId, juce::Colour(0xffc8c8d0));
    scrollLabel.setInterceptsMouseClicks(false, false);

    trackButton.setEnabled(false);
    trackButton.setButtonText("No score");
    trackButton.setTooltip("Choose the tracks to show");
    openButton.setTooltip("Open a score (.gp file)");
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
    pageScrollButton.setTooltip("Scroll: Page (turn a screen at a time: when the cursor reaches the bottom or the "
                                "right edge, its line goes to the top or the left)");
    smoothScrollButton.setTooltip("Scroll: Smooth (keep the cursor in place, near the middle of the view)");

    // The layout: Page (systems wrapped to the window, vertical scrolling) or Row (one line, horizontal scrolling).
    for (auto* button : {&pageViewButton, &rowViewButton})
    {
        button->setRadioGroupId(kViewRadioGroup);
        button->setClickingTogglesState(true);
        button->setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff3d6fb5));
    }
    pageViewButton.setConnectedEdges(juce::Button::ConnectedOnRight);
    rowViewButton.setConnectedEdges(juce::Button::ConnectedOnLeft);
    pageViewButton.setToggleState(true, juce::dontSendNotification);
    pageViewButton.setTooltip("View: Page (systems wrap to the window, scrolled vertically)");
    rowViewButton.setTooltip("View: Row (all bars in one line, scrolled horizontally)");
    pinHeaderToggle.setToggleState(true, juce::dontSendNotification);
    pinHeaderToggle.setTooltip("Pin header");

    // The notation toggles of the shown track; they are enabled once a track with a staff is shown.
    tabNotationButton.setTooltip(kTabTooltip);
    staffNotationButton.setTooltip(kStaffTooltip);
    tabNotationButton.setConnectedEdges(juce::Button::ConnectedOnRight);
    staffNotationButton.setConnectedEdges(juce::Button::ConnectedOnLeft);
    tabNotationButton.setToggleState(true, juce::dontSendNotification);
    tabNotationButton.setEnabled(false);
    staffNotationButton.setEnabled(false);
    pinHeaderToggle.setVisible(false); // row layout only

    infoButton.setClickingTogglesState(true);
    // Expand repeats: an icon toggle (|: :|), on in blue like the other toggles.
    expandRepeatsButton.setClickingTogglesState(true);
    expandRepeatsButton.setTooltip("Expand repeats: follow the playback order (off: the bars as printed)");
    // The dark score: only the paper of the score is drawn dark (the toolbar and the panels are dark already). The key
    // D is the standalone app's (a plugin editor takes no keys).
    darkScoreButton.setClickingTogglesState(true);
    darkScoreButton.setTooltip(standaloneMode ? "Dark score (D)" : "Dark score");
    infoButton.setTooltip("Show or hide the diagnostics");
    makeNonFocusable(practiceButton);
    addChildComponent(practiceButton);
    practiceButton.setVisible(standaloneMode);
    practiceButton.setClickingTogglesState(true);
    practiceButton.setTooltip(kPracticeTooltip);

    backToCursorButton.setVisible(false);
    backToCursorButton.setTooltip("Scroll back to the cursor and follow it again");

    // The slot of the message is small: the tooltip shows all of it. The label takes the mouse for that, and the panel
    // listens to its clicks to release the keyboard focus like it does for the blank part of the panel.
    feedbackLabel.setInterceptsMouseClicks(true, false);
    feedbackLabel.addMouseListener(this, false);
    feedbackLabel.setColour(juce::Label::textColourId, toneColour(Tone::Neutral));

    // The one component that needs the keyboard: it takes focus when clicked and releases it again.
    barNumberField.setWantsKeyboardFocus(true);
    barNumberField.setMouseClickGrabsKeyboardFocus(true);
    barNumberField.setMultiLine(false);
    setUpNumberField(barNumberField);
    barNumberField.setInputRestrictions(kMaxBarDigits, "-0123456789");
    barNumberField.setSelectAllWhenFocused(true);
    barNumberField.setText("1", false);
    barNumberField.onReturnKey = [this] { applyBarNumber(); };
    barNumberField.onEscapeKey = [this] { barNumberField.giveAwayKeyboardFocus(); };
    addAndMakeVisible(barNumberField);

    // The display offset field: like the other number fields it takes the keyboard focus while the user types, and
    // commits on Return or when it loses the focus. A text that is not a whole number goes back to the current value.
    offsetField.setWantsKeyboardFocus(true);
    offsetField.setMouseClickGrabsKeyboardFocus(true);
    offsetField.setMultiLine(false);
    offsetField.setInputRestrictions(kMaxOffsetChars, "+-0123456789");
    offsetField.setSelectAllWhenFocused(true);
    setUpNumberField(offsetField);
    offsetField.setTooltip("Display offset in milliseconds, -2000 to +2000. Positive moves the cursor ahead of the "
                           "host position (to make up for a late display), negative moves it behind");
    offsetField.onReturnKey = [this]
    {
        commitOffsetField();
        releaseKeyboardFocus();
    };
    offsetField.onEscapeKey = [this]
    {
        offsetEditing = false;
        setOffsetFieldText(formatOffsetText(displayOffsetMs));
        releaseKeyboardFocus();
    };
    offsetField.onTextChange = [this] { offsetEditing = true; }; // not sent for setText(..., false)
    // TextEditor reports the loss of the focus late (as a queued message): by then the user may have clicked into the
    // field again, which must not commit what is being typed.
    offsetField.onFocusLost = [this]
    {
        if (!offsetField.hasKeyboardFocus(false))
            commitOffsetField();
    };
    addAndMakeVisible(offsetField);
    offsetMinusButton.setConnectedEdges(juce::Button::ConnectedOnRight);
    offsetPlusButton.setConnectedEdges(juce::Button::ConnectedOnLeft);
    offsetMinusButton.setTooltip("Offset -5 ms (Shift: -1 ms)");
    offsetPlusButton.setTooltip("Offset +5 ms (Shift: +1 ms)");
    // The typed text is committed here, before the step: the field reports the loss of the focus only later.
    offsetMinusButton.onClick = [this]
    {
        commitOffsetField();
        releaseKeyboardFocus();
        stepDisplayOffset(-1);
    };
    offsetPlusButton.onClick = [this]
    {
        commitOffsetField();
        releaseKeyboardFocus();
        stepDisplayOffset(1);
    };
    setOffsetFieldText(formatOffsetText(displayOffsetMs));

    // Follow and Embed: icon toggles, on in blue like the other toggles.
    for (auto* toggle : {&followToggle, &embedToggle})
        toggle->setClickingTogglesState(true);
    followToggle.setTooltip("Follow the DAW playhead (off: the cursor stops)");
    embedToggle.setTooltip("Embed score in project: save a copy of the score in the DAW project, so that it opens "
                           "even when the file is gone or moved. Turning this on copies the score shown now into the "
                           "project; saving the project then stores that copy");
    applyButton.setTooltip("Apply: the typed DAW bar becomes bar 1 of the score");
    saveVersionButton.setTooltip("Copy the score file that is shown into the DAW project, replacing the copy saved there "
                                 "(a restored score is never copied by itself)");
    setCurrentBarButton.setTooltip("Make the bar where the DAW's playhead is now bar 1 of the score");
    loadNetworkButton.setTooltip("Opens the score file that the saved project points to, on a network location");

    // Standalone row 2.
    for (auto* label : {&tempoLabel, &bpmUnitLabel, &rateLabel})
    {
        label->setColour(juce::Label::textColourId, juce::Colour(0xffc8c8d0));
        label->setInterceptsMouseClicks(false, false);
    }
    tempoLabel.setText("Tempo", juce::dontSendNotification);
    bpmUnitLabel.setText("BPM", juce::dontSendNotification);
    rateLabel.setText("x", juce::dontSendNotification);
    rateLabel.setJustificationType(juce::Justification::centredRight);

    startButton.setTooltip("Back to the start (Home)");
    playPauseButton.setTooltip("Play or pause (Space)");
    repeatButton.setClickingTogglesState(true);
    repeatButton.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff3d6fb5));
    repeatButton.setTooltip(kRepeatTooltip);
    for (auto* button : {&scoreTempoButton, &manualTempoButton})
    {
        button->setRadioGroupId(kTempoRadioGroup);
        button->setClickingTogglesState(true);
        button->setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff3d6fb5));
    }
    scoreTempoButton.setConnectedEdges(juce::Button::ConnectedOnRight);
    manualTempoButton.setConnectedEdges(juce::Button::ConnectedOnLeft);
    scoreTempoButton.setToggleState(true, juce::dontSendNotification);
    scoreTempoButton.setTooltip("Tempo: Score (follow the tempo written in the score)");
    manualTempoButton.setTooltip("Tempo: Manual (use the BPM you type)");

    // The two number fields take the keyboard focus while the user types and give it back on Return, Escape or a
    // click elsewhere (the focus home of the standalone app, or nobody in the plugin build).
    bpmField.setWantsKeyboardFocus(true);
    bpmField.setMouseClickGrabsKeyboardFocus(true);
    bpmField.setMultiLine(false);
    setUpNumberField(bpmField);
    bpmField.setInputRestrictions(kMaxTempoChars, "0123456789.");
    bpmField.setSelectAllWhenFocused(true);
    bpmField.setDrawsOutlineWhenDisabled(true); // dimmed while Tempo is Score (setStandaloneSettings)
    bpmField.onReturnKey = [this]
    {
        commitBpmField();
        releaseKeyboardFocus();
    };
    bpmField.onEscapeKey = [this]
    {
        setBpmFieldText(formatNumber(standaloneSettings.manualBpm));
        releaseKeyboardFocus();
    };
    bpmField.onFocusLost = [this] { commitBpmField(); };
    addAndMakeVisible(bpmField);

    rateField.setWantsKeyboardFocus(true);
    rateField.setMouseClickGrabsKeyboardFocus(true);
    rateField.setMultiLine(false);
    setUpNumberField(rateField);
    rateField.setInputRestrictions(kMaxTempoChars, "0123456789.%");
    rateField.setSelectAllWhenFocused(true);
    rateField.setTooltip("Playback speed in percent (10-200)");
    rateField.onReturnKey = [this]
    {
        commitRateField();
        releaseKeyboardFocus();
    };
    rateField.onEscapeKey = [this]
    {
        setRateFieldText(formatRateText(standaloneSettings.rate));
        releaseKeyboardFocus();
    };
    rateField.onFocusLost = [this] { commitRateField(); };
    addAndMakeVisible(rateField);
    rateMenuButton.setTooltip("Choose a playback speed");

    // The metronome: a toggle, a loudspeaker icon, a volume slider and its value. None takes the keyboard focus (NFR-8).
    for (juce::Component* component :
         {static_cast<juce::Component*>(&countInButton), static_cast<juce::Component*>(&metronomeButton),
          static_cast<juce::Component*>(&volumeIcon),
          static_cast<juce::Component*>(&volumeSlider), static_cast<juce::Component*>(&volumeValueLabel)})
    {
        makeNonFocusable(*component);
        addAndMakeVisible(*component);
    }
    volumeValueLabel.setColour(juce::Label::textColourId, juce::Colour(0xffc8c8d0));
    volumeValueLabel.setJustificationType(juce::Justification::centredLeft);
    volumeValueLabel.setBorderSize({1, 2, 1, 1}); // close to the slider, whose track already ends inside its bounds
    volumeValueLabel.setInterceptsMouseClicks(false, false);
    metronomeButton.setClickingTogglesState(true);
    metronomeButton.setTooltip("Metronome click, on every beat of the bar (accent on the first). It follows the score "
                               "tempo or the manual BPM, and the "
                               "playback speed (off by default)");
    volumeSlider.setRange(0.0, 1.0, 0.01);
    volumeSlider.setValue(core::kDefaultMetronomeVolume, juce::dontSendNotification);
    volumeSlider.setDoubleClickReturnValue(true, core::kDefaultMetronomeVolume);
    volumeSlider.setColour(juce::Slider::backgroundColourId, juce::Colour(0xff3a3a44));
    volumeSlider.setColour(juce::Slider::trackColourId, juce::Colour(0xff3d6fb5));
    volumeSlider.setColour(juce::Slider::thumbColourId, juce::Colour(0xffc8c8d0));
    volumeSlider.setTooltip("Click volume (double-click for the default)");
    // The value as a percentage of the slider (the gain follows a dB curve, see core::metronomeGain), in the label
    // beside it and in a bubble above it while it is dragged (the bubble is a child of the panel: no window of its own).
    volumeSlider.textFromValueFunction = [](double value)
    { return juce::String(juce::roundToInt(value * 100.0)) + "%"; };
    volumeSlider.setPopupDisplayEnabled(true, false, this);
    const auto reportMetronome = [this]
    {
        updateVolumeReadout();
        if (onMetronomeChanged)
            onMetronomeChanged(core::MetronomeSettings{metronomeButton.getToggleState(), volumeSlider.getValue()});
    };
    // The count-in toggle: the same setting as the Count-in check box of the practice panel (the editor keeps it and
    // shows it on both). The number of bars and "before every pass" are set in the panel only.
    countInButton.setClickingTogglesState(true);
    countInButton.setTooltip(kCountInTooltip);
    countInButton.onClick = [this]
    {
        releaseKeyboardFocus();
        if (onCountInToggled)
            onCountInToggled(countInButton.getToggleState());
    };
    metronomeButton.onClick = [this, reportMetronome]
    {
        releaseKeyboardFocus();
        reportMetronome();
    };
    volumeSlider.onValueChange = reportMetronome;
    volumeSlider.onDragEnd = [] { releaseKeyboardFocus(); };
    updateVolumeReadout();

    startButton.onClick = [this]
    {
        releaseKeyboardFocus();
        if (onStartRequested)
            onStartRequested();
    };
    playPauseButton.onClick = [this]
    {
        releaseKeyboardFocus();
        if (onPlayPauseRequested)
            onPlayPauseRequested();
    };
    repeatButton.onClick = [this]
    {
        releaseKeyboardFocus();
        if (onRepeatToggled)
            onRepeatToggled(repeatButton.getToggleState());
    };
    scoreTempoButton.onClick = [this]
    {
        releaseKeyboardFocus();
        if (scoreTempoButton.getToggleState() && onTempoModeChanged)
            onTempoModeChanged(core::TempoMode::Score);
    };
    manualTempoButton.onClick = [this]
    {
        releaseKeyboardFocus();
        if (manualTempoButton.getToggleState() && onTempoModeChanged)
            onTempoModeChanged(core::TempoMode::Manual);
    };
    rateMenuButton.onClick = [this]
    {
        releaseKeyboardFocus();
        showRateMenu();
    };
    setStandaloneSettings(standaloneSettings);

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
    saveVersionButton.onClick = [this]
    {
        releaseKeyboardFocus();
        if (onSaveVersion)
            onSaveVersion();
    };
    loadNetworkButton.onClick = [this]
    {
        releaseKeyboardFocus();
        if (onLoadFromNetwork)
            onLoadFromNetwork();
    };
    applyButton.onClick = [this] { applyBarNumber(); };
    expandRepeatsButton.onClick = [this]
    {
        releaseKeyboardFocus();
        if (onExpandRepeatsChanged)
            onExpandRepeatsChanged(expandRepeatsButton.getToggleState());
    };
    followToggle.onClick = [this]
    {
        releaseKeyboardFocus();
        if (onFollowChanged)
            onFollowChanged(followToggle.getToggleState());
    };
    embedToggle.onClick = [this]
    {
        releaseKeyboardFocus();
        if (onEmbedChanged)
            onEmbedChanged(embedToggle.getToggleState());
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
    pageViewButton.onClick = [this]
    {
        releaseKeyboardFocus();
        if (pageViewButton.getToggleState() && onLayoutModeChanged)
            onLayoutModeChanged(core::LayoutMode::Page);
    };
    rowViewButton.onClick = [this]
    {
        releaseKeyboardFocus();
        if (rowViewButton.getToggleState() && onLayoutModeChanged)
            onLayoutModeChanged(core::LayoutMode::Horizontal);
    };
    tabNotationButton.onClick = [this] { notationButtonClicked(tabNotationButton); };
    staffNotationButton.onClick = [this] { notationButtonClicked(staffNotationButton); };
    pinHeaderToggle.onClick = [this]
    {
        releaseKeyboardFocus();
        if (onPinHeaderChanged)
            onPinHeaderChanged(pinHeaderToggle.getToggleState());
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
    darkScoreButton.onClick = [this]
    {
        releaseKeyboardFocus();
        if (onDarkScoreToggled)
            onDarkScoreToggled(darkScoreButton.getToggleState());
    };
    practiceButton.onClick = [this]
    {
        releaseKeyboardFocus();
        if (onPracticeToggled)
            onPracticeToggled(practiceButton.getToggleState());
    };

    setZoom(zoom);
    updateRowVisibility();
}

void ControlPanel::updateRowVisibility()
{
    // The row 2 of the plugin and the one of the standalone app share the toggles, the message and the right edge.
    for (juce::Component* component :
         {static_cast<juce::Component*>(&setCurrentBarButton), static_cast<juce::Component*>(&barNumberLabel),
          static_cast<juce::Component*>(&barNumberField), static_cast<juce::Component*>(&applyButton)})
        component->setVisible(!standaloneMode);
    loadNetworkButton.setVisible(networkLoadVisible && !standaloneMode);
    saveVersionButton.setVisible(saveVersionVisible && !standaloneMode);
    embedToggle.setVisible(!standaloneMode); // the standalone app never embeds the score
    // The display offset makes up for the latency of the host; the standalone app has none.
    for (juce::Component* component :
         {static_cast<juce::Component*>(&offsetLabel), static_cast<juce::Component*>(&offsetField),
          static_cast<juce::Component*>(&offsetUnitLabel), static_cast<juce::Component*>(&offsetMinusButton),
          static_cast<juce::Component*>(&offsetPlusButton)})
        component->setVisible(!standaloneMode);

    for (juce::Component* component :
         {static_cast<juce::Component*>(&startButton), static_cast<juce::Component*>(&playPauseButton),
          static_cast<juce::Component*>(&repeatButton), static_cast<juce::Component*>(&tempoLabel),
          static_cast<juce::Component*>(&scoreTempoButton), static_cast<juce::Component*>(&manualTempoButton),
          static_cast<juce::Component*>(&bpmField),
          static_cast<juce::Component*>(&bpmUnitLabel), static_cast<juce::Component*>(&rateLabel),
          static_cast<juce::Component*>(&rateField), static_cast<juce::Component*>(&rateMenuButton),
          static_cast<juce::Component*>(&countInButton), static_cast<juce::Component*>(&metronomeButton),
          static_cast<juce::Component*>(&volumeIcon), static_cast<juce::Component*>(&volumeSlider),
          static_cast<juce::Component*>(&volumeValueLabel)})
        component->setVisible(standaloneMode);
    // The standalone app always follows its own playback: no Follow toggle (owner's decision, 2026-11-28).
    followToggle.setVisible(!standaloneMode);
}

void ControlPanel::setPlaying(bool playing)
{
    playPauseButton.setIcon(playing ? TransportIconButton::Icon::Pause : TransportIconButton::Icon::Play);
}

void ControlPanel::setRepeat(bool enabled)
{
    repeatButton.setToggleState(enabled, juce::dontSendNotification);
}

void ControlPanel::setCountIn(bool enabled)
{
    countInButton.setToggleState(enabled, juce::dontSendNotification);
}

void ControlPanel::setDarkScore(bool enabled)
{
    darkScoreButton.setToggleState(enabled, juce::dontSendNotification);
}

void ControlPanel::setPracticeLocked(bool locked)
{
    if (practiceLocked == locked)
        return;
    practiceLocked = locked;
    using core::license::PracticeFeature;
    repeatButton.setEnabled(!locked);
    repeatButton.setTooltip(locked ? juce::String(core::license::lockedFeatureNotice(PracticeFeature::Repeat))
                                   : juce::String(kRepeatTooltip));
    practiceButton.setTooltip(locked ? juce::String(core::license::kPracticeLockedTooltip)
                                     : juce::String(kPracticeTooltip));
    countInButton.setEnabled(!locked);
    countInButton.setTooltip(locked ? juce::String(core::license::lockedFeatureNotice(PracticeFeature::CountIn))
                                    : juce::String(kCountInTooltip));
}

void ControlPanel::setStandaloneSettings(const core::StandaloneSettings& settings)
{
    standaloneSettings = core::sanitizedStandalone(settings);
    const bool manual = standaloneSettings.tempoMode == core::TempoMode::Manual;
    (manual ? manualTempoButton : scoreTempoButton).setToggleState(true, juce::dontSendNotification);
    bpmField.setEnabled(manual);
    // While Tempo is Score the field cannot be typed into, and its text, frame and unit are drawn at 50% (the rule
    // of the toolbar for what is disabled; a disabled TextEditor does not dim its text by itself). The field still
    // shows the manual tempo, not the tempo of the score.
    const auto dimmed = [manual](juce::Colour colour) { return manual ? colour : colour.withMultipliedAlpha(0.5f); };
    auto& panelLookAndFeel = getLookAndFeel();
    bpmField.applyColourToAllText(dimmed(panelLookAndFeel.findColour(juce::TextEditor::textColourId)), true);
    bpmField.setColour(juce::TextEditor::outlineColourId,
                       dimmed(panelLookAndFeel.findColour(juce::TextEditor::outlineColourId)));
    bpmUnitLabel.setColour(juce::Label::textColourId, dimmed(juce::Colour(0xffc8c8d0)));
    bpmField.setTooltip(manual ? "Manual tempo in quarter notes per minute (20-400)"
                               : "Manual tempo (used with Tempo: Manual)");
    if (!bpmField.hasKeyboardFocus(false))
        setBpmFieldText(formatNumber(standaloneSettings.manualBpm));
    if (!rateField.hasKeyboardFocus(false) && !trainerRateShown)
        setRateFieldText(formatRateText(standaloneSettings.rate));
}

void ControlPanel::setTrainerRate(std::optional<double> trainerRate)
{
    if (trainerRateShown == trainerRate)
        return;
    const bool locked = trainerRate.has_value();
    const bool wasLocked = trainerRateShown.has_value();
    trainerRateShown = trainerRate;
    if (locked && !wasLocked && rateField.hasKeyboardFocus(false))
        releaseKeyboardFocus(); // what was being typed is dropped: the trainer has the speed now
    rateField.setReadOnly(locked);
    rateField.setWantsKeyboardFocus(!locked);
    rateField.setMouseClickGrabsKeyboardFocus(!locked);
    rateMenuButton.setEnabled(!locked);
    rateField.setColour(juce::TextEditor::outlineColourId,
                        locked ? juce::Colour(0xff3d6fb5) : getLookAndFeel().findColour(juce::TextEditor::outlineColourId));
    rateField.setColour(juce::TextEditor::focusedOutlineColourId,
                        locked ? juce::Colour(0xff3d6fb5)
                               : getLookAndFeel().findColour(juce::TextEditor::focusedOutlineColourId));
    rateField.setTooltip(locked ? "Speed trainer is controlling the speed" : "Playback speed in percent (10-200)");
    setRateFieldText(formatRateText(locked ? *trainerRate : standaloneSettings.rate));
    rateField.repaint();
}

void ControlPanel::setMetronomeSettings(const core::MetronomeSettings& settings)
{
    const auto clean = core::sanitizedMetronome(settings);
    metronomeButton.setToggleState(clean.enabled, juce::dontSendNotification);
    if (!volumeSlider.isMouseButtonDown())
        volumeSlider.setValue(clean.volume, juce::dontSendNotification);
    updateVolumeReadout();
}

void ControlPanel::updateVolumeReadout()
{
    const auto value = volumeSlider.getValue();
    volumeValueLabel.setText(volumeSlider.getTextFromValue(value), juce::dontSendNotification);
    volumeIcon.setState(value, metronomeButton.getToggleState());
}

void ControlPanel::setBpmFieldText(const juce::String& text)
{
    bpmField.setText(text, false);
    bpmShownText = bpmField.getText(); // what the field really holds (input restrictions may change the text)
}

void ControlPanel::setRateFieldText(const juce::String& text)
{
    rateField.setText(text, false);
    rateShownText = rateField.getText();
}

void ControlPanel::commitBpmField()
{
    const auto text = bpmField.getText();
    // Only a text that the user changed is committed: clicking into the field and out again must not round a
    // restored value (a rate of 12.34% shows as 12.3%).
    if (text == bpmShownText)
        return;
    const auto value = core::parseTypedNumber(text.toStdString());
    if (!value)
    {
        setFieldFeedback(FeedbackField::Bpm, "Enter a tempo between 20 and 400 BPM.", true);
        setBpmFieldText(formatNumber(standaloneSettings.manualBpm));
        return;
    }

    const double bpm = std::clamp(*value, core::kMinManualBpm, core::kMaxManualBpm);
    if (bpm != *value)
        setFieldFeedback(FeedbackField::Bpm, "The tempo is limited to 20-400 BPM.", false);
    else
        clearFieldFeedback(FeedbackField::Bpm); // a good value: the field's complaint about an earlier one goes
    setBpmFieldText(formatNumber(bpm));
    if (bpm != standaloneSettings.manualBpm)
    {
        standaloneSettings.manualBpm = bpm;
        if (onManualBpmApplied)
            onManualBpmApplied(bpm);
    }
}

void ControlPanel::commitRateField()
{
    const auto text = rateField.getText();
    if (text == rateShownText || trainerRateShown)
        return;
    const auto value = core::parseTypedNumber(text.toStdString());
    if (!value)
    {
        setFieldFeedback(FeedbackField::Rate, "Enter a speed between 10 and 200 percent.", true);
        setRateFieldText(formatRateText(standaloneSettings.rate));
        return;
    }

    const double rate = std::clamp(*value / 100.0, core::kMinPlaybackRate, core::kMaxPlaybackRate);
    if (rate != *value / 100.0)
        setFieldFeedback(FeedbackField::Rate, "The speed is limited to 10-200%.", false);
    else
        clearFieldFeedback(FeedbackField::Rate);
    setRateFieldText(formatRateText(rate));
    if (rate != standaloneSettings.rate)
    {
        standaloneSettings.rate = rate;
        if (onRateApplied)
            onRateApplied(rate);
    }
}

void ControlPanel::setOffsetFieldText(const juce::String& text)
{
    offsetField.setText(text, false);
    offsetShownText = offsetField.getText(); // what the field really holds (input restrictions may change the text)
}

void ControlPanel::commitOffsetField()
{
    const bool wasEditing = offsetEditing;
    offsetEditing = false;
    const auto text = offsetField.getText().trim();
    // Only a text that the user changed is committed: clicking into the field and out again keeps a restored value
    // that is not a whole number as it is. The field then shows the current value again (it may have been set from
    // outside while the user had it).
    if (offsetField.getText() == offsetShownText)
    {
        if (wasEditing || !offsetField.hasKeyboardFocus(false))
            setOffsetFieldText(formatOffsetText(displayOffsetMs));
        return;
    }

    const auto value = core::parseDecimalInteger(std::string_view(text.toRawUTF8(), text.getNumBytesAsUTF8()), 16);
    if (!value)
    {
        setFieldFeedback(FeedbackField::Offset, "Enter whole ms, e.g. -40.", true);
        setOffsetFieldText(formatOffsetText(displayOffsetMs));
        return;
    }

    const double wanted = static_cast<double>(*value); // saturated to +-INT64_MAX: far beyond the limit, so it clamps
    const double offset = wholeOffsetMs(wanted);
    if (offset != wanted)
        setFieldFeedback(FeedbackField::Offset, "Limited to +-2000 ms.", false);
    else
        clearFieldFeedback(FeedbackField::Offset);
    applyDisplayOffset(offset);
}

void ControlPanel::applyDisplayOffset(double milliseconds)
{
    const double offset = wholeOffsetMs(milliseconds);
    setOffsetFieldText(formatOffsetText(offset));
    offsetMinusButton.setEnabled(offset > -kMaxOffsetMs);
    offsetPlusButton.setEnabled(offset < kMaxOffsetMs);
    if (offset == displayOffsetMs)
        return;
    displayOffsetMs = offset;
    if (onDisplayOffsetChanged)
        onDisplayOffsetChanged(offset);
}

void ControlPanel::stepDisplayOffset(int direction)
{
    const int step = juce::ModifierKeys::getCurrentModifiers().isShiftDown() ? kOffsetFineStepMs : kOffsetStepMs;
    // From the whole number that the field shows (a restored offset may be a fraction of a millisecond).
    applyDisplayOffset(wholeOffsetMs(displayOffsetMs) + direction * step);
    clearFieldFeedback(FeedbackField::Offset); // a step lands on a good value
}

void ControlPanel::setDisplayOffset(double milliseconds)
{
    displayOffsetMs = std::isfinite(milliseconds) ? std::clamp(milliseconds, -kMaxOffsetMs, kMaxOffsetMs) : 0.0;
    const double whole = wholeOffsetMs(displayOffsetMs);
    offsetMinusButton.setEnabled(whole > -kMaxOffsetMs);
    offsetPlusButton.setEnabled(whole < kMaxOffsetMs);
    if (!offsetEditing && !offsetField.hasKeyboardFocus(false))
        setOffsetFieldText(formatOffsetText(displayOffsetMs));
}

void ControlPanel::showRateMenu()
{
    juce::PopupMenu menu;
    for (std::size_t i = 0; i < core::kRatePercentSteps.size(); ++i)
    {
        const int percent = core::kRatePercentSteps[i];
        menu.addItem(juce::PopupMenu::Item(juce::String(percent) + "%")
                         .setID(kMenuIdBase + static_cast<int>(i))
                         .setTicked(std::abs(standaloneSettings.rate * 100.0 - percent) < 0.05));
    }

    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&rateMenuButton),
                       [safeThis = juce::Component::SafePointer<ControlPanel>(this)](int result)
                       {
                           if (safeThis == nullptr || result < kMenuIdBase)
                               return;
                           const auto index = static_cast<std::size_t>(result - kMenuIdBase);
                           if (index >= core::kRatePercentSteps.size())
                               return;
                           const double rate = core::kRatePercentSteps[index] / 100.0;
                           safeThis->standaloneSettings.rate = rate;
                           safeThis->setRateFieldText(formatRateText(rate));
                           safeThis->clearFieldFeedback(FeedbackField::Rate); // a speed from the list is a good one
                           if (safeThis->onRateApplied)
                               safeThis->onRateApplied(rate);
                       });
}

// ------------------------------------------------------------------------------------------------
// The track list (a row of the track menu)
// ------------------------------------------------------------------------------------------------

/**
 * One row of the track menu: a check box, the name of the track and its own [TAB] and treble clef toggles. Not
 * triggered by a click (so the menu stays open): it handles its own clicks, and takes no keyboard focus. It reads what
 * it shows from the panel (tracks and trackStates) in refresh(), which the panel calls whenever the choice changes.
 */
class ControlPanel::TrackRow final : public juce::PopupMenu::CustomComponent
{
public:
    static constexpr int kWidth = 340;
    static constexpr int kHeight = 28;
    static constexpr int kCheckX = 8;
    static constexpr int kCheckSize = 14;
    static constexpr int kNameX = 32;
    static constexpr int kButtonWidth = 30;
    static constexpr int kRightPad = 8;
    static constexpr int kButtonsX = kWidth - kRightPad - 2 * kButtonWidth;

    /** The right end of the text: before the toggles, or the row's right padding when the row has none. */
    static int textRight(const TrackChoice& choice) { return choice.canShowTab ? kButtonsX - 6 : kWidth - kRightPad; }

    TrackRow(ControlPanel& owner, int trackIndex)
        : juce::PopupMenu::CustomComponent(false)
        , panel(&owner)
        , index(trackIndex)
        , tabButton(GlyphToggleButton::Face::Tab)
        , staffButton(GlyphToggleButton::Face::Staff)
    {
        makeNonFocusable(*this);
        for (auto* button : {&tabButton, &staffButton})
        {
            makeNonFocusable(*button);
            addAndMakeVisible(*button);
        }
        tabButton.setConnectedEdges(juce::Button::ConnectedOnRight);
        staffButton.setConnectedEdges(juce::Button::ConnectedOnLeft);
        tabButton.setTooltip(kTabTooltip);
        staffButton.setTooltip(kStaffTooltip);
        tabButton.onClick = [this] { notationClicked(tabButton); };
        staffButton.onClick = [this] { notationClicked(staffButton); };
        refresh();
    }

    void getIdealSize(int& idealWidth, int& idealHeight) override
    {
        idealWidth = kWidth;
        idealHeight = kHeight;
    }

    void resized() override
    {
        const int top = (getHeight() - 22) / 2;
        tabButton.setBounds(getWidth() - kRightPad - 2 * kButtonWidth, top, kButtonWidth, 22);
        staffButton.setBounds(getWidth() - kRightPad - kButtonWidth, top, kButtonWidth, 22);
    }

    /**
     * Takes over what the panel says about this track: the toggles, and the check box and the text (painted from it).
     */
    void refresh()
    {
        if (panel == nullptr || index < 0 || static_cast<std::size_t>(index) >= panel->tracks.size())
            return;
        const auto& choice = panel->tracks[static_cast<std::size_t>(index)];
        const auto state = panel->trackStateAt(static_cast<std::size_t>(index));
        const bool usable = rowUsable();
        const core::NotationMode mode = choice.canShowTab ? state.notation : core::NotationMode::Standard;
        // A track without tablature (drums, an instrument without strings, a grand staff) has no toggles: its row shows
        // none (the toolbar's toggles skip it).
        tabButton.setVisible(choice.canShowTab);
        staffButton.setVisible(choice.canShowTab);
        tabButton.setEnabled(usable && choice.canShowTab);
        staffButton.setEnabled(usable && choice.canShowTab);
        tabButton.setToggleState(core::tabToggleOn(mode), juce::dontSendNotification);
        staffButton.setToggleState(core::standardToggleOn(mode), juce::dontSendNotification);
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        if (panel == nullptr || index < 0 || static_cast<std::size_t>(index) >= panel->tracks.size())
            return;
        const auto& choice = panel->tracks[static_cast<std::size_t>(index)];
        const auto state = panel->trackStateAt(static_cast<std::size_t>(index));
        const bool usable = rowUsable();
        const bool lastShown = state.shown && panel->shownTrackCount() <= 1; // cannot be unticked
        const bool highlighted = isItemHighlighted() && usable;

        if (highlighted)
            g.fillAll(findColour(juce::PopupMenu::highlightedBackgroundColourId));
        const auto text = findColour(highlighted ? juce::PopupMenu::highlightedTextColourId : juce::PopupMenu::textColourId);
        const float alpha = usable ? 1.0f : 0.45f;

        // The check box.
        const auto box = juce::Rectangle<float>(static_cast<float>(kCheckX),
                                                0.5f * static_cast<float>(getHeight() - kCheckSize),
                                                static_cast<float>(kCheckSize), static_cast<float>(kCheckSize));
        const float boxAlpha = lastShown ? std::min(alpha, 0.6f) : alpha;
        if (state.shown)
        {
            g.setColour(juce::Colour(0xff3d6fb5).withMultipliedAlpha(boxAlpha));
            g.fillRoundedRectangle(box, 2.0f);
            juce::Path tick;
            tick.startNewSubPath(box.getX() + 3.0f, box.getCentreY());
            tick.lineTo(box.getX() + 6.0f, box.getBottom() - 4.0f);
            tick.lineTo(box.getRight() - 3.0f, box.getY() + 3.5f);
            g.setColour(juce::Colours::white.withMultipliedAlpha(boxAlpha));
            g.strokePath(tick, juce::PathStrokeType(1.8f));
        }
        else
        {
            g.setColour(text.withMultipliedAlpha(0.8f * boxAlpha));
            g.drawRoundedRectangle(box.reduced(0.6f), 2.0f, 1.2f);
        }

        // The name (cut with an ellipsis) and, for a row that cannot be used, why.
        const juce::Font font = fonts().regular(13.0f);
        g.setFont(font);
        juce::String note;
        if (!choice.selectable)
            note = "(not supported yet)";
        else if (!usable)
            note = "(up to " + juce::String(static_cast<int>(core::kMaxShownTracks)) + " tracks)";
        auto area = juce::Rectangle<int>(kNameX, 0, textRight(choice) - kNameX, getHeight());
        // The widths are measured once per text (shaping the text is not free, and a menu
        // repaints on every mouse move).
        if (labelWidth < 0)
            labelWidth = textWidthOf(font, choice.label) + 2;
        int noteWidth = 0;
        if (note.isNotEmpty())
        {
            int& cached = choice.selectable ? cappedNoteWidth : unsupportedNoteWidth;
            if (cached < 0)
                cached = textWidthOf(font, note) + 6;
            noteWidth = cached;
        }
        const int nameRoom = std::max(0, area.getWidth() - noteWidth);
        const int nameWidth = std::min(labelWidth, nameRoom);
        g.setColour(text.withMultipliedAlpha(alpha));
        g.drawText(choice.label, area.removeFromLeft(nameWidth), juce::Justification::centredLeft, true);
        if (note.isNotEmpty())
        {
            g.setColour(text.withMultipliedAlpha(0.6f));
            g.drawText(note, area.withTrimmedLeft(6), juce::Justification::centredLeft, true);
        }
    }

    void mouseUp(const juce::MouseEvent& event) override
    {
        if (panel == nullptr || !rowUsable() || !event.mouseWasClicked())
            return;
        if (event.x >= kButtonsX && panel->tracks[static_cast<std::size_t>(index)].canShowTab)
            return; // the toggles take their own clicks
        const auto state = panel->trackStateAt(static_cast<std::size_t>(index));
        if (event.x < kNameX - 4)
        {
            // The check box. The last shown track cannot be unticked.
            if (state.shown && panel->shownTrackCount() <= 1)
                return;
            if (panel->onTrackToggled)
                panel->onTrackToggled(index, !state.shown);
            if (panel != nullptr)
                panel->refreshTrackRows();
            return;
        }
        // The name: this track only, as the menu has always done; and the menu closes, as it always did. (Closing this
        // row's own menu leaves any other menu alone. Nothing of the row is touched after it.)
        const auto safePanel = panel;
        const juce::Component::SafePointer<juce::Component> self(this);
        if (safePanel->onTrackSelected)
            safePanel->onTrackSelected(index);
        if (self != nullptr)
            triggerMenuItem();
    }

private:
    /**
     * The fonts of the editor; only while the panel is alive (the menu is closed before the panel goes: ~ControlPanel).
     */
    const ScoreFonts& fonts() const
    {
        jassert(panel != nullptr);
        return panel->fonts;
    }

    /** A row can be used when its track can be drawn and it is shown already or there is room for one more. */
    bool rowUsable() const
    {
        if (panel == nullptr || index < 0 || static_cast<std::size_t>(index) >= panel->tracks.size())
            return false;
        const auto state = panel->trackStateAt(static_cast<std::size_t>(index));
        return panel->tracks[static_cast<std::size_t>(index)].selectable &&
               (state.shown || panel->shownTrackCount() < core::kMaxShownTracks);
    }

    void notationClicked(GlyphToggleButton& clicked)
    {
        // The same rule as the toolbar toggles: both on = both; the last one on cannot be turned off.
        const auto mode = core::notationFromToggles(tabButton.getToggleState(), staffButton.getToggleState());
        if (!mode)
        {
            clicked.setToggleState(true, juce::dontSendNotification);
            return;
        }
        if (panel != nullptr && panel->onTrackNotationChanged)
            panel->onTrackNotationChanged(index, *mode);
        refresh(); // what the editor made of it (it may have refused)
    }

    juce::Component::SafePointer<ControlPanel> panel;
    const int index;
    // Widths of the texts, measured on the first paint (-1 = not yet): the name and the two notes.
    int labelWidth = -1;
    int cappedNoteWidth = -1;
    int unsupportedNoteWidth = -1;
    GlyphToggleButton tabButton;
    GlyphToggleButton staffButton;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TrackRow)
};

std::unique_ptr<juce::PopupMenu::CustomComponent> ControlPanel::createTrackRow(int index)
{
    if (index < 0 || static_cast<std::size_t>(index) >= tracks.size())
        return nullptr;
    return std::make_unique<TrackRow>(*this, index);
}

TrackShowState ControlPanel::trackStateAt(std::size_t index) const
{
    return index < trackStates.size() ? trackStates[index] : TrackShowState{};
}

std::size_t ControlPanel::shownTrackCount() const
{
    return static_cast<std::size_t>(std::count_if(trackStates.begin(), trackStates.end(),
                                                  [](const TrackShowState& state) { return state.shown; }));
}

void ControlPanel::refreshTrackRows()
{
    std::erase_if(trackRows, [](const auto& row) { return row == nullptr; });
    for (const auto& row : trackRows)
        if (auto* trackRow = dynamic_cast<TrackRow*>(row.getComponent()))
            trackRow->refresh();
}

void ControlPanel::dismissTrackMenu()
{
    if (!trackMenuOpen)
        return;
    trackMenuOpen = false; // (the menu is going: asking again does nothing)
    // A row ends its own menu and no other one; with no row in sight (it is already going) every menu is closed.
    bool closedByRow = false;
    for (const auto& row : trackRows)
        if (auto* trackRow = dynamic_cast<TrackRow*>(row.getComponent()))
            if (trackRow->isShowing())
            {
                trackRow->triggerMenuItem();
                closedByRow = true;
                break;
            }
    // Closing through a row leaves the window showing until a later callback, and this panel (with the fonts the rows
    // draw with) may be destroyed before that: the rows are hidden now so that nothing paints them any more.
    for (const auto& row : trackRows)
        if (row != nullptr)
            row->setVisible(false);
    trackRows.clear();
    if (!closedByRow)
        juce::PopupMenu::dismissAllActiveMenus();
}

ControlPanel::~ControlPanel()
{
    // The rows of an open track menu draw with the fonts of the editor, which go right after this panel, and call back
    // into it. The menu is closed at once: dismissAllActiveMenus makes the windows invisible (closing it through one of
    // its rows would leave it showing until a later callback), and the rows are hidden so that nothing paints them any
    // more. Closing every menu is fine when the panel goes.
    if (trackMenuOpen)
    {
        for (const auto& row : trackRows)
            if (row != nullptr)
                row->setVisible(false);
        juce::PopupMenu::dismissAllActiveMenus();
    }
    trackRows.clear();
}

void ControlPanel::showTrackMenu()
{
    if (tracks.empty())
        return;

    juce::PopupMenu menu;
    trackRows.clear();
    for (std::size_t i = 0; i < tracks.size(); ++i)
    {
        auto row = createTrackRow(static_cast<int>(i));
        trackRows.emplace_back(row.get());
        // (the text is only what a screen reader says: the row draws itself)
        juce::PopupMenu::Item item(tracks[i].label);
        item.setID(kMenuIdBase + static_cast<int>(i))
            .setEnabled(tracks[i].selectable)
            .setCustomComponent(juce::ReferenceCountedObjectPtr<juce::PopupMenu::CustomComponent>(row.release()));
        menu.addItem(std::move(item));
    }

    // The menu is a window of its own, but JUCE keeps it from taking the keyboard focus. Its rows are
    // not triggered by a click: the menu stays open while tracks are ticked, and it ends on a click
    // outside, Escape or a click on a name.
    trackMenuOpen = true;
    // withDeletionCheck only keeps the result of a menu that outlives the panel from being used; what protects against
    // a menu that is still showing when the panel is deleted is the dismissal in ~ControlPanel.
    // The generation tells the callback of an older menu (a quick reopen) from the one of the menu that is open now.
    const unsigned generation = ++trackMenuGeneration;
    menu.showMenuAsync(juce::PopupMenu::Options()
                           .withTargetComponent(&trackButton)
                           .withMinimumWidth(trackButton.getWidth())
                           .withDeletionCheck(*this),
                       [safeThis = juce::Component::SafePointer<ControlPanel>(this), generation](int)
                       {
                           if (safeThis == nullptr || generation != safeThis->trackMenuGeneration)
                               return;
                           safeThis->trackMenuOpen = false;
                           safeThis->trackRows.clear();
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

void ControlPanel::setTracks(std::vector<TrackChoice> choices, std::vector<TrackShowState> states, bool scoreLoaded)
{
    hasScore = scoreLoaded;
    const bool listChanged = choices != tracks;
    if (listChanged && trackMenuOpen)
        dismissTrackMenu(); // what the open menu offers is out of date
    tracks = std::move(choices);
    states.resize(tracks.size());
    trackStates = std::move(states);
    updateTrackButton();
    refreshTrackRows();
}

void ControlPanel::updateTrackButton()
{
    if (tracks.empty())
    {
        trackButton.setEnabled(false);
        trackButton.setSuffix({});
        trackButton.setTooltip("Choose the tracks to show");
        trackButton.setButtonText(hasScore ? "No tracks" : "No score");
        return;
    }

    trackButton.setEnabled(true);
    const auto first = std::find_if(trackStates.begin(), trackStates.end(), [](const TrackShowState& s) { return s.shown; });
    if (first == trackStates.end())
    {
        trackButton.setSuffix({});
        trackButton.setTooltip("Choose the tracks to show");
        trackButton.setButtonText("Track: -");
        return;
    }
    const auto& choice = tracks[static_cast<std::size_t>(first - trackStates.begin())];
    const std::size_t shownCount = shownTrackCount();
    trackButton.setButtonText("Track: " + choice.label + (choice.selectable ? "" : " (not supported)"));
    trackButton.setSuffix(core::trackCountSuffix(shownCount));
    if (shownCount <= 1)
    {
        trackButton.setTooltip("Choose the tracks to show");
    }
    else
    {
        juce::StringArray names;
        for (std::size_t i = 0; i < tracks.size(); ++i)
            if (trackStates[i].shown)
                names.add(tracks[i].label);
        trackButton.setTooltip("Shown: " + names.joinIntoString(", "));
    }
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
    if (networkLoadVisible == visible)
        return;
    networkLoadVisible = visible;
    updateRowVisibility();
    resized();
}

void ControlPanel::setSaveVersionVisible(bool visible)
{
    if (saveVersionVisible == visible)
        return;
    saveVersionVisible = visible;
    updateRowVisibility();
    resized();
}

void ControlPanel::mouseDown(const juce::MouseEvent&)
{
    // A click on the blank part of the panel ends editing of the bar number field.
    releaseKeyboardFocus();
}

void ControlPanel::setExpandRepeats(bool enabled)
{
    expandRepeatsButton.setToggleState(enabled, juce::dontSendNotification);
}

void ControlPanel::setFollow(bool enabled)
{
    followToggle.setToggleState(enabled, juce::dontSendNotification);
}

void ControlPanel::setEmbedEnabled(bool enabled)
{
    embedToggle.setToggleState(enabled, juce::dontSendNotification);
}

void ControlPanel::setScrollMode(core::AutoScrollMode mode)
{
    (mode == core::AutoScrollMode::Page ? pageScrollButton : smoothScrollButton)
        .setToggleState(true, juce::dontSendNotification);
}

void ControlPanel::setLayoutMode(core::LayoutMode mode)
{
    const bool row = mode == core::LayoutMode::Horizontal;
    (row ? rowViewButton : pageViewButton).setToggleState(true, juce::dontSendNotification);
    pinHeaderToggle.setVisible(row); // its slot stays reserved either way: nothing shifts when the layout changes
}

void ControlPanel::setPinHeader(bool pinned)
{
    pinHeaderToggle.setToggleState(pinned, juce::dontSendNotification);
}

void ControlPanel::setNotation(core::NotationMode mode, bool available, bool mixed)
{
    mixed = mixed && available;
    tabNotationButton.setEnabled(available);
    staffNotationButton.setEnabled(available);
    // Mixed: both toggles are off and drawn indeterminate; the first click then turns one on
    // (see notationButtonClicked).
    tabNotationButton.setToggleState(!mixed && core::tabToggleOn(mode), juce::dontSendNotification);
    staffNotationButton.setToggleState(!mixed && core::standardToggleOn(mode), juce::dontSendNotification);
    tabNotationButton.setIndeterminate(mixed);
    staffNotationButton.setIndeterminate(mixed);
    tabNotationButton.setTooltip(mixed ? kMixedNotationTooltip : kTabTooltip);
    staffNotationButton.setTooltip(mixed ? kMixedNotationTooltip : kStaffTooltip);
}

void ControlPanel::notationButtonClicked(GlyphToggleButton& clicked)
{
    releaseKeyboardFocus();
    const auto mode = core::notationFromToggles(tabNotationButton.getToggleState(), staffNotationButton.getToggleState());
    // The last toggle that is on cannot be turned off.
    if (!mode)
    {
        clicked.setToggleState(true, juce::dontSendNotification);
        return;
    }
    // A click settles a mixed state: the toggles now stand for one notation (the owner
    // answers with setNotation() as usual).
    tabNotationButton.setIndeterminate(false);
    staffNotationButton.setIndeterminate(false);
    if (onNotationChanged)
        onNotationChanged(*mode);
}

void ControlPanel::setBackToCursorVisible(bool visible)
{
    backToCursorButton.setVisible(visible);
}

void ControlPanel::setInfoShown(bool shown)
{
    infoButton.setToggleState(shown, juce::dontSendNotification);
}

void ControlPanel::setPracticeShown(bool shown)
{
    practiceButton.setToggleState(shown, juce::dontSendNotification);
}

void ControlPanel::setBarNumberText(const juce::String& text)
{
    if (!barNumberField.hasKeyboardFocus(false) && barNumberField.getText() != text)
        barNumberField.setText(text, false);
}

void ControlPanel::setFieldFeedback(FeedbackField field, const juce::String& text, bool isError)
{
    setFeedback(text, isError);
    feedbackField = field;
}

void ControlPanel::clearFieldFeedback(FeedbackField field)
{
    // Only the field's own message: a message of another field or of the editor (e.g. "Score bar 1 = DAW bar 5") stays.
    if (feedbackField == field)
        setFeedback({}, false);
}

void ControlPanel::setFeedback(const juce::String& text, bool isError)
{
    feedbackField = FeedbackField::None; // whoever calls this owns the message now
    feedbackLabel.setText(text, juce::dontSendNotification);
    feedbackLabel.setTooltip(text);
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
    tabNotationButton.setBounds(row1.removeFromLeft(CP::kNotationButtonWidth));
    staffNotationButton.setBounds(row1.removeFromLeft(CP::kNotationButtonWidth));
    row1.removeFromLeft(kGap);
    zoomOutButton.setBounds(row1.removeFromLeft(CP::kZoomStepWidth));
    zoomValueButton.setBounds(row1.removeFromLeft(CP::kZoomValueWidth));
    zoomInButton.setBounds(row1.removeFromLeft(CP::kZoomStepWidth));
    row1.removeFromLeft(kGap);
    pageViewButton.setBounds(row1.removeFromLeft(CP::kViewPageWidth));
    rowViewButton.setBounds(row1.removeFromLeft(CP::kViewRowWidth));
    row1.removeFromLeft(kGap);
    pinHeaderToggle.setBounds(row1.removeFromLeft(CP::kPinHeaderWidth));
    row1.removeFromLeft(kGap);
    scrollLabel.setBounds(row1.removeFromLeft(CP::kScrollLabelWidth));
    pageScrollButton.setBounds(row1.removeFromLeft(CP::kPageWidth));
    smoothScrollButton.setBounds(row1.removeFromLeft(CP::kSmoothWidth));
    row1.removeFromLeft(kGap);
    infoButton.setBounds(row1.removeFromRight(CP::kInfoWidth));
    row1.removeFromRight(kGap);
    if (standaloneMode)
    {
        practiceButton.setBounds(row1.removeFromRight(CP::kPracticeWidth));
        row1.removeFromRight(kGap);
    }
    // The slot of this button stays reserved so that nothing shifts when it appears.
    backToCursorButton.setBounds(row1.removeFromLeft(CP::kBackToCursorWidth));

    area.removeFromTop(kRowGap);
    auto row2 = area.removeFromTop(kRowHeight);
    if (standaloneMode)
    {
        // Row 2 (standalone): transport, tempo, rate, playback options, message.
        startButton.setBounds(row2.removeFromLeft(CP::kStartWidth));
        row2.removeFromLeft(4);
        playPauseButton.setBounds(row2.removeFromLeft(CP::kPlayWidth));
        row2.removeFromLeft(4);
        repeatButton.setBounds(row2.removeFromLeft(CP::kRepeatWidth));
        row2.removeFromLeft(kGap);
        tempoLabel.setBounds(row2.removeFromLeft(CP::kTempoLabelWidth));
        scoreTempoButton.setBounds(row2.removeFromLeft(CP::kTempoScoreWidth));
        manualTempoButton.setBounds(row2.removeFromLeft(CP::kTempoManualWidth));
        row2.removeFromLeft(kGap);
        bpmField.setBounds(row2.removeFromLeft(CP::kBpmFieldWidth));
        bpmUnitLabel.setBounds(row2.removeFromLeft(CP::kBpmUnitWidth));
        row2.removeFromLeft(kGap);
        rateLabel.setBounds(row2.removeFromLeft(CP::kRateLabelWidth));
        rateField.setBounds(row2.removeFromLeft(CP::kRateFieldWidth));
        rateMenuButton.setBounds(row2.removeFromLeft(CP::kRateMenuWidth).reduced(4, 6));
        row2.removeFromLeft(kGap);
        countInButton.setBounds(row2.removeFromLeft(CP::kCountInWidth));
        row2.removeFromLeft(4);
        metronomeButton.setBounds(row2.removeFromLeft(CP::kClickWidth));
        row2.removeFromLeft(4);
        volumeIcon.setBounds(row2.removeFromLeft(CP::kVolumeIconWidth));
        volumeSlider.setBounds(row2.removeFromLeft(CP::kVolumeWidth));
        volumeValueLabel.setBounds(row2.removeFromLeft(CP::kVolumeValueWidth));
        row2.removeFromLeft(kGap);
        expandRepeatsButton.setBounds(row2.removeFromLeft(CP::kExpandWidth));
        row2.removeFromLeft(kGap);
        darkScoreButton.setBounds(row2.removeFromRight(CP::kDarkWidth));
        row2.removeFromRight(kGap);
        feedbackLabel.setBounds(row2);
        feedbackLabel.setVisible(row2.getWidth() >= CP::kMessageShownMinWidth);
        return;
    }

    // Row 2 (sync): playback options, anchor, message, network button.
    expandRepeatsButton.setBounds(row2.removeFromLeft(CP::kExpandWidth));
    row2.removeFromLeft(CP::kToggleGap);
    followToggle.setBounds(row2.removeFromLeft(CP::kFollowWidth));
    row2.removeFromLeft(CP::kToggleGap);
    embedToggle.setBounds(row2.removeFromLeft(CP::kEmbedWidth));
    row2.removeFromLeft(kGap);
    setCurrentBarButton.setBounds(row2.removeFromLeft(CP::kSetBarWidth));
    row2.removeFromLeft(kGap);
    barNumberLabel.setBounds(row2.removeFromLeft(CP::kBarLabelWidth));
    barNumberField.setBounds(row2.removeFromLeft(CP::kBarFieldWidth));
    row2.removeFromLeft(kGap);
    applyButton.setBounds(row2.removeFromLeft(CP::kApplyWidth));
    row2.removeFromLeft(kGap);
    offsetLabel.setBounds(row2.removeFromLeft(CP::kOffsetLabelWidth));
    offsetField.setBounds(row2.removeFromLeft(CP::kOffsetFieldWidth));
    offsetUnitLabel.setBounds(row2.removeFromLeft(CP::kOffsetUnitWidth));
    offsetMinusButton.setBounds(row2.removeFromLeft(CP::kOffsetStepWidth));
    offsetPlusButton.setBounds(row2.removeFromLeft(CP::kOffsetStepWidth));
    row2.removeFromLeft(kGap);
    darkScoreButton.setBounds(row2.removeFromRight(CP::kDarkWidth));
    row2.removeFromRight(kGap);
    if (loadNetworkButton.isVisible())
    {
        loadNetworkButton.setBounds(row2.removeFromRight(CP::kNetworkWidth));
        row2.removeFromRight(kGap);
    }
    if (saveVersionButton.isVisible())
    {
        saveVersionButton.setBounds(row2.removeFromRight(CP::kSaveVersionWidth));
        row2.removeFromRight(kGap);
    }
    feedbackLabel.setBounds(row2);
    // At the narrowest width the network button leaves the message too little room to read: hide it then.
    feedbackLabel.setVisible(row2.getWidth() >= CP::kMessageShownMinWidth);
}

} // namespace tss::ui
