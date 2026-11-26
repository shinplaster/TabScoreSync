// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// Parser tests against the Guitar Pro 8 fixtures in tests/fixtures. The expected values come from
// the intended content of the fixtures (alphaTex source gen.mjs and its README), cross-checked
// with the GPIF the files really contain; they are not copies of the parser output.

#include "FixtureExpectations.h"
#include "TestSupport.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <vector>

using namespace tss::test;
using Catch::Approx;

namespace
{

const ScoreModel& modelOf(const LoadResult& result)
{
    REQUIRE(result.ok());
    REQUIRE(result.error == LoadError::None);
    return *result.score;
}

void checkBeat(const Beat& beat, Rational start, Rational duration)
{
    CHECK(beat.start == start);
    CHECK(beat.duration == duration);
}

void checkNote(const Note& note, int string, int fret, int midi)
{
    CHECK(note.string == string);
    CHECK(note.fret == fret);
    CHECK(note.midiPitch == midi);
}

/** The only note of a beat (fails when there is not exactly one). */
const Note& soleNote(const Beat& beat)
{
    REQUIRE(beat.notes.size() == 1);
    REQUIRE_FALSE(beat.isRest);
    return beat.notes.front();
}

bool hasNote(const Beat& beat, int articulation, int midi)
{
    return std::any_of(beat.notes.begin(), beat.notes.end(),
                       [&](const Note& n) { return n.articulation == articulation && n.midiPitch == midi; });
}

const char* const kAllFixtures[] = {"simple_44",  "rhythm",     "repeats", "alternate_endings", "ds_al_coda",
                                    "dc_al_fine", "multitrack", "tempo",   "techniques"};

const std::vector<int> kStandardTuningHighFirst = {64, 59, 55, 50, 45, 40};

/** Common checks of the single-guitar-track fixtures. */
void checkGuitarTrack(const ScoreModel& score, const std::string& title, std::size_t barCount)
{
    CHECK(score.metadata.title == title);
    REQUIRE(score.tracks.size() == 1);
    const auto& track = score.tracks[0];
    CHECK(track.name == "Guitar");
    CHECK(track.instrument == InstrumentKind::Guitar);
    CHECK(track.tuningMidi == kStandardTuningHighFirst);
    CHECK(track.capo == 0);
    REQUIRE(track.staves.size() == 1);
    CHECK(track.staves[0].bars.size() == barCount);
    REQUIRE(score.masterBars.size() == barCount);
}

/** Bar n of the repeat/jump fixtures holds one whole note at fret n of string 3 (midi 55 + n). */
void checkNumberedWholeNoteBars(const ScoreModel& score)
{
    for (std::size_t bar = 0; bar < score.masterBars.size(); ++bar)
    {
        const auto& voice = voiceOf(score, 0, bar);
        REQUIRE(voice.beats.size() == 1);
        checkBeat(voice.beats[0], Rational(0), Rational(1));
        const int n = static_cast<int>(bar) + 1;
        checkNote(soleNote(voice.beats[0]), 3, n, 55 + n);
        CHECK(score.masterBars[bar].timeSig.numerator == 4);
        CHECK(score.masterBars[bar].timeSig.denominator == 4);
        CHECK(score.masterBars[bar].duration() == Rational(1));
    }
}

} // namespace

