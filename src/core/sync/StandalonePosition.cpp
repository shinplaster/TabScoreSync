// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/sync/StandalonePosition.h"

#include "core/timeline/BarSeek.h"

namespace tss::core
{

RebaseOrigin rebaseOrigin(double ppq, const std::optional<ScorePosition>& position) noexcept
{
    RebaseOrigin origin;
    origin.ppq = ppq;
    if (position)
    {
        origin.masterBarIndex = position->masterBarIndex;
        origin.atEnd = position->status == SyncStatus::AfterEnd;
    }
    return origin;
}

std::optional<double> rebaseTargetPpq(const RebaseOrigin& origin, bool timelineChanged,
                                      const PlaybackTimeline& newTimeline) noexcept
{
    if (!timelineChanged)
        return origin.ppq;
    if (!origin.masterBarIndex)
        return std::nullopt;
    if (origin.atEnd)
        return newTimeline.totalLengthPpq();
    return firstOccurrenceStartPpq(newTimeline, *origin.masterBarIndex).value_or(0.0);
}

} // namespace tss::core
