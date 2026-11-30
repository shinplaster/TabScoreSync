// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/layout/CursorMapping.h"
#include "core/layout/LayoutResult.h"
#include "core/layout/RowScrollAnchor.h"
#include "core/layout/ScrollPolicy.h"
#include "ui/DisplayModel.h"
#include "ui/ScoreCanvas.h"
#include "ui/ScoreRenderer.h"

#include <functional>
#include <limits>
#include <memory>
#include <optional>

#include <juce_gui_basics/juce_gui_basics.h>

namespace tss::ui
{

class ScoreViewport;

/**
 * The main area of the editor: the tab page in a vertically scrolling viewport (or, for a layout in
 * LayoutMode::Horizontal, the tab row in a horizontally scrolling one), with the bar highlight and the
 * cursor line on top. When there is no layout it shows a message instead ("No
 * score", "Loading...", an error, ...).
 *
 * Drawing. The systems of the layout are drawn by ScoreRenderer into cached images at the physical
 * pixel resolution of the display and only the visible ones are kept; the highlight and the cursor
 * are drawn on top every time the area is repainted, and update() repaints only the small regions
 * that changed. Scrolling never redraws a system.
 *
 * Auto-scroll follows the cursor (Page or Smooth, see core/layout/ScrollPolicy.h), along y in a page and along x
 * in a row (where the pinned header, when on, takes room at the left of the view). Scrolling by hand
 * (wheel, scroll bar) suspends ONLY auto-scroll: the cursor and the highlight keep moving. Nothing of
 * this is persisted. resumeAutoScroll() ends the suspension.
 *
 * Keyboard: nothing in here ever takes keyboard focus (NFR-8); a click releases the focus of the
 * bar number field, as everywhere in the editor. Message thread only.
 */
class ScoreView final : public juce::Component
{
public:
    /** Thickness of the scroll bar (the vertical one of a page, the horizontal one of a row). */
    static constexpr int kScrollBarThickness = 10;

    explicit ScoreView(const ScoreRenderer& rendererToUse);
    ~ScoreView() override;

    /** Called when auto-scroll gets suspended (true) or resumed (false). */
    std::function<void(bool suspended)> onAutoScrollSuspendedChanged;
    /** Called when the width that the layout should use changes. */
    std::function<void(int width)> onLayoutWidthChanged;
    /** Ctrl + mouse wheel over the page: whole zoom steps (positive = zoom in). */
    std::function<void(int steps)> onZoomStepsRequested;
    /** A click on a bar (the master bar index); only while setBarClickEnabled(true). */
    std::function<void(int masterBarIndex)> onBarClicked;

    /** Whether a click on a bar is reported (the standalone app moves the position there). Off by default. */
    void setBarClickEnabled(bool enabled) noexcept
    {
        barClickEnabled = enabled;
    }

    /** The repeat range drawn on the score (empty: none); see ScoreCanvas. */
    void setRangeBand(const std::optional<RangeBand>& band);
    /** Whether the range can be chosen with the mouse (the standalone app); see ScoreCanvas. */
    void setRangeEditing(bool enabled);
    /** Bar ranges locked (the standalone app after the trial); see ScoreCanvas::setRangeLocked. */
    void setRangeLocked(bool locked);
    /** Range editing on the score (see ScoreCanvas): a drag across bars, a Shift + click, a dragged marker. */
    std::function<void(int first, int last)> onBarsSelected;
    std::function<void(int masterBarIndex)> onBarShiftClicked;
    std::function<void(int fromIndex, int toIndex)> onRangeMarkersMoved;

    /**
     * Makes the NEXT setLayout() that replaces a layout keep the place on screen (design 6.3): the system of
     * `masterBarIndex` (empty: the bar at the top of the view) stays at the same height in the view, instead of the
     * top bar moving to the top. Used when the practice panel changes the width.
     */
    void keepPlaceOnNextLayout(std::optional<int> masterBarIndex);
    /** Drops a keepPlaceOnNextLayout() request (no new layout is coming for it). */
    void cancelKeepPlace() noexcept
    {
        keepPlace = false;
        keepPlaceBar.reset();
    }

    /**
     * Shows `layout` (null: show the message instead). Replacing a layout keeps the top of the view (the left of
     * it in a row) at the same bar; a layout that follows a null one starts at the top and resumes auto-scroll.
     */
    void setLayout(std::shared_ptr<const core::LayoutResult> layout);
    std::shared_ptr<const core::LayoutResult> getLayout() const noexcept
    {
        return layout;
    }

