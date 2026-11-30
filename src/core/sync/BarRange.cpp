// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/sync/BarRange.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace tss::core
{

int masterBarIndexOfPrinted(const ScoreModel& score, int printedNumber) noexcept
{
    const int count = static_cast<int>(score.masterBars.size());
    if (count == 0)
        return -1;
    const bool pickup = score.masterBars.front().isPickup();
    // printed = index + 1, or index after a pickup (see printedBarNumber); computed in a wider type (no overflow).
    const long long index = static_cast<long long>(printedNumber) - (pickup ? 0 : 1);
    return static_cast<int>(std::clamp<long long>(index, 0, count - 1));
}

std::optional<BarRange> barRangeFromPrinted(const ScoreModel& score, int fromPrinted, int toPrinted) noexcept
{
    if (score.masterBars.empty())
        return std::nullopt;
    int from = masterBarIndexOfPrinted(score, fromPrinted);
    int to = masterBarIndexOfPrinted(score, toPrinted);
    if (from > to)
        std::swap(from, to);
    return BarRange{from, to};
}

namespace
{

/** The first entry that plays any bar of `range` (the start of its placement), and the bar it plays. */
struct FoundEntry
{
    std::size_t entry = 0;
    int bar = 0;
};

std::optional<FoundEntry> findStart(const PlaybackTimeline& timeline, const BarRange& range) noexcept
{
    // Bars from the limit on are not played: no need to look at them (the range may come from anywhere).
    const int last = std::min(range.toIndex, timeline.playedBarLimit() - 1);
    for (int bar = range.fromIndex; bar <= last; ++bar)
        if (const auto entry = timeline.firstEntryOfBar(bar))
            return FoundEntry{*entry, bar};
    return std::nullopt;
}

/**
 * The end of a range that starts at entry `start` (which plays `firstBar`) and whose last bar is `lastBar`: the first entry
 * at or after `start` of the highest bar from `lastBar` down to `firstBar` that is played there, and that bar.
 */
std::optional<FoundEntry> findEnd(const PlaybackTimeline& timeline, std::size_t start, int firstBar, int lastBar) noexcept
{
    for (int bar = std::min(lastBar, timeline.playedBarLimit() - 1); bar >= firstBar; --bar)
        if (const auto entry = timeline.firstEntryOfBarFrom(bar, start))
            return FoundEntry{*entry, bar};
    return std::nullopt;
}

} // namespace

std::optional<BarRangePlacement> placeBarRange(const PlaybackTimeline& timeline, const BarRange& range) noexcept
{
    if (timeline.empty() || range.fromIndex > range.toIndex || range.fromIndex < 0)
        return std::nullopt;

    const auto start = findStart(timeline, range);
    if (!start)
        return std::nullopt;

    const auto& entries = timeline.entries();
    const auto end = findEnd(timeline, start->entry, start->bar, range.toIndex);
    if (!end)
        return std::nullopt; // not reached: the first bar is found at the start entry itself

    BarRangePlacement placement;
    placement.startEntry = start->entry;
    placement.endEntry = end->entry;
    placement.ppq.startPpq = start->entry == 0 ? 0.0 : entries[start->entry].startPpq;
    placement.ppq.endPpq = entries[end->entry].startPpq + entries[end->entry].lengthPpq;
    return placement;
}

LimitedBarRange limitBarRange(const PlaybackTimeline& timeline, const BarRange& range,
                              std::optional<std::size_t> limitEntry) noexcept
{
    if (!limitEntry)
        return {range, false};
    const auto placement = placeBarRange(timeline, range);
    if (!placement)
        return {range, false};
    if (placement->endEntry < *limitEntry)
        return {range, false};

    // A shorter range starts where the whole one does (its first played bar is the same) and ends at the entry that
    // findEnd gives for its last bar. A range whose last bar is not played at or after the start ends at the same entry as
    // the next lower bar that is, so a failed candidate skips every bar down to that one: O(bars) lookups in all.
    const auto& entries = timeline.entries();
    const int firstBar = entries[placement->startEntry].masterBarIndex;
    for (int last = range.toIndex - 1; last >= firstBar;)
    {
        const auto end = findEnd(timeline, placement->startEntry, firstBar, last);
        if (!end)
            break;
        if (end->entry < *limitEntry)
            return {BarRange{range.fromIndex, last}, true};
        last = end->bar - 1;
    }

    if (*limitEntry == 0 || *limitEntry > entries.size())
        return {range, false}; // no free bar at all (not a limit that trialLimitEntry gives)
    const int lastFree = entries[*limitEntry - 1].masterBarIndex;
    return {BarRange{lastFree, lastFree}, true};
}

double homeTargetPpq(std::optional<double> rangeStartPpq, double currentPpq, double tolerancePpq) noexcept
{
    if (!rangeStartPpq || !std::isfinite(*rangeStartPpq))
        return 0.0;
    if (std::isfinite(currentPpq) && std::abs(currentPpq - *rangeStartPpq) <= tolerancePpq)
        return 0.0; // already at the start of the range: the second press goes to the start of the song
    return *rangeStartPpq;
}

} // namespace tss::core
