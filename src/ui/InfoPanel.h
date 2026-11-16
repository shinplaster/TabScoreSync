// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "ui/DisplayModel.h"
#include "ui/ScoreFonts.h"

namespace tss::ui
{

/** Diagnostics: DAW transport values, anchor, score and plugin information. Display only. */
class InfoPanel final : public juce::Component
{
public:
    /** Height of one row. */
    static constexpr int kRowHeight = 22;
    /** From this width on the rows are laid out in two columns. */
    static constexpr int kTwoColumnMinWidth = 700;
    /** The most rows the editor ever shows; used to size the editor so that no row is clipped. */
    static constexpr int kMaxRows = 18;

    explicit InfoPanel(const ScoreFonts& fonts);

    /** Repaints only the rows that differ from the current ones (everything if the row count changed). */
    void setModel(const InfoModel& newModel);

    void paint(juce::Graphics& g) override;

    /** A click ends editing of the bar number field, so the host gets its keys back (NFR-8). */
    void mouseDown(const juce::MouseEvent& event) override;

private:
    /** Bounds of row `index` of `rowCount` rows at the current width. */
    juce::Rectangle<int> rowBounds(int index, int rowCount) const;

    InfoModel model;
    juce::Font font; // the embedded sans serif: see StatusBar

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(InfoPanel)
};

} // namespace tss::ui