TEST_CASE("simple_44.gp: bars, rests and chords", "[gpif][fixture]")
{
    const auto result = loadFixture("simple_44");
    const auto& score = modelOf(result);
    CHECK(result.warnings.empty());
    checkGuitarTrack(score, "simple_44", 8);

    for (const auto& mb : score.masterBars)
    {
        CHECK(mb.timeSig.numerator == 4);
        CHECK(mb.timeSig.denominator == 4);
        CHECK(mb.keySig.accidentalCount == 0);
        CHECK_FALSE(mb.keySig.minor);
        CHECK_FALSE(mb.repeatStart);
        CHECK(mb.repeatEndCount == 0);
        CHECK(mb.alternateEndingsMask == 0);
        CHECK(mb.targets.empty());
        CHECK(mb.jumps.empty());
        CHECK_FALSE(mb.section.has_value());
        CHECK(mb.tripletFeel == TripletFeel::None);
        CHECK(mb.beamGroups.empty());
    }

    // Bar 1: quarter notes on open string 3 up to fret 5.
    {
        const int frets[] = {0, 2, 4, 5};
        const int midis[] = {55, 57, 59, 60};
        const auto& voice = voiceOf(score, 0, 0);
        REQUIRE(voice.beats.size() == 4);
        for (std::size_t i = 0; i < 4; ++i)
        {
            checkBeat(voice.beats[i], Rational(static_cast<std::int64_t>(i), 4), Rational(1, 4));
            checkNote(soleNote(voice.beats[i]), 3, frets[i], midis[i]);
        }
    }
    // Bar 2: eight eighth notes.
    {
        const int frets[] = {5, 4, 2, 0, 2, 4, 5, 4};
        const auto& voice = voiceOf(score, 0, 1);
        REQUIRE(voice.beats.size() == 8);
        for (std::size_t i = 0; i < 8; ++i)
        {
            checkBeat(voice.beats[i], Rational(static_cast<std::int64_t>(i), 8), Rational(1, 8));
            checkNote(soleNote(voice.beats[i]), 3, frets[i], 55 + frets[i]);
        }
    }
    // Bar 3: two notes on string 2, a quarter rest, one more note.
    {
        const auto& voice = voiceOf(score, 0, 2);
        REQUIRE(voice.beats.size() == 4);
        checkNote(soleNote(voice.beats[0]), 2, 3, 62);
        checkNote(soleNote(voice.beats[1]), 2, 5, 64);
        CHECK(voice.beats[2].isRest);
        CHECK(voice.beats[2].notes.empty());
        checkBeat(voice.beats[2], Rational(1, 2), Rational(1, 4));
        checkNote(soleNote(voice.beats[3]), 2, 5, 64);
        checkBeat(voice.beats[3], Rational(3, 4), Rational(1, 4));
    }
    // Bar 4: two notes on string 1 and a half rest.
    {
        const auto& voice = voiceOf(score, 0, 3);
        REQUIRE(voice.beats.size() == 3);
        checkNote(soleNote(voice.beats[0]), 1, 0, 64);
        checkNote(soleNote(voice.beats[1]), 1, 2, 66);
        CHECK(voice.beats[2].isRest);
        checkBeat(voice.beats[2], Rational(1, 2), Rational(1, 2));
    }
    // Bar 5: a three-note chord (open strings 3, 2, 1), then three single notes.
    {
        const auto& voice = voiceOf(score, 0, 4);
        REQUIRE(voice.beats.size() == 4);
        const auto& chord = voice.beats[0];
        REQUIRE(chord.notes.size() == 3);
        CHECK_FALSE(chord.isRest);
        checkNote(chord.notes[0], 3, 0, 55);
        checkNote(chord.notes[1], 2, 0, 59);
        checkNote(chord.notes[2], 1, 0, 64);
        checkNote(soleNote(voice.beats[1]), 3, 3, 58);
        checkNote(soleNote(voice.beats[2]), 3, 5, 60);
        checkNote(soleNote(voice.beats[3]), 3, 7, 62);
    }
    // Bar 6: eighth, eighth, quarter, eighth, eighth, quarter.
    {
        const auto& voice = voiceOf(score, 0, 5);
        const Rational starts[] = {Rational(0),    Rational(1, 8), Rational(1, 4),
                                   Rational(1, 2), Rational(5, 8), Rational(3, 4)};
        const Rational durations[] = {Rational(1, 8), Rational(1, 8), Rational(1, 4),
                                      Rational(1, 8), Rational(1, 8), Rational(1, 4)};
        const int frets[] = {7, 5, 7, 5, 3, 5};
        REQUIRE(voice.beats.size() == 6);
        for (std::size_t i = 0; i < 6; ++i)
        {
            checkBeat(voice.beats[i], starts[i], durations[i]);
            checkNote(soleNote(voice.beats[i]), 3, frets[i], 55 + frets[i]);
        }
    }
    // Bar 7: three notes and a trailing quarter rest.
    {
        const auto& voice = voiceOf(score, 0, 6);
        REQUIRE(voice.beats.size() == 4);
        checkNote(soleNote(voice.beats[0]), 3, 3, 58);
        checkNote(soleNote(voice.beats[1]), 3, 2, 57);
        checkNote(soleNote(voice.beats[2]), 3, 0, 55);
        CHECK(voice.beats[3].isRest);
        checkBeat(voice.beats[3], Rational(3, 4), Rational(1, 4));
    }
    // Bar 8: a whole note.
    {
        const auto& voice = voiceOf(score, 0, 7);
        REQUIRE(voice.beats.size() == 1);
        checkBeat(voice.beats[0], Rational(0), Rational(1));
        checkNote(soleNote(voice.beats[0]), 3, 0, 55);
    }

    // One tempo of 120 bpm at the start (the file's default).
    REQUIRE(score.tempos.size() == 1);
    CHECK(score.tempos[0].barIndex == 0);
    CHECK(score.tempos[0].bpmQuarter == Approx(120.0));
    CHECK(score.tempos[0].referenceUnitRaw == 2);
    CHECK_FALSE(score.tempos[0].linear);
}

