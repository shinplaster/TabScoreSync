// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// Parser tests on small hand-written GPIF documents, for content that the Guitar Pro 8 fixtures do
// not exercise (several voices, tie chains, tempo unit codes, drum fallbacks, instrument kinds, ...).

#include "TestSupport.h"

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

std::string masterBar(const std::string& barIds, const std::string& extra = "")
{
    return "<MasterBar><Time>4/4</Time><Bars>" + barIds + "</Bars>" + extra + "</MasterBar>";
}

std::string track(int id, const std::string& instrumentType, const std::string& staffProperties = "")
{
    const std::string set =
        instrumentType.empty() ? "" : "<InstrumentSet><Type>" + instrumentType + "</Type></InstrumentSet>";
    return "<Track id=\"" + std::to_string(id) + "\"><Name>T" + std::to_string(id) + "</Name>" + set +
           "<Staves><Staff><Properties>" + staffProperties + "</Properties></Staff></Staves></Track>";
}

} // namespace

TEST_CASE("several voices of a bar each start at position zero", "[gpif][synthetic]")
{
    GpifBuilder g;
    g.rhythms = "<Rhythm id=\"0\"><NoteValue>Quarter</NoteValue></Rhythm>"
                "<Rhythm id=\"1\"><NoteValue>Half</NoteValue></Rhythm>";
    g.notes = GpifBuilder::note(0, 3, 0) + GpifBuilder::note(1, 2, 1);
    g.beats = "<Beat id=\"0\"><Rhythm ref=\"1\"/><Notes>0</Notes></Beat>"  // upper voice: half note
              "<Beat id=\"1\"><Rhythm ref=\"1\"/><Notes>0</Notes></Beat>"  // upper voice: half note
              "<Beat id=\"2\"><Rhythm ref=\"0\"/><Notes>1</Notes></Beat>"; // lower voice: quarter notes
    g.voices = "<Voice id=\"0\"><Beats>0 1</Beats></Voice><Voice id=\"1\"><Beats>2 2 2 2</Beats></Voice>";
    g.bars = "<Bar id=\"0\"><Voices>0 1 -1 -1</Voices></Bar>"
             "<Bar id=\"1\"><Voices>-1 1 -1 -1</Voices></Bar>"
             "<Bar id=\"2\"><Voices>0 -1 -1 1</Voices></Bar>"
             "<Bar id=\"3\"><Voices>-1 -1 -1 -1</Voices></Bar>";
    g.masterBars = masterBar("0") + masterBar("1") + masterBar("2") + masterBar("3");

    const auto r = loadFromZip(g.str());
    REQUIRE(r.ok());
    const auto& staff = r.score->tracks[0].staves[0];

    // Bar 1: two voices, both starting at zero; trailing unused slots are removed.
    {
        const auto& bar = staff.bars[0];
        REQUIRE(bar.voices.size() == 2);
        REQUIRE(bar.voices[0].beats.size() == 2);
        CHECK(bar.voices[0].beats[0].start == Rational(0));
        CHECK(bar.voices[0].beats[1].start == Rational(1, 2));
        REQUIRE(bar.voices[1].beats.size() == 4);
        CHECK(bar.voices[1].beats[0].start == Rational(0));
        CHECK(bar.voices[1].beats[3].start == Rational(3, 4));
        CHECK(bar.voices[1].beats[0].notes.at(0).string == 4); // GPIF string 2 of 6, counted from the top
        CHECK(bar.voices[0].beats[0].notes.at(0).string == 3);
    }
    // Bar 2: the first slot is unused, the second slot keeps its index.
    {
        const auto& bar = staff.bars[1];
        REQUIRE(bar.voices.size() == 2);
        CHECK(bar.voices[0].beats.empty());
        REQUIRE(bar.voices[1].beats.size() == 4);
        CHECK(bar.voices[1].beats[0].start == Rational(0));
    }
    // Bar 3: voice slots 0 and 3 are used, the empty slots in between stay.
    {
        const auto& bar = staff.bars[2];
        REQUIRE(bar.voices.size() == 4);
        CHECK(bar.voices[0].beats.size() == 2);
        CHECK(bar.voices[1].beats.empty());
        CHECK(bar.voices[2].beats.empty());
        CHECK(bar.voices[3].beats.size() == 4);
    }
    // Bar 4: nothing at all.
    CHECK(staff.bars[3].voices.empty());
}

