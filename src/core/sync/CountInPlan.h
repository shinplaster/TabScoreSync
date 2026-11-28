// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/model/ScoreModel.h"
#include "core/sync/PracticeSettings.h"
#include "core/sync/StandaloneLoop.h"
#include "core/timeline/PlaybackTimeline.h"
#include "core/timeline/TempoMap.h"

#include <optional>

namespace tss::core
{

/** How playing starts with a count-in. */
struct CountInPlan
{
    /** Where the play head waits during the count-in and starts from after it (timeline PPQ). */
    double startPpq = 0.0;
    /** The master bar that playing starts in (for the countdown: "Bar 5"). */
    int masterBarIndex = 0;
    /** The clicks: the transport plays them (StandaloneTransport::startWithCountIn). */
    CountIn countIn;
};

/**
 * Plans a count-in of `bars` bars (forced into [kMinCountInBars, kMaxCountInBars]) before playing from `positionPpq`
 * (design 3.3 and owner's decision Q8):
 *  - Playing starts at the START of the bar that holds the position (a position in the middle of a bar goes back to
 *    its first beat; a position before the first bar, or past the last, counts as the first or the last bar).
 *  - The clicks follow the time signature of that bar: one per beat of 4 / denominator quarter notes (a 6/8 bar clicks
 *    six eighth notes), `numerator` per bar, the first of each bar accented.
 *  - The beat lasts as long as at the tempo of `tempoMap` at the start of the bar, kept constant (a tempo change or a
 *    ramp inside the bar is not followed). The manual tempo is a constant map.
 *  - `includeLeadIn` and the first bar is a pickup: the count-in goes on through the missing beats of its bar (a pickup
 *    of one beat in 4/4 after one bar: "1 2 3 4 / 1 2 3", then the pickup), and playing starts at the pickup itself,
 *    so the missing beats are counted whether the metronome is on or not. Only when the missing part is a whole number
 *    of beats; otherwise playing starts at 0 (the missing part as rests, as without a count-in). A count-in before
 *    every pass passes false: the play head waits at the start of the range, which already holds the missing beats.
 * std::nullopt for an empty timeline. Never throws.
 */
std::optional<CountInPlan> planCountIn(const PlaybackTimeline& timeline, const ScoreModel& score, const TempoMap& tempoMap,
                                       double positionPpq, int bars, bool includeLeadIn) noexcept;

} // namespace tss::core
