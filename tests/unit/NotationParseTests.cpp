// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// Phase 4b: written pitches (GPIF TransposedPitch), track transposition and key spelling in the parser.

#include "TestSupport.h"

#include "core/layout/LayoutSettings.h"
#include "core/notation/KeySignatures.h"
#include "core/notation/StaffPosition.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <string>

using namespace tss::test;

namespace
{

bool anyWarningContains(const LoadResult& result, const std::string& text)
{
    return std::any_of(result.warnings.begin(), result.warnings.end(),
                       [&](const std::string& w) { return w.find(text) != std::string::npos; });
}

std::string pitchNote(int id, const std::string& step, const std::string& accidental, const std::string& octave)
{
    return "<Note id=\"" + std::to_string(id) +
           "\"><Properties><Property name=\"String\"><String>3</String></Property>"
           "<Property name=\"Fret\"><Fret>0</Fret></Property>"
           "<Property name=\"TransposedPitch\"><Pitch><Step>" +
           step + "</Step><Accidental>" + accidental + "</Accidental><Octave>" + octave +
           "</Octave></Pitch></Property></Properties></Note>";
}

/** Loads a one-bar score whose beats hold the given notes (one note per beat) and returns the notes. */
std::vector<Note> loadNotes(const std::string& notesXml, int count, LoadResult& result)
{
    GpifBuilder g;
    g.notes = notesXml;
    g.beats.clear();
    std::string ids;
    for (int i = 0; i < count; ++i)
    {
        g.beats += "<Beat id=\"" + std::to_string(i) + "\"><Rhythm ref=\"0\"/><Notes>" + std::to_string(i) +
                   "</Notes></Beat>";
        ids += std::to_string(i) + " ";
    }
    g.voices = "<Voice id=\"0\"><Beats>" + ids + "</Beats></Voice>";
    result = loadFromZip(g.str());
    std::vector<Note> out;
    if (!result.ok())
        return out;
    for (const auto& beat : voiceOf(*result.score, 0, 0).beats)
        for (const auto& note : beat.notes)
            out.push_back(note);
    return out;
}

} // namespace

TEST_CASE("TransposedPitch becomes the written pitch with a scientific octave", "[gpif][staff]")
{
    LoadResult r;
    const auto notes = loadNotes(pitchNote(0, "G", "", "5") + pitchNote(1, "F", "#", "4") + pitchNote(2, "B", "b", "3") +
                                     pitchNote(3, "C", "x", "6") + pitchNote(4, "E", "bb", "5") +
                                     pitchNote(5, "a", "n", "4") + pitchNote(6, "D", "##", "5"),
                                 7, r);
    REQUIRE(r.ok());
    REQUIRE(notes.size() == 7);
    // GPIF's octave is one higher than the scientific one: G5 in the file is G4 (the written pitch of a guitar's G).
    CHECK(notes[0].writtenPitch == SpelledPitch{4, 0, 4});
    CHECK(notes[1].writtenPitch == SpelledPitch{3, 1, 3});
    CHECK(notes[2].writtenPitch == SpelledPitch{6, -1, 2});
    CHECK(notes[3].writtenPitch == SpelledPitch{0, 2, 5});
    CHECK(notes[4].writtenPitch == SpelledPitch{2, -2, 4});
    CHECK(notes[5].writtenPitch == SpelledPitch{5, 0, 3}); // lower case letter and "n" are accepted
    CHECK(notes[6].writtenPitch == SpelledPitch{1, 2, 4}); // "##" is a double sharp as well
    CHECK(r.warnings.empty());
}

TEST_CASE("an unusable TransposedPitch is dropped with a warning and the note stays", "[gpif][staff]")
{
    LoadResult r;
    const auto notes =
        loadNotes(pitchNote(0, "H", "", "5") + pitchNote(1, "G", "!?", "5") + pitchNote(2, "G", "", "99") +
                      pitchNote(3, "G", "", "-9") + pitchNote(4, "G", "", "") + pitchNote(5, "", "", "5") +
                      pitchNote(6, "GG", "", "5") +
                      "<Note id=\"7\"><Properties><Property name=\"String\"><String>3</String></Property>"
                      "<Property name=\"Fret\"><Fret>0</Fret></Property>"
                      "<Property name=\"TransposedPitch\"><Nope/></Property></Properties></Note>" +
                      "<Note id=\"8\"><Properties><Property name=\"String\"><String>3</String></Property>"
                      "<Property name=\"Fret\"><Fret>0</Fret></Property></Properties></Note>",
                  9, r);
    REQUIRE(r.ok());
    REQUIRE(notes.size() == 9);
    for (const auto& note : notes)
    {
        CHECK_FALSE(note.writtenPitch.has_value());
        CHECK(note.fret == 0);
        CHECK(note.string == 3);
    }
    CHECK(anyWarningContains(r, "TransposedPitch"));
    // The last note had no property at all: no warning for it, so the count is 8 warnings (one per bad note).
    CHECK(std::count_if(r.warnings.begin(), r.warnings.end(),
                        [](const std::string& w) { return w.find("TransposedPitch") != std::string::npos; }) == 8);
}

