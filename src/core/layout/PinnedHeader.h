// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster
#pragma once

#include "core/layout/LayoutResult.h"

#include <cstddef>
#include <optional>

namespace tss::core
{

/**
 * Which strip of LayoutResult::pinnedHeaders the pinned header of a row shows when the bar at page x `pageX` is the one right
 * of the header: the strip of the bar that contains `pageX` (the last start at or left of it; the first strip left of the first
 * bar). nullopt when the layout has no strips (a page, or no staff).
 */
std::optional<std::size_t> pinnedHeaderIndexAt(const LayoutResult& layout, double pageX) noexcept;

/**
 * The strip for a row that is scrolled so that the right edge of the pinned header is at page x `headerRightX`: the one of the
 * bar that the header leaves visible first. The auto-scroll puts the left edge of a bar kRowScrollLeftPadding right of the
 * header (rounded down to whole pixels, so up to a pixel more), so the bar is looked up a little right of the edge: a bar that
 * starts at or shortly after the edge counts as the one right of the header. A bar that is only partly under the header counts
 * if it reaches past that point. One rule for the canvas and for the scorerender tool.
 */
std::optional<std::size_t> pinnedHeaderIndexForView(const LayoutResult& layout, double headerRightX) noexcept;

/** The strip that belongs to bar `masterBarIndex` (the last start at or before that bar). nullopt when there are none. */
std::optional<std::size_t> pinnedHeaderIndexForBar(const LayoutResult& layout, int masterBarIndex) noexcept;

} // namespace tss::core
