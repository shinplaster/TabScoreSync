// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "ui/ScoreFonts.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace tss::ui
{

/**
 * The countdown over the score during a count-in of the standalone app (design 3.3, mock "countin"): a dark rounded
 * box with "Count-in", the beat of the bar as a big number and a line about the bar that playing starts in ("Bar 5 ·
 * 4/4 · 84 BPM (70%)"). Display only: it never takes the mouse or the keyboard focus.
 */
class CountInOverlay final : public juce::Component
{
public:
    static constexpr int kWidth = 220;
    static constexpr int kHeight = 124;

    explicit CountInOverlay(const ScoreFonts& fonts);

    /** Repaints only when something changed. */
    void setContent(int beatOfBar, const juce::String& detail);

    void paint(juce::Graphics& g) override;

private:
    const ScoreFonts& fonts;
    int beat = 1;
    juce::String detailText;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CountInOverlay)
};

} // namespace tss::ui
