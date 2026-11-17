// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/layout/ViewZoom.h"

#include <functional>

#include <juce_gui_basics/juce_gui_basics.h>

namespace tss::ui
{

/**
 * The vertically scrolling area of the score. It never takes the keyboard focus (a juce::Viewport
 * does by default and scrolls with the arrow keys), reports every change of the visible area so that
 * ScoreView can tell a scroll by the user from one it made itself, and releases the focus of the bar
 * number field when the user presses the mouse on it or on its scroll bar (a ScrollBar swallows the
 * mouse press, so the editor never sees it; NFR-8).
 */
class ScoreViewport final : public juce::Viewport
{
public:
    ScoreViewport();
    ~ScoreViewport() override;

    std::function<void(const juce::Rectangle<int>&)> onVisibleAreaChanged;
    /** Ctrl + mouse wheel: whole zoom steps (positive = zoom in). The wheel does not scroll then. */
    std::function<void(int steps)> onZoomWheel;

    void visibleAreaChanged(const juce::Rectangle<int>& area) override;
    /** Also receives the mouse presses on the scroll bars (registered as their mouse listener). */
    void mouseDown(const juce::MouseEvent& event) override;
    /** Ctrl (Command on a Mac) + wheel zooms; the wheel alone scrolls as a Viewport does. */
    void mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override;

private:
    core::WheelZoomAccumulator zoomWheel;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ScoreViewport)
};

} // namespace tss::ui
