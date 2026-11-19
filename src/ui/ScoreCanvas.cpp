// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "ui/ScoreCanvas.h"

#include "ui/DisplayModel.h"

#include "core/layout/BarHitTest.h"
#include "core/layout/PinnedHeader.h"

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
    headerStrip.reset();
    headerImage = {};
    headerFailed = false;
    cacheBytes = 0;
    cursorPlace.reset();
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

void ScoreCanvas::mouseDown(const juce::MouseEvent& event)
{
    // The button is only reliable here, not in mouseUp (where it has been released already).
    leftButtonPressed = event.mods.isLeftButtonDown() && !event.mods.isPopupMenu();
    releaseKeyboardFocus();
}

void ScoreCanvas::mouseUp(const juce::MouseEvent& event)
{
    const bool leftClick = leftButtonPressed;
    leftButtonPressed = false;
    if (!onBarClicked || layout == nullptr || !leftClick || event.mouseWasDraggedSinceMouseDown())
        return;

    // The canvas is the page (its origin is the page origin), so event positions are page coordinates.
    // While the content is shifted by the sub-pixel offset, what is at a position of the component is the page `offset` to
    // the right of it.
    const auto down = event.getMouseDownPosition();
    const float downX = static_cast<float>(down.x) + subPixelOffset;
    const float downY = static_cast<float>(down.y);
    const float releasedX = event.position.x + subPixelOffset;
    // The pinned header covers the score: a click on it hits nothing.
    const auto header = pinnedHeaderRect();
    if (header.contains(downX, downY) || header.contains(releasedX, event.position.y))
        return;
    const auto pressed = core::hitTestBar(*layout, downX, downY);
    const auto released = core::hitTestBar(*layout, releasedX, event.position.y);
    if (pressed && released && *pressed == *released)
        onBarClicked(*released);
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
    if (scale != cacheScale)
    {
        cache.clear();
        failed.clear();
        headerStrip.reset();
        headerImage = {};
        headerFailed = false;
        cacheBytes = 0;
        cacheScale = scale;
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
        // The strip of the bar that is right of the header (a row with a five-line or a tab staff has them; otherwise the left part
        // of the first segment is the header). The width is the same for all of them.
        const auto strip = core::pinnedHeaderIndexForView(*layout, static_cast<double>(header.getRight()));
        if (strip != headerStrip)
        {
            headerStrip = strip;
            headerImage = {};
            headerFailed = false;
        }
        if (!headerImage.image.isValid() && !headerFailed)
        {
            try
            {
                const auto stripWidth =
                    static_cast<float>(std::floor(static_cast<double>(layout->pinnedHeaderWidth) * scale) / scale);
                headerImage = strip ? renderer.renderStrip(layout->pinnedHeaders[*strip], scale, stripWidth)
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
