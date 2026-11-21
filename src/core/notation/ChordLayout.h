// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/layout/SmuflMetrics.h"
#include "core/model/Rational.h"
#include "core/model/ScoreModel.h"

#include <cstdint>
#include <span>
#include <vector>

namespace tss::core
{

/**
 * Stems, noteheads and voices of the standard notation (Phase 4b). Everything is expressed in staff positions (see
 * StaffPosition.h: 0 = bottom line, 4 = middle line, 8 = top line, one step = half a staff space, up = larger).
 */

enum class StemDirection : std::uint8_t
{
    Up,
    Down
};

/** Which side of its stem a notehead sits on. Normal: left of an up stem, right of a down stem. */
enum class NoteheadSide : std::uint8_t
{
    Normal,
    Flipped
};

/** The notehead shape by note value; the value is the index into the smufl::kNotehead* tables. */
enum class NoteheadKind : std::uint8_t
{
    Whole,
    Half,
    Black
};

/** Special noteheads: dead notes are crosses, natural harmonics are diamonds. */
enum class NoteheadStyle : std::uint8_t
{
    Normal,
    Dead,
    Diamond
};

/** Whole note and longer: Whole; 1/2: Half; everything shorter: Black (`noteValue` has no dots or tuplet). */
NoteheadKind noteheadKindOf(const Rational& noteValue) noexcept;

/** Dead note -> Dead; natural harmonic -> Diamond; everything else Normal. (The other harmonics: UNVERIFIED.) */
NoteheadStyle noteheadStyleOf(const NoteEffects& effects) noexcept;

const smufl::NoteheadMetrics& noteheadMetrics(NoteheadKind kind, NoteheadStyle style) noexcept;

/**
 * Stem direction of a chord, or of a whole beamed group when `positions` are all the notes of the group: the stem
 * goes AWAY from the note that is farthest from the middle line (that note is above the middle line: stem down;
 * below: stem up). When the farthest notes above and below are equally far, and when there are no notes, the stem
 * goes DOWN (common engraving practice).
 */
StemDirection stemDirectionFor(std::span<const int> positions) noexcept;

/**
 * Which noteheads of a chord are drawn on the other side of the stem. Noteheads a step apart (a second) or on the same
 * position would overlap, so they alternate: for an up stem the lowest note is Normal and the walk goes upward, for a
 * down stem the highest note is Normal and the walk goes downward (from the stem's base to its end); a note that is at
 * most one step from the previous note and that note is Normal becomes Flipped, anything else is Normal. Clusters of
 * 3 and 4 neighbours alternate: Normal, Flipped, Normal, Flipped. The result is in the order of the input.
 */
std::vector<NoteheadSide> noteheadSides(std::span<const int> positions, StemDirection direction);

/**
 * The stem end in the usual length of 3.5 staff spaces (7 steps) from the far notehead, but never shorter than up to
 * (or down to) the middle line. Beams and long beamed groups are the engine's business.
 */
int standardStemEndPosition(int lowestPosition, int highestPosition, StemDirection direction) noexcept;

// ---- Voices ----

/** Voices 1 and 3 (indices 0 and 2) have their stems up, 2 and 4 down, as in Guitar Pro. Any index is accepted. */
StemDirection voiceStemDirection(int voiceIndex) noexcept;

/**
 * The stem direction of every voice slot of `bar` (parallel to bar.voices). Normally voiceStemDirection(slot). But when the voices
 * that have beats would all go the same way (voices 1 and 3, or 2 and 4, without the voice between them: Guitar Pro 8 draws
 * the second of them with its stems down), the active voices alternate by their order: up, down, up ... A bar with one active
 * voice gives it voiceStemDirection too (the engine decides per chord or beam group then). Total; linear in the voices.
 */
std::vector<StemDirection> voiceStemDirections(const Bar& bar);

/** Voice slots of the bar that have at least one beat (a voice of only rests counts). */
int activeVoiceCount(const Bar& bar) noexcept;

/** More than one active voice: the stems are forced by voice and rests are moved aside. */
bool isMultiVoice(const Bar& bar) noexcept;

/**
 * Where the baseline of a rest glyph goes, as a staff position. `restKind` is the index of the smufl::kRest* tables
 * (0 whole, 1 half, 2 quarter, ... 7 128th). The whole rest hangs from the fourth line (6), the half rest sits on the
 * middle line (4) and the others are centred on the middle line (4). In a multi-voice bar the rests of the voices
 * with stems up move up and those with stems down move down: by 2 steps for whole and half rests and by 4 steps for
 * the others (so a quarter rest of the upper voice is centred on the top line).
 */
int restBaselinePosition(int restKind, StemDirection voiceDirection, bool multiVoice) noexcept;

/** What two voices with opposite stems at the same onset need so that their noteheads do not collide. */
enum class VoiceOverlap : std::uint8_t
{
    /** The chords do not touch: draw both normally. */
    None,
    /** One unison, same notehead shape: both voices use the same notehead. */
    SharedNotehead,
    /** Move the chord of the voice with the stems DOWN to the right by one notehead width. */
    OffsetLowerVoice
};

/**
 * Decides how the chord of the up-stem voice and that of the down-stem voice at the same onset (each given by the
 * staff positions of its notes; neither may be empty) fit together. They touch when the lowest note of the upper voice
 * is at or below one step above the highest note of the lower voice (this includes crossed voices). A single shared
 * position with the same notehead kind and no other note within one step is a SharedNotehead; everything else that
 * touches is an OffsetLowerVoice. Empty input gives None.
 */
VoiceOverlap voiceOverlap(std::span<const int> upperVoice, NoteheadKind upperKind, std::span<const int> lowerVoice,
                          NoteheadKind lowerKind) noexcept;

} // namespace tss::core
