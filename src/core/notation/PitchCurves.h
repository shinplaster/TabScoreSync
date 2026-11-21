// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/model/ScoreModel.h"

#include <cstddef>
#include <optional>
#include <vector>

namespace tss::core
{

/**
 * The pitch curves of the five-line staff (Phase 4d-3): what Guitar Pro 8 draws for a bend or a whammy bar next to a note
 * (small noteheads at the pitches that are reached, joined by a line), and the diamond of an artificial harmonic. Pure
 * functions on the model, in semitones; the spelling, the accidentals and the page positions are decided elsewhere
 * (StaffBarAnalysis, StandardMeasure).
 *
 * ROUNDING. Bends and the whammy bar are in finer units than a notehead can show (a bend is counted in quarter tones, the
 * whammy bar in hundredths of a whole tone). A pitch is shown at the NEAREST SEMITONE, a half semitone (a quarter tone of a
 * bend, a quarter of a whole tone of the whammy bar) goes AWAY from zero: a small dive or a quarter-tone bend still shows a head.
 * Distances beyond +-kMaxCurveShift semitones are cut.
 */

/** Largest distance (semitones) a curve moves a pitch; larger (or not finite) values are cut. */
inline constexpr int kMaxCurveShift = 24;
/** The most small noteheads (and line ends) after the main head of a curve; a longer curve keeps its first ones and its last. */
inline constexpr std::size_t kMaxCurveNodes = 4;

/** A point after the main head of a curve. */
struct CurveNode
{
    int shift = 0;     // semitones from the written pitch of the note
    bool head = true;  // a small notehead; false = the line ends at the next beat (no head of its own)

    bool operator==(const CurveNode&) const noexcept = default;
};

/** What is drawn for one note (or, for a whammy bar, one beat). */
struct PitchCurve
{
    /** Semitones the main head is moved from the written pitch of the note (a pre-bend and a whammy bar that continues). */
    int mainShift = 0;
    /** A small head in parentheses at the written pitch before the main head (the note starts bent). */
    bool hasPre = false;
    std::vector<CurveNode> nodes;

    /** True when anything is drawn besides the (moved) main head: a pre head or a line to the next heads. */
    bool drawn() const noexcept
    {
        return hasPre || !nodes.empty();
    }
};

/** A pitch at a time along a note or a beat. */
struct CurvePoint
{
    double t = 0.0;         // 0..1
    double semitones = 0.0; // from the written pitch (fractions allowed)
};

/** The nearest semitone (halves away from zero), cut to +-kMaxCurveShift; 0 for a value that is not finite. */
int roundSemitones(double semitones) noexcept;

/** A quarter tone of a bend (BendPoint::quarterTones) in semitones. */
inline constexpr double semitonesOfQuarterTones(double quarterTones) noexcept
{
    return quarterTones * 0.5;
}

/** A hundredth of a whole tone of the whammy bar (WhammyBar values) in semitones. */
inline constexpr double semitonesOfWhammyValue(double value) noexcept
{
    return value * 0.02;
}

/**
 * The curve of a bend. The first point is where the note starts: a bent start (a pre-bend) puts the main head at the bent
 * pitch and the written pitch in parentheses before it. The following points are small heads (points on a straight line
 * between their neighbours and repetitions of a pitch are left out); the last point is always a head, also when the bend
 * returns to the written pitch. Empty (drawn() false, mainShift 0) for a note without a bend.
 */
PitchCurve bendPitchCurve(const NoteEffects& effects);

/**
 * The curve of the whammy bar of a beat, as read from the Guitar Pro 8 screens. When the beat before (of the same voice) had a
 * whammy bar too, `previousDestination` is its destination value: the line goes on from there (the origin of this beat is not
 * used), and the main head is drawn at that pitch. A line that comes back to the pitch of the main head ends at the next beat
 * (the last node has no head of its own).
 */
PitchCurve whammyPitchCurve(const WhammyBar& whammy, std::optional<double> previousDestination);

/**
 * Semitones from the fretted note to the sounding pitch of an artificial, pinch, tap, semi or feedback harmonic (where Guitar
 * Pro adds a diamond at that pitch next to the fretted head): 0 for every other note and for a distance that is not between 1
 * and 60 semitones.
 */
int harmonicDiamondSemitones(const Track& track, const Note& note) noexcept;

} // namespace tss::core
