// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// Phase 6c: where the notes of a drum kit sit on the staff and which heads they get (notation/PercussionStaff.h).

#include "core/layout/SmuflMetrics.h"
#include "core/model/ScoreModel.h"
#include "core/notation/PercussionStaff.h"

#include <catch2/catch_test_macros.hpp>

#include <array>

using namespace tss::core;

namespace
{

DrumArticulation articulation(int staffLine, std::array<DrumNotehead, 3> heads, int midi)
{
    DrumArticulation a;
    a.elementType = "drum";
    a.staffLine = staffLine;
    a.noteheads = heads;
    a.outputMidi = midi;
    return a;
}

constexpr std::array<DrumNotehead, 3> kNormalHeads{DrumNotehead::Black, DrumNotehead::Half, DrumNotehead::Whole};

Track kitTrack()
{
    Track track;
    track.instrument = InstrumentKind::Drums;
    track.staves.emplace_back();
    track.drumKit = {articulation(3, kNormalHeads, 38),                                                       // 0 snare
                     articulation(-1, {DrumNotehead::XBlack, DrumNotehead::XHalf, DrumNotehead::XWhole}, 42), // 1 closed hi-hat
                     articulation(7, kNormalHeads, 36),                                                       // 2 kick
                     articulation(9, {DrumNotehead::XBlack, DrumNotehead::XBlack, DrumNotehead::XBlack}, 44), // 3 pedal hi-hat
                     articulation(-2, {DrumNotehead::HeavyX, DrumNotehead::HeavyX, DrumNotehead::HeavyX}, 49), // 4 crash
                     articulation(-3, {DrumNotehead::HeavyXHat, DrumNotehead::HeavyXHat, DrumNotehead::HeavyXHat}, 52), // 5 china
                     articulation(0, {DrumNotehead::XBlack, DrumNotehead::DiamondWhite, DrumNotehead::HeavyX}, 51)}; // 6 distinct heads
    for (const DrumArticulation& a : track.drumKit)
        track.articulationMidi.push_back(a.outputMidi);
    return track;
}

Note noteOf(const Track& track, int articulationIndex)
{
    Note note;
    note.articulation = articulationIndex;
    if (articulationIndex >= 0 && static_cast<std::size_t>(articulationIndex) < track.drumKit.size())
        note.midiPitch = track.drumKit[static_cast<std::size_t>(articulationIndex)].outputMidi;
    return note;
}

Beat beatOf(Rational start, std::vector<Note> notes)
{
    Beat beat;
    beat.start = start;
    beat.noteValue = Rational(1, 4);
    beat.duration = Rational(1, 4);
    beat.isRest = notes.empty();
    beat.notes = std::move(notes);
    return beat;
}

} // namespace

TEST_CASE("percussionPosition is 8 - StaffLine, clamped", "[percussion]")
{
    const Track track = kitTrack();
    CHECK(percussionPosition(track, noteOf(track, 0)) == 5);   // the snare: the third space
    CHECK(percussionPosition(track, noteOf(track, 1)) == 9);   // the closed hi-hat: the space above the staff
    CHECK(percussionPosition(track, noteOf(track, 2)) == 1);   // the kick: the first space
    CHECK(percussionPosition(track, noteOf(track, 3)) == -1);  // the pedal hi-hat: the space below
    CHECK(percussionPosition(track, noteOf(track, 4)) == 10);  // the crash: the first ledger line above
    CHECK(percussionPosition(track, noteOf(track, 6)) == kTopLinePosition); // StaffLine 0: the top line

    // Whatever the file says, the position stays inside the limits of the staff.
    Track extreme = kitTrack();
    extreme.drumKit.push_back(articulation(-1000, kNormalHeads, 1));
    extreme.drumKit.push_back(articulation(1000, kNormalHeads, 2));
    CHECK(percussionPosition(extreme, noteOf(extreme, 7)) == kMaxStaffPosition);
    CHECK(percussionPosition(extreme, noteOf(extreme, 8)) == kMinStaffPosition);
}

TEST_CASE("percussionPosition: a note whose articulation the kit does not have uses the General MIDI table", "[percussion]")
{
    Track track = kitTrack();
    Note unknown;
    unknown.articulation = 999;
    unknown.midiPitch = 36; // a kick
    CHECK(percussionPosition(track, unknown) == 1);
    unknown.midiPitch = 42; // a closed hi-hat
    CHECK(percussionPosition(track, unknown) == 9);
    unknown.midiPitch = 38;
    CHECK(percussionPosition(track, unknown) == 5);
    unknown.midiPitch = 120; // not in the table: the snare line
    CHECK(percussionPosition(track, unknown) == 5);
    unknown.articulation = -3;
    CHECK(percussionPosition(track, unknown) == 5);

    // A track without a kit at all (the notes of a file that lists no instrument set).
    Track bare;
    bare.instrument = InstrumentKind::Drums;
    Note kick;
    kick.midiPitch = 36;
    CHECK(percussionPosition(bare, kick) == 1);
    CHECK(generalMidiStaffLine(51) == 0);
    CHECK(generalMidiStaffLine(49) == -2);
}

