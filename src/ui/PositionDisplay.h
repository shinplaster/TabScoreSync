// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "ui/DisplayModel.h"

namespace tss::ui
{

/** The big readout: current bar, beat, pass and the follow status. Display only. */
class PositionDisplay final : public juce::Component
{
public:
    PositionDisplay();

    /** Repaints only if the model differs from the current one. */
    void setModel(const PositionModel& newModel);

    void paint(juce::Graphics& g) override;

    /** A click ends editing of the bar number field, so the host gets its keys back (NFR-8). */
    void mouseDown(const juce::MouseEvent& event) override;

private:
    PositionModel model;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PositionDisplay)
};

} // namespace tss::ui
