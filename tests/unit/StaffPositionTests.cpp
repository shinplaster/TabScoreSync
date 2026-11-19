// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/notation/StaffPosition.h"

#include <catch2/catch_test_macros.hpp>

#include <climits>

using namespace tss::core;

namespace
{

// Letters: C 0, D 1, E 2, F 3, G 4, A 5, B 6.
SpelledPitch P(int step, int alter, int octave)
{
    return SpelledPitch{step, alter, octave};
}

} // namespace

TEST_CASE("spelled pitches have names and MIDI numbers", "[staff][pitch]")
{
    CHECK(spelledPitchName(P(0, 0, 4)) == "C4");
    CHECK(spelledPitchName(P(3, 1, 3)) == "F#3");
    CHECK(spelledPitchName(P(6, -1, 2)) == "Bb2");
    CHECK(spelledPitchName(P(1, 2, 5)) == "Dx5");
    CHECK(spelledPitchName(P(2, -2, 4)) == "Ebb4");

    CHECK(midiOf(P(0, 0, 4)) == 60);
    CHECK(midiOf(P(5, 0, 4)) == 69);
    CHECK(midiOf(P(6, 1, 3)) == 60); // B#3 is the same key as C4
    CHECK(midiOf(P(0, -1, 5)) == 71);
    CHECK(midiOf(P(4, 0, -1)) == 7); // G-1
}

TEST_CASE("garbage pitches are brought into range", "[staff][pitch]")
{
    const SpelledPitch p = sanitized(P(99, -9, 1000));
    CHECK(p.step == 6);
    CHECK(p.alter == -2);
    CHECK(p.octave == 12);
    const SpelledPitch q = sanitized(P(-5, 9, -1000));
    CHECK(q.step == 0);
    CHECK(q.alter == 2);
    CHECK(q.octave == -2);
    CHECK(sanitized(P(4, 1, 3)) == P(4, 1, 3));
    CHECK(diatonicIndex(P(0, 0, 4)) == 28);
    CHECK(semitonesOfStep(99) == 11);
}

TEST_CASE("treble clef positions", "[staff][pitch]")
{
    CHECK(staffPosition(P(2, 0, 4), Clef::G2) == 0);   // E4: bottom line
    CHECK(staffPosition(P(4, 0, 4), Clef::G2) == 2);   // G4: the line the clef curls around
    CHECK(staffPosition(P(6, 0, 4), Clef::G2) == 4);   // B4: middle line
    CHECK(staffPosition(P(3, 0, 5), Clef::G2) == 8);   // F5: top line
    CHECK(staffPosition(P(4, 0, 5), Clef::G2) == 9);   // G5: space above
    CHECK(staffPosition(P(0, 0, 4), Clef::G2) == -2);  // middle C: first ledger line below
    CHECK(staffPosition(P(5, 0, 5), Clef::G2) == 10);  // A5: first ledger line above
    CHECK(staffPosition(P(3, 1, 4), Clef::G2) == 1);   // an accidental does not move the note
    CHECK(staffPosition(P(3, -1, 4), Clef::G2) == 1);
}

TEST_CASE("bass and C clef positions", "[staff][pitch]")
{
    CHECK(staffPosition(P(4, 0, 2), Clef::F4) == 0);  // G2: bottom line
    CHECK(staffPosition(P(1, 0, 3), Clef::F4) == 4);  // D3: middle line
    CHECK(staffPosition(P(3, 0, 3), Clef::F4) == 6);  // F3: the line between the clef's dots
    CHECK(staffPosition(P(5, 0, 3), Clef::F4) == 8);  // A3: top line
    CHECK(staffPosition(P(0, 0, 4), Clef::F4) == 10); // middle C: first ledger line above
    CHECK(staffPosition(P(2, 0, 2), Clef::F4) == -2); // E2: first ledger line below

    CHECK(staffPosition(P(0, 0, 4), Clef::C3) == 4); // alto: middle C on the middle line
    CHECK(staffPosition(P(3, 0, 3), Clef::C3) == 0); // F3: bottom line
    CHECK(staffPosition(P(4, 0, 4), Clef::C3) == 8); // G4: top line

    CHECK(staffPosition(P(0, 0, 4), Clef::C4) == 6); // tenor: middle C on the fourth line
    CHECK(staffPosition(P(1, 0, 3), Clef::C4) == 0); // D3: bottom line
    CHECK(staffPosition(P(2, 0, 4), Clef::C4) == 8); // E4: top line
}

TEST_CASE("a neutral clef is drawn as a treble clef", "[staff][pitch]")
{
    CHECK(effectiveClef(Clef::Neutral) == Clef::G2);
    CHECK(effectiveClef(Clef::F4) == Clef::F4);
    for (int step = 0; step < 7; ++step)
        CHECK(staffPosition(P(step, 0, 4), Clef::Neutral) == staffPosition(P(step, 0, 4), Clef::G2));
    CHECK(bottomLineDiatonicIndex(Clef::Neutral) == bottomLineDiatonicIndex(Clef::G2));
}

