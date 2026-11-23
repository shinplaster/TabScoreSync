// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/model/Rational.h"
#include "core/model/ScoreModel.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace tss::core
{

/** What the rhythm of a note looks like below the staff. */
enum class StemKind : std::uint8_t
{
    None,  // whole note (or longer): no stem
    Short, // half note
    Full   // quarter note and shorter
};

/** Stem of a note value (noteValue is the base value without dots or tuplet). */
StemKind stemKindOf(const Rational& noteValue) noexcept;

/**
 * Number of flags (or beams) of a note value: 0 for a quarter note and longer, 1 for an eighth, 2 for a
 * sixteenth ... capped at kMaxBeamLevel (a 128th note and anything shorter).
 */
int beamLevelOf(const Rational& noteValue) noexcept;
inline constexpr int kMaxBeamLevel = 5;

/**
 * Where the beams of a bar are cut. A bar is divided into segments; two consecutive notes can share a
 * beam only when they start in the same segment.
 *
 * The segments come from the "beamGroups" of the bar (MasterBar::beamGroups) when they are usable: every
 * size is positive, there are at most 256 of them, the unit is 1..1024 and the groups add up to exactly the
 * bar length. Otherwise the default of the time signature applies: one beat (1/denominator) in a simple
 * meter, a dotted beat (3/denominator) in a compound meter (numerator divisible by 3 and greater than 3,
 * denominator at least 8), and for an odd meter over eighths 3/8 = 3, 5/8 = 3+2, 7/8 = 2+2+3 and so on
 * (2+2+...+3; numerators up to 63, not divisible by 3 unless 3 itself).
 */
class BeamBoundaries
{
public:
    /** The override of the bar when valid, the default of the time signature otherwise. */
    static BeamBoundaries forMasterBar(const MasterBar& bar);

    /** Segments of equal length; a non-positive length means a single segment. */
    static BeamBoundaries periodic(const Rational& length);

    /** Segment k ends at ends[k] (strictly increasing); everything after the last end is one more segment. */
    static BeamBoundaries explicitEnds(std::vector<Rational> ends);

    /**
     * Segment index of a position inside the bar (never negative). Total: no overflow, no throw. A pickup's positions are
     * counted from the start of its full bar (forMasterBar adds MasterBar::pickupLeadIn()).
     */
    std::int64_t segmentOf(const Rational& start) const noexcept;

    /** True when the bar's own beam groups were used. */
    bool isOverride() const noexcept
    {
        return overridden;
    }

    /** The length of a segment of the default grid for a time signature (see above). */
    static Rational defaultSegmentLength(int numerator, int denominator) noexcept;

private:
    /** forMasterBar without the origin of a pickup. */
    static BeamBoundaries forFullBar(const MasterBar& bar);

    bool overridden = false;
    Rational segmentLength;       // periodic grid: > 0
    std::vector<Rational> ends;   // explicit grid
    Rational origin;              // added to every position (the lead-in of a pickup)
    bool isPeriodic = true;
};

/** A note as far as beaming is concerned. */
struct BeamBeat
{
    /** Position that picks the segment of the beam grid (the engine gives all beats of a tuplet the start of its first). */
    Rational start;
    /** A stemmed note shorter than a quarter note. Rests and quarter notes and longer are not beamable. */
    bool beamable = false;
};

/** The notes first .. first + count - 1 (count >= 2) are joined by a primary beam. */
struct BeamGroup
{
    std::size_t first = 0;
    std::size_t count = 0;
};

/**
 * Joins runs of consecutive beamable notes that start in the same segment. A rest or a longer note
 * breaks a run; a note that is left alone gets no group (it is drawn with flags). Groups are sorted
 * and do not overlap. Pure and deterministic.
 */
std::vector<BeamGroup> groupBeams(std::span<const BeamBeat> beats, const BeamBoundaries& boundaries);

} // namespace tss::core
