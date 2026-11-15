// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "ui/DisplayModel.h"

namespace tss::ui
{

/**
 * One line at the bottom of the editor: bar, beat, pass and entry on the left, the follow status in
 * the middle, the score name or the last error on the right, and a thin progress line through the
 * current bar along the top edge. Display only.
 */
class StatusBar final : public juce::Component
{
public:
    static constexpr int kHeight = 28;

    StatusBar();

    /** Repaints only if the model differs from the current one. */
    void setModel(const PositionModel& newModel);

    void paint(juce::Graphics& g) override;

    /** A click ends editing of the bar number field, so the host gets its keys back (NFR-8). */
    void mouseDown(const juce::MouseEvent& event) override;

private:
    PositionModel model;
    // Fonts are made once, not in every paint.
    juce::Font boldFont;
    juce::Font plainFont;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(StatusBar)
};

} // namespace tss::ui