TEST_CASE("tempo reference unit codes are normalized to quarter notes", "[gpif][synthetic]")
{
    // Code 2 (quarter note) is verified against Guitar Pro 8 fixtures. The other codes follow the
    // choices of the tempo dialog and are UNVERIFIED; this test only locks the current mapping.
    GpifBuilder g;
    g.masterBars = repeated(masterBar("0"), 6);
    const int units[] = {1, 2, 3, 4, 5, 6};
    for (int bar = 0; bar < 6; ++bar)
        g.automations += "<Automation><Type>Tempo</Type><Bar>" + std::to_string(bar) +
                         "</Bar><Position>0</Position><Value>100 " + std::to_string(units[bar]) +
                         "</Value></Automation>";
    const auto r = loadFromZip(g.str());
    REQUIRE(r.ok());
    REQUIRE(r.score->tempos.size() == 6);
    const double expected[] = {50.0, 100.0, 150.0, 200.0, 300.0, 100.0};
    for (std::size_t i = 0; i < 6; ++i)
    {
        CHECK(r.score->tempos[i].referenceUnitRaw == units[i]);
        CHECK(r.score->tempos[i].bpmQuarter == expected[i]);
    }
    CHECK(anyWarningContains(r, "Unknown tempo reference unit 6")); // unknown code: treated as a quarter note
}

TEST_CASE("tie states", "[gpif][synthetic]")
{
    GpifBuilder g;
    g.notes = "<Note id=\"0\"><Properties><Property name=\"Midi\"><Number>60</Number></Property></Properties></Note>"
              "<Note id=\"1\"><Tie origin=\"true\" destination=\"false\"/><Properties>"
              "<Property name=\"Midi\"><Number>60</Number></Property></Properties></Note>"
              "<Note id=\"2\"><Tie origin=\"false\" destination=\"true\"/><Properties>"
              "<Property name=\"Midi\"><Number>60</Number></Property></Properties></Note>"
              "<Note id=\"3\"><Tie origin=\"true\" destination=\"true\"/><Properties>"
              "<Property name=\"Midi\"><Number>60</Number></Property></Properties></Note>";
    g.beats = "<Beat id=\"0\"><Rhythm ref=\"0\"/><Notes>0</Notes></Beat>"
              "<Beat id=\"1\"><Rhythm ref=\"0\"/><Notes>1</Notes></Beat>"
              "<Beat id=\"2\"><Rhythm ref=\"0\"/><Notes>2</Notes></Beat>"
              "<Beat id=\"3\"><Rhythm ref=\"0\"/><Notes>3</Notes></Beat>";
    const auto r = loadFromZip(g.str());
    REQUIRE(r.ok());
    const TieState expected[] = {TieState::None, TieState::Origin, TieState::Destination, TieState::Both};
    for (std::size_t i = 0; i < 4; ++i)
        CHECK(beatOf(*r.score, 0, 0, i).notes.at(0).tie == expected[i]);
}

