// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/RowScrollAnchor.h"

#include <algorithm>
#include <cmath>

namespace tss::core
{

RowScrollAnchor::RowScrollAnchor(const LayoutResult& layout)
{
    if (!layout.ok() || layout.mode != LayoutMode::Horizontal)
        return;

    double t = 0.0;
    prefix.push_back(0.0);
    for (const SystemLayout& system : layout.systems)
        for (const BarLayout& bar : system.bars)
        {
            const double length = bar.lengthPpq;
            const double barLeft = static_cast<double>(bar.rect.x);
            const double barWidth = static_cast<double>(bar.rect.w);
            if (!(length > 0.0) || !std::isfinite(length) || !std::isfinite(barLeft) || !std::isfinite(barWidth))
                continue;
            masterIndex.push_back(bar.masterBarIndex);
            startPpq.push_back(t);
            lengthPpq.push_back(length);
            left.push_back(barLeft);
            width.push_back(barWidth);
            prefix.push_back(prefix.back() + barLeft * length + 0.5 * barWidth * length);
            t += length;
        }
    totalPpq = t;
    if (startPpq.empty())
    {
        prefix.clear();
        return;
    }
    // The window is one bar long: the MEDIAN length (the mean would let one very long bar widen it for every bar).
    std::vector<double> lengths = lengthPpq;
    const auto middle = lengths.begin() + static_cast<std::ptrdiff_t>(lengths.size() / 2);
    std::nth_element(lengths.begin(), middle, lengths.end());
    window = std::max(1.0, *middle);
}

std::optional<double> RowScrollAnchor::timeOf(int masterBarIndex, double inBarPpq) const noexcept
{
    if (!valid())
        return std::nullopt;
    const auto it = std::lower_bound(masterIndex.begin(), masterIndex.end(), masterBarIndex);
    if (it == masterIndex.end() || *it != masterBarIndex)
        return std::nullopt;
    const auto i = static_cast<std::size_t>(it - masterIndex.begin());
    const double within = std::isnan(inBarPpq) ? 0.0 : std::clamp(inBarPpq, 0.0, lengthPpq[i]);
    return startPpq[i] + within;
}

double RowScrollAnchor::rawAtTime(double t) const noexcept
{
    if (!valid())
        return 0.0;
    if (!(t > 0.0))
        return left.front();
    if (t >= totalPpq)
        return left.back() + width.back();
    const auto it = std::upper_bound(startPpq.begin(), startPpq.end(), t);
    const auto i = static_cast<std::size_t>(it - startPpq.begin()) - 1;
    return left[i] + (t - startPpq[i]) / lengthPpq[i] * width[i];
}

double RowScrollAnchor::integralTo(double t) const noexcept
{
    if (!(t > 0.0))
        return left.front() * t; // constant (the first left edge) before the start
    if (t >= totalPpq)
        return prefix.back() + (left.back() + width.back()) * (t - totalPpq);
    const auto it = std::upper_bound(startPpq.begin(), startPpq.end(), t);
    const auto i = static_cast<std::size_t>(it - startPpq.begin()) - 1;
    const double d = t - startPpq[i];
    return prefix[i] + left[i] * d + 0.5 * width[i] * d * d / lengthPpq[i];
}

double RowScrollAnchor::smoothedAtTime(double t) const noexcept
{
    if (!valid())
        return 0.0;
    const double half = 0.5 * window;
    return (integralTo(t + half) - integralTo(t - half)) / window;
}

std::optional<double> RowScrollAnchor::rawX(int masterBarIndex, double inBarPpq) const noexcept
{
    const auto t = timeOf(masterBarIndex, inBarPpq);
    if (!t)
        return std::nullopt;
    return rawAtTime(*t);
}

std::optional<double> RowScrollAnchor::smoothedX(int masterBarIndex, double inBarPpq) const noexcept
{
    const auto t = timeOf(masterBarIndex, inBarPpq);
    if (!t)
        return std::nullopt;
    return smoothedAtTime(*t);
}

} // namespace tss::core
