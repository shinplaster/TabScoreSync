// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/layout/CursorMapping.h"
#include "core/layout/LayoutResult.h"
#include "core/layout/PaintBudget.h"
#include "core/layout/ScrollPolicy.h"
#include "ui/ScoreRenderer.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <utility>

#include <juce_gui_basics/juce_gui_basics.h>

namespace tss::ui
{

/**
 * The page (or, in the row view, the row) inside the viewport: the cached system images (drawn by ScoreRenderer at the physical
 * pixel resolution of the display) with the bar highlight and the cursor line on top.
 *
 * Cache. Only the systems that are painted are rendered. The cache is bounded by a count and by a
 * byte budget; when it is over either, the systems farthest from the visible ones go first. The
 * systems of the VISIBLE AREA of the viewport (not just of the repainted clip) are never evicted, and
 * the budget grows to cover them (x1.5, up to kHardByteCeiling), so that a cursor-only repaint on a
 * big or HiDPI screen does not throw away what is on screen. A change of the display scale empties it.
 *
 * Row view (a layout in LayoutMode::Horizontal): the "systems" are the segments of the row, side by side; they are
 * culled by x instead of y. With the header pinned, a strip with the clef and the tuning names (the left part of the
 * first segment) is drawn at the left edge of the visible area, over the score, whenever the row is scrolled.
 */
class ScoreCanvas final : public juce::Component
{
public:
    static constexpr std::size_t kMaxCachedSystems = 48;
    static constexpr std::int64_t kCacheByteBudget = 64LL * 1024 * 1024;
    static constexpr std::int64_t kHardByteCeiling = 256LL * 1024 * 1024;

    explicit ScoreCanvas(const ScoreRenderer& rendererToUse);

    void setLayout(std::shared_ptr<const core::LayoutResult> next);
    void setCursor(const std::optional<core::CursorPlacement>& placement);

    /**
     * The part of the page (page coordinates) that the viewport shows; its systems are protected from eviction,
     * and a pinned header is drawn at its left edge.
     */
    void setVisibleArea(const juce::Rectangle<int>& area) noexcept
    {
        visibleArea = area;
    }

    /** Row view: whether the header stays at the left edge of the visible area when the row is scrolled. */
    void setHeaderPinned(bool pinned);

    /**
     * Sub-pixel scrolling (a row in Smooth mode while it moves): the content is shifted left by `fraction` (0 to 1 logical
     * pixel) on top of the whole-pixel position of the viewport. paint() translates its Graphics by it (NOT a
     * juce::Component transform: that changes the content bounds that juce::Viewport reports, and with them its view
     * position, by a pixel, so the viewport never sees the offset). The cached system images are only drawn again
     * (resampled: the image quality of paint() is medium, slightly soft while it moves), never rendered again. Mouse
     * positions are shifted by the offset before the hit test. The pinned header is drawn at the left edge of the view,
     * so it stands still on screen. 0 (the default, and at rest) draws the plain, crisp component.
     */
    void setSubPixelOffset(float fraction);
    float getSubPixelOffset() const noexcept
    {
        return subPixelOffset;
    }

    /** The time one paint may spend on rendering systems that are not cached (see core::PaintBudget). */
    void setPaintBudget(const core::PaintBudget& budget) noexcept
    {
        paintBudget = budget;
    }

    /**
     * True when the last paint left systems blank because the budget was used up: the canvas has asked
     * for another paint, which renders the next ones.
     */
    bool hasPendingSystems() const noexcept
    {
        return pending;
    }

    /** What the last paint did: systems rendered, systems left for the next paint, and its duration. */
    struct PaintStats
    {
        int rendered = 0;
        int deferred = 0;
        double milliseconds = 0.0;
    };
    const PaintStats& getLastPaintStats() const noexcept
    {
        return lastPaint;
    }

    /** Device pixels per logical pixel of the last paint; 1 before the first one. */
    float getPhysicalScale() const noexcept
    {
        return cacheScale > 0.0f ? cacheScale : 1.0f;
    }

    /**
     * Called with the master bar that the user clicked (a click: the press and the release are on the same bar,
     * without dragging in between). Empty: clicks do nothing but release the keyboard focus.
     */
    std::function<void(int masterBarIndex)> onBarClicked;

    void mouseDown(const juce::MouseEvent& event) override;
    void mouseUp(const juce::MouseEvent& event) override;
    void paint(juce::Graphics& g) override;

private:
    void evict(std::size_t firstProtected, std::size_t lastProtected);
    /** The systems that reach into `area`: [first, end). Sorted by y in a page, by x in a row. */
    std::pair<std::size_t, std::size_t> systemsIn(const juce::Rectangle<int>& area) const;
    bool isRow() const noexcept;
    /** The strip of the pinned header in page coordinates, or an empty rectangle when there is none to draw now. */
    juce::Rectangle<float> pinnedHeaderRect() const;

    const ScoreRenderer& renderer;
    std::shared_ptr<const core::LayoutResult> layout;
    std::optional<core::CursorPlacement> cursorPlace;
    std::map<std::size_t, ScoreRenderer::SystemImage> cache;
    std::set<std::size_t> failed; // systems whose rendering threw: skipped until the layout or the scale changes
    std::int64_t cacheBytes = 0;
    float cacheScale = 0.0f;
    juce::Rectangle<int> visibleArea;
    float subPixelOffset = 0.0f;
    bool headerPinned = core::kDefaultPinHeader; // the same default as the view state and the view
    ScoreRenderer::SystemImage headerImage; // the left part of the first segment, drawn at the left edge when pinned
    bool headerFailed = false;
    std::optional<std::size_t> headerStrip; // which strip of the layout headerImage shows (none: the left of the first segment)
    core::PaintBudget paintBudget = core::kDefaultPaintBudget;
    bool pending = false;
    bool leftButtonPressed = false; // the press that is going on was made with the left button only
    PaintStats lastPaint;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ScoreCanvas)
};

} // namespace tss::ui
