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

    // Systems are sorted by y: the first one whose band ends below the point, if the point is not above it.
    const auto& systems = layout.systems;
    const auto system = std::upper_bound(systems.begin(), systems.end(), y,
                                         [](float value, const SystemLayout& s) { return value < s.bounds.bottom(); });
    if (system == systems.end() || y < system->bounds.y)
        return std::nullopt;

    // Bars of a system are sorted by x: the last one that starts at or left of the point.
    const auto& bars = system->bars;
    auto bar = std::upper_bound(bars.begin(), bars.end(), x, [](float value, const BarLayout& b) { return value < b.rect.x; });
    if (bar == bars.begin())
        return std::nullopt;
    --bar;
    if (x >= bar->rect.right())
        return std::nullopt;
    return bar->masterBarIndex;
}

} // namespace tss::core
