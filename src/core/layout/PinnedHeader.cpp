// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster
#include "core/layout/PinnedHeader.h"

#include "core/layout/ScrollPolicy.h"

#include <algorithm>
#include <cmath>

namespace tss::core
{

std::optional<std::size_t> pinnedHeaderIndexAt(const LayoutResult& layout, double pageX) noexcept
{
    const auto& starts = layout.pinnedHeaderStarts;
    if (starts.empty())
        return std::nullopt;
    if (std::isnan(pageX))
        pageX = 0.0;
    const auto after = std::upper_bound(starts.begin(), starts.end(), pageX,
                                        [](double x, const PinnedHeaderStart& s) { return x < static_cast<double>(s.x); });
    const auto chosen = after == starts.begin() ? starts.begin() : after - 1;
    const std::size_t header = chosen->header;
    return header < layout.pinnedHeaders.size() ? std::optional<std::size_t>(header) : std::nullopt;
}

std::optional<std::size_t> pinnedHeaderIndexForView(const LayoutResult& layout, double headerRightX) noexcept
{
    // (kRowScrollLeftPadding, plus a pixel for the rounding of the scroll position and the sub-pixel offset.)
    return pinnedHeaderIndexAt(layout, headerRightX + kRowScrollLeftPadding + 1.0);
}

std::optional<std::size_t> pinnedHeaderIndexForBar(const LayoutResult& layout, int masterBarIndex) noexcept
{
    const auto& starts = layout.pinnedHeaderStarts;
    if (starts.empty())
        return std::nullopt;
    const auto after = std::upper_bound(starts.begin(), starts.end(), masterBarIndex,
                                        [](int bar, const PinnedHeaderStart& s) { return bar < s.masterBarIndex; });
    const auto chosen = after == starts.begin() ? starts.begin() : after - 1;
    const std::size_t header = chosen->header;
    return header < layout.pinnedHeaders.size() ? std::optional<std::size_t>(header) : std::nullopt;
}

} // namespace tss::core
