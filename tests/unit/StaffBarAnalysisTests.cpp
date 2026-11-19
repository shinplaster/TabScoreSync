// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "TestSupport.h"

#include "core/notation/KeySignatures.h"
#include "core/notation/StaffBarAnalysis.h"

#include <catch2/catch_test_macros.hpp>

#include <vector>

using namespace tss::core;

namespace
{

constexpr int C = 0, D = 1, E = 2, F = 3, G = 4, A = 5, B = 6;

Note noteAt(SpelledPitch pitch, TieState tie = TieState::None)
{
    Note n;
    n.writtenPitch = pitch;
    n.midiPitch = 60;
    n.tie = tie;
    return n;
}

Beat beatAt(Rational start, std::vector<Note> notes, GraceType grace = GraceType::None)
{
    Beat b;
    b.start = start;
    b.duration = Rational(1, 4);
    b.noteValue = Rational(1, 4);
    b.grace = grace;
    b.isRest = notes.empty();
    b.notes = std::move(notes);
    return b;
}

Track plainGuitar()
{
    Track t;
    t.tuningMidi = {64, 59, 55, 50, 45, 40};
    t.transposeOctave = -1;
    return t;
}

constexpr SpelledPitch Fs4{F, 1, 4};
constexpr SpelledPitch Fn4{F, 0, 4};

} // namespace

TEST_CASE("positions, accidentals and notehead sides of a chord with a second", "[staff][bar]")
{
    Bar bar;
    bar.clef = Clef::G2;
    bar.voices.resize(1);
    bar.voices[0].beats.push_back(
        beatAt(Rational(0), {noteAt({E, 0, 4}), noteAt({F, 0, 4}), noteAt({G, 1, 4})}));
    const StaffBar analysis = analyzeStaffBar(plainGuitar(), bar, KeySignature{});
    REQUIRE(analysis.voices.size() == 1);
    REQUIRE(analysis.voices[0].size() == 1);
    const StaffBeat& beat = analysis.voices[0][0];
    REQUIRE(beat.notes.size() == 3);
    CHECK(beat.notes[0].position == 0);
    CHECK(beat.notes[1].position == 1);
    CHECK(beat.notes[2].position == 2);
    CHECK(beat.notes[0].accidental == AccidentalKind::None);
    CHECK(beat.notes[1].accidental == AccidentalKind::None);
    CHECK(beat.notes[2].accidental == AccidentalKind::Sharp);
    CHECK(beat.stem == StemDirection::Up); // the whole chord is below the middle line
    CHECK(beat.notes[0].side == NoteheadSide::Normal);
    CHECK(beat.notes[1].side == NoteheadSide::Flipped);
    CHECK(beat.notes[2].side == NoteheadSide::Normal);
    CHECK(beat.lowestPosition == 0);
    CHECK(beat.highestPosition == 2);
    CHECK(beat.ledger == LedgerLines{0, 0});
    CHECK_FALSE(analysis.multiVoice);
}

TEST_CASE("ledger lines of a chord and the clef of the bar", "[staff][bar]")
{
    Bar bar;
    bar.clef = Clef::F4;
    bar.voices.resize(1);
    // Bass staff: middle C is one ledger line above, E1 is two below (E2 = -2, E1 = -9... clamped by the pitch).
    bar.voices[0].beats.push_back(beatAt(Rational(0), {noteAt({C, 0, 4}), noteAt({C, 0, 2})}));
    const StaffBar analysis = analyzeStaffBar(plainGuitar(), bar, KeySignature{});
    CHECK(analysis.clef == Clef::F4);
    const StaffBeat& beat = analysis.voices[0][0];
    CHECK(beat.notes[0].position == 10);
    CHECK(beat.notes[1].position == -4);
    CHECK(beat.ledger == LedgerLines{1, 2});

    bar.clef = Clef::Neutral;
    CHECK(analyzeStaffBar(plainGuitar(), bar, KeySignature{}).clef == Clef::G2);
}

