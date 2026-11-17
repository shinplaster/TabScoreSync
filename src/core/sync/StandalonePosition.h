// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/sync/SyncMapper.h"
#include "core/timeline/PlaybackTimeline.h"

#include <cstdint>
#include <optional>

namespace tss::core
{

/**
 * A seek of the standalone transport that the audio thread has not reported as applied yet. While it is
 * pending, the editor shows `seconds` instead of the (older) position of the snapshot.
 */
struct PendingSeek
{
    std::uint64_t generation = 0;
    double seconds = 0.0;
};

/**
 * True once the audio thread has applied the seek: the generation that its snapshot reports is the seek's or
 * a later one (a later seek supersedes this one).
 */
inline bool isSeekApplied(const PendingSeek& pending, std::uint64_t reportedGeneration) noexcept
{
    return reportedGeneration >= pending.generation;
}

/** Where the position was before the tempo or the playback order changed. */
struct RebaseOrigin
{
    /** The position in timeline PPQ (of the old tempo map and order). */
    double ppq = 0.0;
    /** The master bar that was current; empty when the position does not lie in a score. */
    std::optional<int> masterBarIndex;
    /** The position was at or past the end of the score. */
    bool atEnd = false;
};

/** The origin for `ppq`, whose place in the old order is `position` (empty without a score). */
RebaseOrigin rebaseOrigin(double ppq, const std::optional<ScorePosition>& position) noexcept;

/**
 * Where to seek after the change, in PPQ of the NEW tempo map and order.
 *  - A new tempo (timelineChanged false): the same PPQ, so the same place in the score (the seconds are
 *    computed again with the new map).
 *  - A new playback order (timelineChanged true): the position at the end of the score stays at the end of the
 *    new order; otherwise the start of the first pass of the bar that was current (0 if the new order does not
 *    play it). Without a bar (no score): std::nullopt, nothing to keep.
 */
std::optional<double> rebaseTargetPpq(const RebaseOrigin& origin, bool timelineChanged,
                                      const PlaybackTimeline& newTimeline) noexcept;

} // namespace tss::core
