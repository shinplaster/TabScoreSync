// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

// Shared by StandardMeasure.cpp and StandardEmit.cpp; not part of the interface of StandardStaff.h.

#include "core/layout/SmuflMetrics.h"
#include "core/layout/StandardStaff.h"

#include <algorithm>
#include <cstddef>
#include <limits>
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
/** A second label over an arc (the "sl." of a slide above the letter of a hammer-on on the same note) is this far above the first. */
inline constexpr double kLabelStepSp = 1.3;
inline constexpr double kMarginSp = 0.5;

// ---- Marks of Phase 4d-1 (staff spaces unless a name says u) ----
/** A drum staff: the accent and the marcato stand this far beyond the end of the stem (staff spaces). */
inline constexpr double kStemAccentGapSp = 0.65;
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

// ---- Phase 4d-3: pitch curves, slides before and after a note (staff spaces unless a name says u) ----
/** The small heads of a curve are as small as grace notes. */
inline constexpr double kCurveHeadScale = kGraceScale;
/** From the main head to the first small head after it (the least), between the centres of the small heads, and to what follows. */
inline constexpr double kCurveFirstGapSp = 0.5;
inline constexpr double kCurveStepSp = 1.5;
inline constexpr double kCurveEndGapSp = 0.3;
inline constexpr double kCurveBarGapSp = 0.6;
/** The head in parentheses of a note that starts bent: from its parenthesis to the main head, from the heads to the parentheses. */
inline constexpr double kPreGapSp = 1.2;
inline constexpr double kPreParenGapSp = 0.25;
inline constexpr double kPreParenBulgeSp = 0.3;
inline constexpr double kPreParenThickSp = 0.11;
/** Where the line starts (right of a head's centre, beyond it on the side of the line) and where it ends (left of the next head's centre). */
inline constexpr double kCurveStartDxSp = 0.25;
inline constexpr double kCurveStartOffSp = 0.7;
inline constexpr double kCurveEndDxSp = -0.2;
inline constexpr double kCurveEndOffSp = 0.65;
/** The roof of a segment: this far beyond the head it goes towards, or beyond the head it starts at (growing with the length). */
inline constexpr double kCurveTowardSp = 2.0;
inline constexpr double kCurveAwayMinSp = 1.0;
inline constexpr double kCurveAwayMaxSp = 1.5;
/** Thickness of the line of a curve and of the slides before and after a note (u). */
inline constexpr double kCurveLineThick = 0.09;
inline constexpr double kSlideLineThick = 0.12;
/** A slide before or after a note: this wide and this high, this far from the head. */
inline constexpr double kSlideWidthSp = 1.0;
inline constexpr double kSlideHeightSp = 1.0;
inline constexpr double kSlideGapInSp = 0.5;
inline constexpr double kSlideGapOutSp = 0.6;

/** Width (u) of the augmentation dots of a chord (the first dot's gap, the steps, the last dot): 0 without dots. */
inline double dotsWidthOf(int dots) noexcept
{
    return dots > 0 ? (kDotGapSp + kDotStepSp * static_cast<double>(dots - 1) + static_cast<double>(smufl::kAugmentationDotBox.advance)) * kSp
                    : 0.0;
}

/** Width (u) of a small head of a curve. */
double curveHeadWidth() noexcept;

/**
 * The height (staff spaces above the bottom line) of the peak of the line between two heads at `yA` and `yB`: on the side of the
 * line (`above`), 2 staff spaces beyond the head it goes towards, else 1 to 1.5 beyond the head it starts at (`lengthSp` long).
 */
double curveApexSp(double yA, double yB, bool above, double lengthSp) noexcept;

/** The centres (u, relative to the onset) of the small heads after a main head whose right edge is at `mainRight`: the least positions. */
double curveHeadMinCentre(double mainRight, std::size_t index) noexcept;

/** One articulation symbol of a beat: the glyph, where its origin is and how far its ink reaches. */
struct ArticSymbol
{
    std::uint32_t codepoint = 0;
    double x = 0.0;        // u, relative to the onset: the left end of the glyph
    double yBaseline = 0.0; // staff spaces above the bottom line
    double top = 0.0;      // the ink, staff spaces above the bottom line
    double bottom = 0.0;
};

