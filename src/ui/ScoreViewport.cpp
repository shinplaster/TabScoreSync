// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "ui/ScoreViewport.h"

#include "ui/DisplayModel.h"

namespace tss::ui
{

ScoreViewport::ScoreViewport()
{
    makeNonFocusable(*this);
    makeNonFocusable(getVerticalScrollBar());
    makeNonFocusable(getHorizontalScrollBar());
    // Nested children too: a look-and-feel may build the scroll bar from buttons.
    getVerticalScrollBar().addMouseListener(this, true);
    getHorizontalScrollBar().addMouseListener(this, true);
}

ScoreViewport::~ScoreViewport()
{
    getVerticalScrollBar().removeMouseListener(this);
    getHorizontalScrollBar().removeMouseListener(this);
}

void ScoreViewport::visibleAreaChanged(const juce::Rectangle<int>& area)
{
    juce::Viewport::visibleAreaChanged(area);
    if (onVisibleAreaChanged)
        onVisibleAreaChanged(area);
}

void ScoreViewport::mouseDown(const juce::MouseEvent&)
{
    juce::Component::unfocusAllComponents();
}

void ScoreViewport::mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    if (event.mods.isCtrlDown() || event.mods.isCommandDown())
    {
        // The wheel zooms and does not scroll (the base class ignores a wheel with Ctrl held, too).
        const int steps =
            zoomWheel.add(static_cast<double>(wheel.deltaY), juce::Time::getMillisecondCounterHiRes() / 1000.0);
        if (steps != 0 && onZoomWheel)
            onZoomWheel(steps);
        return;
    }

    zoomWheel.reset();
    juce::Viewport::mouseWheelMove(event, wheel);
}

} // namespace tss::ui
