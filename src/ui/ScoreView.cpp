// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "ui/ScoreView.h"

#include "ui/ScoreCanvas.h"
#include "ui/ScoreViewport.h"

#include "core/timeline/BarNavigation.h"

#include <algorithm>
#include <cmath>

namespace tss::ui
{

// ------------------------------------------------------------------------------------------------
// ScoreView
// ------------------------------------------------------------------------------------------------

ScoreView::ScoreView(const ScoreRenderer& rendererToUse)
    : renderer(rendererToUse)
    , viewport(std::make_unique<ScoreViewport>())
    , canvas(std::make_unique<ScoreCanvas>(rendererToUse))
{
    makeNonFocusable(*this);

    viewport->setScrollBarsShown(true, false);
    viewport->setScrollBarThickness(kScrollBarThickness);
    viewport->setViewedComponent(canvas.get(), false);
    viewport->onVisibleAreaChanged = [this](const juce::Rectangle<int>& area) { handleVisibleAreaChanged(area); };
    viewport->onZoomWheel = [this](int steps)
    {
        if (onZoomStepsRequested)
            onZoomStepsRequested(steps);
    };
    canvas->onBarClicked = [this](int masterBarIndex)
    {
        if (barClickEnabled && onBarClicked)
            onBarClicked(masterBarIndex);
    };
    canvas->onBarsSelected = [this](int first, int last)
    {
        if (onBarsSelected)
            onBarsSelected(first, last);
    };
    canvas->onBarShiftClicked = [this](int masterBarIndex)
    {
        if (onBarShiftClicked)
            onBarShiftClicked(masterBarIndex);
    };
    canvas->onRangeMarkersMoved = [this](int fromIndex, int toIndex)
    {
        if (onRangeMarkersMoved)
            onRangeMarkersMoved(fromIndex, toIndex);
    };
    canvas->setHeaderPinned(headerPinned); // one source of truth: the view's flag, whatever the canvas defaults to
    viewport->setVisible(false);
    addAndMakeVisible(*viewport);
}

ScoreView::~ScoreView()
{
    // Nothing may call out of a view that is being destroyed: detaching the canvas below makes the viewport report a
    // visible-area change, which would suspend auto-scroll and notify the owner. The owner's members declared after
    // this view (the control panel) are already gone by then (a use after free that corrupted the host's heap when the
    // editor was closed while scrolled, e.g. after a resize).
    viewport->onVisibleAreaChanged = nullptr;
    viewport->onZoomWheel = nullptr;
    canvas->onBarClicked = nullptr;
    canvas->onBarsSelected = nullptr;
    canvas->onBarShiftClicked = nullptr;
    canvas->onRangeMarkersMoved = nullptr;
    onBarsSelected = nullptr;
    onBarShiftClicked = nullptr;
    onRangeMarkersMoved = nullptr;
    onAutoScrollSuspendedChanged = nullptr;
    onLayoutWidthChanged = nullptr;
    onZoomStepsRequested = nullptr;
    onBarClicked = nullptr;
    viewport->setViewedComponent(nullptr, false);
}

void ScoreView::mouseDown(const juce::MouseEvent&)
{
    releaseKeyboardFocus();
}

void ScoreView::paint(juce::Graphics& g)
{
    g.fillAll(renderer.palette().paper);
    if (layout != nullptr)
        return;

    auto area = getLocalBounds().reduced(32);
    g.setColour(renderer.palette().text(placeholderTone));
    // The embedded sans serif (see StatusBar): the default font lacks many characters of a file name.
    const auto& fonts = renderer.getFonts();
    g.setFont(fonts.bold(18.0f));
    const auto titleArea = area.withHeight(34).withY(area.getCentreY() - 40);
    // Not drawFittedText: it shapes the text again for every size it tries (ten times the cost), and some of
    // these strings contain a file name or a path. drawText shapes once and cuts with an ellipsis.
    g.drawText(placeholderTitle, titleArea, juce::Justification::centred, true);

    if (placeholderDetail.isNotEmpty())
    {
        g.setColour(renderer.palette().text(Tone::Neutral));
        g.setFont(fonts.regular(13.0f));
        const auto detailArea = area.withTop(titleArea.getBottom() + 8).withHeight(80);
        const juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(detailArea);
        g.drawMultiLineText(placeholderDetail, detailArea.getX(), detailArea.getY() + 15, detailArea.getWidth(),
                            juce::Justification::centred);
    }
}

void ScoreView::resized()
{
    const juce::ScopedValueSetter<bool> guard(programmaticScroll, true);
    viewport->setBounds(getLocalBounds());
    updateCanvasSize();
    canvas->setVisibleArea(viewport->getViewArea());

    const int width = std::max(0, getWidth() - kScrollBarThickness);
    if (width != layoutWidth)
    {
        layoutWidth = width;
        if (onLayoutWidthChanged)
            onLayoutWidthChanged(layoutWidth);
    }
    lastViewX = viewport->getViewPositionX();
    lastViewY = viewport->getViewPositionY();
}

void ScoreView::updateCanvasSize()
{
    const int pageHeight = layout != nullptr ? static_cast<int>(std::ceil(layout->totalHeight)) : 0;
    if (isRow())
    {
        // A row: as wide as its content (at least the view), and no higher than the view needs. The scroll bar
        // at the bottom takes room only while the row is wider than the view; the row never scrolls vertically.
        // The vertical bar appears only when the row is higher than the view (a zoom above 100% in a small window).
        // Each bar takes room from the other axis, which can make the other one necessary: settle that first, so that
        // the canvas is never wider or higher than the view needs (that would give a bar a few pixels of range).
        const int rowWidth = static_cast<int>(std::ceil(layout->totalWidth));
        bool verticalBar = pageHeight > getHeight();
        bool horizontalBar = rowWidth > getWidth() - (verticalBar ? kScrollBarThickness : 0);
        verticalBar = pageHeight > getHeight() - (horizontalBar ? kScrollBarThickness : 0);
        horizontalBar = rowWidth > getWidth() - (verticalBar ? kScrollBarThickness : 0);
        canvas->setSize(std::max(rowWidth, std::max(1, getWidth() - (verticalBar ? kScrollBarThickness : 0))),
                        std::max(pageHeight, std::max(1, getHeight() - (horizontalBar ? kScrollBarThickness : 0))));
        return;
    }
    const int width = std::max(1, getWidth() - kScrollBarThickness);
    canvas->setSize(width, std::max(pageHeight, std::max(1, getHeight())));
}

void ScoreView::setPlaceholder(const juce::String& title, const juce::String& detail, Tone tone)
{
    if (placeholderTitle == title && placeholderDetail == detail && placeholderTone == tone)
        return;
    placeholderTitle = title;
    placeholderDetail = detail;
    placeholderTone = tone;
    if (layout == nullptr)
        repaint();
}

double ScoreView::pinnedHeaderWidth() const
{
    if (!headerPinned || !isRow() || viewport->getViewPositionX() <= 0)
        return 0.0;
    return core::effectivePinnedHeaderWidth(static_cast<double>(layout->pinnedHeaderWidth),
                                            static_cast<double>(viewport->getViewWidth()));
}

int ScoreView::topBarOfView() const
{
    if (layout == nullptr || layout->systems.empty())
        return -1;
    if (isRow())
    {
        // The first bar that ends right of the left edge of the usable part of the view.
        const float left = static_cast<float>(viewport->getViewPositionX() + pinnedHeaderWidth());
        for (const auto& system : layout->systems)
            if (system.bounds.right() > left)
                for (const auto& bar : system.bars)
                    if (bar.rect.right() > left)
                        return bar.masterBarIndex;
        return layout->systems.back().bars.empty() ? -1 : layout->systems.back().bars.back().masterBarIndex;
    }
    const float top = static_cast<float>(viewport->getViewPositionY());
    for (const auto& system : layout->systems)
        if (system.bounds.bottom() > top && !system.bars.empty())
            return system.bars.front().masterBarIndex;
    return layout->systems.back().bars.empty() ? -1 : layout->systems.back().bars.front().masterBarIndex;
}

void ScoreView::setRangeBand(const std::optional<RangeBand>& band)
{
    canvas->setRangeBand(band);
}

void ScoreView::setRangeEditing(bool enabled)
{
    canvas->setRangeEditing(enabled);
}

void ScoreView::setRangeLocked(bool locked)
{
    canvas->setRangeLocked(locked);
}

void ScoreView::keepPlaceOnNextLayout(std::optional<int> masterBarIndex)
{
    keepPlace = true;
    keepPlaceBar = masterBarIndex;
}

void ScoreView::setHeaderPinned(bool pinned)
{
    if (headerPinned == pinned)
        return;
    headerPinned = pinned;
    canvas->setHeaderPinned(pinned); // the canvas draws the strip: it must always hold the same flag as the view
    animating = false;
}

void ScoreView::setLayout(std::shared_ptr<const core::LayoutResult> next)
{
    if (next == layout)
        return;

    const juce::ScopedValueSetter<bool> guard(programmaticScroll, true);

    // The bar at the top of the view (the left of it in a row), to keep it there when the page reflows. When asked to keep
    // the place (keepPlaceOnNextLayout), the chosen bar keeps its height in the view instead of going to the top.
    const bool keepHeight = keepPlace && layout != nullptr && next != nullptr && !isRow();
    int anchorBar = (layout != nullptr && next != nullptr) ? topBarOfView() : -1;
    double anchorOffset = 0.0; // the top of the anchor's system minus the top of the view
    if (keepHeight)
    {
        if (keepPlaceBar && *keepPlaceBar >= 0)
            anchorBar = *keepPlaceBar;
        if (const auto old = core::locateCursor(*layout, anchorBar, 0.0))
            anchorOffset = static_cast<double>(old->systemBounds.y) - static_cast<double>(viewport->getViewPositionY());
    }
    cancelKeepPlace(); // used up (or not applicable): never for a later, unrelated layout
    // A row keeps its vertical position (a window lower than the row scrolls vertically): the same part of the row,
    // scaled by the change of the zoom.
    const bool wasRow = isRow();
    const int previousY = viewport->getViewPositionY();
    const double previousZoom = layout != nullptr ? layout->zoom : 1.0;

    layout = std::move(next);
    canvas->setLayout(layout);
    canvas->setSubPixelOffset(0.0f);
    const bool row = isRow();
    rowAnchor = row ? core::RowScrollAnchor(*layout) : core::RowScrollAnchor();
    rowFollower.reset();
    viewport->setScrollBarsShown(true, row); // a row: the vertical bar only shows when the row is taller than the view
    viewport->setRowMode(row);
    updateCanvasSize();
    viewport->setVisible(layout != nullptr);

    int newX = 0;
    int newY = 0;
    if (layout != nullptr && anchorBar >= 0)
    {
        if (const auto placement = core::locateCursor(*layout, anchorBar, 0.0))
        {
            if (row)
            {
                const double strip = headerPinned
                                         ? core::effectivePinnedHeaderWidth(static_cast<double>(layout->pinnedHeaderWidth),
                                                                            static_cast<double>(viewport->getViewWidth()))
                                         : 0.0;
                // (The first bar lands at 0 whole, with the key signature that the narrower strip does not show.)
                const double left = core::snapRowScrollX(static_cast<double>(placement->barRect.x) - strip - core::kRowScrollLeftPadding,
                                                         static_cast<double>(layout->headerWidth), strip);
                newX = left > 0.0 ? snapScroll(std::floor(left)) : 0;
            }
            else
            {
                if (keepHeight)
                {
                    const double top = static_cast<double>(placement->systemBounds.y) - anchorOffset;
                    const int maxY = std::max(0, canvas->getHeight() - viewport->getViewHeight());
                    newY = std::clamp(snapScroll(std::floor(top)), 0, maxY);
                }
                else
                {
                    newY = snapScroll(std::floor(placement->systemBounds.y));
                }
            }
        }
        else if (!layout->systems.empty())
        {
            if (row)
                newX = snapScroll(std::floor(layout->systems.back().bounds.x)); // the bar was cut off: the end of the row
            else
                newY = snapScroll(std::floor(layout->systems.back().bounds.y)); // the bar was cut off: the end of the page
        }
    }
    if (row && wasRow && previousZoom > 0.0)
    {
        const int maxY = std::max(0, canvas->getHeight() - viewport->getViewHeight());
        newY = std::clamp(static_cast<int>(std::lround(static_cast<double>(previousY) * layout->zoom / previousZoom)), 0, maxY);
    }
    // (The staff of the cursor is brought into view by update(), at the next frame, while auto-scroll is not suspended.)
    viewport->setViewPosition(newX, newY);
    lastViewX = viewport->getViewPositionX();
    lastViewY = viewport->getViewPositionY();
    canvas->setVisibleArea(viewport->getViewArea());

    animating = false;
    if (layout == nullptr || anchorBar < 0)
        setSuspended(false); // a new page: follow the cursor again
    repaint();
}

int ScoreView::snapStep() const
{
    // A scroll position puts the page at y * scale device pixels; when that is not a whole number the
    // system images are resampled and blur. The positions that are whole are every 2nd row at 150%,
    // every 4th at 125%.
    const double scale = canvas->getPhysicalScale();
    for (int k = 1; k <= 8; ++k)
    {
        const double pixels = k * scale;
        if (std::abs(pixels - std::round(pixels)) < 1.0e-4)
            return k;
    }
    return 1;
}

int ScoreView::snapScroll(double position) const
{
    // The nearest position that puts the page on whole device pixels.
    const int step = snapStep();
    return static_cast<int>(std::lround(position / step)) * step;
}

void ScoreView::setSuspended(bool shouldSuspend)
{
    if (suspended == shouldSuspend)
        return;
    suspended = shouldSuspend;
    animating = false;
    if (onAutoScrollSuspendedChanged)
        onAutoScrollSuspendedChanged(suspended);
}

void ScoreView::handleVisibleAreaChanged(const juce::Rectangle<int>& area)
{
    const int x = area.getX();
    const int y = area.getY();
    canvas->setVisibleArea(area);
    if (!programmaticScroll)
        canvas->setSubPixelOffset(0.0f); // the user scrolls: whole pixels (the viewport never sees the offset itself)
    // The user scrolled. In a row a vertical scroll stops auto-scroll too, except when the cursor's range is taller
    // than the view (several tracks): that scroll is to look at the lower tracks, and verticalRevealTarget() leaves a
    // view alone that shows part of the range.
    const bool verticalOnly = x == lastViewX && y != lastViewY;
    const bool keepsFollowing = verticalOnly && isRow() &&
                                core::rowVerticalScrollKeepsFollowing(static_cast<double>(viewport->getViewHeight()),
                                                                      cursorRangeTop, cursorRangeBottom);
    const bool scrolledAlong = (x != lastViewX || y != lastViewY) && !keepsFollowing;
    if (!programmaticScroll && scrolledAlong && layout != nullptr)
        setSuspended(true);
    lastViewX = x;
    lastViewY = y;
}

void ScoreView::setAutoScrollMode(core::AutoScrollMode mode)
{
    if (scrollMode == mode)
        return;
    scrollMode = mode;
    animating = false;
}

void ScoreView::resumeAutoScroll(bool bringIntoView)
{
    forcePageScroll = bringIntoView;
    setSuspended(false);
}

void ScoreView::scrollByPage(int direction)
{
    if (layout == nullptr || direction == 0)
        return;
    const bool row = isRow();
    const double pinned = row && headerPinned
                              ? core::effectivePinnedHeaderWidth(static_cast<double>(layout->pinnedHeaderWidth),
                                                                 static_cast<double>(viewport->getViewWidth()))
                              : 0.0;
    const int step = core::pageScrollStep(row, viewport->getViewWidth(), viewport->getViewHeight(), pinned) *
                     (direction > 0 ? 1 : -1);
    // Not programmatic: handleVisibleAreaChanged() suspends auto-scroll as for the wheel. The viewport keeps the
    // position within the page (it stops at the ends).
    if (row)
        viewport->setViewPosition(viewport->getViewPositionX() + step, viewport->getViewPositionY());
    else
        viewport->setViewPosition(viewport->getViewPositionX(), viewport->getViewPositionY() + step);
}

void ScoreView::update(const std::optional<core::CursorPlacement>& cursorPlace, double nowSeconds)
{
    // dt (limited: an animation step) and the real time since the last frame (a stall of the UI is not a speed).
    const double elapsed = lastUpdateSeconds >= 0.0 ? std::max(0.0, nowSeconds - lastUpdateSeconds) : 0.0;
    const double dt = std::min(elapsed, 0.1);
    lastUpdateSeconds = nowSeconds;

    canvas->setCursor(cursorPlace);
    cursorRangeTop = cursorPlace ? static_cast<double>(cursorPlace->lineTop - core::kCursorLineOverhang)
                                 : std::numeric_limits<double>::quiet_NaN();
    cursorRangeBottom = cursorPlace ? static_cast<double>(cursorPlace->lineBottom + core::kCursorLineOverhang)
                                    : std::numeric_limits<double>::quiet_NaN();
    // Everything that update() changes (the scroll position, the sub-pixel offset) is the view's own doing, not the user's.
    const juce::ScopedValueSetter<bool> guard(programmaticScroll, true);
    if (layout == nullptr || !cursorPlace || suspended)
    {
        animating = false;
        canvas->setSubPixelOffset(0.0f);
        return;
    }

    const bool force = forcePageScroll && scrollMode == core::AutoScrollMode::Page;
    forcePageScroll = false;

    // The scroll position along the axis of the layout: y in a page, x in a row.
    const bool row = isRow();
    const double current = static_cast<double>(row ? viewport->getViewPositionX() : viewport->getViewPositionY());
    std::optional<double> target;
    std::optional<double> smoothTarget; // a row in Smooth mode: the continuous target (no rest at 0.5 px: it is fed every frame)
    std::optional<double> revealY; // a row only: the view top that brings the staff of the cursor into view
    if (row)
    {
        core::HorizontalScrollGeometry geometry;
        geometry.viewLeft = current;
        geometry.viewWidth = static_cast<double>(viewport->getViewWidth());
        geometry.contentWidth = static_cast<double>(canvas->getWidth());
        geometry.barLeft = static_cast<double>(cursorPlace->barRect.x);
        geometry.barRight = static_cast<double>(cursorPlace->barRect.right());
        geometry.cursorX = static_cast<double>(cursorPlace->x);
        geometry.pinnedHeaderWidth =
            headerPinned ? core::effectivePinnedHeaderWidth(static_cast<double>(layout->pinnedHeaderWidth), geometry.viewWidth) : 0.0;
        geometry.headerWidth = static_cast<double>(layout->headerWidth);
        if (scrollMode == core::AutoScrollMode::Smooth)
        {
            // Smooth: follow the scroll anchor (continuous, linear in time) rather than the drawn cursor, so the row moves
            // at a near constant speed through bar lines and uneven note spacing; the cursor itself stays in view.
            if (const auto anchor = rowAnchor.smoothedX(cursorPlace->masterBarIndex, cursorPlace->inBarPpq))
                geometry.anchorX = *anchor;
            smoothTarget = core::smoothTargetX(geometry);
        }
        else
        {
            target = force ? core::forcedPageTargetX(geometry) : core::autoScrollTargetX(scrollMode, geometry);
        }
        // The row is higher than a small window at a high zoom: keep the cursor's staff in view, moving only as far as
        // needed (the cursor line is drawn a little beyond the staff: its drawn extent counts). (A manual vertical
        // scroll of a row suspends auto-scroll as usual; only when the range is taller than the view it does not, and
        // is not fought either as long as the view shows part of the range: see verticalRevealTarget
        // and rowVerticalScrollKeepsFollowing.)
        // The view only takes positions that snapScroll() gives (whole device pixels), so a range that sticks out by up to
        // half such a step is in view: asking for its exact edge again would flip the view between the two sides every frame.
        revealY = core::verticalRevealTarget(static_cast<double>(viewport->getViewPositionY()),
                                             static_cast<double>(viewport->getViewHeight()),
                                             static_cast<double>(canvas->getHeight()), static_cast<double>(cursorPlace->lineTop - core::kCursorLineOverhang),
                                             static_cast<double>(cursorPlace->lineBottom + core::kCursorLineOverhang),
                                             core::revealToleranceForStep(snapStep()));
    }
    else
    {
        core::ScrollGeometry geometry;
        geometry.viewTop = current;
        geometry.viewHeight = static_cast<double>(viewport->getViewHeight());
        geometry.contentHeight = static_cast<double>(canvas->getHeight());
        geometry.systemTop = static_cast<double>(cursorPlace->systemBounds.y);
        geometry.systemBottom = static_cast<double>(cursorPlace->systemBounds.bottom());
        target = force ? core::forcedPageTarget(geometry) : core::autoScrollTarget(scrollMode, geometry);
    }
    if (!target && !smoothTarget && !revealY)
    {
        animating = false;
        canvas->setSubPixelOffset(0.0f);
        return;
    }

    int next = static_cast<int>(current);
    double fraction = 0.0; // sub-pixel scrolling: what the content is shifted by on top of the whole-pixel position
    if (smoothTarget)
    {
        if (!animating)
        {
            rowFollower.reset(); // starts from where the view is
            restDetector.reset();
            animating = true;
        }
        const double maxX = static_cast<double>(std::max(0, canvas->getWidth() - viewport->getViewWidth()));
        const double position = std::clamp(rowFollower.step(current, *smoothTarget, elapsed), 0.0, maxX);
        if (restDetector.update(position))
        {
            next = snapScroll(position); // at rest: on a whole device pixel, crisp
        }
        else
        {
            // Moving: at integer positions a slow scroll advances in an uneven 1, 1, 0, 1 cadence (at 100% display scale
            // a pixel is a step). The viewport holds the whole pixels and the canvas draws the rest as a shift (none at
            // the ends of the row: nothing is shifted past its end).
            const auto split = core::splitClampedScrollPosition(position, maxX);
            next = split.whole;
            fraction = split.fraction;
        }
    }
    else if (target)
    {
        if (scrollMode == core::AutoScrollMode::Page)
        {
            next = snapScroll(*target);
        }
        else
        {
            if (!animating)
            {
                smoothPosition = current;
                animating = true;
            }
            smoothPosition = core::smoothScrollStep(smoothPosition, *target, dt);
            next = snapScroll(smoothPosition);
        }
    }
    else
    {
        animating = false;
    }
    canvas->setSubPixelOffset(static_cast<float>(fraction));
    if (row)
    {
        const int nextY = revealY ? snapScroll(*revealY) : viewport->getViewPositionY();
        if (next != viewport->getViewPositionX() || nextY != viewport->getViewPositionY())
            viewport->setViewPosition(next, nextY);
    }
    else if (next != viewport->getViewPositionY())
    {
        viewport->setViewPosition(0, next);
    }
    lastViewX = viewport->getViewPositionX();
    lastViewY = viewport->getViewPositionY();
}

} // namespace tss::ui
