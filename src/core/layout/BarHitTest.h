// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/layout/LayoutResult.h"

#include <optional>

namespace tss::core
{

/**
 * The master bar under a point of the page (page coordinates, as in LayoutResult), or std::nullopt.
 *
 * The point belongs to a bar when it lies in the band of the bar's system (SystemLayout::bounds: from the
 * topmost row to the rhythm band, so the section and tempo rows above the staff count too) and between the
 * bar's left edge (inclusive) and right bar line (exclusive). In a Horizontal layout the systems are the segments of one
 * row, side by side: the segment is found by x (O(log segments)), and the point must lie in the common band. The clef and tuning names at the start of a
 * system, the margins and the gaps between systems belong to no bar. A layout that is not Ok, one without
 * systems and bars that a truncated layout left out give std::nullopt, as do NaN coordinates. O(log systems +
 * log bars). Never throws.
 */
std::optional<int> hitTestBar(const LayoutResult& layout, float x, float y) noexcept;

/** Which bar line of a bar a dragged range marker snaps to. */
enum class BarEdge
{
    Left, // the start of a bar (the start marker of a repeat range)
    Right // the end of a bar (the end marker)
};

/**
 * The bar whose `edge` is nearest to a point that drags a range marker (page coordinates), so that the marker snaps to
 * bar lines. The system is the one whose band holds `y`, else the nearest one by y (a page; a row has one band and
 * finds the segment by x like hitTestBar, the nearest segment when x is outside them all). Within it the bar with the
 * nearest left (or right) edge to `x`. std::nullopt for a layout that is not Ok, without bars, or NaN coordinates.
 */
std::optional<int> nearestBarAtEdge(const LayoutResult& layout, float x, float y, BarEdge edge) noexcept;

} // namespace tss::core