TEST_CASE("the octave range of a written pitch is bounded", "[gpif][staff]")
{
    LoadResult r;
    const auto notes = loadNotes(pitchNote(0, "C", "", "-1") + pitchNote(1, "C", "", "-2") + pitchNote(2, "B", "", "11") +
                                     pitchNote(3, "B", "", "12"),
                                 4, r);
    REQUIRE(notes.size() == 4);
    CHECK(notes[0].writtenPitch.has_value());
    CHECK_FALSE(notes[1].writtenPitch.has_value());
    CHECK(notes[2].writtenPitch.has_value());
    CHECK_FALSE(notes[3].writtenPitch.has_value());
}

TEST_CASE("drum notes never get a written pitch", "[gpif][staff]")
{
    GpifBuilder g;
    g.tracks = "<Track id=\"0\"><Name>D</Name><InstrumentSet><Type>drumKit</Type><Elements><Element>"
               "<Articulations><Articulation><OutputMidiNumber>38</OutputMidiNumber></Articulation>"
               "</Articulations></Element></Elements></InstrumentSet><Staves><Staff><Properties/></Staff></Staves>"
               "</Track>";
    g.notes = "<Note id=\"0\"><InstrumentArticulation>0</InstrumentArticulation><Properties>"
              "<Property name=\"TransposedPitch\"><Pitch><Step>C</Step><Accidental></Accidental><Octave>5</Octave>"
              "</Pitch></Property></Properties></Note>";
    g.beats = "<Beat id=\"0\"><Rhythm ref=\"0\"/><Notes>0</Notes></Beat>";
    g.voices = "<Voice id=\"0\"><Beats>0</Beats></Voice>";
    const auto r = loadFromZip(g.str());
    REQUIRE(r.ok());
    const auto& note = beatOf(*r.score, 0, 0, 0).notes.at(0);
    CHECK(note.midiPitch == 38);
    CHECK_FALSE(note.writtenPitch.has_value());
}

TEST_CASE("the track transposition is read and bounded", "[gpif][staff]")
{
    const auto trackWith = [](const std::string& transpose)
    {
        return "<Track id=\"0\"><Name>G</Name><InstrumentSet><Type>steelGuitar</Type></InstrumentSet>" + transpose +
               "<Staves><Staff><Properties><Property name=\"Tuning\"><Pitches>40 45 50 55 59 64</Pitches></Property>"
               "</Properties></Staff></Staves></Track>";
    };
    const auto load = [&](const std::string& transpose)
    {
        GpifBuilder g;
        g.tracks = trackWith(transpose);
        return loadFromZip(g.str());
    };

    auto r = load("<Transpose><Chromatic>0</Chromatic><Octave>-1</Octave></Transpose>");
    REQUIRE(r.ok());
    CHECK(r.score->tracks[0].transposeChromatic == 0);
    CHECK(r.score->tracks[0].transposeOctave == -1);
    CHECK(r.score->tracks[0].writtenOffsetSemitones() == 12); // written an octave above the sound

    r = load("<Transpose><Chromatic>-2</Chromatic><Octave>0</Octave></Transpose>"); // like a B-flat instrument
    REQUIRE(r.ok());
    CHECK(r.score->tracks[0].transposeChromatic == -2);
    CHECK(r.score->tracks[0].writtenOffsetSemitones() == 2);

    r = load("");
    REQUIRE(r.ok());
    CHECK(r.score->tracks[0].transposeChromatic == 0);
    CHECK(r.score->tracks[0].transposeOctave == 0);
    CHECK(r.score->tracks[0].writtenOffsetSemitones() == 0);

    r = load("<Transpose><Chromatic>x</Chromatic><Octave></Octave></Transpose>");
    REQUIRE(r.ok());
    CHECK(r.score->tracks[0].writtenOffsetSemitones() == 0);

    r = load("<Transpose><Chromatic>1000000</Chromatic><Octave>-1</Octave></Transpose>");
    REQUIRE(r.ok());
    CHECK(r.score->tracks[0].transposeChromatic == 0);
    CHECK(r.score->tracks[0].transposeOctave == 0);
    CHECK(anyWarningContains(r, "transposition"));

    r = load("<Transpose><Chromatic>0</Chromatic><Octave>-99</Octave></Transpose>");
    REQUIRE(r.ok());
    CHECK(r.score->tracks[0].transposeOctave == 0);
    CHECK(anyWarningContains(r, "transposition"));

    r = load("<Transpose><Chromatic>-2147483648</Chromatic><Octave>2147483647</Octave></Transpose>");
    REQUIRE(r.ok()); // no overflow in the range check
    CHECK(r.score->tracks[0].writtenOffsetSemitones() == 0);
    r = load("<Transpose><Chromatic>0</Chromatic><Octave>-2147483648</Octave></Transpose>");
    REQUIRE(r.ok());
    CHECK(r.score->tracks[0].transposeOctave == 0);
    CHECK(r.score->tracks[0].writtenOffsetSemitones() == 0);
    r = load("<Transpose><Chromatic>-2147483648</Chromatic><Octave>-2147483648</Octave></Transpose>");
    REQUIRE(r.ok());
    CHECK(r.score->tracks[0].writtenOffsetSemitones() == 0);
    // The limits themselves are accepted.
    r = load("<Transpose><Chromatic>-48</Chromatic><Octave>4</Octave></Transpose>");
    REQUIRE(r.ok());
    CHECK(r.score->tracks[0].transposeChromatic == -48);
    CHECK(r.score->tracks[0].transposeOctave == 4);
}