TEST_CASE("percussionNotehead indexes the heads of the articulation [black, half, whole] by 2 - NoteheadKind", "[percussion]")
{
    const Track track = kitTrack();
    const Note distinct = noteOf(track, 6); // heads: XBlack, DiamondWhite, HeavyX
    CHECK(percussionNotehead(track, distinct, NoteheadKind::Black) == DrumNotehead::XBlack);
    CHECK(percussionNotehead(track, distinct, NoteheadKind::Half) == DrumNotehead::DiamondWhite);
    CHECK(percussionNotehead(track, distinct, NoteheadKind::Whole) == DrumNotehead::HeavyX);

    const Note snare = noteOf(track, 0);
    CHECK(percussionNotehead(track, snare, NoteheadKind::Black) == DrumNotehead::Black);
    CHECK(percussionNotehead(track, snare, NoteheadKind::Half) == DrumNotehead::Half);
    CHECK(percussionNotehead(track, snare, NoteheadKind::Whole) == DrumNotehead::Whole);

    // No such articulation, or an unset head: the normal head of the note value; never Unset.
    Note unknown;
    unknown.articulation = 50;
    CHECK(percussionNotehead(track, unknown, NoteheadKind::Black) == DrumNotehead::Black);
    CHECK(percussionNotehead(track, unknown, NoteheadKind::Half) == DrumNotehead::Half);
    CHECK(percussionNotehead(track, unknown, NoteheadKind::Whole) == DrumNotehead::Whole);
    Track unset = kitTrack();
    unset.drumKit[0].noteheads = {DrumNotehead::Unset, DrumNotehead::Unset, DrumNotehead::Unset};
    CHECK(percussionNotehead(unset, noteOf(unset, 0), NoteheadKind::Half) == DrumNotehead::Half);
}

TEST_CASE("the table of drum noteheads is indexed by DrumNotehead", "[percussion][smufl]")
{
    using smufl::kDrumNoteheads;
    CHECK(kDrumNoteheads[static_cast<std::size_t>(DrumNotehead::Black)].codepoint == smufl::kNoteheadBlack);
    CHECK(kDrumNoteheads[static_cast<std::size_t>(DrumNotehead::Half)].codepoint == smufl::kNoteheadHalf);
    CHECK(kDrumNoteheads[static_cast<std::size_t>(DrumNotehead::Whole)].codepoint == smufl::kNoteheadWhole);
    CHECK(kDrumNoteheads[static_cast<std::size_t>(DrumNotehead::XBlack)].codepoint == smufl::kNoteheadXBlack);
    CHECK(kDrumNoteheads[static_cast<std::size_t>(DrumNotehead::CircleX)].codepoint == smufl::kNoteheadCircleX);
    CHECK(kDrumNoteheads[static_cast<std::size_t>(DrumNotehead::CircleSlash)].codepoint == smufl::kNoteheadCircleSlash);
    CHECK(kDrumNoteheads[static_cast<std::size_t>(DrumNotehead::HeavyX)].codepoint == smufl::kNoteheadHeavyX);
    CHECK(kDrumNoteheads[static_cast<std::size_t>(DrumNotehead::HeavyXHat)].codepoint == smufl::kNoteheadHeavyXHat);
    CHECK(kDrumNoteheads[static_cast<std::size_t>(DrumNotehead::DiamondWhite)].codepoint == smufl::kNoteheadDiamondWhite);
    CHECK(kDrumNoteheads[static_cast<std::size_t>(DrumNotehead::TriangleUpBlack)].codepoint == smufl::kNoteheadTriangleUpBlack);
    CHECK(kDrumNoteheads[static_cast<std::size_t>(DrumNotehead::SlashedBlack2)].codepoint == smufl::kNoteheadSlashedBlack2);
    CHECK(kDrumNoteheads[static_cast<std::size_t>(DrumNotehead::Null)].codepoint == smufl::kNoteheadNull);
    // The first of the three of a family is the one with a stem anchor; the whole heads have none.
    CHECK(kDrumNoteheads[static_cast<std::size_t>(DrumNotehead::XWhole)].stemUpX == 0.0f);
    CHECK(kDrumNoteheads[static_cast<std::size_t>(DrumNotehead::XBlack)].stemUpX > 0.0f);
    // Every head has a width: it is what the layout spaces by.
    for (const auto& metrics : kDrumNoteheads)
        CHECK(metrics.box.width() > 0.9f);
}

