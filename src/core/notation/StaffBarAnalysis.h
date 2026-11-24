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

/** A point after the main head of a pitch curve (Phase 4d-3): a small notehead, or the end of the line at the next beat. */
struct StaffCurveNode
{
    SpelledPitch pitch;
    int position = 0; // staff position, clamped
    AccidentalKind accidental = AccidentalKind::None;
    bool head = true; // false: the line ends at the next beat, there is no head
};

/** The small heads of a bend or a whammy bar next to one note of a beat. */
struct StaffNoteCurve
{
    std::size_t note = 0; // index into StaffBeat::notes
    bool hasPre = false;  // a small head in parentheses before the main head (the written pitch of a bent start)
    StaffCurveNode pre;
    std::vector<StaffCurveNode> nodes;
};

struct StaffBeat
{
    std::vector<StaffNote> notes; // parallel to Beat::notes (empty for a rest)
    /**
     * Phase 4d-3 (StaffBarOptions::techniques only): the diamonds that Guitar Pro 8 adds to a chord for an artificial, pinch, tap,
     * semi or feedback harmonic, at the sounding pitch. They are notes of the chord (positions, ledger lines, stem and the sides
     * of the heads count them) but not notes of the model: `extraSource[i]` is the index of the note of the model.
     */
    std::vector<StaffNote> extra;
    std::vector<std::size_t> extraSource;
    /** Phase 4d-3: the pitch curves of the beat (at most one per note; the heads of `notes` are already moved by a pre-bend). */
    std::vector<StaffNoteCurve> curves;
    /**
     * Stem direction of the beat on its own: forced by the voice in a multi-voice bar, else stemDirectionFor() its
     * notes. The engine decides again per beamed group (stemDirectionFor over the group) in a single-voice bar.
     */
    StemDirection stem = StemDirection::Down;
    int lowestPosition = 0; // of the notes; 0 for a rest
    int highestPosition = 0;
    LedgerLines ledger;
};

/** What analyzeStaffBar adds for the techniques of Phase 4d-3. Everything is off by default: the notes are just the notes. */
struct StaffBarOptions
{
    /**
     * Bends and the whammy bar (small heads and moved main heads: StaffBeat::curves) and the diamonds of the harmonics other than
     * the natural ones (StaffBeat::extra).
     */
    bool techniques = false;
    /** The most diamonds added in the bar, and the most notes with a curve (the rest are left out: the limits of a bar). */
    std::size_t extraNoteBudget = 0;
    std::size_t curveBudget = 0;
    /**
     * Notes under an octave line are drawn one or two octaves away from their written pitch (Phase 7a). Only the top staff of a
     * track draws octave lines, so the staves under it leave their notes at the written pitch.
     */
    bool octaveLines = true;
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
 * With `options.techniques` (Phase 4d-3) a bend or a whammy bar moves the main head of a pre-bend (and of the beats that go on
 * from the whammy bar of the beat before) and adds the small heads of the curve; they are decided in the order of the x of the
 * page, pre-heads, main heads with the diamonds of harmonics, then the heads after them, so that every sign is in force for
 * what follows. Grace beats get none.
 *
 * `writtenKey` is the key of the bar as written for the track (writtenKey(masterBar.keySig, track)); it is also what
 * spells the notes that have no writtenPitch. `previous` (the written key and the clef of the bar before) only fills
 * hasPrevious / clefChanged() / keyChanged(): what the staff has to show before the bar. Total: no throw; the work is
 * linear (n log n) in the notes of the bar.
 */
StaffBar analyzeStaffBar(const Track& track, const Bar& bar, const KeySignature& writtenKey,
                         const std::optional<StaffBarPrevious>& previous = std::nullopt,
                         const StaffBarOptions& options = StaffBarOptions{});

} // namespace tss::core
