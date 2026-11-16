// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "ui/InfoPanel.h"

#include <utility>

namespace tss::ui
{

namespace
{

constexpr int kLabelWidth = 130;
constexpr int kColumnGap = 16;
constexpr float kFontSize = 13.0f; // em size in the embedded sans serif

} // namespace

InfoPanel::InfoPanel(const ScoreFonts& fonts)
    : font(fonts.regular(kFontSize))
{
    makeNonFocusable(*this);
}

void InfoPanel::mouseDown(const juce::MouseEvent&)
{
    juce::Component::unfocusAllComponents();
}

juce::Rectangle<int> InfoPanel::rowBounds(int index, int rowCount) const
{
    const int columns = getWidth() >= kTwoColumnMinWidth ? 2 : 1;
    const int rowsPerColumn = (rowCount + columns - 1) / columns;
    const int columnWidth = (getWidth() - kColumnGap * (columns - 1)) / columns;
    const int column = rowsPerColumn > 0 ? index / rowsPerColumn : 0;
    const int row = rowsPerColumn > 0 ? index % rowsPerColumn : 0;
    return {column * (columnWidth + kColumnGap), row * kRowHeight, columnWidth, kRowHeight};
}

void InfoPanel::setModel(const InfoModel& newModel)
{
    if (model == newModel)
        return;

    // The position rows change every frame during playback; repaint only the rows that changed so
    // that the rest of the panel is not redrawn at the frame rate.
    const bool sameShape = model.size() == newModel.size();
    const InfoModel previous = std::move(model);
    model = newModel;

    if (!sameShape)
    {
        repaint();
        return;
    }
    const int rowCount = static_cast<int>(model.size());
    for (int i = 0; i < rowCount; ++i)
    {
        const auto index = static_cast<std::size_t>(i);
        if (!(previous[index] == model[index]))
            repaint(rowBounds(i, rowCount));
    }
}

void InfoPanel::paint(juce::Graphics& g)
{
    g.setFont(font);

    const int rowCount = static_cast<int>(model.size());
    for (int i = 0; i < rowCount; ++i)
    {
        const auto& entry = model[static_cast<std::size_t>(i)];
        const auto line = rowBounds(i, rowCount);
        if (!g.getClipBounds().intersects(line))
            continue;

        g.setColour(juce::Colour(0xff8c8c99));
        g.drawText(entry.label, line.withWidth(kLabelWidth), juce::Justification::centredLeft, true);
        g.setColour(toneColour(entry.tone));
        g.drawText(entry.value, line.withTrimmedLeft(kLabelWidth), juce::Justification::centredLeft, true);
    }
}

} // namespace tss::ui
