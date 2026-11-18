// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/CursorMapping.h"

#include <algorithm>
#include <cmath>

namespace tss::core
{

namespace
{

/** Linear x for a position inside a bar. */
float interpolateX(const BarLayout& bar, double inBarPpq) noexcept
{
    const auto& beats = bar.beats;
    if (beats.empty())
        return bar.rect.x;

    // The last beat whose offset is <= inBarPpq.
    const auto after = std::upper_bound(beats.begin(), beats.end(), inBarPpq,
                                        [](double ppq, const BeatPosition& beat) { return ppq < beat.offsetPpqInBar; });
    if (after == beats.begin())
        return beats.front().x; // before the first onset (cannot happen: the first onset is at 0)

    const BeatPosition& left = *(after - 1);
    double rightOffset = bar.lengthPpq;
    float rightX = bar.endX;
    if (after != beats.end())
    {
        rightOffset = after->offsetPpqInBar;
        rightX = after->x;
    }

    const double span = rightOffset - left.offsetPpqInBar;
    if (!(span > 0.0))
        return left.x;
    const double t = std::clamp((inBarPpq - left.offsetPpqInBar) / span, 0.0, 1.0);
    return static_cast<float>(static_cast<double>(left.x) + (static_cast<double>(rightX) - left.x) * t);
}

} // namespace

std::optional<CursorPlacement> locateCursor(const LayoutResult& layout, int masterBarIndex, double inBarPpq) noexcept
{
    if (!layout.ok() || layout.systems.empty() || masterBarIndex < 0)
        return std::nullopt;

    // Bars are laid out in master bar order and every bar once, so the first bar index of each system
    // increases: the system is the last one that starts at or before the bar.
    const auto& systems = layout.systems;
    auto it = std::upper_bound(systems.begin(), systems.end(), masterBarIndex,
                               [](int index, const SystemLayout& system)
                               { return !system.bars.empty() && index < system.bars.front().masterBarIndex; });
    if (it == systems.begin())
        return std::nullopt;
    const auto& system = *(it - 1);
    if (system.bars.empty())
        return std::nullopt;

    const auto offset = static_cast<std::size_t>(masterBarIndex - system.bars.front().masterBarIndex);
    if (offset >= system.bars.size() || system.bars[offset].masterBarIndex != masterBarIndex)
        return std::nullopt;
    const BarLayout& bar = system.bars[offset];

    const double ppq = std::isnan(inBarPpq) ? 0.0 : std::clamp(inBarPpq, 0.0, bar.lengthPpq);

    CursorPlacement placement;
    placement.systemIndex = static_cast<std::size_t>(&system - systems.data());
    placement.barIndexInSystem = offset;
    placement.masterBarIndex = masterBarIndex;
    placement.inBarPpq = ppq;
    placement.barRect = bar.rect;
    placement.x = interpolateX(bar, ppq);
    placement.lineTop = system.staffTop;
    placement.lineBottom = system.staffBottom;
    placement.systemBounds = system.bounds;
    return placement;
}

std::optional<CursorPlacement> locateCursor(const LayoutResult& layout, const ScorePosition& position) noexcept
{
    if (position.status == SyncStatus::NoScore)
        return std::nullopt;
    return locateCursor(layout, position.masterBarIndex, position.inBarPpq);
}

} // namespace tss::core