TEST_CASE("drum notes fall back to the Midi property when the articulation cannot be resolved", "[gpif][synthetic]")
{
    GpifBuilder g;
    g.tracks = "<Track id=\"0\"><Name>D</Name><InstrumentSet><Type>drumKit</Type><Elements><Element>"
               "<Articulations><Articulation><OutputMidiNumber>38</OutputMidiNumber></Articulation>"
               "<Articulation><OutputMidiNumber>0</OutputMidiNumber></Articulation></Articulations>"
               "</Element></Elements></InstrumentSet><Staves><Staff><Properties/></Staff></Staves></Track>";
    const auto drumNote = [](int id, int articulation, const std::string& midi)
    {
        return "<Note id=\"" + std::to_string(id) + "\"><InstrumentArticulation>" + std::to_string(articulation) +
               "</InstrumentArticulation><Properties>" +
               (midi.empty() ? "" : "<Property name=\"Midi\"><Number>" + midi + "</Number></Property>") +
               "</Properties></Note>";
    };
    g.notes = drumNote(0, 0, "11") + // resolved: 38 (the Midi property is the input number)
              drumNote(1, 1, "40") + // articulation without an output number: Midi property
              drumNote(2, 7, "36") + // articulation out of range: Midi property
              drumNote(3, 7, "") +   // nothing to resolve: skipped
              drumNote(4, 7, "999"); // Midi property out of range: skipped
    g.beats = "<Beat id=\"0\"><Rhythm ref=\"0\"/><Notes>0</Notes></Beat>"
              "<Beat id=\"1\"><Rhythm ref=\"0\"/><Notes>1</Notes></Beat>"
              "<Beat id=\"2\"><Rhythm ref=\"0\"/><Notes>2</Notes></Beat>"
              "<Beat id=\"3\"><Rhythm ref=\"0\"/><Notes>3 4</Notes></Beat>";
    const auto r = loadFromZip(g.str());
    REQUIRE(r.ok());
    CHECK(r.score->tracks[0].instrument == InstrumentKind::Drums);
    CHECK(r.score->tracks[0].articulationMidi == std::vector<int>{38, 0});

    const auto& first = beatOf(*r.score, 0, 0, 0).notes.at(0);
    CHECK(first.midiPitch == 38);
    CHECK(first.articulation == 0);
    CHECK(first.string == 0);
    CHECK(first.fret == 0);
    CHECK(beatOf(*r.score, 0, 0, 1).notes.at(0).midiPitch == 40);
    CHECK(beatOf(*r.score, 0, 0, 2).notes.at(0).midiPitch == 36);
    CHECK(beatOf(*r.score, 0, 0, 2).notes.at(0).articulation == 7);
    const auto& skipped = beatOf(*r.score, 0, 0, 3);
    CHECK(skipped.notes.empty());
    CHECK(skipped.isRest);
    CHECK(anyWarningContains(r, "Drum note 3"));
}

TEST_CASE("instrument kinds are derived from the instrument set type", "[gpif][synthetic]")
{
    GpifBuilder g;
    const std::pair<const char*, InstrumentKind> cases[] = {
        {"electricBass", InstrumentKind::Bass},
        {"acousticBass", InstrumentKind::Bass},
        {"steelGuitar", InstrumentKind::Guitar},
        {"nylonGuitar", InstrumentKind::Guitar},
        {"electricGuitar", InstrumentKind::Guitar},
        {"drumKit", InstrumentKind::Drums},
        {"percussion", InstrumentKind::Drums},
        {"piano", InstrumentKind::Other},
        {"", InstrumentKind::Other},
    };
    g.tracks.clear();
    int id = 0;
    for (const auto& c : cases)
    {
        g.tracks += track(id++, c.first);
    }
    g.masterBars = masterBar(repeated("-1 ", 9));
    const auto r = loadFromZip(g.str());
    REQUIRE(r.ok());
    REQUIRE(r.score->tracks.size() == std::size(cases));
    for (std::size_t i = 0; i < std::size(cases); ++i)
    {
        CAPTURE(cases[i].first);
        CHECK(r.score->tracks[i].instrument == cases[i].second);
    }
}

