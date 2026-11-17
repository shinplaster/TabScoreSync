// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/ViewZoom.h"

#include <algorithm>
#include <cmath>

namespace tss::core
{

namespace
{

constexpr double kStepEpsilon = 0.005; // 0.5% of a zoom of 1.0

} // namespace

double zoomOfStep(std::size_t index) noexcept
{
    return static_cast<double>(kZoomPercentSteps[std::min(index, kZoomPercentSteps.size() - 1)]) / 100.0;
}

double clampViewZoom(double zoom) noexcept
{
    if (std::isnan(zoom))
        return kDefaultViewZoom;
    return std::clamp(zoom, kMinViewZoom, kMaxViewZoom);
}

int zoomPercent(double zoom) noexcept
{
    return static_cast<int>(std::lround(clampViewZoom(zoom) * 100.0));
}

std::optional<double> steppedZoom(double zoom, int direction) noexcept
{
    const double current = clampViewZoom(zoom);
    if (direction > 0)
    {
        for (std::size_t i = 0; i < kZoomPercentSteps.size(); ++i)
            if (zoomOfStep(i) > current + kStepEpsilon)
                return zoomOfStep(i);
        return std::nullopt;
    }
    if (direction < 0)
    {
        for (std::size_t i = kZoomPercentSteps.size(); i-- > 0;)
            if (zoomOfStep(i) < current - kStepEpsilon)
                return zoomOfStep(i);
        return std::nullopt;
    }
    return current;
}

std::optional<std::size_t> exactZoomStep(double zoom) noexcept
{
    const double current = clampViewZoom(zoom);
    for (std::size_t i = 0; i < kZoomPercentSteps.size(); ++i)
        if (std::abs(zoomOfStep(i) - current) <= kStepEpsilon)
            return i;
    return std::nullopt;
}

int WheelZoomAccumulator::add(double deltaY, double nowSeconds) noexcept
{
    if (!std::isfinite(deltaY) || deltaY == 0.0)
        return 0;
    deltaY = std::clamp(deltaY, -1000.0, 1000.0);

    // Movement that was left over from an earlier gesture does not count: after a pause (or when the clock is
    // not usable) the sum starts again.
    if (!std::isfinite(nowSeconds) || !(nowSeconds - lastSeconds >= 0.0) || nowSeconds - lastSeconds > kIdleSeconds)
        accumulated = 0.0;
    lastSeconds = nowSeconds;

    if ((deltaY > 0.0) != (accumulated > 0.0) && accumulated != 0.0)
        accumulated = 0.0; // the wheel turned back
    accumulated += deltaY;

    const double whole = std::trunc(accumulated / kThreshold);
    if (whole == 0.0)
        return 0; // below the threshold: keep adding (a smooth wheel sends many small movements)

    // A step was made: the rest is dropped, so that a notch that is a little over the threshold is one step each
    // time and not two every sixth notch.
    accumulated = 0.0;
    return static_cast<int>(
        std::clamp(whole, -static_cast<double>(kMaxStepsPerEvent), static_cast<double>(kMaxStepsPerEvent)));
}

} // namespace tss::core
