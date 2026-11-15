// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/ScrollPolicy.h"

#include <algorithm>
#include <cmath>

namespace tss::core
{

namespace
{

double clampTarget(double target, const ScrollGeometry& g) noexcept
{
    const double maxTop = std::max(0.0, g.contentHeight - g.viewHeight);
    return std::clamp(target, 0.0, maxTop);
}

bool usable(const ScrollGeometry& g) noexcept
{
    return std::isfinite(g.viewTop) && std::isfinite(g.viewHeight) && std::isfinite(g.contentHeight) &&
           std::isfinite(g.systemTop) && std::isfinite(g.systemBottom) && g.viewHeight > 0.0 &&
           g.systemBottom >= g.systemTop;
}

} // namespace

std::optional<double> autoScrollTarget(AutoScrollMode mode, const ScrollGeometry& g) noexcept
{
    if (!usable(g))
        return std::nullopt;

    if (mode == AutoScrollMode::Page)
    {
        const double systemHeight = g.systemBottom - g.systemTop;
        const double viewBottom = g.viewTop + g.viewHeight;
        const bool aboveView = g.systemTop < g.viewTop;
        const bool nearBottom = g.systemBottom > viewBottom - 0.5 * systemHeight;
        if (!aboveView && !nearBottom)
            return std::nullopt;

        const double target = clampTarget(g.systemTop - kPageScrollTopMargin, g);
        if (std::abs(target - g.viewTop) <= 1.0)
            return std::nullopt;
        return target;
    }

    const double centre = 0.5 * (g.systemTop + g.systemBottom);
    const double target = clampTarget(centre - 0.5 * g.viewHeight, g);
    if (std::abs(target - g.viewTop) <= 0.5)
        return std::nullopt;
    return target;
}

std::optional<double> forcedPageTarget(const ScrollGeometry& g) noexcept
{
    if (!usable(g))
        return std::nullopt;
    const double target = clampTarget(g.systemTop - kPageScrollTopMargin, g);
    if (std::abs(target - g.viewTop) <= 1.0)
        return std::nullopt;
    return target;
}

double smoothScrollStep(double current, double target, double dtSeconds, double timeConstantSeconds) noexcept
{
    if (!std::isfinite(current) || !std::isfinite(target))
        return std::isfinite(target) ? target : current;
    if (!(dtSeconds > 0.0))
        return current;

    const double diff = target - current;
    if (std::abs(diff) < 0.5)
        return target;

    const double tau = timeConstantSeconds > 1.0e-6 ? timeConstantSeconds : 1.0e-6;
    const double alpha = 1.0 - std::exp(-dtSeconds / tau);
    const double next = current + diff * alpha;
    return std::abs(target - next) < 0.5 ? target : next;
}

} // namespace tss::core
