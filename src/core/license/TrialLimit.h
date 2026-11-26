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

/** After the trial, the cursor follows the host only through the first 32 bars of each song (printed bar numbers). */
inline constexpr int kTrialFreeBars = 32;

/**
 * The first entry of the playback order that the limited mode does not follow: the first bar instance whose printed
 * bar number (Guitar Pro's numbering; a pickup is bar 0 and does not count) is above `freeBars`. Everything from there
 * on stays limited, including bars 1 to 32 that a D.S. or D.C. plays again later (owner's decision, 2026-11-26).
 * std::nullopt when the whole order stays within the free bars (a short song).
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