TEST_CASE("rhythm.gp: dots, tuplets, ties, meters and beam groups", "[gpif][fixture]")
{
    const auto result = loadFixture("rhythm");
    const auto& score = modelOf(result);
    CHECK(result.warnings.empty());
    checkGuitarTrack(score, "rhythm", 9);

    // Time signatures per bar.
    const int numerators[] = {4, 4, 3, 6, 7, 4, 4, 2, 4};
    const int denominators[] = {4, 4, 4, 8, 8, 4, 4, 4, 4};
    for (std::size_t i = 0; i < 9; ++i)
    {
        CHECK(score.masterBars[i].timeSig.numerator == numerators[i]);
        CHECK(score.masterBars[i].timeSig.denominator == denominators[i]);
    }
    CHECK(score.masterBars[2].duration() == Rational(3, 4));
    CHECK(score.masterBars[3].duration() == Rational(3, 4));
    CHECK(score.masterBars[4].duration() == Rational(7, 8));
    CHECK(score.masterBars[7].duration() == Rational(1, 2));

    // Bar 1: sixteen sixteenth notes; the last one is tied into bar 2.
    {
        const auto& voice = voiceOf(score, 0, 0);
        REQUIRE(voice.beats.size() == 16);
        const int frets[] = {0, 2, 4, 5, 7, 5, 4, 2, 0, 2, 4, 5, 7, 5, 4, 2};
        for (std::size_t i = 0; i < 16; ++i)
        {
            checkBeat(voice.beats[i], Rational(static_cast<std::int64_t>(i), 16), Rational(1, 16));
            const auto& note = soleNote(voice.beats[i]);
            checkNote(note, 3, frets[i], 55 + frets[i]);
            CHECK(note.tie == (i == 15 ? TieState::Origin : TieState::None));
        }
    }
    // Bar 2: tied quarter, dotted quarter, eighth, quarter.
    {
        const auto& voice = voiceOf(score, 0, 1);
        REQUIRE(voice.beats.size() == 4);
        checkBeat(voice.beats[0], Rational(0), Rational(1, 4));
        checkNote(soleNote(voice.beats[0]), 3, 2, 57);
        CHECK(voice.beats[0].notes[0].tie == TieState::Destination);
        checkBeat(voice.beats[1], Rational(1, 4), Rational(3, 8));
        CHECK(voice.beats[1].dots == 1);
        CHECK(voice.beats[1].noteValue == Rational(1, 4));
        CHECK(voice.beats[1].notes[0].tie == TieState::None);
        checkBeat(voice.beats[2], Rational(5, 8), Rational(1, 8));
        checkBeat(voice.beats[3], Rational(3, 4), Rational(1, 4));
        checkNote(soleNote(voice.beats[1]), 3, 4, 59);
        checkNote(soleNote(voice.beats[2]), 3, 5, 60);
        checkNote(soleNote(voice.beats[3]), 3, 4, 59);
    }
    // Bar 3 (3/4): three quarter notes.
    {
        const auto& voice = voiceOf(score, 0, 2);
        REQUIRE(voice.beats.size() == 3);
        for (std::size_t i = 0; i < 3; ++i)
            checkBeat(voice.beats[i], Rational(static_cast<std::int64_t>(i), 4), Rational(1, 4));
    }
    // Bar 4 (6/8) and bar 5 (7/8): eighth notes.
    {
        const auto& six = voiceOf(score, 0, 3);
        REQUIRE(six.beats.size() == 6);
        checkBeat(six.beats[5], Rational(5, 8), Rational(1, 8));
        const auto& seven = voiceOf(score, 0, 4);
        REQUIRE(seven.beats.size() == 7);
        checkBeat(seven.beats[6], Rational(3, 4), Rational(1, 8));
    }
    // Beam grouping: 7/8 is grouped 2+2+3 (unit: eighth notes); others as written by the author.
    {
        CHECK(score.masterBars[4].beamGroups == std::vector<int>{2, 2, 3});
        CHECK(score.masterBars[4].beamGroupUnit == 8);
        CHECK(score.masterBars[5].beamGroups == std::vector<int>{2, 2, 2, 2});
        CHECK(score.masterBars[7].beamGroups == std::vector<int>{2, 2});
        CHECK(score.masterBars[8].beamGroups == std::vector<int>{2, 2, 2, 2});
        for (std::size_t i = 0; i < 4; ++i)
            CHECK(score.masterBars[i].beamGroups.empty()); // no override stored in the file
    }
    // Bar 6: twelve eighth-note triplets (3:2), each 1/12 of a whole note.
    {
        const auto& voice = voiceOf(score, 0, 5);
        REQUIRE(voice.beats.size() == 12);
        for (std::size_t i = 0; i < 12; ++i)
        {
            checkBeat(voice.beats[i], Rational(static_cast<std::int64_t>(i), 12), Rational(1, 12));
            CHECK(voice.beats[i].noteValue == Rational(1, 8));
            CHECK(voice.beats[i].tupletNumerator == 3);
            CHECK(voice.beats[i].tupletDenominator == 2);
            CHECK(voice.beats[i].dots == 0);
        }
        const auto& last = voice.beats.back();
        CHECK(last.start + last.duration == Rational(1));
    }
    // Bar 7: three quarter-note triplets (2 beats), then 2 x (dotted eighth + sixteenth).
    {
        const auto& voice = voiceOf(score, 0, 6);
        REQUIRE(voice.beats.size() == 7);
        const Rational starts[] = {Rational(0),      Rational(1, 6), Rational(1, 3),  Rational(1, 2),
                                   Rational(11, 16), Rational(3, 4), Rational(15, 16)};
        const Rational durations[] = {Rational(1, 6),  Rational(1, 6),  Rational(1, 6), Rational(3, 16),
                                      Rational(1, 16), Rational(3, 16), Rational(1, 16)};
        for (std::size_t i = 0; i < 7; ++i)
            checkBeat(voice.beats[i], starts[i], durations[i]);
        CHECK(voice.beats[0].tupletNumerator == 3);
        CHECK(voice.beats[0].tupletDenominator == 2);
        CHECK(voice.beats[0].noteValue == Rational(1, 4));
        CHECK(voice.beats[3].dots == 1);
        CHECK(voice.beats[3].noteValue == Rational(1, 8));
        CHECK(voice.beats[3].tupletNumerator == 1);
        CHECK(voice.beats[4].noteValue == Rational(1, 16));
    }
    // Bar 8 (2/4) and bar 9 (whole note).
    {
        const auto& voice = voiceOf(score, 0, 7);
        REQUIRE(voice.beats.size() == 2);
        checkBeat(voice.beats[1], Rational(1, 4), Rational(1, 4));
        const auto& whole = voiceOf(score, 0, 8);
        REQUIRE(whole.beats.size() == 1);
        checkBeat(whole.beats[0], Rational(0), Rational(1));
    }

    // Every bar is exactly filled by its voice.
    for (std::size_t bar = 0; bar < score.masterBars.size(); ++bar)
    {
        const auto& beats = voiceOf(score, 0, bar).beats;
        CHECK(beats.back().start + beats.back().duration == score.masterBars[bar].duration());
    }
}

