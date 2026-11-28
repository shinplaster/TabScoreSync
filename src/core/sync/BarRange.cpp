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

/** The first entry at or after `first` that plays `masterBarIndex`. */
std::optional<std::size_t> entryOfBarFrom(const PlaybackTimeline& timeline, int masterBarIndex, std::size_t first) noexcept
{
    const auto& entries = timeline.entries();
    for (std::size_t i = first; i < entries.size(); ++i)
        if (entries[i].masterBarIndex == masterBarIndex)
            return i;
    return std::nullopt;
}

} // namespace

std::optional<BarRangePlacement> placeBarRange(const PlaybackTimeline& timeline, const BarRange& range) noexcept
{
    if (timeline.empty() || range.fromIndex > range.toIndex || range.fromIndex < 0)
        return std::nullopt;

    std::optional<std::size_t> start;
    int firstBar = range.fromIndex;
    for (; firstBar <= range.toIndex && !start; ++firstBar)
        start = entryOfBarFrom(timeline, firstBar, 0);
    if (!start)
        return std::nullopt;
    --firstBar; // the bar that was found

    std::optional<std::size_t> end;
    for (int lastBar = range.toIndex; lastBar >= firstBar && !end; --lastBar)
        end = entryOfBarFrom(timeline, lastBar, *start);
    if (!end)
        return std::nullopt; // not reached: the first bar is found at the start entry itself

    const auto& entries = timeline.entries();
    BarRangePlacement placement;
    placement.startEntry = *start;
    placement.endEntry = *end;
    placement.ppq.startPpq = *start == 0 ? 0.0 : entries[*start].startPpq;
    placement.ppq.endPpq = entries[*end].startPpq + entries[*end].lengthPpq;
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

    for (int last = range.toIndex - 1; last >= range.fromIndex; --last)
    {
        const BarRange shorter{range.fromIndex, last};
        if (const auto shorterPlacement = placeBarRange(timeline, shorter);
            shorterPlacement && shorterPlacement->endEntry < *limitEntry)
            return {shorter, true};
    }

    const auto& entries = timeline.entries();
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
