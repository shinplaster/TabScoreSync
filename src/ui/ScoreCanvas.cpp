// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "ui/ScoreCanvas.h"

#include "ui/DisplayModel.h"

#include "core/layout/BarHitTest.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace tss::ui
{

namespace
{

constexpr float kCursorWidth = 2.0f;
constexpr float kCursorOverhang = 3.0f;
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
    cacheBytes = 0;
    cursorPlace.reset();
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
    const auto down = event.getMouseDownPosition();
    const auto pressed = core::hitTestBar(*layout, static_cast<float>(down.x), static_cast<float>(down.y));
    const auto released = core::hitTestBar(*layout, event.position.x, event.position.y);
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
        cacheBytes = 0;
        cacheScale = scale;
    }

    const auto clip = g.getClipBounds();
    const auto& systems = layout->systems;

    // Systems are sorted by y: the first one that ends below the clip's top, up to the first one that
    // starts below its bottom.
    const auto first = std::lower_bound(systems.begin(), systems.end(), static_cast<float>(clip.getY()),
                                        [](const core::SystemLayout& s, float y) { return s.bounds.bottom() < y; });
    const auto firstIndex = static_cast<std::size_t>(first - systems.begin());
    auto lastIndex = firstIndex;

    // Systems that are not cached are rendered one by one while the budget of this paint lasts (at least
    // one per paint, so it always progresses). The rest stays blank and another paint is asked for.
    const double paintStart = juce::Time::getMillisecondCounterHiRes();
    int rendered = 0;
    int deferred = 0;

    g.setImageResamplingQuality(juce::Graphics::mediumResamplingQuality);
    for (std::size_t i = firstIndex; i < systems.size(); ++i)
    {
        if (systems[i].bounds.y > static_cast<float>(clip.getBottom()))
            break;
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
        g.drawImage(entry.image, juce::Rectangle<float>(0.0f, static_cast<float>(entry.firstRow) * inverse,
                                                        static_cast<float>(entry.image.getWidth()) * inverse,
                                                        static_cast<float>(entry.image.getHeight()) * inverse));
    }

    pending = deferred > 0;
    lastPaint = {rendered, deferred, juce::Time::getMillisecondCounterHiRes() - paintStart};
    if (pending)
        repaint(clip); // the next paint renders the next systems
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

    // Protect what the viewport shows (not only what was repainted just now) and what was painted.
    auto protectedFirst = firstIndex;
    auto protectedLast = lastIndex;
    if (visibleBottom > visibleTop)
    {
        const auto vFirst = std::lower_bound(systems.begin(), systems.end(), static_cast<float>(visibleTop),
                                             [](const core::SystemLayout& s, float y) { return s.bounds.bottom() < y; });
        const auto vFirstIndex = static_cast<std::size_t>(vFirst - systems.begin());
        auto vLastIndex = vFirstIndex;
        for (std::size_t i = vFirstIndex; i < systems.size() && systems[i].bounds.y <= static_cast<float>(visibleBottom); ++i)
            vLastIndex = i;
        protectedFirst = std::min(protectedFirst, vFirstIndex);
        protectedLast = std::max(protectedLast, vLastIndex);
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
