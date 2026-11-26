// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "ui/DisplayModel.h"
#include "ui/ScoreFonts.h"

#include <functional>

namespace tss::ui
{

/** Diagnostics: DAW transport values, anchor, score and plugin information. Display only. */
class InfoPanel final : public juce::Component, private juce::Timer
{
public:
    /** Height of one row. */
    static constexpr int kRowHeight = 22;
    /** From this width on the rows are laid out in two columns. */
    static constexpr int kTwoColumnMinWidth = 700;
    /** The most rows the editor ever shows (the standalone app with a score and dropped states: 21); used to size the editor so
     * that no row is clipped. setModel() cuts a longer model at this many rows. */
    static constexpr int kMaxRows = 22;

    /** Height of the strip under the rows that holds the buttons. */
    static constexpr int kButtonStripHeight = 32;
    /** Height that shows every row and the buttons. */
    static constexpr int kFullHeight = (kMaxRows / 2) * kRowHeight + kButtonStripHeight;

    explicit InfoPanel(const ScoreFonts& fonts);

    /** Set by the editor: the "Copy diagnostics", "About" and "License" buttons. */
    std::function<void()> onCopyDiagnostics;
    std::function<void()> onAbout;
    std::function<void()> onLicense;

    /** Repaints only the rows that differ from the current ones (everything if the row count changed). */
    void setModel(const InfoModel& newModel);

    void paint(juce::Graphics& g) override;
    void resized() override;

    /** A click ends editing of the bar number field, so the host gets its keys back (NFR-8). */
    void mouseDown(const juce::MouseEvent& event) override;

private:
    /** Puts the label of the Copy button back after its brief "Copied". */
    void timerCallback() override;

    /** Bounds of row `index` of `rowCount` rows at the current width. */
    juce::Rectangle<int> rowBounds(int index, int rowCount) const;

    juce::TextButton copyButton{"Copy diagnostics"};
    juce::TextButton aboutButton{"About"};
    juce::TextButton licenseButton{"License"};
    InfoModel model;
    juce::Font font; // the embedded sans serif: see StatusBar

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(InfoPanel)
};

} // namespace tss::ui
