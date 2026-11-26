// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "ui/DisplayModel.h"
#include "ui/ScoreFonts.h"

namespace tss::ui
{

/** Shown in the status bar when the host has never processed this plugin (core::HostSilenceHint). Names no host on purpose. */
inline constexpr const char* kHostSilenceHintText = "No audio from the host: add a clip or turn on input monitoring";
inline constexpr const char* kHostSilenceHintTooltip =
    "The host has not processed audio on this track yet, so the score cannot follow the transport. "
    "Add a clip (region) to the track, or turn on input monitoring for it.";

/**
 * One line at the bottom of the editor: bar, beat, pass and entry on the left (and, in the standalone app, the
 * current tempo), the follow status in the middle, the score name or the last error on the right, and a thin progress line through the
 * current bar along the top edge. Display only.
 */
class StatusBar final : public juce::Component, public juce::SettableTooltipClient
{
public:
    static constexpr int kHeight = 28;

    /** The text is drawn with the embedded sans serif (the system default font lacks many of the characters
     *  of a title or a file name, and every missing one costs a font lookup at every paint). */
    explicit StatusBar(const ScoreFonts& fonts);

    /** Repaints only if the model differs from the current one. */
    void setModel(const PositionModel& newModel);

    void paint(juce::Graphics& g) override;

    /** Width at the right edge that the editor covers with the license badge (nothing is drawn there). */
    void setRightInset(int width);

    /** A click ends editing of the bar number field, so the host gets its keys back (NFR-8). */
    void mouseDown(const juce::MouseEvent& event) override;

private:
    PositionModel model;
    int rightInset = 0;
    // Fonts are made once, not in every paint.
    juce::Font boldFont;
    juce::Font plainFont;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(StatusBar)
};

} // namespace tss::ui
