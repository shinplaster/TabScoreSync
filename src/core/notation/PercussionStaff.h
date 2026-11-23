// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/model/ScoreModel.h"
#include "core/notation/ChordLayout.h"
#include "core/notation/StaffBarAnalysis.h"
#include "core/notation/StaffPosition.h"

namespace tss::core
{

/**
 * The staff of a drum kit (Phase 6c). A drum note has no pitch: where it sits on the five lines and what its head looks like are
 * properties of the ARTICULATION it uses (Track::drumKit; GPIF InstrumentSet), not of the note.
 *
 * POSITION. The GPIF StaffLine counts from the top line of the staff (0 = the top line, +1 = half a staff space down, negative = above
 * the staff). The position of StaffPosition.h counts from the bottom line (8 = the top line), so position = 8 - staffLine
 * (a snare, StaffLine 3, is on 5: the third space; a kick, 7, is on 1: the first space; a closed hi-hat, -1, is on 9: above the staff).
 * Positions are clamped like those of a pitch.
 */

/** The articulation the note names, or nullptr (a note of another track, or a number the kit does not have). */
const DrumArticulation* percussionArticulation(const Track& track, const Note& note) noexcept;

/** Position of a drum note on the staff, clamped to [kMinStaffPosition, kMaxStaffPosition]. */
int percussionPosition(const Track& track, const Note& note) noexcept;

/**
 * The head of a drum note for a note value (`kind`). The articulation lists its heads as [black, half, whole] (GPIF order, the REVERSE
 * of NoteheadKind: Whole = 0, Half = 1, Black = 2), so the index is 2 - kind. A note whose articulation the kit does not have gets the
 * normal head of the note value. Never Unset.
 */
DrumNotehead percussionNotehead(const Track& track, const Note& note, NoteheadKind kind) noexcept;

/** The GPIF StaffLine of the drum with the General MIDI number `midi`, when the kit does not say (a small table); 3 (the snare) if unknown. */
int generalMidiStaffLine(int midi) noexcept;

/**
 * The notation facts of one bar of a drum staff: the positions, the stem direction and the sides of the heads of every beat.
 * No accidentals, no key (keyAccidentalCount 0, hasPrevious false: a percussion staff has no clef or key change). Voices and stems
 * follow the rules of the pitched staves (voiceStemDirections, stemDirectionFor, noteheadSides). Total; no throw.
 */
StaffBar analyzePercussionBar(const Track& track, const Bar& bar);

} // namespace tss::core
