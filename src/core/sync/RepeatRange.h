// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/sync/StandaloneLoop.h"
#include "core/timeline/PlaybackTimeline.h"
#include "core/timeline/TempoMap.h"

#include <cstdint>
#include <optional>

namespace tss::core
{

/** A repeat range of the standalone app in timeline PPQ: [startPpq, endPpq) (half-open). */
struct RepeatRangePpq
{
    double startPpq = 0.0;
    double endPpq = 0.0;

    bool operator==(const RepeatRangePpq& other) const noexcept = default;
};

/**
 * The range that repeats the whole song: from the start of the timeline (position 0, which includes the missing beats
 * of a pickup) to its end (totalLengthPpq). std::nullopt for an empty timeline.
 */
std::optional<RepeatRangePpq> wholeSongRepeatRange(const PlaybackTimeline& timeline) noexcept;

/**
 * The range that the limited mode (after the trial) lets the transport repeat. The limit is decided by POSITION
 * (owner's decision Q2): a range that ends at or before `limitPpq` repeats as it is, however many times it is played
 * (the passes are not counted); a range that reaches beyond the limit does not repeat at all (std::nullopt), so the
 * transport stops at the limit with the notice as before (for the whole song: no wrap back to the start). No limit
 * (std::nullopt): the range as it is. A NaN limit counts as no room at all.
 */
std::optional<RepeatRangePpq> repeatRangeWithinLimit(const RepeatRangePpq& range,
                                                     std::optional<double> limitPpq) noexcept;

/**
 * Where playing starts while repeat holds a range of bars (owner's request, 2026-11-28): from a position outside the
 * range (before it, after it, or at its end) at the start of the range; from a position inside it ([start, end), with
 * `tolerancePpq` of slack at both ends for rounding) where it is. A range that is not in order, or a non-finite
 * position, gives the start of the range.
 */
double repeatPlayStartPpq(const RepeatRangePpq& range, double positionPpq, double tolerancePpq) noexcept;

/**
 * The loop to send to the standalone transport for `range` (or none: a disabled loop) with `tempoMap` (the active map:
 * the score's or the manual tempo), valid from `validFromSeekGeneration`.
 */
StandaloneLoop loopForRange(const std::optional<RepeatRangePpq>& range, const TempoMap& tempoMap,
                            std::uint64_t validFromSeekGeneration) noexcept;

} // namespace tss::core
