// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/model/ScoreModel.h"

#include <string>

namespace tss::core
{

/**
 * Pitch -> position on a five-line staff (Phase 4b). Pure functions, no dependency on the layout engine.
 *
 * STAFF POSITIONS. A position counts diatonic steps (a line or a space each) from the BOTTOM line of the staff:
 * 0 = bottom line, 1 = first space, 2 = second line, 4 = middle line, 8 = top line, 9 = the space above the top
 * line, -1 = the space below the bottom line. Lines are the even positions. One step is half a staff space, so
 * the y offset of a position is position * 0.5 staff spaces above the bottom line.
 *
 * LEDGER LINES. They sit on the even positions outside the staff: 10, 12, ... above and -2, -4, ... below. A note
 * on a space just outside the staff (9 and -1) needs none.
 *
 * LIMITS. A hostile file can ask for any pitch, so positions are clamped to [kMinStaffPosition, kMaxStaffPosition]:
 * at most kMaxLedgerLines ledger lines on either side (a guitar or bass needs at most about 10).
 * A clamped note is drawn at the wrong pitch, which only matters for files that no instrument can play.
 */
inline constexpr int kStaffLineCount = 5;
inline constexpr int kBottomLinePosition = 0;
inline constexpr int kMiddleLinePosition = 4;
inline constexpr int kTopLinePosition = 8;
inline constexpr int kMaxLedgerLines = 12;
inline constexpr int kMinStaffPosition = -(2 * kMaxLedgerLines + 1);                 // the space under the last line
inline constexpr int kMaxStaffPosition = kTopLinePosition + 2 * kMaxLedgerLines + 1; // the space over the last line

/** The clef that is drawn: Neutral (drums, or a pitched track whose file says Neutral) is treated as G2. */
Clef effectiveClef(Clef clef) noexcept;

/** Semitones above C of a letter step (C 0, D 2, E 4, F 5, G 7, A 9, B 11); the step is clamped to 0..6. */
int semitonesOfStep(int step) noexcept;

/** Brings step, alter and octave into their legal ranges (0..6, -2..2, -2..12); a no-op for parsed pitches. */
SpelledPitch sanitized(const SpelledPitch& pitch) noexcept;

/** Diatonic index = 7 * octave + step. Equal indices are the same line or space on any clef. */
int diatonicIndex(const SpelledPitch& pitch) noexcept;

/** MIDI note number (middle C = 60) of the spelled pitch; may fall outside 0..127 for extreme spellings. */
int midiOf(const SpelledPitch& pitch) noexcept;

/** "C4", "F#3", "Bb2", "Dx5", "Ebb4" (x = double sharp) for diagnostics and tests. */
std::string spelledPitchName(const SpelledPitch& pitch);

/** The diatonic index of the bottom line of the staff of a clef (G2: E4, F4: G2, C3: F3, C4: D3). */
int bottomLineDiatonicIndex(Clef clef) noexcept;

/** Position of a pitch on the staff of a clef, clamped to [kMinStaffPosition, kMaxStaffPosition]. */
int staffPosition(const SpelledPitch& pitch, Clef clef) noexcept;

/** Position of a diatonic index (7 * octave + step), clamped like staffPosition. */
int staffPositionOfIndex(int diatonicIdx, Clef clef) noexcept;

struct LedgerLines
{
    int above = 0;
    int below = 0;
    bool operator==(const LedgerLines&) const noexcept = default;
};

/** Ledger lines needed to reach a note at `position` (see above). At most kMaxLedgerLines on a side. */
LedgerLines ledgerLinesFor(int position) noexcept;

/** Ledger lines of a group of notes: the larger count on each side. */
LedgerLines ledgerLinesFor(int lowestPosition, int highestPosition) noexcept;

/**
 * Spells a MIDI note (a WRITTEN pitch, i.e. already transposed for the staff) for a key signature: a key with
 * sharps uses sharps (C C# D D# E F F# G G# A A# B), a key with flats uses flats (C Db D Eb E F Gb G Ab A Bb B). A key
 * without accidentals uses sharps unless `preference` is Flats. In the keys with 6 or 7 accidentals the notes that
 * the key itself spells with E#, B#, Cb or Fb use that spelling. Out-of-range input is clamped.
 */
SpelledPitch spellMidi(int midi, int keyAccidentalCount, KeySpelling preference = KeySpelling::Unspecified) noexcept;

/** The pitch a string/fret position sounds, ignoring the Midi property (which is the harmonic for harmonics). */
int frettedMidi(const Track& track, const Note& note) noexcept;

/**
 * The pitch to draw for a note: its own writtenPitch (sanitized) when it has one, else the fretted pitch moved by
 * track.writtenOffsetSemitones() and spelled for `writtenKey` (see spellMidi). writtenKey.transposeAs only counts for
 * a track with a chromatic transposition: Guitar Pro writes "Flats" into every key, also for plain guitars whose
 * notes it spells with sharps.
 */
SpelledPitch writtenPitchOf(const Track& track, const Note& note, const KeySignature& writtenKey) noexcept;

} // namespace tss::core