TEST_CASE("Key/TransposeAs is read", "[gpif][staff]")
{
    const auto load = [](const std::string& spelling)
    {
        GpifBuilder g;
        g.masterBars = "<MasterBar><Key><AccidentalCount>2</AccidentalCount><Mode>Major</Mode>" + spelling +
                       "</Key><Time>4/4</Time><Bars>0</Bars></MasterBar>";
        return loadFromZip(g.str());
    };
    auto r = load("<TransposeAs>Flats</TransposeAs>");
    REQUIRE(r.ok());
    CHECK(r.score->masterBars[0].keySig.transposeAs == KeySpelling::Flats);
    CHECK(r.score->masterBars[0].keySig.accidentalCount == 2);
    r = load("<TransposeAs>Sharps</TransposeAs>");
    REQUIRE(r.ok());
    CHECK(r.score->masterBars[0].keySig.transposeAs == KeySpelling::Sharps);
    r = load("");
    REQUIRE(r.ok());
    CHECK(r.score->masterBars[0].keySig.transposeAs == KeySpelling::Unspecified);
    r = load("<TransposeAs>Sideways</TransposeAs>");
    REQUIRE(r.ok());
    CHECK(r.score->masterBars[0].keySig.transposeAs == KeySpelling::Unspecified);
    CHECK(anyWarningContains(r, "Sideways"));
}

TEST_CASE("the written pitches of the notation fixture agree with the sounding ones", "[gpif][staff][fixture]")
{
    const auto r = loadFixture("notation");
    REQUIRE(r.ok());
    const auto& track = r.score->tracks.at(0);
    CHECK(track.transposeOctave == -1);
    CHECK(track.writtenOffsetSemitones() == 12);

    int checked = 0;
    int withAccidental = 0;
    for (const auto& bar : track.staves.at(0).bars)
    {
        for (const auto& voice : bar.voices)
        {
            for (const auto& beat : voice.beats)
            {
                for (const auto& note : beat.notes)
                {
                    REQUIRE(note.writtenPitch.has_value());
                    const int written = midiOf(*note.writtenPitch);
                    // Written = fretted + 12 (Midi itself is the harmonic for harmonics).
                    CHECK(written == frettedMidi(track, note) + 12);
                    // The fallback (no TransposedPitch) gives the same sounding pitch, maybe another spelling.
                    Note stripped = note;
                    stripped.writtenPitch.reset();
                    CHECK(midiOf(writtenPitchOf(track, stripped, KeySignature{})) == written);
                    if (note.writtenPitch->alter != 0)
                        ++withAccidental;
                    ++checked;
                }
            }
        }
    }
    CHECK(checked > 30);
    CHECK(withAccidental > 5);
    // The open G string of a guitar is written as G4.
    const Note& first = beatOf(*r.score, 0, 0, 0).notes.at(0);
    CHECK(first.writtenPitch == SpelledPitch{4, 0, 4});
}

