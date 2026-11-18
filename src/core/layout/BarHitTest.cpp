// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/BarHitTest.h"

#include <algorithm>

namespace tss::core
{

std::optional<int> hitTestBar(const LayoutResult& layout, float x, float y) noexcept
{
    if (!layout.ok() || layout.systems.empty() || !(x == x) || !(y == y))
        return std::nullopt;

    const auto& systems = layout.systems;
    const SystemLayout* found = nullptr;
    if (layout.mode == LayoutMode::Horizontal)
    {
        // The systems are the segments of one row, side by side: sorted by x, all in the same band.
        const auto segment = std::upper_bound(systems.begin(), systems.end(), x,
                                              [](float value, const SystemLayout& s) { return value < s.bounds.x; });
        if (segment == systems.begin())
            return std::nullopt;
        found = &*(segment - 1);
        if (y < found->bounds.y || y >= found->bounds.bottom())
            return std::nullopt;
    }
    else
    {
        // Systems are sorted by y: the first one whose band ends below the point, if the point is not above it.
        const auto system = std::upper_bound(systems.begin(), systems.end(), y,
                                             [](float value, const SystemLayout& s) { return value < s.bounds.bottom(); });
        if (system == systems.end() || y < system->bounds.y)
            return std::nullopt;
        found = &*system;
    }

    // Bars of a system are sorted by x: the last one that starts at or left of the point.
    const auto& bars = found->bars;
    auto bar = std::upper_bound(bars.begin(), bars.end(), x, [](float value, const BarLayout& b) { return value < b.rect.x; });
    if (bar == bars.begin())
        return std::nullopt;
    --bar;
    if (x >= bar->rect.right())
        return std::nullopt;
    return bar->masterBarIndex;
}

} // namespace tss::core
