// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/layout/LayoutResult.h"
#include "core/sync/SyncMapper.h"

#include <cstddef>
#include <optional>

namespace tss::core
{

/** How far the cursor line is drawn above the top and below the bottom of the staff (page units). */
inline constexpr float kCursorLineOverhang = 3.0f;

/** Where the cursor goes on the page. */
struct CursorPlacement
{
    std::size_t systemIndex = 0;
    std::size_t barIndexInSystem = 0;
    /** The place that was asked for: the master bar and the position in it (quarter notes, clamped into the bar). */
    int masterBarIndex = 0;
    double inBarPpq = 0.0;
    /** The bar to highlight (page coordinates). */
    RectF barRect;
    /** Page x of the cursor line. */
    float x = 0.0f;
    /** Vertical extent of the cursor line (the tab staff plus a little). */
    float lineTop = 0.0f;
    float lineBottom = 0.0f;
    /** The band of the system (for scrolling). */
    RectF systemBounds;

    bool operator==(const CursorPlacement& other) const noexcept = default;
};

/**
 * Finds the cursor position for a place inside a master bar. A master bar appears once in the
 * layout even when playback repeats it, so only the bar index and the position in the bar matter.
 *
 * x is interpolated linearly in PPQ between the x of the bar's onsets, and between the last onset
 * and the right bar line. `inBarPpq` is clamped to [0, bar length]; NaN counts as 0.
 *
 * Returns std::nullopt when the layout is not usable (status != Ok, no systems) or the bar is not
 * part of it (index out of range, or cut off by truncation). Never throws.
 */
std::optional<CursorPlacement> locateCursor(const LayoutResult& layout, int masterBarIndex,
                                            double inBarPpq) noexcept;

/** Same for a ScorePosition of the SyncMapper; std::nullopt for SyncStatus::NoScore. */
std::optional<CursorPlacement> locateCursor(const LayoutResult& layout, const ScorePosition& position) noexcept;

} // namespace tss::core