TEST_CASE("repeats.gp: repeat signs and alternate endings", "[gpif][fixture]")
{
    const auto result = loadFixture("repeats");
    const auto& score = modelOf(result);
    CHECK(result.warnings.empty());
    checkGuitarTrack(score, "repeats", 8);
    checkNumberedWholeNoteBars(score);

    const bool repeatStart[] = {false, true, false, true, false, false, true, false};
    const int repeatEnd[] = {0, 0, 2, 0, 2, 0, 0, 3};
    const std::uint32_t endings[] = {0, 0, 0, 0, 0b01, 0b10, 0, 0};
    for (std::size_t i = 0; i < 8; ++i)
    {
        CHECK(score.masterBars[i].repeatStart == repeatStart[i]);
        CHECK(score.masterBars[i].repeatEndCount == repeatEnd[i]);
        CHECK(score.masterBars[i].alternateEndingsMask == endings[i]);
        CHECK(score.masterBars[i].targets.empty());
        CHECK(score.masterBars[i].jumps.empty());
    }
}

TEST_CASE("repeat_endings.gp: repeats with alternate endings saved by Guitar Pro 8", "[gpif][fixture]")
{
    // (Signs and brackets only; the playback order from Guitar Pro 8's MIDI export is tested in RepeatExpanderTests.)
    const auto result = loadFixture("repeat_endings");
    const auto& score = modelOf(result);
    REQUIRE(score.masterBars.size() == 16);
    REQUIRE(score.tracks.size() == 1);

    std::vector<bool> repeatStart(16, false);
    for (const std::size_t bar : {2, 4, 7, 10})
        repeatStart[bar - 1] = true;
    std::vector<int> repeatEnd(16, 0);
    repeatEnd[3 - 1] = 2;
    repeatEnd[5 - 1] = 2;
    repeatEnd[8 - 1] = 3;
    repeatEnd[11 - 1] = 2;
    repeatEnd[12 - 1] = 2;
    repeatEnd[13 - 1] = 2;
    repeatEnd[15 - 1] = 2;
    std::vector<std::uint32_t> endings(16, 0);
    endings[5 - 1] = 0b1;
    endings[6 - 1] = 0b10;
    endings[11 - 1] = 0b111;
    endings[12 - 1] = 0b11000;
    endings[13 - 1] = 0b100000;
    endings[14 - 1] = 0b1000000;
    endings[16 - 1] = 0b10000000;
    for (std::size_t i = 0; i < 16; ++i)
    {
        CHECK(score.masterBars[i].repeatStart == repeatStart[i]);
        CHECK(score.masterBars[i].repeatEndCount == repeatEnd[i]);
        CHECK(score.masterBars[i].alternateEndingsMask == endings[i]);
    }
}

TEST_CASE("alternate_endings.gp: a bracket covering two passes", "[gpif][fixture]")
{
    const auto result = loadFixture("alternate_endings");
    const auto& score = modelOf(result);
    CHECK(result.warnings.empty());
    checkGuitarTrack(score, "alternate_endings", 6);
    checkNumberedWholeNoteBars(score);

    // Bar 2 starts the repeat, bar 4 closes it (3 plays in total).
    const bool repeatStart[] = {false, true, false, false, false, false};
    const int repeatEnd[] = {0, 0, 0, 3, 0, 0};
    // Saved by Guitar Pro 8: bar 4 is the "1.2." bracket, bar 5 the "3." bracket.
    const std::uint32_t endings[] = {0, 0, 0, 0b011, 0b100, 0};
    for (std::size_t i = 0; i < 6; ++i)
    {
        CHECK(score.masterBars[i].repeatStart == repeatStart[i]);
        CHECK(score.masterBars[i].repeatEndCount == repeatEnd[i]);
        CHECK(score.masterBars[i].alternateEndingsMask == endings[i]);
        CHECK(score.masterBars[i].jumps.empty());
        CHECK(score.masterBars[i].targets.empty());
    }
}

