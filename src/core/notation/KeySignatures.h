// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/model/ScoreModel.h"
#include "core/notation/Accidentals.h"

#include <vector>

namespace tss::core
{

/**
 * Key signatures on the staff (Phase 4b).
 *
 * The master bars carry the CONCERT key. A transposing track writes its notes (and its key) in another key: the
 * written key is the concert key moved by Track::writtenOffsetSemitones() (only the chromatic part matters; octaves do
 * not change a key). A guitar has a pure octave transposition, so its written key is the concert key.
 */

/**
 * Moves a key by `semitones` (up positive) and returns the number of accidentals (-7..7) of the result. When two
 * keys spell the same pitches (6 sharps or 6 flats, F#/Gb major) the one given by `tieBreak` is taken, and Sharps
 * when it is Unspecified. For any other target the key with fewer accidentals wins (so a result outside -7..7 is
 * never produced; C# major moved by 5 semitones is F#, not 13 sharps). A multiple of 12 semitones keeps the key as
 * it is, even for 7 or -7. Out-of-range counts are clamped first.
 */
int transposeKeyCount(int accidentalCount, int semitones, KeySpelling tieBreak = KeySpelling::Unspecified) noexcept;

/** The key of a master bar as written for a track; mode and spelling preference are carried over. */
KeySignature writtenKey(const KeySignature& concertKey, const Track& track) noexcept;

/** One accidental of a key signature or of its cancellation. */
struct KeyAccidental
{
    /** Staff position (see StaffPosition.h) of the glyph's origin: the line or space the sign is centred on. */
    int position = 0;
    AccidentalKind kind = AccidentalKind::Sharp; // Sharp, Flat or (cancellation) Natural
    int step = 0;                                // the letter it applies to (0 = C ... 6 = B)
    bool operator==(const KeyAccidental&) const noexcept = default;
};

/**
 * The signs of a key signature in the order they are drawn, left to right: sharps in the order F C G D A E B, flats
 * in the order B E A D G C F, at the standard positions of the clef (G2: F5 on the top line ..., F4: the same pattern
 * a third lower, C3 (alto): a second lower; C4 (tenor): the usual zigzag, the flats a second higher than on G2).
 * `accidentalCount` is clamped to -7..7; Neutral is drawn as G2.
 */
std::vector<KeyAccidental> keySignatureAccidentals(int accidentalCount, Clef clef);

/**
 * The naturals that cancel the old key when the key changes, drawn BEFORE the new signature, at the positions of
 * the signs they cancel and in the order of the old key. As in Guitar Pro 8 only a change TO a key without accidentals
 * (C major, A minor) draws them: all signs of the old key. Every other change (sharps <-> flats, more or fewer accidentals
 * of the same kind) shows just the new signature.
 */
std::vector<KeyAccidental> keyCancellationNaturals(int previousCount, int newCount, Clef clef);

} // namespace tss::core
