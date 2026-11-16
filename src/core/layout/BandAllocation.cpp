// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/BandAllocation.h"

#include <cmath>

namespace tss::core
{

BandPlacement stackBands(const BandHeights& heights) noexcept
{
    BandPlacement placement;
    double y = 0.0;
    for (std::size_t i = 0; i < kAboveBandCount; ++i)
    {
        const double wanted = (std::isfinite(heights[i]) && heights[i] > 0.0) ? heights[i] : 0.0;
        placement.top[i] = wanted > 0.0 ? y : 0.0;
        placement.height[i] = wanted;
        y += wanted;
    }
    placement.total = y;
    return placement;
}

void mergeBandHeights(BandHeights& into, const BandHeights& other) noexcept
{
    for (std::size_t i = 0; i < kAboveBandCount; ++i)
        if (other[i] > into[i])
            into[i] = other[i];
}

} // namespace tss::core