TEST_CASE("ds_al_coda.gp: segno, coda and jumps", "[gpif][fixture]")
{
    const auto result = loadFixture("ds_al_coda");
    const auto& score = modelOf(result);
    CHECK(result.warnings.empty());
    checkGuitarTrack(score, "ds_al_coda", 8);
    checkNumberedWholeNoteBars(score);

    for (std::size_t i = 0; i < 8; ++i)
    {
        CHECK_FALSE(score.masterBars[i].repeatStart);
        CHECK(score.masterBars[i].repeatEndCount == 0);
        CHECK(score.masterBars[i].alternateEndingsMask == 0);
    }
    CHECK(score.masterBars[1].targets == std::vector<DirectionTarget>{DirectionTarget::Segno});
    CHECK(score.masterBars[3].jumps == std::vector<DirectionJump>{DirectionJump::DaCoda});
    CHECK(score.masterBars[5].jumps == std::vector<DirectionJump>{DirectionJump::DaSegnoAlCoda});
    CHECK(score.masterBars[6].targets == std::vector<DirectionTarget>{DirectionTarget::Coda});

    for (std::size_t i : {0u, 2u, 4u, 7u})
    {
        CHECK(score.masterBars[i].targets.empty());
        CHECK(score.masterBars[i].jumps.empty());
    }
    CHECK(score.masterBars[1].jumps.empty());
    CHECK(score.masterBars[3].targets.empty());
    CHECK(score.masterBars[5].targets.empty());
    CHECK(score.masterBars[6].jumps.empty());
}

TEST_CASE("dc_al_fine.gp: fine and da capo", "[gpif][fixture]")
{
    const auto result = loadFixture("dc_al_fine");
    const auto& score = modelOf(result);
    CHECK(result.warnings.empty());
    checkGuitarTrack(score, "dc_al_fine", 5);
    checkNumberedWholeNoteBars(score);

    CHECK(score.masterBars[2].targets == std::vector<DirectionTarget>{DirectionTarget::Fine});
    CHECK(score.masterBars[4].jumps == std::vector<DirectionJump>{DirectionJump::DaCapoAlFine});
    for (std::size_t i : {0u, 1u, 3u})
    {
        CHECK(score.masterBars[i].targets.empty());
        CHECK(score.masterBars[i].jumps.empty());
    }
    CHECK(score.masterBars[2].jumps.empty());
    CHECK(score.masterBars[4].targets.empty());
}

TEST_CASE("tempo.gp: tempo automations", "[gpif][fixture]")
{
    const auto result = loadFixture("tempo");
    const auto& score = modelOf(result);
    CHECK(result.warnings.empty());
    checkGuitarTrack(score, "tempo", 8);

    for (std::size_t bar = 0; bar < 8; ++bar)
    {
        const auto& voice = voiceOf(score, 0, bar);
        REQUIRE(voice.beats.size() == 8);
        checkBeat(voice.beats[7], Rational(7, 8), Rational(1, 8));
    }

    REQUIRE(score.tempos.size() == 5);
    struct Expected
    {
        int bar;
        double position;
        double bpm;
        bool linear;
    };
    const Expected expected[] = {{0, 0.0, 100.0, false},
                                 {2, 0.0, 140.0, false},
                                 {4, 0.5, 80.0, false},
                                 {5, 0.0, 80.0, true},
                                 {7, 0.0, 160.0, false}};
    for (std::size_t i = 0; i < 5; ++i)
    {
        CHECK(score.tempos[i].barIndex == expected[i].bar);
        CHECK(score.tempos[i].positionRatio == Approx(expected[i].position));
        CHECK(score.tempos[i].bpmQuarter == Approx(expected[i].bpm));
        CHECK(score.tempos[i].referenceUnitRaw == 2);
        CHECK(score.tempos[i].linear == expected[i].linear);
    }
}