TEST_CASE("accidentals are shared by the voices in time order", "[staff][bar]")
{
    Bar bar;
    bar.voices.resize(2);
    // Voice 1 plays F# on beat 1; voice 2 plays F# on beat 2: the second one needs no sign.
    bar.voices[0].beats.push_back(beatAt(Rational(0), {noteAt(Fs4)}));
    bar.voices[1].beats.push_back(beatAt(Rational(0), {}));
    bar.voices[1].beats.push_back(beatAt(Rational(1, 4), {noteAt(Fs4)}));
    StaffBar analysis = analyzeStaffBar(plainGuitar(), bar, KeySignature{});
    CHECK(analysis.voices[0][0].notes[0].accidental == AccidentalKind::Sharp);
    CHECK(analysis.voices[1][1].notes[0].accidental == AccidentalKind::None);
    CHECK(analysis.multiVoice);

    // The other way round: the second voice sounds first (earlier in time), so the first voice's later note is quiet.
    Bar swapped;
    swapped.voices.resize(2);
    swapped.voices[0].beats.push_back(beatAt(Rational(0), {}));
    swapped.voices[0].beats.push_back(beatAt(Rational(1, 4), {noteAt(Fs4)}));
    swapped.voices[1].beats.push_back(beatAt(Rational(0), {noteAt(Fs4)}));
    analysis = analyzeStaffBar(plainGuitar(), swapped, KeySignature{});
    CHECK(analysis.voices[1][0].notes[0].accidental == AccidentalKind::Sharp);
    CHECK(analysis.voices[0][1].notes[0].accidental == AccidentalKind::None);

    // Same onset in both voices: the lower voice slot is decided first.
    Bar together;
    together.voices.resize(2);
    together.voices[0].beats.push_back(beatAt(Rational(0), {noteAt(Fs4)}));
    together.voices[1].beats.push_back(beatAt(Rational(0), {noteAt(Fs4)}));
    analysis = analyzeStaffBar(plainGuitar(), together, KeySignature{});
    CHECK(analysis.voices[0][0].notes[0].accidental == AccidentalKind::Sharp);
    CHECK(analysis.voices[1][0].notes[0].accidental == AccidentalKind::None);

    // A natural in one voice cancels the sharp of the other.
    Bar cancel;
    cancel.voices.resize(2);
    cancel.voices[0].beats.push_back(beatAt(Rational(0), {noteAt(Fs4)}));
    cancel.voices[1].beats.push_back(beatAt(Rational(0), {}));
    cancel.voices[1].beats.push_back(beatAt(Rational(1, 4), {noteAt(Fn4)}));
    analysis = analyzeStaffBar(plainGuitar(), cancel, KeySignature{});
    CHECK(analysis.voices[1][1].notes[0].accidental == AccidentalKind::Natural);
}

TEST_CASE("grace notes are decided before the beat they decorate", "[staff][bar]")
{
    Bar bar;
    bar.voices.resize(1);
    // The grace beat and the main beat start at the same position; the grace beat comes first in the voice.
    bar.voices[0].beats.push_back(beatAt(Rational(1, 4), {noteAt(Fs4)}, GraceType::BeforeBeat));
    bar.voices[0].beats.push_back(beatAt(Rational(1, 4), {noteAt(Fs4)}));
    const StaffBar analysis = analyzeStaffBar(plainGuitar(), bar, KeySignature{});
    CHECK(analysis.voices[0][0].notes[0].accidental == AccidentalKind::Sharp);
    CHECK(analysis.voices[0][1].notes[0].accidental == AccidentalKind::None);

    // A grace note in another voice slot at the same start still precedes the main note of the earlier slot.
    Bar two;
    two.voices.resize(2);
    two.voices[0].beats.push_back(beatAt(Rational(0), {noteAt(Fs4)}));
    two.voices[1].beats.push_back(beatAt(Rational(0), {noteAt(Fs4)}, GraceType::OnBeat));
    const StaffBar b = analyzeStaffBar(plainGuitar(), two, KeySignature{});
    CHECK(b.voices[1][0].notes[0].accidental == AccidentalKind::Sharp);
    CHECK(b.voices[0][0].notes[0].accidental == AccidentalKind::None);
}

TEST_CASE("the written key decides which notes need a sign", "[staff][bar]")
{
    Bar bar;
    bar.voices.resize(1);
    bar.voices[0].beats.push_back(beatAt(Rational(0), {noteAt(Fs4)}));
    bar.voices[0].beats.push_back(beatAt(Rational(1, 4), {noteAt(Fn4)}));
    bar.voices[0].beats.push_back(beatAt(Rational(1, 2), {noteAt(Fs4)}));
    const StaffBar analysis = analyzeStaffBar(plainGuitar(), bar, KeySignature{1, false});
    CHECK(analysis.keyAccidentalCount == 1);
    CHECK(analysis.voices[0][0].notes[0].accidental == AccidentalKind::None);
    CHECK(analysis.voices[0][1].notes[0].accidental == AccidentalKind::Natural);
    CHECK(analysis.voices[0][2].notes[0].accidental == AccidentalKind::Sharp);
    CHECK(analyzeStaffBar(plainGuitar(), bar, KeySignature{99, false}).keyAccidentalCount == 7);
}

