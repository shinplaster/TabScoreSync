// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/model/ScoreModel.h"
#include "core/sync/SyncMapper.h"
#include "core/timeline/PlaybackTimeline.h"

#include <cstddef>
#include <optional>

namespace tss::core::license
{

/**
 * After the trial, the cursor follows the host only through the first 32 bars that are played: bar instances of the
 * playback order, so a bar that a repeat or a jump plays again counts again (owner's decision, 2026-11-27).
 */
inline constexpr int kTrialFreeBars = 32;

/**
 * The first entry of the playback order that the limited mode does not follow: the entry after the first `freeBars`
 * counted entries. Every entry counts (a bar that a repeat, a D.S. or a D.C. plays again counts each time it is played)
 * except a pickup (printed bar 0), which is shorter than a bar: a song with a pickup gets `freeBars` full bars.
 * Everything from that entry on stays limited (owner's decisions, 2026-11-26 and 2026-11-27). std::nullopt when the
 * order has at most `freeBars` counted entries (a short song). With the repeats not expanded the order is the printed
 * bars, so the limit is printed bar `freeBars` + 1.
 */
std::optional<std::size_t> trialLimitEntry(const PlaybackTimeline& timeline, const ScoreModel& score,
                                           int freeBars = kTrialFreeBars) noexcept;

/** Score position (quarter notes of the timeline) where the limited part starts: the start of that entry. */
double trialLimitPpq(const PlaybackTimeline& timeline, std::size_t limitEntry) noexcept;

/**
 * Holds a mapped position at the limit: a position in or after entry `limitEntry` becomes the end of the entry before
 * it (the end of the last free bar), with `trialLimited` set so that the UI can show the notice. Positions before the
 * limit, BeforeStart and NoScore are returned unchanged.
 */
ScorePosition applyTrialLimit(const ScorePosition& mapped, const PlaybackTimeline& timeline, const ScoreModel& score,
                              std::size_t limitEntry) noexcept;

} // namespace tss::core::license