/**
 * The symbols of the articulations of a beat from the notehead outward (at most 4); 0 for a rest, a grace note or none.
 * `percussion` (a drum staff): the accent and the marcato go on the STEM side, as Guitar Pro 8 draws them: beyond the end of the
 * stem (the beam of a beamed group; every member of a group has the same stem end on a drum staff) by kStemAccentGapSp, above an
 * up stem and below a down stem. A beat without a stem keeps them on the side of the heads like every other staff.
 * `stemEnd` (steps) is the end of the stem as it is DRAWN: the emission passes the value it draws the stem and the beam with, so
 * that the accent follows them whatever the beams do. The measure leaves it out and the end that it stored in the beat is used
 * (StdBeat::stemEnd; on a drum staff the beams are level, so that is the end that is drawn: a test checks it).
 */
std::size_t articulationSymbols(const StdBeat& beat, ArticSymbol (&out)[4], bool percussion = false,
                                double stemEnd = std::numeric_limits<double>::quiet_NaN()) noexcept;

// ---- Technique symbols of a drum staff (Phase 6c; staff spaces) ----
/** The technique symbols are drawn at this fraction of the notation size (as Guitar Pro 8 draws them). */
inline constexpr double kTechniqueScale = 0.5;
/** A mark above (below) a stem end is this far beyond it; beyond the staff or a head, these far. */
inline constexpr double kTechniqueStemGapSp = 1.0;
inline constexpr double kTechniqueStaffGapSp = 0.9;
inline constexpr double kTechniqueHeadGapSp = 0.5;
/** Two marks of a beat on the same side are this far apart. */
inline constexpr double kTechniqueStepSp = 0.2;

/**
 * Places the technique symbols (DrumArticulation::technique) of the beats of a measured drum bar. Needs the final stem ends, so it is
 * called when the bar is complete. Per beat: the symbols of its notes in the order of the articulation numbers (then of the notes),
 * the same (symbol, side) once, at most kMaxDrumTechniqueMarks (the rest are dropped).
 *  - The side: placement Above = above, Below = below, Outside (and Inside, for a symbol other than the parentheses) = the side
 *    opposite the stem of the beat (below for an up stem). The parentheses (Parenthesis, whatever the placement) are not a mark:
 *    the measure makes the note a ghost note (one pair of parentheses around its head).
 *  - The place: beyond ALL the ink of the onset on that side (the heads, the stems that point that way and the accents of every
 *    voice), at least beyond the staff; a second mark on the same side, in the same beat or in a later voice at the same onset, stacks
 *    beyond the first. Each mark is centred over the head of the first note (lowest articulation number, then note order) that
 *    asks for that (symbol, side); a note whose head is shared with another voice asks for nothing (the owning voice draws it).
 * Does nothing for a bar that is not a drum bar.
 */
void placeDrumTechniques(StdBar& bar, const Track& track);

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

/**
 * The staff space (above the bottom line) of the head that an arc of the span clears: the head it starts at, and for the arc that
 * a hammer-on / pull-off draws over a legato slide too (StdSpan::mergedTail), the heads of the slide's origin and of the
 * destination in the same bar. `up` = the outermost head above, else below. 0 when the heads are not in the bar.
 */
double spanArcHeadSp(const StdBar& bar, const StdSpan& span, bool up) noexcept;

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
 * the highest note position of every member. `flat` (a drum staff: Guitar Pro 8 draws all of its beams level) gives a horizontal beam
 * at the height that the highest (or lowest) stem needs.
 */
std::vector<double> beamStemEnds(StemDirection dir, int levels, std::span<const double> t, std::span<const int> lows,
                                 std::span<const int> highs, bool flat = false);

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

/**
 * The metrics of the notehead of a note: a drum note's own head (from its articulation), else the head of the note value of its beat
 * (`kind`) in the style of the note. Every place that measures or draws a head asks here.
 */
inline const smufl::NoteheadMetrics& noteheadMetricsOf(NoteheadKind kind, const StdNote& note) noexcept
{
    if (note.drumHead != DrumNotehead::Unset)
        return smufl::kDrumNoteheads[static_cast<std::size_t>(note.drumHead)];
    return noteheadMetrics(kind, note.style);
}

/** A notehead that has no ink (GPIF noteheadNull: the golpe of a drum kit): its place and width count, nothing is drawn. */
inline bool noteheadIsBlank(const StdNote& note) noexcept
{
    return note.drumHead == DrumNotehead::Null;
}

/** Flag glyph index (0 = 8th ...) of a level. */
inline std::size_t flagIndex(int level) noexcept
{
    return static_cast<std::size_t>(std::clamp(level, 1, smufl::kFlagKindCount) - 1);
}

} // namespace tss::core::stdimpl