TEST_CASE("multitrack.gp: tracks, tunings, capo and drums", "[gpif][fixture]")
{
    const auto result = loadFixture("multitrack");
    const auto& score = modelOf(result);
    CHECK(result.warnings.empty());
    CHECK(score.metadata.title == "multitrack");
    REQUIRE(score.tracks.size() == 3);
    REQUIRE(score.masterBars.size() == 4);

    const auto& guitar = score.tracks[0];
    const auto& bass = score.tracks[1];
    const auto& drums = score.tracks[2];

    CHECK(guitar.name == "Guitar");
    CHECK(guitar.instrument == InstrumentKind::Guitar);
    CHECK(guitar.tuningMidi == kStandardTuningHighFirst);
    CHECK(guitar.capo == 2);

    CHECK(bass.name == "Bass");
    CHECK(bass.instrument == InstrumentKind::Bass);
    // Drop D: GPIF lists 26 33 38 43 (lowest string first); the model lists the highest string first.
    CHECK(bass.tuningMidi == std::vector<int>{43, 38, 33, 26});
    CHECK(bass.capo == 0);

    CHECK(drums.name == "Drums");
    CHECK(drums.instrument == InstrumentKind::Drums);
    CHECK(drums.tuningMidi.empty());
    CHECK(drums.articulationMidi.size() == 95);

    for (const auto& track : score.tracks)
    {
        REQUIRE(track.staves.size() == 1);
        CHECK(track.staves[0].bars.size() == 4); // one bar per master bar, mapped to the right track
    }
    for (const auto& mb : score.masterBars)
        CHECK(mb.timeSig.numerator == 4);

    // Guitar bar 1: quarter notes on string 3 at frets 0, 2, 4, 5. The capo is included in the midi pitch.
    {
        const int frets[] = {0, 2, 4, 5};
        for (std::size_t i = 0; i < 4; ++i)
        {
            const auto& beat = beatOf(score, 0, 0, i);
            checkBeat(beat, Rational(static_cast<std::int64_t>(i), 4), Rational(1, 4));
            checkNote(soleNote(beat), 3, frets[i], 55 + 2 + frets[i]);
        }
    }
    // Guitar bar 3: chord, rest, chord, rest (strings 3, 2, 1 open + capo 2).
    {
        const auto& chord = beatOf(score, 0, 2, 0);
        REQUIRE(chord.notes.size() == 3);
        checkNote(chord.notes[0], 3, 0, 57);
        checkNote(chord.notes[1], 2, 0, 61);
        checkNote(chord.notes[2], 1, 0, 66);
        CHECK(beatOf(score, 0, 2, 1).isRest);
        CHECK(beatOf(score, 0, 2, 2).notes.size() == 3);
        CHECK(beatOf(score, 0, 2, 3).isRest);
        checkBeat(beatOf(score, 0, 2, 3), Rational(3, 4), Rational(1, 4));
    }
    // Guitar bar 4: whole note.
    checkBeat(beatOf(score, 0, 3, 0), Rational(0), Rational(1));

    // Bass bar 1: 4-string bass, string 4 (lowest) is D1 = 26. Bar 2 uses string 3 (A1 = 33).
    {
        checkNote(soleNote(beatOf(score, 1, 0, 0)), 4, 0, 26);
        checkNote(soleNote(beatOf(score, 1, 0, 1)), 4, 0, 26);
        checkNote(soleNote(beatOf(score, 1, 0, 2)), 4, 3, 29);
        checkNote(soleNote(beatOf(score, 1, 0, 3)), 4, 3, 29);
        checkNote(soleNote(beatOf(score, 1, 1, 0)), 3, 5, 38);
        checkNote(soleNote(beatOf(score, 1, 1, 2)), 3, 3, 36);
        CHECK(beatOf(score, 1, 2, 1).isRest);
        checkNote(soleNote(beatOf(score, 1, 3, 0)), 4, 0, 26);
    }
    // The bass staff uses the bass clef (changed by the author in Guitar Pro 8), the drums the neutral clef.
    CHECK(score.tracks[0].staves[0].bars[0].clef == Clef::G2);
    CHECK(bass.staves[0].bars[0].clef == Clef::F4);
    CHECK(drums.staves[0].bars[0].clef == Clef::Neutral);

    // Drums (re-entered by the author in Guitar Pro 8). Articulation indices count through the
    // elements of the instrument set: 0 snare, 3 closed hi-hat, 4 half hi-hat, 5 open hi-hat,
    // 8 kick (36), 22 crash (49). The midi pitch is the OutputMidiNumber of the articulation.
    {
        // Bar 1: eighth-note hi-hat with kick on beats 1 and 3, snare on beats 2 and 4.
        const auto& beat0 = beatOf(score, 2, 0, 0);
        checkBeat(beat0, Rational(0), Rational(1, 8));
        CHECK(beat0.notes.size() == 2);
        CHECK(hasNote(beat0, 8, 36));
        CHECK(hasNote(beat0, 3, 42));
        CHECK(drums.articulationMidi[8] == 36);
        CHECK(drums.articulationMidi[3] == 42);
        CHECK(hasNote(beatOf(score, 2, 0, 2), 0, 38));
        CHECK(hasNote(beatOf(score, 2, 0, 2), 3, 42));
        CHECK(hasNote(beatOf(score, 2, 0, 4), 8, 36));
        CHECK(hasNote(beatOf(score, 2, 0, 5), 8, 36)); // an extra kick on the "and" of beat 3 (author edit)
        CHECK(hasNote(beatOf(score, 2, 0, 6), 0, 38));
        CHECK(beatOf(score, 2, 0, 7).notes.size() == 1);
        CHECK(voiceOf(score, 2, 0).beats.size() == 8);
        for (const auto& note : beat0.notes)
        {
            CHECK(note.string == 0);
            CHECK(note.fret == 0);
        }
        // Bar 2 ends with a half-open hi-hat: its Midi property is the input number 92, but the
        // articulation (index 4) plays note 46.
        const auto& halfOpen = beatOf(score, 2, 1, 7);
        REQUIRE(halfOpen.notes.size() == 1);
        CHECK(halfOpen.notes[0].articulation == 4);
        CHECK(halfOpen.notes[0].midiPitch == 46);
        // Bar 3 ends with a quarter note: open hi-hat (5) with snare (0).
        const auto& bar3 = voiceOf(score, 2, 2);
        REQUIRE(bar3.beats.size() == 7);
        checkBeat(bar3.beats[6], Rational(3, 4), Rational(1, 4));
        CHECK(hasNote(bar3.beats[6], 5, 46));
        CHECK(hasNote(bar3.beats[6], 0, 38));
        // Bar 4: a whole note with kick (8) and a crash cymbal (22).
        const auto& last = beatOf(score, 2, 3, 0);
        checkBeat(last, Rational(0), Rational(1));
        CHECK(last.notes.size() == 2);
        CHECK(hasNote(last, 8, 36));
        CHECK(hasNote(last, 22, 49));
    }
}