TEST_CASE("the destination of a tie shows no accidental", "[staff][bar]")
{
    Bar bar;
    bar.voices.resize(1);
    bar.voices[0].beats.push_back(beatAt(Rational(0), {noteAt(Fs4, TieState::Origin)}));
    bar.voices[0].beats.push_back(beatAt(Rational(1, 4), {noteAt(Fs4, TieState::Both)}));
    bar.voices[0].beats.push_back(beatAt(Rational(1, 2), {noteAt(Fs4, TieState::Destination)}));
    const StaffBar analysis = analyzeStaffBar(plainGuitar(), bar, KeySignature{});
    CHECK(analysis.voices[0][0].notes[0].accidental == AccidentalKind::Sharp);
    CHECK(analysis.voices[0][1].notes[0].accidental == AccidentalKind::None);
    CHECK(analysis.voices[0][2].notes[0].accidental == AccidentalKind::None);

    // A tie that comes over the barline: nothing is shown on it, and the following untied note needs no sign either.
    Bar next;
    next.voices.resize(1);
    next.voices[0].beats.push_back(beatAt(Rational(0), {noteAt(Fs4, TieState::Destination)}));
    next.voices[0].beats.push_back(beatAt(Rational(1, 4), {noteAt(Fs4)}));
    const StaffBar b = analyzeStaffBar(plainGuitar(), next, KeySignature{});
    CHECK(b.voices[0][0].notes[0].accidental == AccidentalKind::None);
    CHECK(b.voices[0][1].notes[0].accidental == AccidentalKind::None);
}

TEST_CASE("in a multi-voice bar the voice decides the stem direction", "[staff][bar]")
{
    Bar bar;
    bar.voices.resize(3);
    // Voice 1 sits low (a single voice would give an up stem... it is forced up anyway), voice 2 sits high (forced
    // down), voice 3 high again (up).
    bar.voices[0].beats.push_back(beatAt(Rational(0), {noteAt({C, 0, 4})}));
    bar.voices[1].beats.push_back(beatAt(Rational(0), {noteAt({C, 0, 6})}));
    bar.voices[2].beats.push_back(beatAt(Rational(0), {noteAt({C, 0, 6})}));
    bar.voices[1].beats.push_back(beatAt(Rational(1, 4), {})); // a rest
    const StaffBar analysis = analyzeStaffBar(plainGuitar(), bar, KeySignature{});
    CHECK(analysis.multiVoice);
    CHECK(analysis.voices[0][0].stem == StemDirection::Up);
    CHECK(analysis.voices[1][0].stem == StemDirection::Down);
    CHECK(analysis.voices[2][0].stem == StemDirection::Up);
    CHECK(analysis.voices[1][1].stem == StemDirection::Down); // rests carry the direction for their offset
    CHECK(analysis.voices[1][1].notes.empty());

    // The same low note alone in a bar: single-voice rule (up for low notes, down for high ones).
    Bar single;
    single.voices.resize(1);
    single.voices[0].beats.push_back(beatAt(Rational(0), {noteAt({C, 0, 6})}));
    CHECK(analyzeStaffBar(plainGuitar(), single, KeySignature{}).voices[0][0].stem == StemDirection::Down);
    single.voices[0].beats[0] = beatAt(Rational(0), {noteAt({C, 0, 4})});
    CHECK(analyzeStaffBar(plainGuitar(), single, KeySignature{}).voices[0][0].stem == StemDirection::Up);
}

TEST_CASE("notes without a written pitch are spelled from the fret", "[staff][bar]")
{
    Track track = plainGuitar();
    Bar bar;
    bar.voices.resize(1);
    Note open;
    open.string = 3; // G string
    open.fret = 0;
    open.midiPitch = 55;
    Note second = open;
    second.fret = 1; // G#/Ab
    bar.voices[0].beats.push_back(beatAt(Rational(0), {open}));
    bar.voices[0].beats.push_back(beatAt(Rational(1, 4), {second}));
    const StaffBar sharpKey = analyzeStaffBar(track, bar, KeySignature{0});
    CHECK(sharpKey.voices[0][0].notes[0].pitch == SpelledPitch{G, 0, 4}); // an octave above the sound
    CHECK(sharpKey.voices[0][0].notes[0].position == 2);
    CHECK(sharpKey.voices[0][1].notes[0].pitch == SpelledPitch{G, 1, 4});
    CHECK(sharpKey.voices[0][1].notes[0].accidental == AccidentalKind::Sharp);
    const StaffBar flatKey = analyzeStaffBar(track, bar, KeySignature{-4});
    CHECK(flatKey.voices[0][1].notes[0].pitch == SpelledPitch{A, -1, 4});
    CHECK(flatKey.voices[0][1].notes[0].accidental == AccidentalKind::None); // Ab is in the key
}

