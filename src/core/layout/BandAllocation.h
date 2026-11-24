// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <array>
#include <cstddef>

namespace tss::core
{

/**
 * The rows above the staff of a system, from the top of the system down to the staff. A system only
 * gets the rows it uses, so systems have different heights.
 */
enum class AboveBand : std::size_t
{
    Section,   // section name (boxed)
    Direction, // navigation (Phase 7a): Segno / Coda glyphs over the first beat, "D.S. al Coda" and "fine" at the end of the bar
    TripletFeel, // the mark of a triplet feel at the start of the bar (Phase 7a)
    Tempo,     // tempo marks
    Capo,      // "Capo 2" (once, at the left edge of the first system; right below the tempo marks)
    Ending,    // alternate ending brackets
    FreeText,  // text of beats
    LetRing,   // "let ring" and its dashed line
    PalmMute,  // "P.M." and its dashed line
    Harmonic,  // harmonic labels (A.H., P.H., ...)
    Vibrato,   // vibrato wiggles
    StdMarks,  // marks above the five-line staff: pick stroke, tap, slap, pop, fermatas (Phase 4d-1)
    TabMarks,  // marks above the tab staff: the same, and in the tab alone the articulations
    Dynamics,  // a drum staff (Phase 6c): the dynamics of its first voice, above the ink of the staff (the others hang below it)
    Overlay,   // right above the staff: bar numbers, bend arrows, hammer-on / pull-off arcs
    Count
};

inline constexpr std::size_t kAboveBandCount = static_cast<std::size_t>(AboveBand::Count);

/** Height needed by each row (in any unit); 0 = the row is not used. */
using BandHeights = std::array<double, kAboveBandCount>;

struct BandPlacement
{
    /** Distance from the top of the system to the top of each row (0 for an unused row: it has no room). */
    std::array<double, kAboveBandCount> top{};
    /** The height of each row actually given (0 for an unused row). */
    std::array<double, kAboveBandCount> height{};
    /** Distance from the top of the system to the staff = the sum of all the rows. */
    double total = 0.0;
};

/**
 * Stacks the rows from the top down in the order of AboveBand, skipping rows that need no room. Negative
 * and non-finite heights count as 0. Pure.
 */
BandPlacement stackBands(const BandHeights& heights) noexcept;

/** The row-wise maximum of two requirements: what a system needs is the maximum over its bars. */
void mergeBandHeights(BandHeights& into, const BandHeights& other) noexcept;

} // namespace tss::core