TEST_CASE("the bass track of the multitrack fixture is written an octave above the sound", "[gpif][staff][fixture]")
{
    const auto r = loadFixture("multitrack");
    REQUIRE(r.ok());
    int pitched = 0;
    for (const auto& track : r.score->tracks)
    {
        for (const auto& bar : track.staves.at(0).bars)
        {
            for (const auto& voice : bar.voices)
            {
                for (const auto& beat : voice.beats)
                {
                    for (const auto& note : beat.notes)
                    {
                        if (track.instrument == InstrumentKind::Drums)
                        {
                            CHECK_FALSE(note.writtenPitch.has_value());
                            continue;
                        }
                        REQUIRE(note.writtenPitch.has_value());
                        CHECK(midiOf(*note.writtenPitch) == frettedMidi(track, note) + track.writtenOffsetSemitones());
                        ++pitched;
                    }
                }
            }
        }
    }
    CHECK(pitched > 0);
}

TEST_CASE("the notation mode is part of the layout settings", "[layout][staff]")
{
    LayoutSettings a;
    CHECK(a.notation == NotationMode::Tab);
    LayoutSettings b = a;
    CHECK(a == b);
    b.notation = NotationMode::Standard;
    CHECK_FALSE(a == b);
    // normalized() keeps it (it changes the layout in every view mode)...
    CHECK(b.normalized().notation == NotationMode::Standard);
    b.mode = LayoutMode::Horizontal;
    CHECK(b.normalized().notation == NotationMode::Standard);
    // ...and two requests that differ only in it do not compare equal after normalization.
    LayoutSettings c = b;
    c.notation = NotationMode::Tab;
    CHECK_FALSE(b.normalized() == c.normalized());
}

TEST_CASE("the staff fixture: Guitar Pro's own spellings", "[gpif][staff][fixture]")
{
    const auto r = loadFixture("staff");
    REQUIRE(r.ok());
    REQUIRE(r.score->tracks.size() == 2);
    CHECK(r.score->masterBars.size() == 44);
    for (const auto& track : r.score->tracks)
    {
        CHECK(track.transposeChromatic == 0);
        CHECK(track.transposeOctave == -1);
    }

    // Key bars (1-based): 14 G, 15 F, 16 D, 17 Bb, 18 E, 19 Eb, 20 B, 21 Db, 22 C#, 23 Cb, 24 C, 25 E minor.
    const auto& bars = r.score->masterBars;
    CHECK(bars[13].keySig.accidentalCount == 1);
    CHECK(bars[14].keySig.accidentalCount == -1);
    CHECK(bars[21].keySig.accidentalCount == 7);
    CHECK(bars[22].keySig.accidentalCount == -7);
    CHECK(bars[24].keySig.accidentalCount == 1);
    CHECK(bars[24].keySig.minor);
    CHECK(bars[13].keySig.transposeAs == KeySpelling::Sharps);
    CHECK(bars[14].keySig.transposeAs == KeySpelling::Flats);

    int notes = 0;
    int sameSpelling = 0;
    int accidentals[5] = {0, 0, 0, 0, 0};
    for (const auto& track : r.score->tracks)
    {
        const auto& staff = track.staves.at(0);
        for (std::size_t m = 0; m < staff.bars.size(); ++m)
        {
            const KeySignature key = writtenKey(bars[m].keySig, track);
            CHECK(key.accidentalCount == bars[m].keySig.accidentalCount); // an octave transposition keeps the key
            for (const auto& voice : staff.bars[m].voices)
            {
                for (const auto& beat : voice.beats)
                {
                    for (const auto& note : beat.notes)
                    {
                        REQUIRE(note.writtenPitch.has_value());
                        ++accidentals[note.writtenPitch->alter + 2];
                        const SpelledPitch fallback = writtenPitchOf(track, [&] { Note n = note; n.writtenPitch.reset(); return n; }(), key);
                        // The sounding pitch always agrees; the spelling is what GP chose.
                        CHECK(midiOf(fallback) == midiOf(*note.writtenPitch));
                        INFO("bar " << (m + 1) << " GP " << spelledPitchName(*note.writtenPitch) << " fallback "
                                     << spelledPitchName(fallback));
                        if (fallback == *note.writtenPitch)
                            ++sameSpelling;

                        ++notes;
                    }
                }
            }
        }
    }
    CHECK(notes > 100);
    // GP8 writes sharps and flats only (no naturals or doubles in this file).
    CHECK(accidentals[0] == 0);
    CHECK(accidentals[4] == 0);
    CHECK(accidentals[1] > 0);
    CHECK(accidentals[3] > 0);
    // The key-based fallback reproduces GP's spelling except where the author wrote an unusual one on purpose
    // (an A# in the key of B-flat in bar 17: 320 of 321 notes agree).
    CHECK(sameSpelling * 100 >= notes * 98);
}