TEST_CASE("ledger lines", "[staff][pitch]")
{
    CHECK(ledgerLinesFor(0) == LedgerLines{0, 0});
    CHECK(ledgerLinesFor(4) == LedgerLines{0, 0});
    CHECK(ledgerLinesFor(8) == LedgerLines{0, 0});
    CHECK(ledgerLinesFor(9) == LedgerLines{0, 0}); // the space above the staff needs no ledger line
    CHECK(ledgerLinesFor(10) == LedgerLines{1, 0});
    CHECK(ledgerLinesFor(11) == LedgerLines{1, 0});
    CHECK(ledgerLinesFor(12) == LedgerLines{2, 0});
    CHECK(ledgerLinesFor(-1) == LedgerLines{0, 0});
    CHECK(ledgerLinesFor(-2) == LedgerLines{0, 1});
    CHECK(ledgerLinesFor(-3) == LedgerLines{0, 1});
    CHECK(ledgerLinesFor(-4) == LedgerLines{0, 2});
    // A chord needs the larger count on each side.
    CHECK(ledgerLinesFor(-4, 12) == LedgerLines{2, 2});
    CHECK(ledgerLinesFor(2, 6) == LedgerLines{0, 0});
}

TEST_CASE("extreme pitches are clamped so that ledger lines and staff height stay bounded", "[staff][pitch]")
{
    CHECK(kMaxLedgerLines == 12);
    CHECK(kMinStaffPosition == -25);
    CHECK(kMaxStaffPosition == 33);
    const SpelledPitch lowest = P(0, 0, -2);
    const SpelledPitch highest = P(6, 0, 12);
    for (const Clef clef : {Clef::G2, Clef::F4, Clef::C3, Clef::C4, Clef::Neutral})
    {
        const int low = staffPosition(lowest, clef);
        const int high = staffPosition(highest, clef);
        CHECK(low >= kMinStaffPosition);
        CHECK(high <= kMaxStaffPosition);
        CHECK(ledgerLinesFor(low).below <= kMaxLedgerLines);
        CHECK(ledgerLinesFor(high).above <= kMaxLedgerLines);
    }
    CHECK(staffPosition(lowest, Clef::G2) == kMinStaffPosition);
    CHECK(staffPosition(highest, Clef::G2) == kMaxStaffPosition);
    CHECK(ledgerLinesFor(kMinStaffPosition) == LedgerLines{0, 12});
    CHECK(ledgerLinesFor(kMaxStaffPosition) == LedgerLines{12, 0});
    // Out-of-range inputs of any size stay total.
    CHECK(staffPositionOfIndex(INT_MAX, Clef::G2) == kMaxStaffPosition);
    CHECK(staffPositionOfIndex(INT_MIN, Clef::F4) == kMinStaffPosition);
    CHECK(staffPosition(P(99, 99, INT_MAX), Clef::G2) == kMaxStaffPosition);
    CHECK(ledgerLinesFor(INT_MAX).above == kMaxLedgerLines);
    CHECK(ledgerLinesFor(INT_MIN).below == kMaxLedgerLines);
    // Everything a guitar can play (written up to MIDI 112, E8) fits without clamping.
    CHECK(staffPosition(spellMidi(112, 0), Clef::G2) < kMaxStaffPosition);
    CHECK(staffPosition(spellMidi(28 - 12, 0), Clef::F4) > kMinStaffPosition);
}

TEST_CASE("MIDI notes are spelled with sharps or flats according to the key", "[staff][spelling]")
{
    CHECK(spelledPitchName(spellMidi(60, 0)) == "C4");
    CHECK(spelledPitchName(spellMidi(61, 0)) == "C#4"); // key of C: sharps
    CHECK(spelledPitchName(spellMidi(61, 0, KeySpelling::Flats)) == "Db4");
    CHECK(spelledPitchName(spellMidi(61, 0, KeySpelling::Sharps)) == "C#4");
    CHECK(spelledPitchName(spellMidi(70, 3)) == "A#4");
    CHECK(spelledPitchName(spellMidi(70, -3)) == "Bb4");
    CHECK(spelledPitchName(spellMidi(70, -3, KeySpelling::Sharps)) == "Bb4"); // the key beats the preference
    CHECK(spelledPitchName(spellMidi(66, 2)) == "F#4");
    CHECK(spelledPitchName(spellMidi(66, -2)) == "Gb4");
    CHECK(spelledPitchName(spellMidi(0, 0)) == "C-1");
    CHECK(spelledPitchName(spellMidi(127, 0)) == "G9");
    CHECK(spelledPitchName(spellMidi(59, 0)) == "B3");

    // The notes that the extreme keys spell with E#, B#, Cb and Fb.
    CHECK(spelledPitchName(spellMidi(65, 7)) == "E#4");
    CHECK(spelledPitchName(spellMidi(60, 7)) == "B#3");
    CHECK(spelledPitchName(spellMidi(65, 6)) == "E#4");
    CHECK(spelledPitchName(spellMidi(60, 6)) == "C4"); // 6 sharps has no B#
    CHECK(spelledPitchName(spellMidi(71, -7)) == "Cb5");
    CHECK(spelledPitchName(spellMidi(64, -7)) == "Fb4");
    CHECK(spelledPitchName(spellMidi(71, -6)) == "Cb5");
    CHECK(spelledPitchName(spellMidi(64, -6)) == "E4"); // 6 flats has no Fb
    CHECK(spelledPitchName(spellMidi(65, 0)) == "F4");
}