    /** The message shown while there is no layout. */
    void setPlaceholder(const juce::String& title, const juce::String& detail, Tone tone);

    /**
     * Once per display frame: moves the highlight and the cursor line, and scrolls. `nowSeconds` is a
     * monotonic clock; only the differences matter (animation of the smooth mode).
     */
    void update(const std::optional<core::CursorPlacement>& placement, double nowSeconds);

    /** Row view: keep the header (clef, tuning names) at the left edge while the row is scrolled. */
    void setHeaderPinned(bool pinned);
    bool isHeaderPinned() const noexcept
    {
        return headerPinned;
    }

    void setAutoScrollMode(core::AutoScrollMode mode);
    core::AutoScrollMode getAutoScrollMode() const noexcept
    {
        return scrollMode;
    }

    bool isAutoScrollSuspended() const noexcept
    {
        return suspended;
    }
    /**
     * Ends the suspension. With `bringIntoView` (the default, "Back to cursor") the next update() scrolls the cursor's
     * system to the top in Page mode; without it the view stays where it is and only follows again once the cursor
     * leaves it (a click on a bar that is on screen must not move the page).
     */
    void resumeAutoScroll(bool bringIntoView = true);
    /**
     * PageDown (`direction` > 0) or PageUp: scrolls the page by one screen (core::pageScrollStep), down in Page view,
     * right in a row; the cursor stays. It counts as the user's scroll, like the mouse wheel: auto-scroll is suspended
     * ("Back to cursor"). Stops at the ends.
     */
    void scrollByPage(int direction);

    /** Width in layout units that the layout should be computed for (0 before the first resize). */
    int getLayoutWidth() const noexcept
    {
        return layoutWidth;
    }

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& event) override;

private:
    void updateCanvasSize();
    void handleVisibleAreaChanged(const juce::Rectangle<int>& area);
    void setSuspended(bool shouldSuspend);
    /** The distance (layout pixels) between two scroll positions at which the page lands on whole device pixels. */
    int snapStep() const;
    /** The scroll position nearest to `position` at which the page lands on whole device pixels. */
    int snapScroll(double position) const;
    /** The bar at the top of the view (a page) or the left-most one that is not under the pinned header (a row). */
    int topBarOfView() const;
    bool isRow() const noexcept
    {
        return layout != nullptr && layout->mode == core::LayoutMode::Horizontal;
    }
    /** Width of the pinned header strip at the current scroll position (0 when not pinned or not scrolled). */
    double pinnedHeaderWidth() const;

    const ScoreRenderer& renderer;

    std::unique_ptr<ScoreViewport> viewport;
    std::unique_ptr<ScoreCanvas> canvas;
    std::shared_ptr<const core::LayoutResult> layout;

    juce::String placeholderTitle;
    juce::String placeholderDetail;
    Tone placeholderTone = Tone::Neutral;

    core::AutoScrollMode scrollMode = core::AutoScrollMode::Page;
    bool suspended = false;
    bool barClickEnabled = false;
    bool forcePageScroll = false;
    bool keepPlace = false;          // see keepPlaceOnNextLayout
    std::optional<int> keepPlaceBar; // the bar to keep in place (empty: the top bar)
    bool programmaticScroll = false;
    bool headerPinned = core::kDefaultPinHeader;
    int lastViewX = 0;
    int lastViewY = 0;
    // The range of the cursor (page y, with the overhang of its line) as of the last update(): NaN without a cursor. A
    // manual vertical scroll of a row keeps auto-scroll on only when this range is taller than the view.
    double cursorRangeTop = std::numeric_limits<double>::quiet_NaN();
    double cursorRangeBottom = std::numeric_limits<double>::quiet_NaN();
    int layoutWidth = 0;
    bool animating = false;
    double smoothPosition = 0.0;
    core::RowScrollAnchor rowAnchor;    // a row: what the smooth scroll follows (built with the layout)
    core::ScrollRestDetector restDetector; // moving (sub-pixel) or at rest (whole pixel), with hysteresis
    core::SmoothFollower rowFollower;   // and how (no lag behind a target that moves at a steady speed)
    double lastUpdateSeconds = -1.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ScoreView)
};

} // namespace tss::ui
