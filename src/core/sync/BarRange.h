// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/model/ScoreModel.h"
#include "core/sync/RepeatRange.h"
#include "core/timeline/PlaybackTimeline.h"

#include <cstddef>
#include <optional>

namespace tss::core
{

/** A range of bars in master bar indices: from the first to the last bar (fromIndex <= toIndex). */
struct BarRange
{
    int fromIndex = 0;
    int toIndex = 0;

    bool operator==(const BarRange& other) const noexcept = default;
};

/**
 * The master bar index of a printed bar number (the inverse of printedBarNumber), rounded to the nearest bar of the
 * score: numbers below the first bar give the first, numbers past the last give the last. -1 for a score without bars.
 */
int masterBarIndexOfPrinted(const ScoreModel& score, int printedNumber) noexcept;

/**
 * The range for two printed bar numbers typed or stored in any order: swapped into order and rounded to the bars of
 * the score (masterBarIndexOfPrinted). std::nullopt for a score without bars.
 */
std::optional<BarRange> barRangeFromPrinted(const ScoreModel& score, int fromPrinted, int toPrinted) noexcept;

/** Where a bar range lies in the playback order. */
struct BarRangePlacement
{
    /** The first and the last entry of the range (indices into PlaybackTimeline::entries()). */
    std::size_t startEntry = 0;
    std::size_t endEntry = 0;
    /** The range in timeline PPQ: from the start of startEntry (0 for the first entry) to the end of endEntry. */
    RepeatRangePpq ppq;
};

/**
 * Places a bar range on the playback order (design 3.2): it starts at the FIRST time its first bar is played (the
 * first entry of that master bar; the first entry of the timeline starts at 0, so a pickup is reached through its
 * missing beats) and ends at the end of the first entry of its last bar at or after that start. A range inside a
 * repeat therefore covers its first pass only; a range that ends after the repeat covers both passes.
 *
 * A first bar that is never played (a jump skips it) is replaced by the next bar of the range that is; a last bar that
 * is not played at or after the start by the nearest bar before it that is (at worst the first bar). std::nullopt when
 * no bar of the range is played, or the range is not in order. O(bars of the range) lookups in the
 * per-bar entry lists of the timeline (PlaybackTimeline::firstEntryOfBar, firstEntryOfBarFrom): no scan of the order.
 */
std::optional<BarRangePlacement> placeBarRange(const PlaybackTimeline& timeline, const BarRange& range) noexcept;

/** A bar range after the limit of the limited mode (after the trial). */
struct LimitedBarRange
{
    BarRange range;
    /** The range was shortened (the caller tells the user). */
    bool clamped = false;
};

/**
 * Keeps a bar range within the free bars (design 5: decided by position). `limitEntry` is the first entry that the
 * limited mode does not play (core::license::trialLimitEntry); std::nullopt = no limit. A range whose placement ends
 * before that entry is returned as it is. Otherwise its last bar is moved down to the latest bar (not before its
 * first) whose range still ends before the limit; when even its first bar alone does not, the range becomes the last
 * free bar (the bar of entry limitEntry - 1) on its own. A range that cannot be placed is returned unchanged.
 */
LimitedBarRange limitBarRange(const PlaybackTimeline& timeline, const BarRange& range,
                              std::optional<std::size_t> limitEntry) noexcept;

/**
 * Where Home goes (design 6.5): with a bar range that repeats, to its start, unless the position is already there
 * (within `tolerancePpq`), in which case to the start of the song (0). Without a range, 0.
 */
double homeTargetPpq(std::optional<double> rangeStartPpq, double currentPpq, double tolerancePpq) noexcept;

} // namespace tss::core
