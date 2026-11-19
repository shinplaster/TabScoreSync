// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/model/ScoreModel.h"
#include "core/notation/Accidentals.h"
#include "core/notation/ChordLayout.h"
#include "core/notation/StaffPosition.h"

#include <optional>
#include <vector>

namespace tss::core
{

/** What the standard notation needs to know about one note of the model. */
struct StaffNote
{
    SpelledPitch pitch;
    int position = 0; // staff position, clamped
    AccidentalKind accidental = AccidentalKind::None;
    /** Side of the stem for StaffBeat::stem. Recompute with noteheadSides() when the engine changes the direction. */
    NoteheadSide side = NoteheadSide::Normal;
};

struct StaffBeat
{
    std::vector<StaffNote> notes; // parallel to Beat::notes (empty for a rest)
    /**
     * Stem direction of the beat on its own: forced by the voice in a multi-voice bar, else stemDirectionFor() its
     * notes. The engine decides again per beamed group (stemDirectionFor over the group) in a single-voice bar.
     */
    StemDirection stem = StemDirection::Down;
    int lowestPosition = 0; // of the notes; 0 for a rest
    int highestPosition = 0;
    LedgerLines ledger;
};

/** The clef and the written key in force before a bar (those of the bar before it). */
struct StaffBarPrevious
{
    KeySignature key;
    Clef clef = Clef::G2;
};

/** The notation facts of one bar of one staff. */
struct StaffBar
{
    Clef clef = Clef::G2;                      // the clef that is drawn (Neutral already turned into G2)
    int keyAccidentalCount = 0;                // the key the accidentals were decided against
    bool multiVoice = false;                   // more than one active voice
    std::vector<std::vector<StaffBeat>> voices; // [voice slot][beat], parallel to Bar::voices

    /** Set when analyzeStaffBar was given the bar before: what was in force there (the clef is effectiveClef'd). */
    bool hasPrevious = false;
    int previousKeyAccidentalCount = 0;
    Clef previousClef = Clef::G2;

    /** The clef differs from the one of the previous bar (never for the first bar). */
    bool clefChanged() const noexcept
    {
        return hasPrevious && previousClef != clef;
    }
    /** The written key differs from the one of the previous bar (never for the first bar). */
    bool keyChanged() const noexcept
    {
        return hasPrevious && previousKeyAccidentalCount != keyAccidentalCount;
    }
};

/**
 * Computes the staff position, the accidental and the notehead sides of every note of a bar. The accidentals are
 * decided over all voices together in TIME ORDER: by beat start, grace beats before the beat they decorate, then by
 * voice slot and beat order. Notes of one beat go in their model order. A note with tie Destination or Both shows no
 * accidental (see BarAccidentals).
 *
 * `writtenKey` is the key of the bar as written for the track (writtenKey(masterBar.keySig, track)); it is also what
 * spells the notes that have no writtenPitch. `previous` (the written key and the clef of the bar before) only fills
 * hasPrevious / clefChanged() / keyChanged(): what the staff has to show before the bar. Total: no throw; the work is
 * linear (n log n) in the notes of the bar.
 */
StaffBar analyzeStaffBar(const Track& track, const Bar& bar, const KeySignature& writtenKey,
                         const std::optional<StaffBarPrevious>& previous = std::nullopt);

} // namespace tss::core
