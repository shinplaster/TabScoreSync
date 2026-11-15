// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "ui/PositionDisplay.h"

namespace tss::ui
{

namespace
{

constexpr float kBarFontSize = 72.0f;
constexpr float kBeatFontSize = 30.0f;
constexpr float kSubFontSize = 18.0f;
constexpr float kStatusFontSize = 20.0f;
constexpr float kDetailFontSize = 15.0f;
constexpr int kPadding = 16;
constexpr int kProgressHeight = 8;

} // namespace

PositionDisplay::PositionDisplay()
{
    makeNonFocusable(*this);
}

void PositionDisplay::mouseDown(const juce::MouseEvent&)
{
    juce::Component::unfocusAllComponents();
}

void PositionDisplay::setModel(const PositionModel& newModel)
{
    if (model == newModel)
        return;
    model = newModel;
    repaint();
}

void PositionDisplay::paint(juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    g.setColour(juce::Colour(0xff2a2a33));
    g.fillRoundedRectangle(bounds, 8.0f);

    auto area = getLocalBounds().reduced(kPadding);

    // Bottom: status and detail.
    auto detailArea = area.removeFromBottom(model.detail.isEmpty() ? 0 : 38);
    auto statusArea = area.removeFromBottom(28);
    g.setColour(toneColour(model.statusTone));
    g.setFont(juce::FontOptions(kStatusFontSize, juce::Font::bold));
    g.drawText(model.status, statusArea, juce::Justification::centredLeft, true);

    if (model.detail.isNotEmpty())
    {
        g.setColour(toneColour(model.detailTone));
        g.setFont(juce::FontOptions(kDetailFontSize));
        g.drawFittedText(model.detail, detailArea, juce::Justification::centredLeft, 2);
    }

    // Left: the bar number.
    auto barArea = area.removeFromLeft(juce::jmax(200, area.getWidth() * 45 / 100));
    g.setColour(juce::Colours::white);
    g.setFont(juce::FontOptions(kBarFontSize, juce::Font::bold));
    g.drawText(model.bar, barArea, juce::Justification::centredLeft, true);

    // Right: beat, progress, pass and entry.
    area.removeFromLeft(kPadding);
    g.setColour(juce::Colours::white);
    g.setFont(juce::FontOptions(kBeatFontSize, juce::Font::bold));
    g.drawText(model.beat, area.removeFromTop(38), juce::Justification::centredLeft, true);

    auto progressArea = area.removeFromTop(kProgressHeight + 8).withTrimmedTop(4).withTrimmedBottom(4);
    if (model.progressPermille >= 0)
    {
        const auto track = progressArea.toFloat();
        g.setColour(juce::Colour(0xff3d3d4a));
        g.fillRoundedRectangle(track, 3.0f);
        g.setColour(juce::Colour(0xff5fa8ff));
        g.fillRoundedRectangle(track.withWidth(track.getWidth() * static_cast<float>(model.progressPermille) / 1000.0f),
                               3.0f);
    }

    g.setColour(toneColour(Tone::Neutral));
    g.setFont(juce::FontOptions(kSubFontSize));
    g.drawText(model.pass, area.removeFromTop(26), juce::Justification::centredLeft, true);
    g.drawText(model.entry, area.removeFromTop(26), juce::Justification::centredLeft, true);
}

} // namespace tss::ui
