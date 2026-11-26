// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "ui/StatusBar.h"

namespace tss::ui
{

namespace
{

// Em size in the embedded sans serif; it looks about as big as the 14 px default font of the first version.
constexpr float kFontSize = 12.5f;
constexpr int kPadding = 12;
constexpr int kProgressHeight = 3;
constexpr int kGap = 18;
constexpr int kBarWidth = 84;
constexpr int kBeatWidth = 170;
constexpr int kPassWidth = 68;
constexpr int kEntryWidth = 124;
constexpr int kTempoWidth = 168;

int textWidth(const juce::Font& font, const juce::String& text)
{
    return juce::GlyphArrangement::getStringWidthInt(font, text);
}

} // namespace

StatusBar::StatusBar(const ScoreFonts& fonts)
    : boldFont(fonts.bold(kFontSize))
    , plainFont(fonts.regular(kFontSize))
{
    makeNonFocusable(*this);
}

void StatusBar::mouseDown(const juce::MouseEvent&)
{
    releaseKeyboardFocus();
}

void StatusBar::setModel(const PositionModel& newModel)
{
    if (model == newModel)
        return;
    model = newModel;
    setTooltip(model.detailTooltip);
    repaint();
}

void StatusBar::setRightInset(int width)
{
    if (width == rightInset)
        return;
    rightInset = width;
    repaint();
}

void StatusBar::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xff2a2a33));

    // Progress through the current bar along the top edge.
    if (model.progressPermille >= 0)
    {
        auto track = getLocalBounds().removeFromTop(kProgressHeight).toFloat();
        g.setColour(juce::Colour(0xff3d3d4a));
        g.fillRect(track);
        g.setColour(juce::Colour(0xff5fa8ff));
        g.fillRect(track.withWidth(track.getWidth() * static_cast<float>(model.progressPermille) / 1000.0f));
    }

    auto area = getLocalBounds().withTrimmedTop(kProgressHeight).reduced(kPadding, 0);
    area.removeFromRight(rightInset);

    const auto& bold = boldFont;
    const auto& plain = plainFont;

    // Left: bar, beat, pass, entry.
    g.setFont(bold);
    g.setColour(juce::Colours::white);
    g.drawText(model.bar, area.removeFromLeft(kBarWidth), juce::Justification::centredLeft, false);

    g.setFont(plain);
    g.setColour(toneColour(Tone::Neutral));
    // Fixed widths: the text changes every frame and must not push its neighbours around.
    g.drawText(model.beat, area.removeFromLeft(kBeatWidth), juce::Justification::centredLeft, false);
    g.drawText(model.pass, area.removeFromLeft(kPassWidth), juce::Justification::centredLeft, false);
    g.drawText(model.entry, area.removeFromLeft(kEntryWidth), juce::Justification::centredLeft, false);
    if (model.tempo.isNotEmpty())
        g.drawText(model.tempo, area.removeFromLeft(kTempoWidth), juce::Justification::centredLeft, true);

    // Middle: the status in its tone.
    g.setFont(bold);
    g.setColour(toneColour(model.statusTone));
    const int statusWidth = juce::jmin(area.getWidth() * 2 / 3, textWidth(bold, model.status) + 6);
    g.drawText(model.status, area.removeFromLeft(statusWidth), juce::Justification::centredLeft, true);
    area.removeFromLeft(kGap);

    // Right: the score name, or the error.
    if (model.detail.isNotEmpty())
    {
        g.setFont(plain);
        g.setColour(toneColour(model.detailTone));
        g.drawText(model.detail, area, juce::Justification::centredRight, true);
    }
}

} // namespace tss::ui