TEST_CASE("an empty bar and an empty voice slot are handled", "[staff][bar]")
{
    Bar bar;
    const StaffBar empty = analyzeStaffBar(plainGuitar(), bar, KeySignature{});
    CHECK(empty.voices.empty());
    CHECK_FALSE(empty.multiVoice);
    bar.voices.resize(2);
    bar.voices[1].beats.push_back(beatAt(Rational(0), {noteAt(Fs4)}));
    const StaffBar b = analyzeStaffBar(plainGuitar(), bar, KeySignature{});
    REQUIRE(b.voices.size() == 2);
    CHECK(b.voices[0].empty());
    CHECK(b.voices[1][0].notes[0].accidental == AccidentalKind::Sharp);
    CHECK_FALSE(b.multiVoice); // only one active voice: the normal rules apply even if it is slot 2
}

namespace
{

/** Analysis of one bar (0-based) of the first track of the staff fixture, with the key of its master bar. */
StaffBar analyzeFixtureBar(const ScoreModel& score, std::size_t bar, std::size_t track = 0)
{
    const Track& t = score.tracks.at(track);
    return analyzeStaffBar(t, t.staves.at(0).bars.at(bar), writtenKey(score.masterBars.at(bar).keySig, t));
}

std::vector<AccidentalKind> accidentalsOf(const StaffBar& bar, std::size_t voice = 0)
{
    std::vector<AccidentalKind> out;
    for (const auto& beat : bar.voices.at(voice))
        for (const auto& note : beat.notes)
            out.push_back(note.accidental);
    return out;
}

constexpr AccidentalKind None = AccidentalKind::None;
constexpr AccidentalKind Sharp = AccidentalKind::Sharp;
constexpr AccidentalKind Natural = AccidentalKind::Natural;

} // namespace

TEST_CASE("the accidentals of the staff fixture (Guitar Pro 8 bars 9-13)", "[staff][bar][fixture]")
{
    const auto r = tss::test::loadFixture("staff");
    REQUIRE(r.ok());
    const ScoreModel& score = *r.score;

    // Bar 9: a chromatic run C5 C#5 D5 D#5 E5 F5 F#5 G5.
    CHECK(accidentalsOf(analyzeFixtureBar(score, 8)) ==
          std::vector<AccidentalKind>{None, Sharp, None, Sharp, None, None, Sharp, None});
    // Bar 10: F# F# F F#: the repeat is quiet, the natural and the sharp after it are shown.
    CHECK(accidentalsOf(analyzeFixtureBar(score, 9)) == std::vector<AccidentalKind>{Sharp, None, Natural, Sharp});
    // Bar 11: F#5 F#6 F#6 F#5: another octave needs its own sign.
    CHECK(accidentalsOf(analyzeFixtureBar(score, 10)) == std::vector<AccidentalKind>{Sharp, Sharp, None, None});
    // Bar 12 ends with a tie origin; bar 13 starts with its destination (no sign), then a note of its own.
    CHECK(accidentalsOf(analyzeFixtureBar(score, 11)) == std::vector<AccidentalKind>{None, None, None, Sharp});
    CHECK(accidentalsOf(analyzeFixtureBar(score, 12)) ==
          std::vector<AccidentalKind>{None, None, None, Natural}); // F#5(tie) F#5 E5 F5: the tie sets the state

    // Bar 1 has three ledger lines below (E3 on a treble staff) and no accidentals.
    const StaffBar first = analyzeFixtureBar(score, 0);
    CHECK(first.voices[0][0].notes[0].position == -7);
    CHECK(first.voices[0][0].ledger == LedgerLines{0, 3});
    CHECK(accidentalsOf(first) == std::vector<AccidentalKind>(8, None));
    // The bass staff of bar 1 starts on E2 (written), which is on the first ledger line below the bass clef staff.
    const StaffBar bass = analyzeFixtureBar(score, 0, 1);
    CHECK(bass.clef == Clef::F4);
    CHECK(bass.voices[0][0].notes[0].position == -2);
    CHECK(bass.voices[0][0].ledger == LedgerLines{0, 1});
}

