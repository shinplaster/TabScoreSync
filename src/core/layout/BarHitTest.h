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

} // namespace tss::core
