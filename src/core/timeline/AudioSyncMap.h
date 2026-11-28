// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/model/ScoreModel.h"
#include "core/timeline/PlaybackTimeline.h"
#include "core/timeline/TempoMap.h"

#include <cstddef>
#include <optional>
#include <span>
#include <vector>

namespace tss::core
{

/** A sync point of the audio track placed on a playback timeline. */
struct AudioSyncPoint
{
    /** Quarter notes from the start of the timeline. */
    double ppq = 0.0;
    /** Seconds into the audio file: (frameOffset - framePadding) / kGpifAudioFrameRate. May be negative (see
     * AudioSyncMap). */
    double audioSeconds = 0.0;
    /** The timeline entry the point is in. */
    std::size_t entryIndex = 0;
    int masterBarIndex = 0;
    int barOccurrence = 0;
    /** Index of the sync point in ScoreModel::syncPoints. */
    std::size_t syncPointIndex = 0;
};

/** Which kind of timeline an AudioSyncMap is built for. */
enum class SyncOrder
{
    /** The play order (repeats expanded): the order the audio was recorded in. The map is aligned with the audio. */
    PlayOrder,
    /** The score order (every bar once): only the tempo of the sync points is used; the audio cannot follow it. */
    ScoreOrder
};

/**
 * The tempo of a score with an audio track (Guitar Pro 8 "sync points"), standalone app only (decision Q4 of the
 * practice design: the sync points give the tempo of Tempo: Score whether the audio plays or not).
 *
 * Placing. A sync point (ScoreModel::syncPoints) belongs to the bar instance of the timeline that plays its master bar
 * for the (barOccurrence + 1)-th time; one whose occurrence is not on the timeline (a score-order timeline only has
 * occurrence 0, a truncated expansion may lack later passes) is left out (unplacedCount()). Its position is
 * `entry.startPpq + positionRatio * entry.lengthPpq`, as for a tempo change (for a pickup the ratio is taken of the
 * pickup's own length, and position 0 is its first note: confirmed with a Guitar Pro 8 fixture). Its audio time is
 * (frameOffset - framePadding) / kGpifAudioFrameRate seconds (a negative FramePadding moves bar 1 later into the audio;
 * see BackingTrack::framePadding).
 *
 * SyncOrder::PlayOrder. A point is kept only when it is strictly later than the last kept point both on the timeline
 * and in the audio, and the tempo between the two lies in [TempoMap::kMinBpm, TempoMap::kMaxBpm]; the others are
 * dropped (rejectedCount()). Between two kept points the tempo is constant: (ppq difference) * 60 / (audio seconds
 * difference), which equals Guitar Pro's ModifiedTempo of the first point in every file seen so far. Before the first
 * kept point the tempo is the first point's ModifiedTempo, after the last one the last point's ModifiedTempo (falling
 * back to the tempo of the neighbouring gap, then OriginalTempo, then 120 BPM; a ModifiedTempo outside [kMinBpm,
 * kMaxBpm] counts as missing). Because the tempo map is made of the gaps between the points, the audio time of a
 * timeline position is the score time of tempoMap() plus a constant (audioOffsetSeconds(), the audio time at position
 * 0). That is exact at every kept point up to double rounding, and it lets the transport keep counting score seconds
 * while the audio is read at score seconds + offset (audioSecondsAtPpq()). The rule compares with the last kept point
 * only: one wild point early in a corrupt file can make the later ones count as going back (they are reported, and the
 * tempo of the score is used when nothing is kept).
 *
 * SyncOrder::ScoreOrder. The audio time between two first passes includes every pass the score order leaves out, so the
 * gaps say nothing about the tempo here. Each kept point (strictly later on the timeline than the last kept one) holds
 * its own ModifiedTempo (else OriginalTempo, else the tempo before it, else 120) until the next one; the first one's
 * tempo also covers the start (a point without a usable tempo silently keeps the tempo before it). Without repeats or
 * jumps this is the same tempo as the play order (up to Guitar Pro's rounding of ModifiedTempo). With repeats, a first
 * pass's ModifiedTempo lasts until the next sync point of the play order, so sparse sync points around a repeat can
 * give a slightly different tempo (Guitar Pro puts a sync point on every tempo change, which keeps this rare). The map
 * is not aligned with the audio: audioSecondsAtPpq() gives nothing.
 *
 * Tempo changes of the score are not used at all: Guitar Pro 8 turns them into sync points when an audio track is added
 * (in every file seen so far each tempo change of the score sits on a sync point).
 *
 * Without a BackingTrack, without sync points, or when none can be kept, the map is empty(): tempoMap() is a constant
 * 120 BPM map that nobody should use (LoadedScore keeps the tempo map of the score then). Immutable after construction;
 * every method is const, noexcept and thread-safe. The constructor allocates, but never lets std::bad_alloc escape (an
 * allocation failure leaves an empty map). Cost O(entries + sync points * log(sync points)).
 */
class AudioSyncMap
{
public:
    /** An empty map. */
    AudioSyncMap() = default;

    /** Places the sync points of `score` on `timeline`, a timeline of the kind `order` (see above). */
    AudioSyncMap(const ScoreModel& score, const PlaybackTimeline& timeline, SyncOrder order);

    bool empty() const noexcept
    {
        return pointList.empty();
    }

    /** True when audio times can be read from the map: a non-empty map of the play order. */
    bool audioAligned() const noexcept
    {
        return !empty() && syncOrder == SyncOrder::PlayOrder;
    }

    /** The kept sync points in timeline order (strictly increasing in ppq; in audioSeconds too when audioAligned()). */
    std::span<const AudioSyncPoint> points() const noexcept
    {
        return pointList;
    }

    /** Sync points whose bar occurrence is not on the timeline. */
    std::size_t unplacedCount() const noexcept
    {
        return unplaced;
    }

    /** Sync points that were placed but dropped (not later than the previous one, or a tempo out of range). */
    std::size_t rejectedCount() const noexcept
    {
        return rejected;
    }

    /** The tempo of the sync points as a step map (a constant 120 BPM map when empty()). */
    const TempoMap& tempoMap() const noexcept
    {
        return tempo;
    }

    /** Seconds into the audio file at timeline position 0 (negative: the audio starts after it); 0 unless
     * audioAligned(). */
    double audioOffsetSeconds() const noexcept
    {
        return offset;
    }

    /** Seconds into the audio file at a timeline position (tempoMap().ppqToSeconds(ppq) + audioOffsetSeconds());
       nullopt unless audioAligned(). */
    std::optional<double> audioSecondsAtPpq(double ppq) const noexcept;

private:
    void keepPlayOrder(const ScoreModel& score, const std::vector<AudioSyncPoint>& candidates);
    void keepScoreOrder(const ScoreModel& score, const std::vector<AudioSyncPoint>& candidates);

    std::vector<AudioSyncPoint> pointList;
    TempoMap tempo;
    double offset = 0.0;
    std::size_t unplaced = 0;
    std::size_t rejected = 0;
    SyncOrder syncOrder = SyncOrder::PlayOrder;
};

} // namespace tss::core
