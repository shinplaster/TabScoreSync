// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/license/TrialLimit.h"

#include <algorithm>

namespace tss::core::license
{

std::optional<std::size_t> trialLimitEntry(const PlaybackTimeline& timeline, const ScoreModel& score,
                                           int freeBars) noexcept
{
    const auto& entries = timeline.entries();
    int counted = 0;
    for (std::size_t i = 0; i < entries.size(); ++i)
    {
        if (printedBarNumber(score, entries[i].masterBarIndex) == 0)
            continue; // a pickup does not count
        if (++counted > freeBars)
            return i;
    }
    return std::nullopt;
}

double trialLimitPpq(const PlaybackTimeline& timeline, std::size_t limitEntry) noexcept
{
    const auto& entries = timeline.entries();
    if (entries.empty())
        return 0.0;
    if (limitEntry >= entries.size())
        return timeline.totalLengthPpq();
    return entries[limitEntry].startPpq;
}

ScorePosition applyTrialLimit(const ScorePosition& mapped, const PlaybackTimeline& timeline, const ScoreModel& score,
                              std::size_t limitEntry) noexcept
{
    const auto& entries = timeline.entries();
    if (mapped.status == SyncStatus::NoScore || mapped.status == SyncStatus::BeforeStart ||
        limitEntry >= entries.size() || mapped.entryIndex < limitEntry)
        return mapped;

    // In score coordinates: with the anchor at bar 1 of the timeline, the mapper's DAW position is the score position.
    SyncSettings scoreCoordinates;
    scoreCoordinates.anchorDawPpq = timeline.barOnePpq();
    const SyncMapper mapper(timeline, score, scoreCoordinates);

    ScorePosition held;
    if (limitEntry == 0)
    {
        // Only with no free bars (freeBars 0, not used by the app) and no pickup, but stay defined: hold at the start.
        held = mapper.map(entries.front().startPpq);
    }
    else
    {
        // Just inside the end of the last free bar: a position within kBoundaryEpsilonPpq of the boundary would count
        // as the next bar, so step back a little more than that.
        const auto& last = entries[limitEntry - 1];
        const double target = std::max(last.startPpq, entries[limitEntry].startPpq - 4.0 * kBoundaryEpsilonPpq);
        held = mapper.map(target);
        if (held.status == SyncStatus::Inside && held.entryIndex == limitEntry - 1)
        {
            // Exactly at the end, like the end of the score (SyncStatus::AfterEnd).
            held.inBarPpq = last.lengthPpq;
            held.beatFraction = 1.0;
        }
    }
    held.trialLimited = true;
    return held;
}

} // namespace tss::core::license
