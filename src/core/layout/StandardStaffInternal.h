// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

// Shared by StandardMeasure.cpp and StandardEmit.cpp; not part of the interface of StandardStaff.h.

#include "core/layout/SmuflMetrics.h"
#include "core/layout/StandardStaff.h"

#include <algorithm>
#include <cstddef>
#include <span>
#include <vector>

namespace tss::core::stdimpl
{

inline constexpr double kSp = kStdSpace;
/** Thickness of a stem in u. */
inline constexpr double kStemThick = static_cast<double>(smufl::kStemThickness) * kSp;
/** Width of a black notehead in u (the reference for displaced noteheads of other voices). */
inline constexpr double kRefHead = 1.18 * kSp;
/** Size of grace notes relative to normal ones. */
inline constexpr double kGraceScale = 0.65;
inline constexpr double kGraceColumnPad = 0.15; // u
inline constexpr double kGraceGap = 0.2;        // u, between the grace notes and the main notes
/** Distance from a notehead to its first dot and between dots (staff spaces). */
inline constexpr double kDotGapSp = 0.3;
inline constexpr double kDotStepSp = 0.7;
/** Stem length in steps (3.5 staff spaces) and what a flag beyond the second adds. */
inline constexpr double kStemSteps = 7.0;
inline constexpr double kExtraFlagSteps = 1.5;
/** A beam never rises more than this many steps over a group (and 2 steps for each gap in it). */
inline constexpr double kMaxBeamRiseSteps = 3.0;
inline constexpr double kBeamRisePerGap = 2.0;
inline constexpr double kBeamThick = static_cast<double>(smufl::kBeamThickness) * kSp;
inline constexpr double kBeamPitch = (static_cast<double>(smufl::kBeamThickness) + static_cast<double>(smufl::kBeamSpacing)) * kSp;
/** Room kept for the ink of ties, slurs, tuplet numbers (staff spaces) and a safety margin. */
inline constexpr double kArcRoomSp = 1.4;
inline constexpr double kTupletRoomSp = 2.3;
inline constexpr double kLabelRoomSp = 1.6;
inline constexpr double kMarginSp = 0.5;

// ---- Marks of Phase 4d-1 (staff spaces unless a name says u) ----
/** Space between a notehead and the first articulation, and between two articulations. */
inline constexpr double kArticGapSp = 0.15;
inline constexpr double kArticStepSp = 0.2;
/** An accent or a marcato lies outside the staff: at least this far beyond the outer line. */
inline constexpr double kArticOutsideSp = 0.3;
/** Ghost note: parentheses this far from the heads, bulging this much, drawn this thick. */
inline constexpr double kGhostGapSp = 0.25;
inline constexpr double kGhostBulgeSp = 0.3;
inline constexpr double kGhostThickSp = 0.11;
inline constexpr double kGhostPadSp = 0.2; // the parentheses reach this far above and below the heads
/** How far the parentheses of a ghost note reach beyond the heads (u). */
inline constexpr double kGhostReach = (kGhostGapSp + kGhostBulgeSp + 0.5 * kGhostThickSp) * kSp;
/** Brush stroke and arpeggio: the arrow is this far left of the ink of the chord and this wide (u). */
inline constexpr double kStrokeGap = 0.25 * kSp;
inline constexpr double kStrokeWidth = 0.9 * kSp;
/** Tremolo slashes across a stem. */
inline constexpr double kTremoloWidthSp = 1.2;
inline constexpr double kTremoloThickSp = 0.32;
inline constexpr double kTremoloRiseSp = 0.45;
inline constexpr double kTremoloPitchSp = 0.55;

/** One articulation symbol of a beat: the glyph, where its origin is and how far its ink reaches. */
struct ArticSymbol
{
    std::uint32_t codepoint = 0;
    double x = 0.0;        // u, relative to the onset: the left end of the glyph
    double yBaseline = 0.0; // staff spaces above the bottom line
    double top = 0.0;      // the ink, staff spaces above the bottom line
    double bottom = 0.0;
};

/** The symbols of the articulations of a beat from the notehead outward (at most 4); 0 for a rest, a grace note or none. */
std::size_t articulationSymbols(const StdBeat& beat, ArticSymbol (&out)[4]) noexcept;

/** One pair of parentheses of a ghost chord: the positions it spans and the x range (u, relative to the onset) it encloses. */
struct GhostRun
{
    int low = 0;
    int high = 0;
    double left = 0.0;
    double right = 0.0;
};

/**
 * The parentheses of a ghost beat. A chord of ghost notes only has one pair around everything (heads and stem); in a chord
 * where only some notes are ghost notes every contiguous run of ghost heads (in the order of the pitches, a head that is not
 * a ghost note breaks the run) has its own pair around those heads, so a head that is not a ghost note is never enclosed. At
 * most kMaxGhostRuns runs are returned (the highest ones). Returns the number of runs; 0 for a beat without ghost notes.
 */
std::size_t ghostRuns(const StdBeat& beat, GhostRun (&out)[kMaxGhostRuns]);

/** The span (staff spaces above the bottom line; yTop > yBottom) of the arrow of a brush stroke or an arpeggio of a beat. */
void strokeSpan(const StdBeat& beat, double& yTop, double& yBottom) noexcept;

/** Steps above the bottom line -> staff spaces above it. */
inline constexpr double spOf(double steps) noexcept
{
    return steps * 0.5;
}

/** The kind of the stem of a beat that has one: a beat with a stem and flags or beams. */
inline bool hasFlagsOrBeams(const StdBeat& beat) noexcept
{
    return beat.hasStem && beat.level >= 1;
}

/**
 * The ends of the stems of a beamed group (steps): the beam is one straight line over the group, its slope limited,
 * high enough that no stem is shorter than the standard length, and the stems reach at least the middle line.
 * `t` are the abscissae of the members (any unit; only their proportions matter), `lows` / `highs` the lowest and
 * the highest note position of every member.
 */
std::vector<double> beamStemEnds(StemDirection dir, int levels, std::span<const double> t, std::span<const int> lows,
                                 std::span<const int> highs);

/** The side of the stems on which a tuplet bracket or number goes: that of its first member with a stem, else up. */
StemDirection tupletSide(const StdBar& bar, const StdTuplet& tuplet) noexcept;

/** The extreme (steps) of what a tuplet covers on its side: the stem ends, the heads, the rests. `ends` = stem ends. */
double tupletExtreme(const StdBar& bar, const StdTuplet& tuplet, StemDirection side, std::span<const double> ends) noexcept;

/** Position (steps) of the baseline of the rest glyph, and of its dot. */
int restBaseline(const StdBar& bar, const StdBeat& beat) noexcept;
int restDotPosition(const StdBar& bar, const StdBeat& beat) noexcept;

/** The (non-grace) beat of a voice that starts at `start`: beats are ordered by voice and (non-decreasing) start. */
const StdBeat* findStdBeat(const StdBar& bar, int voice, const Rational& start) noexcept;

/**
 * The rests of the voices 2-4 of a multi-voice bar are not drawn (as in Guitar Pro 8; the rests of voice 1 stay). The beat
 * keeps its place in the spacing of the bar.
 */
inline bool restHidden(const StdBar& bar, const StdBeat& beat) noexcept
{
    return beat.rest && ((bar.multiVoice && beat.voice >= 1) || beat.deadSlap);
}

/** Flag glyph index (0 = 8th ...) of a level. */
inline std::size_t flagIndex(int level) noexcept
{
    return static_cast<std::size_t>(std::clamp(level, 1, smufl::kFlagKindCount) - 1);
}

} // namespace tss::core::stdimpl