TEST_CASE("techniques.gp: note effects", "[gpif][fixture]")
{
    const auto result = loadFixture("techniques");
    const auto& score = modelOf(result);
    CHECK(result.warnings.empty());
    checkGuitarTrack(score, "techniques", 8);

    // Bar 1: hammer-ons and pull-offs on string 2 (5->7 H, 7->5 P, 5->8 H, 8->7 P).
    {
        const int frets[] = {5, 7, 7, 5, 5, 8, 8, 7};
        for (std::size_t i = 0; i < 8; ++i)
        {
            const auto& beat = beatOf(score, 0, 0, i);
            checkBeat(beat, Rational(static_cast<std::int64_t>(i), 8), Rational(1, 8));
            const auto& note = soleNote(beat);
            checkNote(note, 2, frets[i], 59 + frets[i]);
            CHECK(note.effects.hammerOnOrigin == (i % 2 == 0));
            CHECK(note.effects.hammerOnDestination == (i % 2 == 1));
        }
    }
    // Bar 2: slides. The slide flag is a bitmask: shift 1, legato 2, out down 4, out up 8,
    // in from below 16, in from above 32.
    {
        const std::uint32_t slides[] = {SlideFlag::kLegato,      0,
                                        SlideFlag::kShift,       0,
                                        SlideFlag::kInFromBelow, SlideFlag::kInFromAbove,
                                        SlideFlag::kOutUp,       SlideFlag::kOutDown};
        const int frets[] = {5, 7, 7, 9, 5, 5, 7, 7};
        for (std::size_t i = 0; i < 8; ++i)
        {
            const auto& note = soleNote(beatOf(score, 0, 1, i));
            checkNote(note, 3, frets[i], 55 + frets[i]);
            CHECK(note.effects.slides == slides[i]);
        }
    }
    // Bar 3: the four bend shapes on string 2, fret 7, one whole tone (4 quarter tones).
    {
        struct Expected
        {
            BendKind kind;
            std::vector<BendPoint> points;
        };
        const Expected expected[] = {
            {BendKind::Bend, {{0.0, 0.0}, {0.5, 2.0}, {1.0, 4.0}}},
            {BendKind::BendRelease, {{0.0, 0.0}, {0.5, 4.0}, {1.0, 0.0}}},
            {BendKind::PreBend, {{0.0, 4.0}, {0.5, 4.0}, {1.0, 4.0}}},
            {BendKind::PreBendRelease, {{0.0, 4.0}, {0.5, 2.0}, {1.0, 0.0}}},
        };
        for (std::size_t i = 0; i < 4; ++i)
        {
            const auto& beat = beatOf(score, 0, 2, i);
            checkBeat(beat, Rational(static_cast<std::int64_t>(i), 4), Rational(1, 4));
            const auto& note = soleNote(beat);
            checkNote(note, 2, 7, 66);
            CHECK(note.effects.bendKind == expected[i].kind);
            REQUIRE(note.effects.bendPoints.size() == expected[i].points.size());
            for (std::size_t p = 0; p < expected[i].points.size(); ++p)
            {
                CHECK(note.effects.bendPoints[p].offset == Approx(expected[i].points[p].offset));
                CHECK(note.effects.bendPoints[p].quarterTones == Approx(expected[i].points[p].quarterTones));
            }
        }
        // Notes without a bend carry no bend data.
        CHECK(soleNote(beatOf(score, 0, 1, 0)).effects.bendKind == BendKind::None);
        CHECK(soleNote(beatOf(score, 0, 1, 0)).effects.bendPoints.empty());
    }
    // Bar 4: palm mute on the first four notes (string 5, open A), plain fret 3 afterwards.
    {
        for (std::size_t i = 0; i < 8; ++i)
        {
            const auto& note = soleNote(beatOf(score, 0, 3, i));
            if (i < 4)
            {
                checkNote(note, 5, 0, 45);
                CHECK(note.effects.palmMute);
            }
            else
            {
                checkNote(note, 5, 3, 48);
                CHECK_FALSE(note.effects.palmMute);
            }
        }
    }
    // Bar 5: slight and wide vibrato, alternating.
    {
        for (std::size_t i = 0; i < 4; ++i)
        {
            const auto& note = soleNote(beatOf(score, 0, 4, i));
            checkNote(note, 2, 7, 66);
            CHECK(note.effects.vibrato == (i % 2 == 0 ? Vibrato::Slight : Vibrato::Wide));
        }
        CHECK(soleNote(beatOf(score, 0, 0, 0)).effects.vibrato == Vibrato::None);
    }
    // Bar 6: natural harmonics (12, 7), artificial and pinch harmonic (HFret 12).
    {
        const auto& n0 = soleNote(beatOf(score, 0, 5, 0));
        checkNote(n0, 2, 12, 71);
        CHECK(n0.effects.harmonic == HarmonicType::Natural);
        CHECK(n0.effects.harmonicFret == Approx(12.0));
        const auto& n1 = soleNote(beatOf(score, 0, 5, 1));
        checkNote(n1, 2, 7, 78);
        CHECK(n1.effects.harmonic == HarmonicType::Natural);
        CHECK(n1.effects.harmonicFret == Approx(7.0));
        const auto& n2 = soleNote(beatOf(score, 0, 5, 2));
        checkNote(n2, 3, 5, 72);
        CHECK(n2.effects.harmonic == HarmonicType::Artificial);
        CHECK(n2.effects.harmonicFret == Approx(12.0));
        const auto& n3 = soleNote(beatOf(score, 0, 5, 3));
        checkNote(n3, 3, 5, 72);
        CHECK(n3.effects.harmonic == HarmonicType::Pinch);
        CHECK(n3.effects.harmonicFret == Approx(12.0));
        CHECK(soleNote(beatOf(score, 0, 0, 0)).effects.harmonic == HarmonicType::None);
    }
    // Bar 7: four dead notes (all four beats share one note id in the file), then let ring.
    {
        for (std::size_t i = 0; i < 4; ++i)
        {
            const auto& note = soleNote(beatOf(score, 0, 6, i));
            checkNote(note, 3, 0, 55);
            CHECK(note.effects.deadNote);
            CHECK_FALSE(note.effects.letRing);
        }
        const int strings[] = {4, 3, 2, 1};
        const int frets[] = {9, 6, 3, 0};
        const int midis[] = {59, 61, 62, 64};
        for (std::size_t i = 0; i < 4; ++i)
        {
            const auto& note = soleNote(beatOf(score, 0, 6, 4 + i));
            checkNote(note, strings[i], frets[i], midis[i]);
            CHECK(note.effects.letRing);
            CHECK_FALSE(note.effects.deadNote);
        }
    }
    // Bar 8: grace notes. They keep their notated value (eighth) but do not advance the position.
    {
        const auto& voice = voiceOf(score, 0, 7);
        REQUIRE(voice.beats.size() == 6);
        CHECK(voice.beats[0].grace == GraceType::None);
        checkBeat(voice.beats[0], Rational(0), Rational(1, 4));

        CHECK(voice.beats[1].grace == GraceType::BeforeBeat);
        CHECK(voice.beats[1].duration == Rational(1, 8));
        CHECK(voice.beats[1].start == Rational(1, 4));
        checkNote(soleNote(voice.beats[1]), 3, 2, 57);

        CHECK(voice.beats[2].grace == GraceType::None);
        checkBeat(voice.beats[2], Rational(1, 4), Rational(1, 4)); // the grace note did not move it
        checkNote(soleNote(voice.beats[2]), 3, 3, 58);

        checkBeat(voice.beats[3], Rational(1, 2), Rational(1, 4));

        CHECK(voice.beats[4].grace == GraceType::OnBeat);
        CHECK(voice.beats[4].duration == Rational(1, 8));
        CHECK(voice.beats[4].start == Rational(3, 4));
        checkNote(soleNote(voice.beats[4]), 3, 7, 62);

        CHECK(voice.beats[5].grace == GraceType::None);
        checkBeat(voice.beats[5], Rational(3, 4), Rational(1, 4));
        checkNote(soleNote(voice.beats[5]), 3, 5, 60);
    }
}