TEST_CASE("a chord of the staff fixture (bar 28) and its two voices (bar 36)", "[staff][bar][fixture]")
{
    const auto r = tss::test::loadFixture("staff");
    REQUIRE(r.ok());
    const ScoreModel& score = *r.score;

    const StaffBar chords = analyzeFixtureBar(score, 27);
    // G4 A4 C5: a second at the bottom, stem up (the chord is below the middle line on average): A is flipped.
    const StaffBeat& second = chords.voices[0][1];
    REQUIRE(second.notes.size() == 3);
    CHECK(second.notes[0].position == 2);
    CHECK(second.notes[1].position == 3);
    CHECK(second.notes[2].position == 5);
    CHECK(second.stem == StemDirection::Up);
    CHECK(second.notes[0].side == NoteheadSide::Normal);
    CHECK(second.notes[1].side == NoteheadSide::Flipped);
    CHECK(second.notes[2].side == NoteheadSide::Normal);

    // F#4 A#4 C#5 E5: three signs, all in one chord.
    const StaffBeat& sharps = chords.voices[0][2];
    REQUIRE(sharps.notes.size() == 4);
    CHECK(sharps.notes[0].accidental == AccidentalKind::Sharp);
    CHECK(sharps.notes[1].accidental == AccidentalKind::Sharp);
    CHECK(sharps.notes[2].accidental == AccidentalKind::Sharp);
    CHECK(sharps.notes[3].accidental == AccidentalKind::None);
    std::vector<AccidentalItem> items;
    for (const auto& n : sharps.notes)
        if (n.accidental != AccidentalKind::None)
            items.push_back({n.position, n.accidental});
    const auto placed = placeAccidentals(items);
    CHECK(placed[0].column != placed[1].column); // F# and A# are a third apart
    CHECK(placed[1].column != placed[2].column);

    // Bar 36: two voices; both play G4 on the third beat.
    const StaffBar voices = analyzeFixtureBar(score, 35);
    CHECK(voices.multiVoice);
    REQUIRE(voices.voices.size() == 2);
    CHECK(voices.voices[0][2].notes[0].position == 2);
    CHECK(voices.voices[1][1].notes[0].position == 2);
    CHECK(voices.voices[0][2].stem == StemDirection::Up);
    CHECK(voices.voices[1][1].stem == StemDirection::Down);
    const std::vector<int> upper{voices.voices[0][2].notes[0].position};
    const std::vector<int> lower{voices.voices[1][1].notes[0].position};
    CHECK(voiceOverlap(upper, NoteheadKind::Black, lower, NoteheadKind::Black) == VoiceOverlap::SharedNotehead);
    // The rest of the second voice (first beat) is moved down.
    CHECK(voices.voices[1][0].notes.empty());
    CHECK(restBaselinePosition(1, voices.voices[1][0].stem, voices.multiVoice) == 2);

    // Single-voice bars are not multi-voice; a bar with an empty second voice slot is not either.
    CHECK_FALSE(analyzeFixtureBar(score, 0).multiVoice);
    CHECK_FALSE(analyzeFixtureBar(score, 27).multiVoice);
}

TEST_CASE("a bar knows what was in force before it", "[staff][bar]")
{
    Bar bar;
    bar.clef = Clef::F4;
    bar.voices.resize(1);
    bar.voices[0].beats.push_back(beatAt(Rational(0), {noteAt(Fs4)}));

    // Without the bar before: nothing changed (the first bar of a score has no change to show).
    const StaffBar first = analyzeStaffBar(plainGuitar(), bar, KeySignature{2, false});
    CHECK_FALSE(first.hasPrevious);
    CHECK_FALSE(first.keyChanged());
    CHECK_FALSE(first.clefChanged());

    const StaffBar changed =
        analyzeStaffBar(plainGuitar(), bar, KeySignature{2, false}, StaffBarPrevious{KeySignature{-1, false}, Clef::G2});
    CHECK(changed.hasPrevious);
    CHECK(changed.keyChanged());
    CHECK(changed.clefChanged());
    CHECK(changed.previousKeyAccidentalCount == -1);
    CHECK(changed.previousClef == Clef::G2);

    // The same key and the same clef (a Neutral clef counts as the treble clef): no change.
    bar.clef = Clef::Neutral;
    const StaffBar same =
        analyzeStaffBar(plainGuitar(), bar, KeySignature{2, false}, StaffBarPrevious{KeySignature{2, true}, Clef::G2});
    CHECK(same.hasPrevious);
    CHECK_FALSE(same.keyChanged());
    CHECK_FALSE(same.clefChanged());
}
