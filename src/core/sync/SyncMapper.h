// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/model/ScoreModel.h"
#include "core/sync/SyncSettings.h"
#include "core/timeline/PlaybackTimeline.h"

#include <cstddef>

namespace tss::core
{

enum class SyncStatus
{
    NoScore,     // the timeline is empty
    BeforeStart, // before bar 1 (below the anchor); also used for a NaN position
    Inside,
    AfterEnd // past the end of the last bar; the position is pinned to the end of the last bar
};

/** Where in the score a DAW position falls. */
struct ScorePosition
{
    SyncStatus status = SyncStatus::NoScore;
    std::size_t entryIndex = 0; // index into PlaybackTimeline::entries()
    int masterBarIndex = 0;     // 0-based
    int barNumber = 1;          // printedBarNumber: masterBarIndex + 1, or masterBarIndex after a pickup (the pickup is 0)
    int pass = 1;               // repeat pass of the bar instance
    double inBarPpq = 0.0;      // quarter notes since the start of the bar
    int beatIndex = 0;          // 0-based; a beat is 4 / denominator quarter notes of the SCORE bar (a pickup counts from its full bar)
    double beatFraction = 0.0;  // 0..1 inside the beat
    TimeSignature timeSig;      // time signature of the score bar
    bool trialLimited = false;  // held at the end of the free bars of the limited mode (license/TrialLimit.h)
};

/**
 * Maps a DAW position to a position in the score: scorePpq = dawPpq - anchorDawPpq + timeline.barOnePpq() (the anchor is where
 * bar 1 starts; after a pickup that is the first full bar), then a lookup
 * in the PlaybackTimeline.
 *
 * Non-owning: the timeline and the score must outlive the mapper (it is meant to be created
 * on the stack for a lookup, or kept next to the shared_ptr that owns both).
 *
 * BeforeStart reports the first bar at beat 0; AfterEnd reports the last bar at its end (the last
 * beat with beatFraction 1). Both keep valid indices so a caller may still draw a cursor.
 */
class SyncMapper
{
public:
    SyncMapper(const PlaybackTimeline& timelineRef, const ScoreModel& scoreRef,
               const SyncSettings& settingsRef) noexcept
        : timeline(timelineRef)
        , score(scoreRef)
        , settings(settingsRef)
    {
    }

    /** Never throws; any double (including NaN and infinities) is accepted. */
    ScorePosition map(double dawPpq) const noexcept;

private:
    const PlaybackTimeline& timeline;
    const ScoreModel& score;
    const SyncSettings& settings;
};

} // namespace tss::core
