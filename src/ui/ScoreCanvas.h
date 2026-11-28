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

/** The repeat range drawn on the score (standalone app): master bars fromIndex..toIndex. */
struct RangeBand
{
    int fromIndex = 0;
    int toIndex = 0;
    /** Repeat is on: the full colours. Off (the range is remembered): a faint band. */
    bool active = true;

    bool operator==(const RangeBand& other) const noexcept = default;
};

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
 * culled by x instead of y. With the header pinned, a strip with the clefs, the tuning names and the capo (LayoutResult::pinnedHeader)
 * is drawn at the left edge of the visible area, over the score, whenever the row is scrolled.
 *
 * Repeat range (standalone app, design 3.2 and 9): a light blue band over the bars of the range (across systems) with a
 * line along its top, and the start and end markers (12 x 16 px whatever the zoom) standing on the top of the first
 * and the last bar line. While range editing is enabled: a press on a bar and a release on another selects the bars
 * in between (onBarsSelected; the band follows the pointer while dragging); Shift + click reports onBarShiftClicked
 * instead of onBarClicked; a marker can be dragged and snaps to bar lines (onRangeMarkersMoved on release). The
 * markers light up under the pointer (hover) and while dragged, with a guide line along their bar line.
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

    /** The repeat range to draw (empty: none). */
    void setRangeBand(const std::optional<RangeBand>& band);
    /** Whether the range can be chosen and changed with the mouse (the standalone app). Off by default. */
    void setRangeEditing(bool enabled);
    /**
     * Range editing while bar ranges are locked (the standalone app after the trial): a drag draws no band and does not
     * scroll; on release it counts as a click on the bar where it started (onBarClicked: a seek), and onBarsSelected
     * still reports it so that the owner can say why nothing was chosen.
     */
    void setRangeLocked(bool locked);

    /** Range editing: a drag from bar `first` to bar `last` (in the order of the drag; not equal). */
    std::function<void(int first, int last)> onBarsSelected;
    /** Range editing: a Shift + click on a bar. */
    std::function<void(int masterBarIndex)> onBarShiftClicked;
    /** Range editing: a marker was dragged; the new range (fromIndex <= toIndex). */
    std::function<void(int fromIndex, int toIndex)> onRangeMarkersMoved;

    /** Width and height of a range marker in logical pixels (design 9, icon 2). */
    static constexpr float kMarkerWidth = 12.0f;
    static constexpr float kMarkerHeight = 16.0f;

    void mouseDown(const juce::MouseEvent& event) override;
    void mouseDrag(const juce::MouseEvent& event) override;
    void mouseUp(const juce::MouseEvent& event) override;
    void mouseMove(const juce::MouseEvent& event) override;
    void mouseExit(const juce::MouseEvent& event) override;
    void paint(juce::Graphics& g) override;

private:
    void evict(std::size_t firstProtected, std::size_t lastProtected);
    /** The systems that reach into `area`: [first, end). Sorted by y in a page, by x in a row. */
    std::pair<std::size_t, std::size_t> systemsIn(const juce::Rectangle<int>& area) const;
    bool isRow() const noexcept;
    /** The strip of the pinned header in page coordinates, or an empty rectangle when there is none to draw now. */
    juce::Rectangle<float> pinnedHeaderRect() const;

    enum class Marker
    {
        None,
        Start,
        End
    };
    /** The band that is drawn now: the one being dragged or selected, else the one that was set. */
    std::optional<RangeBand> shownBand() const;
    /** The rectangle of a marker of `band` in page coordinates (empty when its bar is not in the layout). */
    juce::Rectangle<float> markerRect(const RangeBand& band, Marker marker) const;
    /** The marker under a point of the page (with a few pixels of slack), for the band that was set. */
    Marker markerAt(juce::Point<float> position) const;
    /** The point of the page under a mouse position of the component (the sub-pixel offset added). */
    juce::Point<float> pagePoint(juce::Point<float> position) const noexcept;
    void paintRange(juce::Graphics& g, const juce::Rectangle<int>& clip) const;
    /** Repaints the visible part of the page (the band can reach over several systems). */
    void repaintVisible();

    const ScoreRenderer& renderer;
    std::shared_ptr<const core::LayoutResult> layout;
    std::optional<core::CursorPlacement> cursorPlace;
    std::map<std::size_t, ScoreRenderer::SystemImage> cache;
    std::set<std::size_t> failed; // systems whose rendering threw: skipped until the layout or the scale changes
    std::int64_t cacheBytes = 0;
    float cacheScale = 0.0f;
    ScorePalette cachePalette; // the colours of the cached images (the renderer's palette when they were drawn)
    juce::Rectangle<int> visibleArea;
    float subPixelOffset = 0.0f;
    bool headerPinned = core::kDefaultPinHeader; // the same default as the view state and the view
    ScoreRenderer::SystemImage headerImage; // the pinned header strip of the layout, drawn at the left edge when pinned
    bool headerFailed = false;
    core::PaintBudget paintBudget = core::kDefaultPaintBudget;
    bool pending = false;
    bool leftButtonPressed = false; // the press that is going on was made with the left button only
    PaintStats lastPaint;

    // Repeat range.
    std::optional<RangeBand> rangeBand;
    bool rangeEditing = false;
    bool rangeLocked = false;
    Marker hoverMarker = Marker::None;
    Marker draggedMarker = Marker::None; // a marker is being dragged (from the press on)
    std::optional<int> pressedBar;       // the bar under the press (a click or the start of a selection)
    std::optional<RangeBand> dragBand;   // the band while a marker is dragged or bars are selected
    bool selecting = false;              // the drag has left the bar it started on

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ScoreCanvas)
};

} // namespace tss::ui