TEST_CASE("analyzePercussionBar: positions, ledger lines, no accidentals, no key", "[percussion]")
{
    const Track track = kitTrack();
    Bar bar;
    Voice voice;
    voice.beats.push_back(beatOf(Rational(0, 4), {noteOf(track, 1), noteOf(track, 2)})); // hi-hat 9 + kick 1
    voice.beats.push_back(beatOf(Rational(1, 4), {noteOf(track, 4)}));                   // crash: 10, one ledger line above
    voice.beats.push_back(beatOf(Rational(2, 4), {noteOf(track, 5)}));                   // china: 11, one ledger line above
    voice.beats.push_back(beatOf(Rational(3, 4), {}));                                   // a rest
    bar.voices.push_back(voice);

    const StaffBar analysis = analyzePercussionBar(track, bar);
    CHECK(analysis.keyAccidentalCount == 0);
    CHECK_FALSE(analysis.hasPrevious);
    CHECK_FALSE(analysis.clefChanged());
    CHECK_FALSE(analysis.keyChanged());
    CHECK_FALSE(analysis.multiVoice);
    REQUIRE(analysis.voices.size() == 1);
    REQUIRE(analysis.voices[0].size() == 4);

    const StaffBeat& chord = analysis.voices[0][0];
    REQUIRE(chord.notes.size() == 2);
    CHECK(chord.notes[0].position == 9);
    CHECK(chord.notes[1].position == 1);
    CHECK(chord.highestPosition == 9);
    CHECK(chord.lowestPosition == 1);
    CHECK(chord.ledger == LedgerLines{0, 0});
    for (const StaffNote& note : chord.notes)
        CHECK(note.accidental == AccidentalKind::None);
    CHECK(chord.stem == StemDirection::Down); // the farthest note from the middle line is the hi-hat, above it

    CHECK(analysis.voices[0][1].notes[0].position == 10);
    CHECK(analysis.voices[0][1].ledger == LedgerLines{1, 0});
    CHECK(analysis.voices[0][2].notes[0].position == 11);
    CHECK(analysis.voices[0][2].ledger == LedgerLines{1, 0});
    CHECK(analysis.voices[0][3].notes.empty());
}

TEST_CASE("analyzePercussionBar: two voices have their stems up and down; a second apart is displaced", "[percussion]")
{
    const Track track = kitTrack();
    Bar bar;
    Voice upper;
    Voice lower;
    // The closed hi-hat (9) and the crash (10) are a second apart: they cannot share a side of the stem.
    upper.beats.push_back(beatOf(Rational(0, 4), {noteOf(track, 1), noteOf(track, 4)}));
    upper.beats.push_back(beatOf(Rational(1, 4), {noteOf(track, 1)}));
    lower.beats.push_back(beatOf(Rational(0, 4), {noteOf(track, 2)}));
    lower.beats.push_back(beatOf(Rational(1, 4), {}));
    bar.voices.push_back(upper);
    bar.voices.push_back(lower);

    const StaffBar analysis = analyzePercussionBar(track, bar);
    CHECK(analysis.multiVoice);
    REQUIRE(analysis.voices.size() == 2);
    for (const StaffBeat& beat : analysis.voices[0])
        CHECK(beat.stem == StemDirection::Up);
    for (const StaffBeat& beat : analysis.voices[1])
        CHECK(beat.stem == StemDirection::Down); // (the rest too)

    const StaffBeat& chord = analysis.voices[0][0];
    REQUIRE(chord.notes.size() == 2);
    CHECK(chord.notes[0].position == 9);
    CHECK(chord.notes[1].position == 10);
    // An up stem: the lower note is on the normal side (left), the one above it is flipped to the right.
    CHECK(chord.notes[0].side == NoteheadSide::Normal);
    CHECK(chord.notes[1].side == NoteheadSide::Flipped);
}

TEST_CASE("analyzePercussionBar: an empty or odd bar does not throw", "[percussion]")
{
    const Track track = kitTrack();
    Bar empty;
    const StaffBar none = analyzePercussionBar(track, empty);
    CHECK(none.voices.empty());

    Bar odd;
    odd.voices.resize(5); // empty voices
    odd.voices[2].beats.push_back(beatOf(Rational(0, 4), {noteOf(track, 0), noteOf(track, 0), noteOf(track, 0)}));
    const StaffBar analysis = analyzePercussionBar(track, odd);
    REQUIRE(analysis.voices.size() == 5);
    REQUIRE(analysis.voices[2][0].notes.size() == 3);
}
