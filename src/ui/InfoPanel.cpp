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
    // None of the buttons may take the keyboard focus: the host keeps its keys (NFR-8).
    makeNonFocusable(*this);
    makeNonFocusable(copyButton);
    makeNonFocusable(aboutButton);
    makeNonFocusable(licenseButton);
    copyButton.setTooltip("Copy the version, build, host and status lines to the clipboard, for a support request");
    addAndMakeVisible(copyButton);
    addAndMakeVisible(aboutButton);
    addAndMakeVisible(licenseButton);
    copyButton.onClick = [this]
    {
        releaseKeyboardFocus(); // end the editing of the bar number field: the host gets its keys back (NFR-8)
        if (onCopyDiagnostics)
            onCopyDiagnostics();
        // Brief feedback on the button itself. The timer belongs to the panel, so nothing can fire after it is gone.
        copyButton.setButtonText("Copied");
        startTimer(1500);
    };
    aboutButton.onClick = [this]
    {
        releaseKeyboardFocus(); // as above
        if (onAbout)
            onAbout();
    };
    licenseButton.onClick = [this]
    {
        releaseKeyboardFocus(); // as above
        if (onLicense)
            onLicense();
    };
}

void InfoPanel::timerCallback()
{
    stopTimer();
    copyButton.setButtonText("Copy diagnostics");
}

void InfoPanel::resized()
{
    // The buttons sit under the rows, at the left edge.
    const int top = (kMaxRows / 2) * kRowHeight + 4;
    copyButton.setBounds(0, top, 140, kButtonStripHeight - 8);
    aboutButton.setBounds(148, top, 80, kButtonStripHeight - 8);
    licenseButton.setBounds(236, top, 80, kButtonStripHeight - 8);
}

void InfoPanel::mouseDown(const juce::MouseEvent&)
{
    releaseKeyboardFocus();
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

void InfoPanel::setModel(const InfoModel& requested)
{
    // Rows beyond kMaxRows would be clipped (the editor has room for that many): cut them, in Release builds too.
    InfoModel newModel = requested;
    if (newModel.size() > static_cast<std::size_t>(kMaxRows))
        newModel.resize(static_cast<std::size_t>(kMaxRows));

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
