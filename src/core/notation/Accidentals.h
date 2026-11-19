// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/layout/SmuflMetrics.h"
#include "core/model/ScoreModel.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace tss::core
{

/** An accidental sign. Natural, Sharp, ... are indices (kind - 1) into the smufl::kAccidental* tables. */
enum class AccidentalKind : std::uint8_t
{
    None,
    Natural,
    Sharp,
    Flat,
    DoubleSharp,
    DoubleFlat
};

/** Index of a kind (other than None) into smufl::kAccidentalCodepoints / kAccidentalBoxes. */
inline constexpr int accidentalGlyphIndex(AccidentalKind kind) noexcept
{
    return static_cast<int>(kind) - 1;
}

/** The sign that spells an alteration: -2..2 -> DoubleFlat, Flat, Natural, Sharp, DoubleSharp. */
AccidentalKind accidentalKindForAlter(int alter) noexcept;

/** The alteration the key signature gives to a letter step (0..6): +1 for the sharps of the key, -1 for the flats. */
int keyAlterOfStep(int keyAccidentalCount, int step) noexcept;

/**
 * Decides which notes of one staff and one bar show an accidental. Feed it the notes of the bar in TIME ORDER, all
 * voices through the same object (the accidentals of a staff are shared by its voices).
 *
 * RULES (no courtesy accidentals in Phase 4b):
 *  - The state is kept per letter AND octave: an accidental does not carry over to the same letter in another
 *    octave. Initially every letter has the alteration of the key signature (in every octave).
 *  - A note whose alteration differs from the current state of its letter and octave shows an accidental: natural
 *    for 0, sharp for +1, flat for -1, double sharp / double flat for +2 / -2. Going from a double sharp to a
 *    sharp shows just a sharp (no "natural + sharp"). The state then takes the note's alteration.
 *  - The destination of a tie shows nothing but DOES set the state to its own alteration (as Guitar Pro 8 does): the
 *    untied note of the same pitch after a tied-over F# shows no sharp, and an F natural after it shows a natural.
 *  - A new object (a new bar) starts again from the key signature: accidentals are cancelled by the barline.
 *    A note that is tied over the barline carries no accidental in the next bar, but sets the state there.
 */
class BarAccidentals
{
public:
    explicit BarAccidentals(int keyAccidentalCount) noexcept;

    /** The accidental to show for `pitch` (None for no sign). `tieDestination`: the note continues a tie. */
    AccidentalKind decide(const SpelledPitch& pitch, bool tieDestination) noexcept;

    /** The alteration currently in force for a letter step and octave. */
    int currentAlter(int step, int octave) const noexcept;

private:
    static constexpr int kMinOctave = -2;
    static constexpr int kMaxOctave = 12;
    static constexpr int kSlots = (kMaxOctave - kMinOctave + 1) * 7;
    static constexpr std::int8_t kUnset = 127;

    int keyCount = 0;
    std::array<std::int8_t, kSlots> overridden;
};

/** An accidental of a chord: the staff position of its note and the sign. */
struct AccidentalItem
{
    int position = 0;
    AccidentalKind kind = AccidentalKind::Sharp;
};

/**
 * True when two accidentals cannot share a column of a chord: the vertical room between their note positions
 * (half a staff space per step) is smaller than what the two glyphs need (the lower extent of the higher glyph plus
 * the upper extent of the lower one, from the Bravura bounding boxes). Two signs at the same position always collide.
 */
bool accidentalsCollide(int higherPosition, AccidentalKind higher, int lowerPosition, AccidentalKind lower) noexcept;

/** Where the accidental of one chord note goes. */
struct AccidentalPlacement
{
    /** 0 = the column next to the noteheads, 1 = the next one to its left, ... */
    int column = 0;
    /**
     * Distance in staff spaces from the reference x (the left edge of the leftmost notehead of the chord) to the RIGHT
     * edge of the glyph's bounding box, going left. The glyph origin is at x = reference - rightEdgeOffset - box.neX.
     * Within a column the glyphs are right-aligned.
     */
    float rightEdgeOffset = 0.0f;
};

inline constexpr float kAccidentalNoteGap = 0.2f;   // between the first column and the noteheads (staff spaces)
inline constexpr float kAccidentalColumnGap = 0.15f; // between two columns
/** A chord never gets more columns than this; a sign that fits in none of them goes into the last one. */
inline constexpr std::size_t kMaxAccidentalColumns = 8;

/**
 * Assigns the accidentals of one chord to columns so that no two overlap. Zig-zag order: the highest accidental
 * first, then the lowest, then the second highest, the second lowest, ...; each takes the first column (counting
 * from the noteheads) in which it collides with nothing. The result is in the order of the input; deterministic.
 * `noteGap` / `columnGap` are in staff spaces.
 */
std::vector<AccidentalPlacement> placeAccidentals(std::span<const AccidentalItem> items,
                                                  float noteGap = kAccidentalNoteGap,
                                                  float columnGap = kAccidentalColumnGap);

} // namespace tss::core