TEST_CASE("instrument types are matched exactly and decide whether a track has strings", "[gpif][synthetic]")
{
    struct Case
    {
        const char* type;
        InstrumentKind kind;
        bool tabCapable;
    };
    const Case cases[] = {
        // Fretted instruments (Guitar Pro 8's "stringed" group).
        {"electricBass", InstrumentKind::Bass, true},
        {"uprightBass", InstrumentKind::Bass, true},
        {"fretlessBass", InstrumentKind::Bass, true},
        {"synthBass", InstrumentKind::Bass, true},
        {"steelGuitar", InstrumentKind::Guitar, true},
        {"resonatorGuitar", InstrumentKind::Guitar, true},
        {"banjo", InstrumentKind::Other, true},
        {"ukulele", InstrumentKind::Other, true},
        // Names that contain "bass" but are not bass guitars.
        {"contrabass", InstrumentKind::Other, true},
        {"contrabassoon", InstrumentKind::Other, false},
        {"bassoon", InstrumentKind::Other, false},
        {"bassSynthesizer", InstrumentKind::Other, false},
        // Instruments without frets (bowed strings and the generic "pitched" keep the tuning as the criterion).
        {"acousticPiano", InstrumentKind::Other, false},
        {"electricPiano", InstrumentKind::Other, false},
        {"violin", InstrumentKind::Other, true},
        {"voice", InstrumentKind::Other, false},
        {"pitched", InstrumentKind::Other, true},
        // Drums are matched by name as before; unknown and missing types keep the tuning as the criterion.
        {"drumKit", InstrumentKind::Drums, true},
        {"percussion", InstrumentKind::Drums, true},
        // Unpitched percussion of Guitar Pro 8's idiophone / membranophone groups is a drum kit too.
        {"unpitched", InstrumentKind::Drums, true},
        {"cowbell", InstrumentKind::Drums, true},
        {"hiHat", InstrumentKind::Drums, true},
        {"tambourine", InstrumentKind::Drums, true},
        {"conga", InstrumentKind::Drums, true},
        {"melodicTom", InstrumentKind::Drums, true},
        {"timpani", InstrumentKind::Other, false},
        {"somethingNew", InstrumentKind::Other, true},
        {"newGuitar", InstrumentKind::Guitar, true},
        {"", InstrumentKind::Other, true},
    };
    GpifBuilder g;
    g.tracks.clear();
    int id = 0;
    for (const auto& c : cases)
        g.tracks += track(id++, c.type);
    g.masterBars = masterBar(repeated("-1 ", std::size(cases)));
    const auto r = loadFromZip(g.str());
    REQUIRE(r.ok());
    REQUIRE(r.score->tracks.size() == std::size(cases));
    for (std::size_t i = 0; i < std::size(cases); ++i)
    {
        CAPTURE(cases[i].type);
        CHECK(r.score->tracks[i].instrument == cases[i].kind);
        CHECK(r.score->tracks[i].tabCapable == cases[i].tabCapable);
        CHECK(r.score->tracks[i].instrumentType == cases[i].type);
    }
}

