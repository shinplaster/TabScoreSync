// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/model/ScoreModel.h"
#include "core/timeline/PlaybackTimeline.h"

#include <cstddef>
#include <span>
#include <vector>

namespace tss::core
{

/** One tempo change placed on the playback timeline. */
struct TempoPoint
{
    /** Quarter notes from the start of the timeline (non-decreasing along the map). */
    double ppq = 0.0;
    /** Quarter-note tempo, clamped to [TempoMap::kMinBpm, TempoMap::kMaxBpm]. */
    double bpm = 120.0;
    /** True: the tempo ramps linearly in PPQ from this bpm to the bpm of the next point (UNVERIFIED, see TempoMap). */
    bool linear = false;
    /** Seconds from the start of the timeline to `ppq` (cumulative integral of 60 / bpm). */
    double seconds = 0.0;
};

/**
 * Converts between timeline PPQ (quarter note = 1.0, origin = start of the playback order) and seconds of
 * playback at the tempo of the score. Immutable after construction; every conversion method is const,
 * noexcept, thread-safe and returns a finite number for ANY input. The constructors allocate, but never let
 * std::bad_alloc escape (an allocation failure while building leaves a constant 120 BPM map).
 *
 * Construction. Every TempoChange of a master bar becomes a point at
 * `entry.startPpq + clamp(positionRatio, 0, 1) * entry.lengthPpq` for EVERY entry of the timeline that plays this
 * master bar, so a repeated bar contributes a point on every pass. Points are kept in playback order (the order
 * of the timeline; a position that would go backwards is raised to the previous point). Before the first point
 * the tempo is kDefaultBpm (120); without any tempo change the whole map is constant 120 BPM. A change with a
 * non-finite tempo is skipped; other tempos are clamped to [kMinBpm, kMaxBpm]. At most kMaxPoints points are
 * made (hostile files can combine many tempo changes with many passes); when the limit cuts the list short
 * truncated() is true and the last point that fit holds on constant. The changes at the start of a pickup that begins the
 * timeline move to 0, so that its missing beats (PlaybackTimeline::leadInPpq) are played at the tempo of the start.
 *
 * Shape. A point with `linear == false` holds its tempo until the next point (a step). With `linear == true` the
 * tempo ramps linearly IN PPQ from this point's tempo to the tempo of the NEXT point in playback order; without a
 * next point it holds constant. That reading of Guitar Pro's "Linear" flag (set on the start of a transition) is
 * UNVERIFIED against Guitar Pro's own playback: the ramp could instead be linear in time, which gives slightly
 * different seconds. Seconds are integrated analytically (a constant segment: dt = dPpq * 60 / bpm; a ramp: the
 * logarithmic form, with a series fallback when the two tempos are nearly equal). A ramp shorter than
 * kMinRampLength quarter notes (two points that coincide or nearly so) is treated as a step: its tempo change
 * is instantaneous, and no division by a vanishing length happens.
 *
 * Inputs. ppqToSeconds and secondsToPpq are inverses of each other (up to double rounding; inside a segment
 * shorter than about 1e-12 quarter notes the seconds cannot tell positions apart any more). Negative,
 * NaN and -infinity inputs count as 0; values above kMaxInput (and +infinity) are clamped to it. Beyond the last
 * point the tempo of the last point is extrapolated.
 */
class TempoMap
{
public:
    static constexpr double kDefaultBpm = 120.0;
    static constexpr double kMinBpm = 1.0;
    static constexpr double kMaxBpm = 1000.0;
    /** Upper bound of the number of tempo points. */
    static constexpr std::size_t kMaxPoints = 1'000'000;
    /** Largest ppq or seconds value that is converted; larger inputs are clamped to it. */
    static constexpr double kMaxInput = 1.0e12;
    /** Ramps shorter than this many quarter notes count as steps. */
    static constexpr double kMinRampLength = 1.0e-9;

    /** A constant 120 BPM map. */
    TempoMap();

    /** Places the tempo changes of `score` on `timeline` (see above). Cost O(entries * log(tempo changes)). */
    TempoMap(const ScoreModel& score, const PlaybackTimeline& timeline);

    /** A map with a single constant tempo (the bpm is clamped like any other; non-finite gives 120). */
    static TempoMap constant(double bpm);

    /**
     * A map of steps (no ramps: `linear` and `seconds` of the input are ignored): each tempo holds from its ppq to the next
     * point. Used for the tempo of the sync points of an audio track (AudioSyncMap). The points are taken in the given order;
     * a point with a non-finite ppq or bpm is skipped, a ppq that would go backwards is raised to the previous one, and bpms
     * are clamped. When the first point is not at 0 (or there is none), the first tempo (or 120) also covers the start. At
     * most kMaxPoints points are kept (truncated()).
     */
    static TempoMap fromSteps(std::span<const TempoPoint> steps);

    /** Seconds from the start for a position in quarter notes. */
    double ppqToSeconds(double ppq) const noexcept;
    /** Inverse of ppqToSeconds. */
    double secondsToPpq(double seconds) const noexcept;
    /** The tempo at a position: the value of the step, or the interpolated value inside a ramp. */
    double bpmAt(double ppq) const noexcept;

    /** The tempo changes in playback order (without the implicit 120 BPM origin). */
    std::span<const TempoPoint> points() const noexcept
    {
        return std::span<const TempoPoint>(pointList).subspan(originIsImplicit ? 1 : 0);
    }

    /** Number of tempo changes (== points().size()). */
    std::size_t size() const noexcept
    {
        return pointList.size() - (originIsImplicit ? 1 : 0);
    }

    bool empty() const noexcept
    {
        return size() == 0;
    }

    /** True when kMaxPoints cut the list of points short. */
    bool truncated() const noexcept
    {
        return wasTruncated;
    }

private:
    /** Index of the last point whose ppq is <= the given (clamped) ppq. pointList is never empty. */
    std::size_t segmentOfPpq(double ppq) const noexcept;
    std::size_t segmentOfSeconds(double seconds) const noexcept;
    /** True when segment `index` is a real ramp: a linear point with a next point at least kMinRampLength away. */
    bool isRamp(std::size_t index) const noexcept;
    /** Tempo that ends segment `index` (the next point's tempo) when it ramps, otherwise the start tempo. */
    double endBpm(std::size_t index) const noexcept;
    /** Length in quarter notes of segment `index`; infinite for the last one. */
    double segmentLength(std::size_t index) const noexcept;
    /** Seconds needed to play `u` quarter notes from the start of segment `index` (0 <= u <= length). */
    double secondsIntoSegment(std::size_t index, double u) const noexcept;

    // Never empty; the first point is at ppq 0 (an implicit 120 BPM one when the first change is later).
    std::vector<TempoPoint> pointList;
    bool originIsImplicit = true;
    bool wasTruncated = false;
};

} // namespace tss::core
