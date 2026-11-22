// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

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
 * with several staves (a grand staff) is always drawn as standard notation, whatever the mode; the engine does not draw a drum kit.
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
        return out;
    }

    bool operator==(const LayoutSettings& other) const noexcept = default;
};

} // namespace tss::core
