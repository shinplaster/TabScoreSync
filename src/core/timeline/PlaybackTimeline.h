// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/model/ScoreModel.h"
#include "core/timeline/RepeatExpander.h"

#include <cstddef>
#include <optional>
#include <vector>

namespace tss::core
{

/**
 * Tolerance, in quarter notes, for positions that sit a rounding error short of a bar boundary
 * (for example 15.999999999999998 for the start of bar 5 when the host gives only seconds and a
 * tempo, so that the position is computed as seconds * bpm / 60). A position within this distance
 * below a boundary counts as the boundary. 1e-6 quarter notes is far below a sample at any sane
 * tempo and sample rate and far above double rounding noise for scores of up to 1e7 quarter notes.
 */
inline constexpr double kBoundaryEpsilonPpq = 1.0e-6;

/** One bar instance of the playback order. */
struct TimelineEntry
{
    int masterBarIndex = 0;
    double startPpq = 0.0;  // quarter notes from the start of the score (timeline origin = 0)
    double lengthPpq = 0.0; // MasterBar::duration() * 4; always > 0 for entries of a timeline
    int pass = 1;           // repeat pass (1-based), for display
};

enum class TimelineStatus
{
    BeforeStart, // the position is before the first bar (also used for NaN)
    Inside,
    AfterEnd // at or after the end of the last bar
};

struct TimelinePosition
{
    TimelineStatus status = TimelineStatus::BeforeStart;
    std::size_t entryIndex = 0; // BeforeStart: 0; Inside: the bar; AfterEnd: the last entry
    double inBarPpq = 0.0;      // 0 <= inBarPpq <= lengthPpq of the entry
};

/**
 * The score in playback order, indexed by PPQ (quarter note = 1.0, timeline origin = 0).
 *
 * Immutable after construction. Start positions are accumulated exactly as Rational values and
 * converted to double per entry, so no rounding error builds up over a long score. If the exact sum
 * overflows 64 bits (only possible with absurd time signatures) the remaining positions are summed
 * in double instead.
 *
 * Bars with a zero, negative or otherwise unusable length, and expanded entries whose masterBarIndex
 * is out of range, are left out of the timeline (counted in skippedBars()), so every entry has a
 * strictly positive length and starts strictly after the previous one.
 */
class PlaybackTimeline
{
public:
    PlaybackTimeline() = default;
    PlaybackTimeline(const ScoreModel& score, const std::vector<ExpandedBar>& order);

    const std::vector<TimelineEntry>& entries() const noexcept
    {
        return entryList;
    }

    bool empty() const noexcept
    {
        return entryList.empty();
    }

    double totalLengthPpq() const noexcept
    {
        return total;
    }

    /** Number of entries of the order that were left out (invalid index or length). */
    std::size_t skippedBars() const noexcept
    {
        return skipped;
    }

    /**
     * Finds the bar instance that contains the score position (binary search, O(log n)).
     * Returns std::nullopt only for an empty timeline. Never throws. Boundaries are fuzzy by
     * kBoundaryEpsilonPpq: a position that is that close below a bar start belongs to that bar.
     *  - scorePpq < -kBoundaryEpsilonPpq, -inf and NaN: BeforeStart (entry 0, inBarPpq 0).
     *  - scorePpq >= totalLengthPpq() - kBoundaryEpsilonPpq, +inf: AfterEnd (last entry, inBarPpq =
     *    its length).
     *  - otherwise Inside, with inBarPpq in [0, lengthPpq] (a value within the tolerance below 0 is 0).
     */
    std::optional<TimelinePosition> locate(double scorePpq) const noexcept;

private:
    std::vector<TimelineEntry> entryList;
    double total = 0.0;
    std::size_t skipped = 0;
};

} // namespace tss::core