TEST_CASE("the spelling of every MIDI note in every key sounds the same pitch", "[staff][spelling]")
{
    for (int key = -7; key <= 7; ++key)
    {
        for (int midi = 0; midi <= 139; ++midi)
        {
            const SpelledPitch p = spellMidi(midi, key);
            REQUIRE(midiOf(p) == midi);
            REQUIRE(p.alter >= -1);
            REQUIRE(p.alter <= 1);
        }
    }
}

TEST_CASE("spelling is total for absurd input", "[staff][spelling]")
{
    CHECK(spelledPitchName(spellMidi(INT_MIN, 0)) == "C-2");
    CHECK(spelledPitchName(spellMidi(INT_MAX, 0)) == "B12");
    CHECK(spelledPitchName(spellMidi(60, 100)) == spelledPitchName(spellMidi(60, 7)));
    CHECK(spelledPitchName(spellMidi(60, -100)) == spelledPitchName(spellMidi(60, -7)));
}

namespace
{

Track guitar()
{
    Track t;
    t.tuningMidi = {64, 59, 55, 50, 45, 40}; // string 1 = high E
    t.transposeOctave = -1;
    return t;
}

} // namespace

TEST_CASE("the fretted pitch ignores the Midi property of harmonics", "[staff][spelling]")
{
    Track t = guitar();
    Note n;
    n.string = 3; // G
    n.fret = 7;
    n.midiPitch = 74; // the harmonic that Midi reports
    CHECK(frettedMidi(t, n) == 62);
    t.capo = 2;
    CHECK(frettedMidi(t, n) == 64);
    n.string = 0; // no string: the Midi number is all there is
    CHECK(frettedMidi(t, n) == 74);
    n.string = 9; // a string that the tuning does not have
    CHECK(frettedMidi(t, n) == 74);
}

TEST_CASE("a note without a written pitch is moved by the transposition and spelled for the key", "[staff][spelling]")
{
    const Track t = guitar();
    Note open;
    open.string = 3;
    open.fret = 0;
    open.midiPitch = 55;
    CHECK(spelledPitchName(writtenPitchOf(t, open, KeySignature{})) == "G4"); // an octave above the sound

    Note sharpened = open;
    sharpened.fret = 1;
    CHECK(spelledPitchName(writtenPitchOf(t, sharpened, KeySignature{0, false})) == "G#4");
    CHECK(spelledPitchName(writtenPitchOf(t, sharpened, KeySignature{-4, false})) == "Ab4");
    // The preference of the file counts only for a track transposed by semitones; this one is a plain guitar.
    CHECK(spelledPitchName(writtenPitchOf(t, sharpened, KeySignature{0, false, KeySpelling::Flats})) == "G#4");

    Track clarinet;
    clarinet.transposeChromatic = -2; // written a whole tone above the sound
    Note n;
    n.midiPitch = 59;
    CHECK(spelledPitchName(writtenPitchOf(clarinet, n, KeySignature{2, false})) == "C#4");
    n.midiPitch = 59; // written 61
    CHECK(spelledPitchName(writtenPitchOf(clarinet, n, KeySignature{0, false, KeySpelling::Flats})) == "Db4");
    CHECK(spelledPitchName(writtenPitchOf(clarinet, n, KeySignature{0, false, KeySpelling::Sharps})) == "C#4");
}

TEST_CASE("the written pitch of the file wins and is sanitized", "[staff][spelling]")
{
    const Track t = guitar();
    Note n;
    n.string = 3;
    n.fret = 0;
    n.midiPitch = 55;
    n.writtenPitch = P(1, -1, 4); // Db4: not what the fallback would say
    CHECK(writtenPitchOf(t, n, KeySignature{}) == P(1, -1, 4));
    n.writtenPitch = P(9, 7, 99);
    CHECK(writtenPitchOf(t, n, KeySignature{}) == P(6, 2, 12));
}