TEST_CASE("all fixtures load through ScoreLoader and from memory", "[gpif][fixture]")
{
    for (const char* name : kAllFixtures)
    {
        CAPTURE(name);
        const auto file = fixtureFile(name);
        REQUIRE(file.existsAsFile());

        juce::MemoryBlock bytes;
        REQUIRE(file.loadFileAsData(bytes));
        const auto fromMemory = loadScore(bytes.getData(), bytes.getSize());
        const auto fromFile = loadScore(file);
        REQUIRE(fromMemory.ok());
        REQUIRE(fromFile.ok());
        CHECK(fromMemory.score->masterBars.size() == fromFile.score->masterBars.size());
        CHECK(fromMemory.score->tracks.size() == fromFile.score->tracks.size());
        CHECK(fromMemory.warnings == fromFile.warnings);
    }
}

TEST_CASE("fixtures were saved by Guitar Pro 8", "[gpif][fixture]")
{
    for (const char* name : kAllFixtures)
    {
        CAPTURE(name);
        const auto result = loadFixture(name);
        REQUIRE(result.ok());
        CHECK(result.score->metadata.formatVersion.rfind("8.", 0) == 0);
    }
}

TEST_CASE("expected playback orders only use bars that exist in their fixtures", "[gpif][fixture]")
{
    using namespace tss::test::expectations;
    const std::pair<const char*, const std::vector<int>*> cases[] = {
        {"repeats", &kRepeatsOrder},
        {"ds_al_coda", &kDsAlCodaOrder},
        {"dc_al_fine", &kDcAlFineOrder},
        {"alternate_endings", &kAlternateEndingsOrder},
    };
    for (const auto& [name, order] : cases)
    {
        CAPTURE(name);
        const auto result = loadFixture(name);
        const auto& score = modelOf(result);
        const int barCount = static_cast<int>(score.masterBars.size());

        REQUIRE_FALSE(order->empty());
        CHECK(order->front() == 1);
        for (const int bar : *order)
        {
            CHECK(bar >= 1);
            CHECK(bar <= barCount);
        }
        // Every bar of these small fixtures is played at least once.
        for (int bar = 1; bar <= barCount; ++bar)
            CHECK(std::count(order->begin(), order->end(), bar) >= 1);
    }
}
