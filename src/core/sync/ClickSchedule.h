// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/CancellationToken.h"
#include "core/model/ScoreModel.h"
#include "core/timeline/PlaybackTimeline.h"
#include "core/timeline/TempoMap.h"

#include <cstddef>
#include <vector>

namespace tss::core
{

/** One click of the metronome. */
struct ClickPoint
{
    /** Quarter notes from the start of the timeline. */
    double ppq = 0.0;
    /** Seconds from the start at the tempo of the score (TempoMap::ppqToSeconds(ppq)). */
    double seconds = 0.0;
    /** The first beat of a bar. */
    bool accent = false;
};

/**
 * The clicks of a playback timeline, in ascending order of both ppq and seconds. Immutable once built (a
 * LoadedScore holds one per timeline); the audio thread reads it through a raw pointer while the owner keeps it
 * alive (see StandaloneMetronome).
 */
struct ClickSchedule
{
    /** Upper bound of the number of clicks of one schedule (hostile files can combine many bars with many passes). */
    static constexpr std::size_t kMaxClicks = 1'000'000;

    std::vector<ClickPoint> clicks;
    /** True when kMaxClicks cut the list short. */
    bool truncated = false;
};

/**
 * Places the clicks of the metronome on `timeline`: for every entry, one click at k * beatPpq for k = 0, 1, ... while
 * k * beatPpq < lengthPpq - kBoundaryEpsilonPpq, where beatPpq = 4 / denominator of the time signature of the entry's
 * master bar (a 6/8 bar clicks six times, every eighth note). The click k = 0, at the start of the bar, is the accent.
 * The length of an entry comes from the time signature of its bar (num / den of a whole note), so a bar holds exactly
 * `numerator` beats; the length check keeps the clicks inside the entry whatever the timeline gives.
 * A pickup (TimelineEntry::leadInPpq > 0) clicks on the beats of its full bar, which starts leadInPpq before the entry: at the
 * start of the timeline every beat of that bar from 0 (the missing beats count in to the pickup, with the accent at 0), a pickup
 * played again later only the beats from its own start (without an accent).
 * `tempoMap` turns each position into seconds (ramps included). An entry with an unknown master bar is skipped.
 * `cancel` (may be null) is polled once per entry; a cancelled build returns what it has so far (the caller discards
 * it). Does not throw: when memory runs out the schedule is left empty and flagged truncated.
 */
ClickSchedule buildClickSchedule(const ScoreModel& score, const PlaybackTimeline& timeline, const TempoMap& tempoMap,
                                 const CancellationToken* cancel = nullptr) noexcept;

} // namespace tss::core
