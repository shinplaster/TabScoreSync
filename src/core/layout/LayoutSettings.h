// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace tss::core
{

/** How the bars are arranged. */
enum class LayoutMode : std::uint8_t
{
    /** Systems wrapped to the width of the page, scrolled vertically. */
    Page,
    /**
     * One row of bars at their natural width, scrolled horizontally. `availableWidth` plays no role: there is no
     * wrapping and no justification, so the layout does not change when the window is resized.
     */
    Horizontal
};

/**
 * Which notation a track is drawn in. Phase 4b adds Standard (a five-line staff); 4c adds the combination of both.
 * Tab and Both need a track with strings (a fretted instrument with a tuning and one staff). A track without strings (a piano) or
 * with several staves (a grand staff) is always drawn as standard notation, whatever the mode; a drum kit is drawn on a percussion staff, whatever the mode.
 */
enum class NotationMode : std::uint8_t
{
    /** The tab staff (the notation of Phases 3 and 4a). */
    Tab,
    /** A five-line staff with clef, key signature, accidentals and rhythm notation. */
    Standard,
    /**
     * The five-line staff above the tab staff (Phase 4c). The rhythm (stems, beams, flags) is drawn on the five-line
     * staff only; the tab staff shows the fret numbers and the techniques.
     */
    Both
};

/** One track of a layout that shows several: which track and in what notation (the same meaning as `trackIndex` and `notation`). */
struct TrackView
{
    int trackIndex = 0;
    NotationMode notation = NotationMode::Tab;

    bool operator==(const TrackView& other) const noexcept = default;
};

/** The most tracks one layout shows at once (Phase 6b; provisional, to be fixed by measurement). */
inline constexpr std::size_t kMaxShownTracks = 8;

/**
 * A list of at most kMaxShownTracks track views with a fixed capacity (no allocation, so that LayoutSettings stays trivially
 * copyable and its comparison and normalization stay noexcept). The unused entries always keep their default value, so that the
 * comparison of two lists is the comparison of their contents.
 */
struct TrackViewList
{
    std::array<TrackView, kMaxShownTracks> items{};
    std::uint8_t count = 0;

    /** Appends a view; ignored when the list is full. */
    void push(const TrackView& view) noexcept
    {
        if (count < kMaxShownTracks)
            items[count++] = view;
    }
    const TrackView* begin() const noexcept
    {
        return items.data();
    }
    const TrackView* end() const noexcept
    {
        return items.data() + count;
    }
    std::size_t size() const noexcept
    {
        return count;
    }
    bool empty() const noexcept
    {
        return count == 0;
    }

    bool operator==(const TrackViewList& other) const noexcept = default;
};

/**
 * Inputs of the layout besides the score.
 *
 * UNITS. A layout unit is one logical pixel at zoom 1.0. The engine scales every distance by `zoom`,
 * so the output is already in logical pixels at the requested zoom: a system laid out at zoom 2 is
 * twice as wide and as high as one laid out at zoom 1 (and `availableWidth` is a width in the output
 * units, so a window of w pixels at 200% leaves w / 2 layout units of room).
 */
struct LayoutSettings
{
    /** Index into ScoreModel::tracks. */
    int trackIndex = 0;
    /** 1.0 = 100%. Forced into [kMinZoom, kMaxZoom]. */
    double zoom = 1.0;
    /** Width available for the page, in output units (see above). */
    double availableWidth = 900.0;
    /** Distance between two adjacent tab lines at zoom 1.0, in layout units. */
    double staffSpacing = kDefaultStaffSpacing;
    LayoutMode mode = LayoutMode::Page;
    /** Part of the cache key like every other field (the whole struct is compared). */
    NotationMode notation = NotationMode::Tab;
    /**
     * The tracks to show, top to bottom (Phase 6b). EMPTY (the usual case) = the one track `trackIndex` in `notation`; the two
     * fields above are then the whole request. A list of one is the same request, so normalized() folds it into them: one track is
     * always spelled the same way (and compares equal). With several, `trackIndex` and `notation` are ignored; normalized() puts
     * the list in score order without duplicates and resets them to their defaults.
     * Use normalizedTrackViews() (StaffSlots.h) to get the list a layout actually draws.
     */
    TrackViewList tracks;

    static constexpr double kDefaultStaffSpacing = 11.0;
    static constexpr double kMinStaffSpacing = 4.0;
    static constexpr double kMaxStaffSpacing = 40.0;
    static constexpr double kMinZoom = 0.25;
    static constexpr double kMaxZoom = 8.0;
    /** Narrowest and widest page the engine accepts (output units). */
    static constexpr double kMinWidth = 120.0;
    static constexpr double kMaxWidth = 100000.0;

    /**
     * The settings with everything that cannot influence the result of the mode removed, so that two requests that
     * give the same layout compare equal: a horizontal layout does not depend on `availableWidth`.
     */
    LayoutSettings normalized() const noexcept
    {
        LayoutSettings out = *this;
        if (out.mode == LayoutMode::Horizontal)
            out.availableWidth = kMinWidth;
        if (out.tracks.size() >= 2)
        {
            // Several tracks: in score order, one entry per track (the first of a track wins). This does not need the score, so
            // two requests for the same tracks compare equal; what does (the notation of a track that has no tab) stays with the
            // layout (normalizedTrackViews): a caller that wants equal cache keys passes views that are normalized that way.
            TrackViewList sorted;
            for (const TrackView& view : out.tracks)
            {
                bool seen = false;
                for (const TrackView& kept : sorted)
                    seen = seen || kept.trackIndex == view.trackIndex;
                if (seen)
                    continue;
                std::size_t at = sorted.count;
                while (at > 0 && sorted.items[at - 1].trackIndex > view.trackIndex)
                {
                    sorted.items[at] = sorted.items[at - 1];
                    --at;
                }
                sorted.items[at] = view;
                ++sorted.count;
            }
            out.tracks = sorted;
        }
        if (out.tracks.size() == 1)
        {
            out.trackIndex = out.tracks.items[0].trackIndex;
            out.notation = out.tracks.items[0].notation;
            out.tracks = TrackViewList{};
        }
        else if (out.tracks.size() >= 2)
        {
            out.trackIndex = LayoutSettings{}.trackIndex; // (the list is the request: the legacy fields do not take part)
            out.notation = LayoutSettings{}.notation;
        }
        return out;
    }

    bool operator==(const LayoutSettings& other) const noexcept = default;
};

} // namespace tss::core
