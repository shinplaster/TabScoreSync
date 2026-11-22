// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/layout/LayoutEngine.h"
#include "core/layout/LayoutSettings.h"
#include "core/layout/StandardStaff.h"

#include <algorithm>
#include <cstddef>

namespace tss::core
{

/**
 * The per-bar limits of ONE track of a layout (Phase 6b). A system holds the same bar of several tracks, and a system never gets
 * more than kMaxLayoutSystemPrimitives, so each track of a layout of several tracks gets a share of the limits of a single track.
 * The share is 1 / d(N), d(1) = 1 and d(N) = N + 1 for N >= 2 (one more than the tracks: the staves' fixed parts and the
 * columns that are shared take room too). For a single track every value is the constant of the engine: nothing changes.
 */
struct TrackBudget
{
    /** Distinct onsets of a bar (kMaxLayoutOnsetsPerBar). */
    std::size_t onsetsPerBar = kMaxLayoutOnsetsPerBar;
    /** Grace notes of a bar (kMaxBarGraceMarks). */
    std::size_t graceMarks = kMaxBarGraceMarks;
    /** Decoration primitives of a bar (kMaxBarDecorationPrimitives). */
    std::size_t decorations = kMaxBarDecorationPrimitives;
    /** The limits of the notation of a bar (kMaxStdBeatsPerBar, kMaxStdNotesPerBar, kMaxStdCurvesPerBar). */
    std::size_t stdBeats = kMaxStdBeatsPerBar;
    std::size_t stdNotes = kMaxStdNotesPerBar;
    std::size_t stdCurves = kMaxStdCurvesPerBar;

    bool operator==(const TrackBudget& other) const noexcept = default;
};

/** The divisor of the limits for a layout of `trackCount` tracks (see TrackBudget). */
constexpr std::size_t trackBudgetDivisor(std::size_t trackCount) noexcept
{
    return trackCount <= 1 ? 1 : trackCount + 1;
}

/** The limits of one track of a layout of `trackCount` tracks; every value is at least 1. */
constexpr TrackBudget budgetFor(std::size_t trackCount) noexcept
{
    const std::size_t d = trackBudgetDivisor(trackCount);
    const auto share = [d](std::size_t whole) { return std::max<std::size_t>(1, whole / d); };
    TrackBudget budget;
    budget.onsetsPerBar = share(kMaxLayoutOnsetsPerBar);
    budget.graceMarks = share(kMaxBarGraceMarks);
    budget.decorations = share(kMaxBarDecorationPrimitives);
    budget.stdBeats = share(kMaxStdBeatsPerBar);
    budget.stdNotes = share(kMaxStdNotesPerBar);
    budget.stdCurves = share(kMaxStdCurvesPerBar);
    return budget;
}

/**
 * The bars a layout of `trackCount` tracks lays out at most: every track keeps its measured bars (about 1 KiB and its onsets and
 * marks each) until the layout is done, so the bars of all the tracks together stay within kMaxLayoutBars, the limit of one track.
 * A score that has more is cut off like one that is too long for a single track (`LayoutResult::truncated`).
 */
constexpr std::size_t maxLayoutBarsFor(std::size_t trackCount) noexcept
{
    return trackCount <= 1 ? kMaxLayoutBars : std::max<std::size_t>(1, kMaxLayoutBars / trackCount);
}
static_assert(maxLayoutBarsFor(1) == kMaxLayoutBars);
static_assert(maxLayoutBarsFor(kMaxShownTracks) * kMaxShownTracks <= kMaxLayoutBars);

/**
 * Worst case of the primitives of ONE bar of one track whose limits are `budget`: the largest of the arrangements of the staves
 * (a tab staff; a five-line staff; both; a grand staff of kMaxLayoutStaves staves), each with its limits at the most. (For
 * budgetFor(1) the tab arrangement is kMaxLayoutBarPrimitives.)
 */
constexpr std::size_t worstBarPrimitives(const TrackBudget& budget) noexcept
{
    const std::size_t tab = kMaxBarFixedPrimitives + budget.onsetsPerBar * (1 + 2 * static_cast<std::size_t>(kMaxLayoutStrings)) +
                            kMaxRhythmPrimitivesPerOnset * budget.onsetsPerBar + 2 * budget.graceMarks + budget.decorations;
    const std::size_t notation = budget.stdBeats * (2 * static_cast<std::size_t>(kMaxLedgerLines) + 17 + kMaxStdBeatMarkPrimitives) +
                                 kMaxStdNotePrimitives * budget.stdNotes + budget.stdCurves * kMaxStdCurvePrimitives;
    const std::size_t standard = kMaxBarFixedPrimitives + kMaxStdChangePrimitives + notation + budget.decorations;
    const std::size_t both =
        standard + kMaxBarFixedPrimitives + budget.onsetsPerBar + 2 * budget.stdNotes + 2 * budget.graceMarks;
    const std::size_t grand =
        standard + static_cast<std::size_t>(kMaxLayoutStaves - 1) * (kMaxBarFixedPrimitives + kMaxStdChangePrimitives);
    return std::max(std::max(tab, standard), std::max(both, grand));
}

/**
 * Upper bound of the primitives of a system of ONE bar of `trackCount` tracks: for each track its worst bar and the fixed part of
 * a track of the most staves, and the line that joins the tracks and a name per track. A system always takes at least one bar.
 */
constexpr std::size_t worstSingleBarSystemPrimitives(std::size_t trackCount) noexcept
{
    return trackCount * (worstBarPrimitives(budgetFor(trackCount)) + systemPrimitiveOverhead(static_cast<std::size_t>(kMaxLayoutStaves))) +
           trackCount + 1;
}

constexpr bool everyTrackCountFitsASystem() noexcept
{
    for (std::size_t n = 1; n <= kMaxShownTracks; ++n)
        if (worstSingleBarSystemPrimitives(n) > kMaxLayoutSystemPrimitives)
            return false;
    return true;
}
static_assert(everyTrackCountFitsASystem(), "one bar of kMaxShownTracks tracks (or fewer) must always fit into one system");
static_assert(budgetFor(1) == TrackBudget{});

} // namespace tss::core
