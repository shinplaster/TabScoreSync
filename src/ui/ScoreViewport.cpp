// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "ui/ScoreViewport.h"

#include "ui/DisplayModel.h"

#include <cmath>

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
    releaseKeyboardFocus();
}

void ScoreViewport::mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    // Only a wheel over the content: the viewport is also a mouse listener of its scroll bars, which scroll by
    // themselves (as in juce::Viewport::mouseWheelMove). Neither scrolling nor zooming may act on top of them.
    if (event.eventComponent != this)
        return;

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
    if (!rowMode)
    {
        juce::Viewport::mouseWheelMove(event, wheel);
        return;
    }

    // A row. Horizontal by default: the larger of the two deltas (a horizontal wheel or touchpad, or the vertical wheel
    // turned sideways). With Shift the vertical delta scrolls vertically (horizontally when the row fits the view
    // vertically). An axis whose scroll bar is not shown (the
    // content fits) does not scroll; then the other one does, and the event goes on to the parent when neither can.
    // Alt is left alone, as in juce::Viewport.
    if (event.mods.isAltDown())
    {
        juce::Component::mouseWheelMove(event, wheel);
        return;
    }
    const auto rescale = [](float delta)
    {
        if (delta == 0.0f)
            return 0;
        const float pixels = delta * 14.0f * 16.0f; // as juce::Viewport: 14 steps of the default single step (16 px) per wheel unit
        return juce::roundToInt(pixels < 0.0f ? juce::jmin(pixels, -1.0f) : juce::jmax(pixels, 1.0f));
    };
    const bool canHorizontal = getHorizontalScrollBar().isVisible();
    const bool canVertical = getVerticalScrollBar().isVisible();
    const float horizontalDelta = std::abs(wheel.deltaX) > std::abs(wheel.deltaY) ? wheel.deltaX : wheel.deltaY;
    const float verticalDelta = wheel.deltaY != 0.0f ? wheel.deltaY : wheel.deltaX;

    auto position = getViewPosition();
    if (event.mods.isShiftDown() ? canVertical : (!canHorizontal && canVertical && wheel.deltaX == 0.0f))
        position.y -= rescale(verticalDelta);
    else if (canHorizontal)
        position.x -= rescale(horizontalDelta);
    if (position != getViewPosition())
        setViewPosition(position);
    else
        juce::Component::mouseWheelMove(event, wheel);
}

} // namespace tss::ui
