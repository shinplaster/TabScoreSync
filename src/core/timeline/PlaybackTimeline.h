// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/model/ScoreModel.h"
#include "core/timeline/RepeatExpander.h"

#include <cstddef>
#include <cstdint>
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
    /**
     * The part of a full bar before the start of this entry, in quarter notes (MasterBar::pickupLeadIn() * 4): non-zero only for
     * a pickup bar. Position p in the entry is beat position p + leadInPpq of its (full) bar.
     */
    double leadInPpq = 0.0;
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
 *
 * A pickup (Phase 7a, MasterBar::isPickup) is as long as its notes. When the order starts with it, the timeline starts with the
 * missing beats of its bar (leadInPpq()): the first entry starts there, not at 0, so that the bars after the pickup fall on the
 * bar lines of full bars (barOnePpq() = the start of bar 1, the first full bar; the pickup stands at the end of the DAW bar
 * before the anchor, decision of 2026-11-24). A pickup that is played again later (after a D.C.) gets no such gap.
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

    /**
     * Quarter notes before the first entry (the missing beats of a pickup at the start; 0 otherwise). Positions in
     * [0, leadInPpq()) are BeforeStart.
     */
    double leadInPpq() const noexcept
    {
        return entryList.empty() ? 0.0 : entryList.front().startPpq;
    }

    /**
     * Where bar 1 of the score starts (quarter notes): the end of a pickup that starts the timeline (its full bar: the lead-in
     * plus the pickup), 0 otherwise. Bar 1 is the first full bar, as Guitar Pro 8 numbers it (printedBarNumber); the anchor of
     * the sync settings is the DAW position of this point.
     */
    double barOnePpq() const noexcept
    {
        return (!entryList.empty() && entryList.front().leadInPpq > 0.0)
                   ? entryList.front().startPpq + entryList.front().lengthPpq
                   : 0.0;
    }

    /** Number of entries of the order that were left out (invalid index or length). */
    std::size_t skippedBars() const noexcept
    {
        return skipped;
    }

    /**
     * The first and the last entry that play the master bar `masterBarIndex` (the first and the last time it is played), or
     * std::nullopt when the timeline never plays it (a bar the expansion did not reach, a skipped bar, an index out of range).
     * O(1): the lists below are built once with the timeline, so a lookup per bar (the section keys, the bar ranges) never
     * scans the order (a hostile file can make the order 160 000 entries long).
     */
    std::optional<std::size_t> firstEntryOfBar(int masterBarIndex) const noexcept;
    std::optional<std::size_t> lastEntryOfBar(int masterBarIndex) const noexcept;

    /** The first entry at or after `from` that plays `masterBarIndex`, or std::nullopt. O(log n): a binary search in the bar's list. */
    std::optional<std::size_t> firstEntryOfBarFrom(int masterBarIndex, std::size_t from) const noexcept;

    /** One past the highest master bar index that any entry plays (0 for an empty timeline): no bar from here on is played. */
    int playedBarLimit() const noexcept
    {
        return barOffsets.empty() ? 0 : static_cast<int>(barOffsets.size()) - 1;
    }

    /**
     * Finds the bar instance that contains the score position (binary search, O(log n)).
     * Returns std::nullopt only for an empty timeline. Never throws. Boundaries are fuzzy by
     * kBoundaryEpsilonPpq: a position that is that close below a bar start belongs to that bar.
     *  - scorePpq < leadInPpq() - kBoundaryEpsilonPpq, -inf and NaN: BeforeStart (entry 0, inBarPpq 0).
     *  - scorePpq >= totalLengthPpq() - kBoundaryEpsilonPpq, +inf: AfterEnd (last entry, inBarPpq =
     *    its length).
     *  - otherwise Inside, with inBarPpq in [0, lengthPpq] (a value within the tolerance below 0 is 0).
     */
    std::optional<TimelinePosition> locate(double scorePpq) const noexcept;

private:
    std::vector<TimelineEntry> entryList;
    /**
     * The entries of every master bar (immutable, built with the timeline): the entries that play bar b are
     * barEntries[barOffsets[b] .. barOffsets[b + 1]), ascending. barOffsets has playedBarLimit() + 1 elements (none for an empty
     * timeline). 4 bytes per entry.
     */
    std::vector<std::uint32_t> barOffsets;
    std::vector<std::uint32_t> barEntries;
    double total = 0.0;
    std::size_t skipped = 0;
};

} // namespace tss::core
