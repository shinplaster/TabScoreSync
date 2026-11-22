// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/model/Rational.h"

#include <cmath>
#include <cstddef>
#include <vector>

namespace tss::core
{

/** log2 without libm: exact at powers of two, linear in between (monotonic and deterministic). */
inline double approxLog2(double x) noexcept
{
    int exponent = 0;
    const double mantissa = std::frexp(x, &exponent); // x = mantissa * 2^exponent, mantissa in [0.5, 1)
    return static_cast<double>(exponent - 1) + (mantissa * 2.0 - 1.0);
}

/**
 * Phase 6b: the tracks of a layout share the columns of a bar (the x of a beat is the same in every track and a bar is as wide
 * in every track). This is the pure part: from the onsets of the tracks in one bar to the union of their columns and the
 * space that each column takes. It follows the spacing of the engine (one track: the same numbers as the engine gives).
 */

/** One onset of one track in the bar. */
struct ColumnInput
{
    Rational start;
    double offsetPpq = 0.0;
    /** Room left and right of the centre and taken by the grace notes before the onset (u). */
    double halfLeft = 0.0;
    double halfRight = 0.0;
    double graceWidth = 0.0;
};

/** The onset `to` of a track must be at least `distance` (u) right of the onset `from` (two dynamics that must not meet). */
struct PairMin
{
    std::size_t from = 0;
    std::size_t to = 0;
    double distance = 0.0;
};

struct TrackColumnsInput
{
    /** Sorted by start, one per distinct start. */
    std::vector<ColumnInput> onsets;
    std::vector<PairMin> pairs;
};

struct SpacingParams
{
    double onsetPad = 0.5;
    double endPad = 0.6;
    double quarterSpace = 3.2;
    double spacePerOctave = 0.3;
    double minRelativeSpace = 0.35;
    double minBarFlex = 4.0;
};

/** A column of the union. `minSpace` / `natSpace` = the distance to the next column (the last one: to the end of the bar's notes). */
struct SharedColumn
{
    Rational start;
    double offsetPpq = 0.0;
    double halfLeft = 0.0;
    double halfRight = 0.0;
    double graceWidth = 0.0;
    double minSpace = 0.0;
    double natSpace = 0.0;
};

struct SharedColumns
{
    /** The distinct starts of all the tracks, ascending. */
    std::vector<SharedColumn> columns;
    /** Per track and onset: its column. */
    std::vector<std::vector<std::size_t>> columnOf;
    double natFlex = 0.0;
    double minFlex = 0.0;
};

/**
 * The union of the onsets of `tracks` in a bar of `lengthPpq` quarter notes. A column has the largest room of its members. The
 * space after a column is computed as the engine does for the onsets of one track (the room right of this column and left of
 * the next one, a pad, the grace notes before the next one; at least the space that the duration to the next column asks for;
 * the last column: room right of it and the end pad); a `PairMin` that the spaces between its two columns do not meet is met
 * by widening the last of them. Guarantee: between two onsets of one track, the sum of the minimum spaces of the columns
 * between them is at least the minimum space that the track alone would have there. Never throws (an allocation failure aside).
 */
SharedColumns buildSharedColumns(const std::vector<TrackColumnsInput>& tracks, double lengthPpq, const SpacingParams& params);

} // namespace tss::core