TEST_CASE("a piano with a placeholder guitar tuning has no strings and takes its pitch from Midi", "[gpif][synthetic]")
{
    const std::string tuning = "<Property name=\"Tuning\"><Pitches>40 45 50 55 59 64</Pitches></Property>";
    // Note 0 has Midi 72 and a (meaningless) string / fret that would sound otherwise; note 1 has no Midi at all.
    const std::string noteXml = "<Note id=\"0\"><Properties><Property name=\"String\"><String>3</String></Property>"
                                "<Property name=\"Fret\"><Fret>2</Fret></Property>"
                                "<Property name=\"Midi\"><Number>72</Number></Property></Properties></Note>"
                                "<Note id=\"1\"><Properties><Property name=\"String\"><String>3</String></Property>"
                                "<Property name=\"Fret\"><Fret>2</Fret></Property></Properties></Note>";
    GpifBuilder g;
    g.tracks = track(0, "acousticPiano", tuning);
    g.notes = noteXml;
    g.beats = "<Beat id=\"0\"><Rhythm ref=\"0\"/><Notes>0</Notes></Beat>"
              "<Beat id=\"1\"><Rhythm ref=\"0\"/><Notes>1</Notes></Beat>"
              "<Beat id=\"2\"><Rhythm ref=\"0\"/></Beat><Beat id=\"3\"><Rhythm ref=\"0\"/></Beat>";
    const auto r = loadFromZip(g.str());
    REQUIRE(r.ok());
    const auto& piano = r.score->tracks[0];
    CHECK_FALSE(piano.tabCapable);
    CHECK(piano.tuningMidi.empty());
    CHECK(piano.stringCount() == 0);
    const auto& first = beatOf(*r.score, 0, 0, 0).notes.at(0);
    CHECK(first.string == 0);
    CHECK(first.fret == 0);
    CHECK(first.midiPitch == 72);
    // Without a Midi pitch the placeholder string and fret still give one: GPIF string 3 (counted from the lowest) is the open
    // G3 (55), plus fret 2.
    const auto& second = beatOf(*r.score, 0, 0, 1).notes.at(0);
    CHECK(second.string == 0);
    CHECK(second.fret == 0);
    CHECK(second.midiPitch == 57);
    CHECK_FALSE(anyWarningContains(r, "skipped"));
}

TEST_CASE("repeat end counts", "[gpif][synthetic]")
{
    GpifBuilder g;
    g.masterBars = masterBar("0", "<Repeat start=\"false\" end=\"true\"/>") +             // no count at all
                   masterBar("0", "<Repeat start=\"false\" end=\"true\" count=\"0\"/>") + // zero
                   masterBar("0", "<Repeat start=\"false\" end=\"true\" count=\"1\"/>") + // meaningless
                   masterBar("0", "<Repeat start=\"false\" end=\"true\" count=\"5\"/>") +
                   masterBar("0", "<Repeat start=\"false\" end=\"true\" count=\"5000\"/>") +
                   masterBar("0", "<Repeat start=\"true\" end=\"false\" count=\"7\"/>") + // not an end
                   masterBar("0", "<Repeat start=\"true\" end=\"true\" count=\"3\"/>");
    const auto r = loadFromZip(g.str());
    REQUIRE(r.ok());
    const int expected[] = {2, 2, 2, 5, 999, 0, 3};
    const bool start[] = {false, false, false, false, false, true, true};
    for (std::size_t i = 0; i < 7; ++i)
    {
        CHECK(r.score->masterBars[i].repeatEndCount == expected[i]);
        CHECK(r.score->masterBars[i].repeatStart == start[i]);
    }
}

