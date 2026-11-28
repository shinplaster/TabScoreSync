// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/sync/RepeatRange.h"

#include <cmath>

namespace tss::core
{

std::optional<RepeatRangePpq> wholeSongRepeatRange(const PlaybackTimeline& timeline) noexcept
{
    if (timeline.empty() || !(timeline.totalLengthPpq() > 0.0))
        return std::nullopt;
    return RepeatRangePpq{0.0, timeline.totalLengthPpq()};
}

std::optional<RepeatRangePpq> repeatRangeWithinLimit(const RepeatRangePpq& range,
                                                     std::optional<double> limitPpq) noexcept
{
    if (!limitPpq)
        return range;
    if (!(range.endPpq <= *limitPpq)) // also false for NaN
        return std::nullopt;
    return range;
}

double repeatPlayStartPpq(const RepeatRangePpq& range, double positionPpq, double tolerancePpq) noexcept
{
    const double tolerance = std::isfinite(tolerancePpq) && tolerancePpq > 0.0 ? tolerancePpq : 0.0;
    const bool inside = std::isfinite(positionPpq) && range.endPpq > range.startPpq &&
                        positionPpq >= range.startPpq - tolerance && positionPpq < range.endPpq - tolerance;
    return inside ? positionPpq : range.startPpq;
}

StandaloneLoop loopForRange(const std::optional<RepeatRangePpq>& range, const TempoMap& tempoMap,
                            std::uint64_t validFromSeekGeneration) noexcept
{
    StandaloneLoop loop;
    loop.validFromSeekGeneration = validFromSeekGeneration;
    if (!range || !std::isfinite(range->startPpq) || !std::isfinite(range->endPpq) || !(range->endPpq > range->startPpq))
        return loop;
    loop.startSeconds = tempoMap.ppqToSeconds(range->startPpq);
    loop.endSeconds = tempoMap.ppqToSeconds(range->endPpq);
    loop.enabled = std::isfinite(loop.startSeconds) && std::isfinite(loop.endSeconds) &&
                   loop.endSeconds > loop.startSeconds;
    return loop;
}

} // namespace tss::core
