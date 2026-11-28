// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "ui/ScoreCanvas.h"

#include "ui/DisplayModel.h"

#include "core/layout/BarHitTest.h"
#include "core/layout/CursorMapping.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace tss::ui
{

namespace
{

constexpr float kCursorWidth = 2.0f;
constexpr float kCursorOverhang = core::kCursorLineOverhang;
constexpr int kRepaintMargin = 3;

juce::Rectangle<int> toIntRect(const core::RectF& r)
{
    return juce::Rectangle<float>(r.x, r.y, r.w, r.h).getSmallestIntegerContainer().expanded(kRepaintMargin);
}

juce::Rectangle<int> cursorLineRect(const core::CursorPlacement& c)
{
    return juce::Rectangle<float>(c.x - kCursorWidth * 0.5f - 1.0f, c.lineTop - kCursorOverhang, kCursorWidth + 2.0f,
                                  c.lineBottom - c.lineTop + 2.0f * kCursorOverhang)
        .getSmallestIntegerContainer()
        .expanded(kRepaintMargin);
}

std::int64_t imageBytes(const ScoreRenderer::SystemImage& entry)
{
    return static_cast<std::int64_t>(entry.image.getWidth()) * entry.image.getHeight() * 4;
}

} // namespace

ScoreCanvas::ScoreCanvas(const ScoreRenderer& rendererToUse)
    : renderer(rendererToUse)
{
    makeNonFocusable(*this);
    setOpaque(true);
}

void ScoreCanvas::setLayout(std::shared_ptr<const core::LayoutResult> next)
{
    layout = std::move(next);
    cache.clear();
    failed.clear();
    headerImage = {};
    headerFailed = false;
    cacheBytes = 0;
    cursorPlace.reset();
    if (hoverMarker != Marker::None)
    {
        hoverMarker = Marker::None; // the markers are elsewhere on the new page
        setMouseCursor(juce::MouseCursor::NormalCursor);
    }
}

void ScoreCanvas::setSubPixelOffset(float fraction)
{
    const float offset = std::isfinite(fraction) ? std::clamp(fraction, 0.0f, 1.0f) : 0.0f;
    if (offset == subPixelOffset)
        return;
    subPixelOffset = offset;
    // Only paint() and the mouse handling know about it (NOT a juce::Component transform: that changes the bounds that
    // juce::Viewport reports for the content, and so its view position by a pixel). Everything is repainted: the whole
    // content moved.
    repaint();
}

bool ScoreCanvas::isRow() const noexcept
{
    return layout != nullptr && layout->mode == core::LayoutMode::Horizontal;
}

void ScoreCanvas::setHeaderPinned(bool pinned)
{
    if (headerPinned == pinned)
        return;
    headerPinned = pinned;
    repaint();
}

juce::Rectangle<float> ScoreCanvas::pinnedHeaderRect() const
{
    // Only a scrolled row needs it: at the left end the header is where it belongs.
    if (!headerPinned || !isRow() || layout->systems.empty() || visibleArea.getX() <= 0)
        return {};
    // Whole device pixels, rounded down: the strip must not reach into the first bar (its section box or bar line would show
    // as a sliver at the right edge of the strip); the bar's own staff lines go on from there.
    const double scale = static_cast<double>(getPhysicalScale());
    const double effective = core::effectivePinnedHeaderWidth(static_cast<double>(layout->pinnedHeaderWidth),
                                                              static_cast<double>(visibleArea.getWidth()));
    const double width = std::floor(effective * scale) / scale;
    if (!(width > 0.0))
        return {};
    const auto& first = layout->systems.front();
    // The left edge of the view is at the whole-pixel position plus the fraction that the content is shifted by.
    return {static_cast<float>(visibleArea.getX()) + subPixelOffset, first.bounds.y, static_cast<float>(width), first.bounds.h};
}

std::pair<std::size_t, std::size_t> ScoreCanvas::systemsIn(const juce::Rectangle<int>& area) const
{
    if (layout == nullptr)
        return {0, 0};
    const auto& systems = layout->systems;
    std::vector<core::SystemLayout>::const_iterator first;
    if (isRow())
        first = std::lower_bound(systems.begin(), systems.end(), static_cast<float>(area.getX()),
                                 [](const core::SystemLayout& s, float x) { return s.bounds.right() < x; });
    else
        first = std::lower_bound(systems.begin(), systems.end(), static_cast<float>(area.getY()),
                                 [](const core::SystemLayout& s, float y) { return s.bounds.bottom() < y; });
    auto last = first;
    if (isRow())
        while (last != systems.end() && last->bounds.x <= static_cast<float>(area.getRight()))
            ++last;
    else
        while (last != systems.end() && last->bounds.y <= static_cast<float>(area.getBottom()))
            ++last;
    return {static_cast<std::size_t>(first - systems.begin()), static_cast<std::size_t>(last - systems.begin())};
}

void ScoreCanvas::setCursor(const std::optional<core::CursorPlacement>& placement)
{
    if (cursorPlace == placement)
        return;

    // Repaint only what changed: the cursor line while it moves inside a bar, the two bars when it
    // changes bar.
    const auto previous = cursorPlace;
    cursorPlace = placement;
    if (previous && placement && previous->barRect == placement->barRect)
    {
        repaint(cursorLineRect(*previous).getUnion(cursorLineRect(*placement)));
        return;
    }
    if (previous)
        repaint(toIntRect(previous->barRect).getUnion(cursorLineRect(*previous)));
    if (placement)
        repaint(toIntRect(placement->barRect).getUnion(cursorLineRect(*placement)));
}

juce::Point<float> ScoreCanvas::pagePoint(juce::Point<float> position) const noexcept
{
    // The canvas is the page (its origin is the page origin), so event positions are page coordinates. While the content
    // is shifted by the sub-pixel offset, what is at a position of the component is the page `offset` to the right of it.
    return {position.x + subPixelOffset, position.y};
}

void ScoreCanvas::setRangeBand(const std::optional<RangeBand>& band)
{
    if (rangeBand == band)
        return;
    rangeBand = band;
    if (hoverMarker != Marker::None)
    {
        // The markers moved: the next mouse move finds out what is under the pointer now.
        hoverMarker = Marker::None;
        setMouseCursor(juce::MouseCursor::NormalCursor);
    }
    repaintVisible();
}

void ScoreCanvas::setRangeEditing(bool enabled)
{
    rangeEditing = enabled;
}

void ScoreCanvas::setRangeLocked(bool locked)
{
    rangeLocked = locked;
}

void ScoreCanvas::repaintVisible()
{
    repaint(visibleArea.isEmpty() ? getLocalBounds() : visibleArea.expanded(2));
}

std::optional<RangeBand> ScoreCanvas::shownBand() const
{
    return dragBand ? dragBand : rangeBand;
}

juce::Rectangle<float> ScoreCanvas::markerRect(const RangeBand& band, Marker marker) const
{
    if (layout == nullptr || marker == Marker::None)
        return {};
    const int bar = marker == Marker::Start ? band.fromIndex : band.toIndex;
    const auto place = core::locateCursor(*layout, bar, 0.0);
    if (!place)
        return {};
    const auto& rect = place->barRect;
    // The start marker stands with its left edge on the first bar line, the end marker with its right edge on the last;
    // both on top of the bar (above the line along the top of the band).
    const float x = marker == Marker::Start ? rect.x : rect.right() - kMarkerWidth;
    return {x, rect.y - kMarkerHeight, kMarkerWidth, kMarkerHeight};
}

ScoreCanvas::Marker ScoreCanvas::markerAt(juce::Point<float> position) const
{
    if (!rangeBand || !rangeEditing || pinnedHeaderRect().contains(position))
        return Marker::None; // the pinned header covers what is under it
    for (const auto marker : {Marker::Start, Marker::End})
        if (markerRect(*rangeBand, marker).expanded(3.0f).contains(position))
            return marker;
    return Marker::None;
}

void ScoreCanvas::mouseDown(const juce::MouseEvent& event)
{
    // The button is only reliable here, not in mouseUp (where it has been released already).
    leftButtonPressed = event.mods.isLeftButtonDown() && !event.mods.isPopupMenu();
    releaseKeyboardFocus();

    pressedBar.reset();
    dragBand.reset();
    selecting = false;
    draggedMarker = Marker::None;
    if (!leftButtonPressed || layout == nullptr)
        return;
    if (rangeEditing)
        beginDragAutoRepeat(30); // a pointer held still at the edge of the view keeps scrolling the page
    const auto point = pagePoint(event.position);
    if (pinnedHeaderRect().contains(point))
        return; // the pinned header covers the score: nothing under it can be pressed
    draggedMarker = markerAt(point);
    if (draggedMarker != Marker::None)
    {
        dragBand = rangeBand;
        repaintVisible();
        return;
    }
    pressedBar = core::hitTestBar(*layout, point.x, point.y);
}

void ScoreCanvas::mouseDrag(const juce::MouseEvent& event)
{
    if (!leftButtonPressed || layout == nullptr || !rangeEditing)
        return;
    const auto point = pagePoint(event.position);
    if (draggedMarker == Marker::None && !pressedBar)
        return; // the press was not on a bar or a marker: nothing to drag
    if (rangeLocked && draggedMarker == Marker::None)
    {
        // Locked: no band and no scrolling, only whether the pointer left the bar it was pressed on.
        if (const auto bar = core::hitTestBar(*layout, point.x, point.y); bar && *bar != *pressedBar)
            selecting = true;
        return;
    }
    if (auto* viewport = findParentComponentOfClass<juce::Viewport>())
    {
        // Near an edge of the view the page scrolls along, so that a range can reach bars off screen.
        const auto inViewport = viewport->getLocalPoint(this, event.position.toInt());
        viewport->autoScroll(inViewport.x, inViewport.y, 24, 12);
    }

    if (draggedMarker != Marker::None && dragBand)
    {
        const auto edge = draggedMarker == Marker::Start ? core::BarEdge::Left : core::BarEdge::Right;
        if (const auto bar = core::nearestBarAtEdge(*layout, point.x, point.y, edge))
        {
            auto next = *dragBand;
            if (draggedMarker == Marker::Start)
                next.fromIndex = std::min(*bar, next.toIndex);
            else
                next.toIndex = std::max(*bar, next.fromIndex);
            if (next != *dragBand)
            {
                dragBand = next;
                repaintVisible();
            }
        }
        return;
    }

    if (!pressedBar)
        return;
    // Between systems or over the margins the last bar stays: a selection does not flicker back to the start.
    const auto bar = core::hitTestBar(*layout, point.x, point.y);
    if (!bar)
        return;
    if (*bar != *pressedBar)
        selecting = true;
    if (!selecting)
        return;
    const RangeBand next{std::min(*pressedBar, *bar), std::max(*pressedBar, *bar), true};
    if (dragBand != next)
    {
        dragBand = next;
        repaintVisible();
    }
}

void ScoreCanvas::mouseUp(const juce::MouseEvent& event)
{
    const bool leftClick = leftButtonPressed;
    leftButtonPressed = false;
    const auto marker = draggedMarker;
    const auto band = dragBand;
    const bool wasSelecting = selecting;
    const auto pressed = pressedBar;
    draggedMarker = Marker::None;
    dragBand.reset();
    selecting = false;
    pressedBar.reset();
    if (band)
        repaintVisible(); // the band goes back to the one that is set (the owner sets the new one)
    if (layout == nullptr || !leftClick)
        return;

    if (marker != Marker::None)
    {
        if (band && rangeBand && (band->fromIndex != rangeBand->fromIndex || band->toIndex != rangeBand->toIndex) &&
            onRangeMarkersMoved)
            onRangeMarkersMoved(band->fromIndex, band->toIndex);
        return;
    }
    if (wasSelecting && !band && pressed && rangeEditing && rangeLocked)
    {
        // Locked: the drag is a click on the bar where it started, and the owner hears of the refused range.
        const auto released = core::hitTestBar(*layout, pagePoint(event.position).x, pagePoint(event.position).y);
        if (onBarClicked)
            onBarClicked(*pressed);
        if (onBarsSelected && released && *released != *pressed)
            onBarsSelected(*pressed, *released);
        return;
    }
    if (wasSelecting && band && pressed && rangeEditing)
    {
        // Dragged away and back to the bar it started on: nothing is chosen (and it is not a click either).
        if (band->fromIndex != band->toIndex && onBarsSelected)
            onBarsSelected(*pressed, *pressed == band->fromIndex ? band->toIndex : band->fromIndex);
        return;
    }
    if (event.mouseWasDraggedSinceMouseDown())
        return;

    const auto down = pagePoint(event.getMouseDownPosition().toFloat());
    const auto released = pagePoint(event.position);
    // The pinned header covers the score: a click on it hits nothing.
    const auto header = pinnedHeaderRect();
    if (header.contains(down) || header.contains(released))
        return;
    const auto pressedHit = core::hitTestBar(*layout, down.x, down.y);
    const auto releasedHit = core::hitTestBar(*layout, released.x, released.y);
    if (!pressedHit || !releasedHit || *pressedHit != *releasedHit)
        return;
    if (rangeEditing && event.mods.isShiftDown() && onBarShiftClicked)
        onBarShiftClicked(*releasedHit);
    else if (onBarClicked)
        onBarClicked(*releasedHit);
}

void ScoreCanvas::mouseMove(const juce::MouseEvent& event)
{
    const auto marker = markerAt(pagePoint(event.position));
    if (marker == hoverMarker)
        return;
    hoverMarker = marker;
    setMouseCursor(marker != Marker::None ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
    repaintVisible();
}

void ScoreCanvas::mouseExit(const juce::MouseEvent&)
{
    if (hoverMarker == Marker::None)
        return;
    hoverMarker = Marker::None;
    setMouseCursor(juce::MouseCursor::NormalCursor);
    repaintVisible();
}

void ScoreCanvas::paintRange(juce::Graphics& g, const juce::Rectangle<int>& clip) const
{
    const auto band = shownBand();
    if (!band || layout == nullptr)
        return;
    const bool active = band->active;
    const auto& palette = renderer.palette();
    // Design 9: the band and its top line (full while repeat is on, faint while it is off).
    const juce::Colour fill = active ? palette.rangeFill : palette.rangeFillOff;
    const juce::Colour line = active ? palette.rangeLine : palette.rangeLineOff;

    const auto [firstIndex, endIndex] = systemsIn(clip);
    for (std::size_t i = firstIndex; i < endIndex; ++i)
    {
        for (const auto& bar : layout->systems[i].bars)
        {
            if (bar.masterBarIndex < band->fromIndex || bar.masterBarIndex > band->toIndex)
                continue;
            const juce::Rectangle<float> rect(bar.rect.x, bar.rect.y, bar.rect.w, bar.rect.h);
            g.setColour(fill);
            g.fillRect(rect);
            g.setColour(line);
            g.fillRect(rect.withHeight(2.0f).translated(0.0f, -1.0f));
        }
    }

    // The markers (icon 2a / 2b): a pennant with two grip slits, its point on the top of the bar line.
    static const juce::Path startShape = juce::Drawable::parseSVGPath(
        "M 0 1.5 Q 0 0 1.5 0 L 10 0 Q 12 0 12 2 L 12 8.2 Q 12 9.4 10.9 10.1 L 0 16 Z M 4 3 L 4 8 L 5 8 L 5 3 Z "
        "M 7 3 L 7 8 L 8 8 L 8 3 Z");
    static const juce::Path endShape = juce::Drawable::parseSVGPath(
        "M 12 1.5 Q 12 0 10.5 0 L 2 0 Q 0 0 0 2 L 0 8.2 Q 0 9.4 1.1 10.1 L 12 16 Z M 4 3 L 4 8 L 5 8 L 5 3 Z "
        "M 7 3 L 7 8 L 8 8 L 8 3 Z");
    for (const auto marker : {Marker::Start, Marker::End})
    {
        const auto rect = markerRect(*band, marker);
        if (rect.isEmpty())
            continue;
        const bool dragged = draggedMarker == marker;
        const bool hovered = !dragged && draggedMarker == Marker::None && hoverMarker == marker;
        const float alpha = active ? 1.0f : 0.5f;

        // The guide line along the bar line, down through the bar (only while the marker is under the pointer or
        // dragged, and the faint one otherwise).
        const int bar = marker == Marker::Start ? band->fromIndex : band->toIndex;
        if (const auto place = core::locateCursor(*layout, bar, 0.0))
        {
            const float lineX = marker == Marker::Start ? place->barRect.x : place->barRect.right();
            const float width = dragged || hovered ? 2.0f : 1.5f;
            const juce::Colour guide = dragged ? palette.guideDrag : hovered ? palette.guideHover : palette.guide;
            g.setColour(guide.withMultipliedAlpha(alpha));
            g.fillRect(juce::Rectangle<float>(lineX - width * 0.5f, place->barRect.y, width, place->barRect.h));
        }

        auto shape = marker == Marker::Start ? startShape : endShape;
        shape.setUsingNonZeroWinding(false); // the slits are holes (fill-rule evenodd)
        shape.applyTransform(juce::AffineTransform::translation(rect.getX(), rect.getY()));
        if (dragged)
        {
            g.setColour(palette.haloDrag);
            g.strokePath(shape, juce::PathStrokeType(3.0f, juce::PathStrokeType::curved));
        }
        else if (hovered)
        {
            g.setColour(palette.haloHover);
            g.strokePath(shape, juce::PathStrokeType(4.0f, juce::PathStrokeType::curved));
        }
        const juce::Colour body = dragged ? palette.markerDrag : hovered ? palette.markerHover : palette.marker;
        g.setColour(body.withMultipliedAlpha(alpha));
        g.fillPath(shape);
    }
}

void ScoreCanvas::paint(juce::Graphics& g)
{
    const auto& palette = renderer.palette();
    g.fillAll(palette.paper);
    if (layout == nullptr || layout->systems.empty())
        return;

    // Device pixels per logical pixel here (display scale, plugin window scale, ...).
    float scale = g.getInternalContext().getPhysicalPixelScaleFactor();
    // std::clamp passes NaN through: a broken scale counts as 1.
    scale = std::isfinite(scale) ? std::clamp(std::round(scale * 8.0f) / 8.0f, 0.5f, 8.0f) : 1.0f;
    // The images keep the colours they were drawn with: a new scale or a new palette (the dark score) draws them again.
    if (scale != cacheScale || palette != cachePalette)
    {
        cache.clear();
        failed.clear();
        headerImage = {};
        headerFailed = false;
        cacheBytes = 0;
        cacheScale = scale;
        cachePalette = palette;
    }

    // Sub-pixel scrolling: the content is drawn shifted left by the offset, everything below in page coordinates. (The
    // paper above was filled before: it covers the whole clip.) The clip bounds in these coordinates are that much
    // further right, which takes in the systems that the shift brings into view at the right edge.
    if (subPixelOffset > 0.0f)
        g.addTransform(juce::AffineTransform::translation(-subPixelOffset, 0.0f));
    const auto clip = g.getClipBounds();

    // The systems that reach into the clip, in drawing order.
    const auto [firstIndex, endIndex] = systemsIn(clip);
    std::size_t lastIndex = firstIndex;

    // Systems that are not cached are rendered one by one while the budget of this paint lasts (at least
    // one per paint, so it always progresses). The rest stays blank and another paint is asked for.
    const double paintStart = juce::Time::getMillisecondCounterHiRes();
    int rendered = 0;
    int deferred = 0;

    g.setImageResamplingQuality(juce::Graphics::mediumResamplingQuality);
    for (std::size_t i = firstIndex; i < endIndex; ++i)
    {
        lastIndex = i;

        auto it = cache.find(i);
        if (it == cache.end())
        {
            // A system that could not be rendered (out of memory) is not tried again until the layout or the
            // scale changes: it would use up the system every paint is guaranteed and nothing after it
            // would ever be drawn.
            if (failed.count(i) != 0)
                continue;
            if (!paintBudget.mayStart(rendered, juce::Time::getMillisecondCounterHiRes() - paintStart))
            {
                ++deferred;
                continue;
            }
            ++rendered;
            try
            {
                it = cache.emplace(i, renderer.renderSystem(*layout, i, scale)).first;
                cacheBytes += imageBytes(it->second);
            }
            catch (...)
            {
                failed.insert(i);
                continue; // out of memory: this system stays blank, nothing else is affected
            }
        }
        const auto& entry = it->second;
        if (!entry.image.isValid())
            continue;

        const float inverse = 1.0f / entry.scale;
        g.drawImage(entry.image, juce::Rectangle<float>(static_cast<float>(entry.firstColumn) * inverse,
                                                        static_cast<float>(entry.firstRow) * inverse,
                                                        static_cast<float>(entry.image.getWidth()) * inverse,
                                                        static_cast<float>(entry.image.getHeight()) * inverse));
    }

    pending = deferred > 0;
    lastPaint = {rendered, deferred, juce::Time::getMillisecondCounterHiRes() - paintStart};
    if (pending)
        repaint(clip.expanded(2, 0)); // the next paint renders the next systems (component coordinates: the shift is under 1 px)
    if (rendered > 0)
    {
        DBG("ScoreCanvas: " << rendered << " system(s) rendered, " << deferred << " deferred, " << lastPaint.milliseconds
                            << " ms");
    }

    paintRange(g, clip);

    if (cursorPlace)
    {
        g.setColour(palette.highlight);
        g.fillRect(juce::Rectangle<float>(cursorPlace->barRect.x, cursorPlace->barRect.y, cursorPlace->barRect.w,
                                          cursorPlace->barRect.h));
        g.setColour(palette.cursor);
        g.fillRect(juce::Rectangle<float>(cursorPlace->x - kCursorWidth * 0.5f, cursorPlace->lineTop - kCursorOverhang,
                                          kCursorWidth,
                                          cursorPlace->lineBottom - cursorPlace->lineTop + 2.0f * kCursorOverhang));
    }

    // The pinned header goes over the score (the highlight and the cursor included, which scroll beneath it).
    if (const auto header = pinnedHeaderRect(); !header.isEmpty() && clip.toFloat().intersects(header))
    {
        if (!headerImage.image.isValid() && !headerFailed)
        {
            try
            {
                const auto stripWidth =
                    static_cast<float>(std::floor(static_cast<double>(layout->pinnedHeaderWidth) * scale) / scale);
                // The one strip of the layout (clefs, tuning names, capo); without one, the left part of the first segment.
                headerImage = layout->pinnedHeader ? renderer.renderStrip(*layout->pinnedHeader, scale, stripWidth)
                                                   : renderer.renderSystem(*layout, 0, scale, stripWidth);
            }
            catch (...)
            {
                headerFailed = true; // out of memory: the row scrolls without it
            }
        }
        if (headerImage.image.isValid())
        {
            const juce::Graphics::ScopedSaveState state(g);
            // The strip ends exactly at the header's width (not at the next whole pixel, which would show a sliver of the
            // left edge of the first bar's section box or bar line); a header limited to half the view is cut here too.
            juce::Path stripClip;
            stripClip.addRectangle(header);
            g.reduceClipRegion(stripClip, juce::AffineTransform());
            const float inverse = 1.0f / headerImage.scale;
            g.drawImage(headerImage.image,
                        juce::Rectangle<float>(header.getX() + static_cast<float>(headerImage.firstColumn) * inverse,
                                               static_cast<float>(headerImage.firstRow) * inverse,
                                               static_cast<float>(headerImage.image.getWidth()) * inverse,
                                               static_cast<float>(headerImage.image.getHeight()) * inverse));
        }
    }

    // Protect what the viewport shows (not only what was repainted just now) and what was painted.
    auto protectedFirst = firstIndex;
    auto protectedLast = lastIndex;
    if (!visibleArea.isEmpty())
    {
        const auto [vFirstIndex, vEnd] = systemsIn(visibleArea);
        if (vEnd > vFirstIndex)
        {
            protectedFirst = std::min(protectedFirst, vFirstIndex);
            protectedLast = std::max(protectedLast, vEnd - 1);
        }
    }
    evict(protectedFirst, protectedLast);
}

void ScoreCanvas::evict(std::size_t firstVisible, std::size_t lastVisible)
{
    // The budget grows to hold the protected systems with some room, but never past the ceiling.
    std::int64_t protectedBytes = 0;
    std::size_t protectedCount = 0;
    for (const auto& [index, entry] : cache)
        if (index >= firstVisible && index <= lastVisible)
        {
            protectedBytes += imageBytes(entry);
            ++protectedCount;
        }
    const std::int64_t budget =
        std::min(kHardByteCeiling, std::max(kCacheByteBudget, protectedBytes + protectedBytes / 2));
    const std::size_t maxCount = std::max(kMaxCachedSystems, protectedCount + protectedCount / 2);

    if (cache.size() <= maxCount && cacheBytes <= budget)
        return;

    // The systems that were not painted just now, the farthest from the visible ones first.
    struct Candidate
    {
        std::size_t distance;
        std::size_t index;
    };
    std::vector<Candidate> candidates;
    candidates.reserve(cache.size());
    for (const auto& [index, entry] : cache)
    {
        if (index >= firstVisible && index <= lastVisible)
            continue;
        candidates.push_back({index < firstVisible ? firstVisible - index : index - lastVisible, index});
    }
    std::sort(candidates.begin(), candidates.end(),
              [](const Candidate& a, const Candidate& b) { return a.distance > b.distance; });

    for (const auto& candidate : candidates)
    {
        if (cache.size() <= maxCount && cacheBytes <= budget)
            break;
        const auto it = cache.find(candidate.index);
        cacheBytes -= imageBytes(it->second);
        cache.erase(it);
    }
}

} // namespace tss::ui