TEST_CASE("notes of a staff without a usable tuning are pitch-only", "[gpif][synthetic]")
{
    const std::string note = "<Note id=\"0\"><Properties><Property name=\"String\"><String>3</String></Property>"
                             "<Property name=\"Fret\"><Fret>2</Fret></Property>"
                             "<Property name=\"Midi\"><Number>60</Number></Property></Properties></Note>"
                             "<Note id=\"1\"><Properties><Property name=\"String\"><String>3</String></Property>"
                             "<Property name=\"Fret\"><Fret>2</Fret></Property></Properties></Note>";
    const auto tuning = [](const std::string& pitches)
    { return "<Property name=\"Tuning\"><Pitches>" + pitches + "</Pitches></Property>"; };

    struct Case
    {
        const char* type;
        std::string staffProperties;
    };
    const Case cases[] = {
        {"steelGuitar", ""},                    // no tuning at all
        {"steelGuitar", tuning("0 0 0 0 0 0")}, // all-zero tuning
        {"electricBass", tuning("0 0 0 0")},    // the same for a bass
        {"piano", tuning("0 0 0")},             // and for any other kind
        {"steelGuitar", tuning("")},            // empty list
    };
    for (const auto& c : cases)
    {
        CAPTURE(c.type, c.staffProperties);
        GpifBuilder g;
        g.tracks = track(0, c.type, c.staffProperties);
        g.notes = note;
        g.beats = "<Beat id=\"0\"><Rhythm ref=\"0\"/><Notes>0</Notes></Beat>"
                  "<Beat id=\"1\"><Rhythm ref=\"0\"/><Notes>1</Notes></Beat>";
        g.voices = "<Voice id=\"0\"><Beats>0 1</Beats></Voice>";
        const auto r = loadFromZip(g.str());
        REQUIRE(r.ok());
        const auto& t = r.score->tracks[0];
        CHECK(t.tuningMidi.empty());
        CHECK(t.stringCount() == 0);
        const auto& beats = voiceOf(*r.score, 0, 0).beats;
        REQUIRE(beats.size() == 2);
        // A pitch is known: the note is kept without string and fret.
        REQUIRE(beats[0].notes.size() == 1);
        CHECK(beats[0].notes[0].string == 0);
        CHECK(beats[0].notes[0].fret == 0);
        CHECK(beats[0].notes[0].midiPitch == 60);
        // Without a pitch there is nothing to show: the note is dropped.
        CHECK(beats[1].notes.empty());
        CHECK(anyWarningContains(r, "Note 1"));
    }
}

TEST_CASE("a tuned staff reverses the string numbering", "[gpif][synthetic]")
{
    GpifBuilder g;
    g.notes = GpifBuilder::note(0, 0, 0) + GpifBuilder::note(1, 5, 0); // lowest and highest string
    g.beats = "<Beat id=\"0\"><Rhythm ref=\"0\"/><Notes>0 1</Notes></Beat>";
    g.voices = "<Voice id=\"0\"><Beats>0</Beats></Voice>";
    const auto r = loadFromZip(g.str());
    REQUIRE(r.ok());
    const auto& chord = beatOf(*r.score, 0, 0, 0);
    REQUIRE(chord.notes.size() == 2);
    CHECK(chord.notes[0].string == 6);
    CHECK(chord.notes[0].midiPitch == 40);
    CHECK(chord.notes[1].string == 1);
    CHECK(chord.notes[1].midiPitch == 64);
    CHECK(r.score->tracks[0].tuningMidi == std::vector<int>{64, 59, 55, 50, 45, 40});
}

TEST_CASE("double bar lines and hidden tempo marks (Phase 7a)", "[gpif][synthetic]")
{
    GpifBuilder g;
    g.masterBars = masterBar("0", "<DoubleBar/>") + masterBar("0") + masterBar("0", "<DoubleBar>false</DoubleBar>");
    g.automations = "<Automation><Type>Tempo</Type><Bar>0</Bar><Position>0</Position><Visible>true</Visible>"
                    "<Value>120 2</Value></Automation>"
                    "<Automation><Type>Tempo</Type><Bar>1</Bar><Position>0</Position><Visible>false</Visible>"
                    "<Value>100 2</Value></Automation>"
                    "<Automation><Type>Tempo</Type><Bar>2</Bar><Position>0</Position><Value>90 2</Value></Automation>";
    const auto r = loadFromZip(g.str());
    REQUIRE(r.ok());
    REQUIRE(r.score->masterBars.size() == 3);
    CHECK(r.score->masterBars[0].doubleBar);
    CHECK_FALSE(r.score->masterBars[1].doubleBar);
    CHECK_FALSE(r.score->masterBars[2].doubleBar);
    REQUIRE(r.score->tempos.size() == 3);
    CHECK(r.score->tempos[0].visible);
    CHECK_FALSE(r.score->tempos[1].visible); // hidden, but still a tempo change
    CHECK(r.score->tempos[1].bpmQuarter == 100.0);
    CHECK(r.score->tempos[2].visible); // no Visible element: shown
    CHECK_FALSE(anyWarningContains(r, "DoubleBar"));
}
