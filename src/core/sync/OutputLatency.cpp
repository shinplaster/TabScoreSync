// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/sync/OutputLatency.h"

#include <algorithm>
#include <cmath>

namespace tss::core
{

double sanitizedOutputLatency(double seconds) noexcept
{
    if (!std::isfinite(seconds) || seconds <= 0.0)
        return 0.0;
    return std::min(seconds, kMaxOutputLatencySeconds);
}

double compensatedSeconds(double liveSeconds, double latencySeconds, double rate, bool playing, bool seekPending,
                          double floorSeconds) noexcept
{
    if (!std::isfinite(liveSeconds) || !playing || seekPending)
        return liveSeconds;

    const double usableRate = std::isfinite(rate) && rate > 0.0 ? rate : 1.0;
    const double shifted = liveSeconds - sanitizedOutputLatency(latencySeconds) * usableRate;
    const double floor = std::isfinite(floorSeconds) ? std::min(floorSeconds, liveSeconds) : liveSeconds;
    return std::min(std::max({shifted, floor, 0.0}), liveSeconds);
}

} // namespace tss::core
