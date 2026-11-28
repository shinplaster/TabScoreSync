// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/BarHitTest.h"

#include <algorithm>
#include <cmath>
#include <limits>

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

std::optional<int> nearestBarAtEdge(const LayoutResult& layout, float x, float y, BarEdge edge) noexcept
{
    if (!layout.ok() || layout.systems.empty() || !std::isfinite(x) || !std::isfinite(y))
        return std::nullopt;

    // The system: the one that holds the point (along y in a page, x in a row), else the nearest.
    const SystemLayout* best = nullptr;
    float bestDistance = std::numeric_limits<float>::max();
    for (const auto& system : layout.systems)
    {
        if (system.bars.empty())
            continue;
        const bool row = layout.mode == LayoutMode::Horizontal;
        const float low = row ? system.bounds.x : system.bounds.y;
        const float high = row ? system.bounds.right() : system.bounds.bottom();
        const float value = row ? x : y;
        const float distance = value < low ? low - value : value >= high ? value - high : 0.0f;
        if (distance < bestDistance)
        {
            bestDistance = distance;
            best = &system;
        }
    }
    if (best == nullptr)
        return std::nullopt;

    const BarLayout* nearest = nullptr;
    float nearestDistance = std::numeric_limits<float>::max();
    for (const auto& bar : best->bars)
    {
        const float lineX = edge == BarEdge::Left ? bar.rect.x : bar.rect.right();
        const float distance = std::abs(lineX - x);
        if (distance < nearestDistance)
        {
            nearestDistance = distance;
            nearest = &bar;
        }
    }
    return nearest != nullptr ? std::optional<int>(nearest->masterBarIndex) : std::nullopt;
}

} // namespace tss::core
