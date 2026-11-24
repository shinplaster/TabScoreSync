// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// Hostile and broken input: the loader must never crash and must either report an error or return
// a partial model together with warnings.

#include "TestSupport.h"

#include "core/gpif/Utf8Text.h"
#include "core/timeline/RepeatExpander.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <random>
#include <string>
#include <utility>
#include <vector>

using namespace tss::test;

namespace
{

bool anyWarningContains(const LoadResult& result, const std::string& text)
{
    return std::any_of(result.warnings.begin(), result.warnings.end(),
                       [&](const std::string& w) { return w.find(text) != std::string::npos; });
}

void checkConsistent(const LoadResult& result)
{
    // Invariant of LoadResult: a score exists exactly when there is no error.
    CHECK(result.ok() == (result.error == LoadError::None));
    if (!result.ok())
        CHECK_FALSE(result.message.empty());
    CHECK(result.warnings.size() <= GpifParser::kMaxWarnings);
}

} // namespace

TEST_CASE("empty and non-ZIP input is rejected", "[gpif][robustness]")
{
    SECTION("no data")
    {
        const auto r = loadScore(nullptr, 0);
        CHECK(r.error == LoadError::NotAZip);
        checkConsistent(r);
    }
    SECTION("empty file on disk")
    {
        const juce::TemporaryFile temporary(".gp");    // deleted when it goes out of scope, even on failure
        REQUIRE(temporary.getFile().create().wasOk()); // a zero-byte file
        const auto r = loadScore(temporary.getFile());
        CHECK(r.error == LoadError::NotAZip);
        checkConsistent(r);
    }
    SECTION("missing file")
    {
        const auto missing = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("tss_no_file.gp");
        const auto r = loadScore(missing);
        CHECK(r.error == LoadError::FileNotFound);
        checkConsistent(r);
    }
    SECTION("a directory")
    {
        const auto r = loadScore(juce::File::getSpecialLocation(juce::File::tempDirectory));
        CHECK(r.error == LoadError::FileNotFound);
    }
    SECTION("random bytes")
    {
        std::mt19937 rng(42);
        std::string bytes(8192, '\0');
        for (auto& c : bytes)
            c = static_cast<char>(rng() & 0xFF);
        const auto r = loadScore(bytes.data(), bytes.size());
        CHECK_FALSE(r.ok());
        checkConsistent(r);
    }
    SECTION("plain text")
    {
        const std::string text = "<GPIF></GPIF>";
        const auto r = loadScore(text.data(), text.size());
        CHECK(r.error == LoadError::NotAZip);
    }
}

TEST_CASE("an archive beyond the size limit is not opened", "[gpif][robustness]")
{
    // The size check happens before the data is touched, so a one-byte buffer is enough.
    const char byte = 'x';
    const auto r = loadScore(&byte, static_cast<std::size_t>(kMaxArchiveBytes) + 1);
    CHECK(r.error == LoadError::TooLarge);
    checkConsistent(r);
}

TEST_CASE("a ZIP without the score entry is rejected", "[gpif][robustness]")
{
    const auto zip = makeZip({{"Content/other.txt", "hello"}, {"VERSION", "7.0"}});
    const auto r = loadScore(zip.getData(), zip.getSize());
    CHECK(r.error == LoadError::MissingScoreEntry);
    checkConsistent(r);
}

TEST_CASE("a truncated ZIP is rejected", "[gpif][robustness]")
{
    juce::MemoryBlock bytes;
    REQUIRE(fixtureFile("simple_44").loadFileAsData(bytes));
    for (const double fraction : {0.9, 0.5, 0.1, 0.01})
    {
        const auto size = static_cast<std::size_t>(static_cast<double>(bytes.getSize()) * fraction);
        const auto r = loadScore(bytes.getData(), size);
        CAPTURE(fraction);
        CHECK_FALSE(r.ok());
        checkConsistent(r);
    }
}

TEST_CASE("a score entry beyond the size limit is rejected", "[gpif][robustness]")
{
    // Spaces compress to a few tens of KiB but expand beyond the limit.
    const std::string huge(static_cast<std::size_t>(GpArchiveReader::kMaxScoreBytes) + 1024 * 1024, ' ');
    const auto zip = makeZip({{"Content/score.gpif", huge}}, 1);
    const auto r = loadScore(zip.getData(), zip.getSize());
    CHECK(r.error == LoadError::TooLarge);
    checkConsistent(r);

    // The parser enforces the same limit on text that did not come through the archive reader.
    CHECK(GpifParser::parse(huge).error == LoadError::TooLarge);
}

TEST_CASE("broken XML is rejected", "[gpif][robustness]")
{
    CHECK(GpifParser::parse("").error == LoadError::MalformedXml);
    CHECK(GpifParser::parse("not xml at all").error == LoadError::MalformedXml);
    CHECK(GpifParser::parse("<GPIF><Score>").error == LoadError::MalformedXml);
    CHECK(GpifParser::parse("<GPIF></Score>").error == LoadError::MalformedXml);
    CHECK(GpifParser::parse("<a/><b/>").error == LoadError::MalformedXml);
    CHECK(GpifParser::parse("<GPIF/>text").error == LoadError::MalformedXml);

    const std::string invalidUtf8 = "<GPIF><Score><Title>\xFF\xFE\xC0</Title></Score></GPIF>";
    CHECK(GpifParser::parse(invalidUtf8).error == LoadError::MalformedXml);

    const std::string dtd = "<?xml version=\"1.0\"?><!DOCTYPE GPIF [<!ENTITY a \"aaaa\">]><GPIF>&a;</GPIF>";
    CHECK(GpifParser::parse(dtd).error == LoadError::MalformedXml);

    const std::string withNul = std::string("<GPIF><Score>") + '\0' + "</Score></GPIF>";
    CHECK_FALSE(GpifParser::parse(withNul).ok());
}

TEST_CASE("the pre-scan fails closed on constructs it cannot follow", "[gpif][robustness]")
{
    // Comments and PIs inside a start tag (the real parser skips them silently).
    CHECK(GpifParser::parse("<GPIF <!-- ' -->><MasterBars/></GPIF>").error == LoadError::MalformedXml);
    CHECK(GpifParser::parse("<GPIF a=\"1\" <?pi ?> b=\"2\"></GPIF>").error == LoadError::MalformedXml);
    // Unquoted and unterminated attribute values.
    CHECK(GpifParser::parse("<GPIF a=b></GPIF>").error == LoadError::MalformedXml);
    CHECK(GpifParser::parse("<GPIF a=\"b></GPIF>").error == LoadError::MalformedXml);
    CHECK(GpifParser::parse("<GPIF a='b\"></GPIF>").error == LoadError::MalformedXml);
    CHECK(GpifParser::parse("<GPIF a></GPIF>").error == LoadError::MalformedXml);
    CHECK(GpifParser::parse("<GPIF a=\"<\"></GPIF>").error == LoadError::MalformedXml);
    // End of input inside a quote, comment, CDATA section, PI or tag.
    CHECK(GpifParser::parse("<GPIF a=\"x").error == LoadError::MalformedXml);
    CHECK(GpifParser::parse("<GPIF><!-- never closed").error == LoadError::MalformedXml);
    CHECK(GpifParser::parse("<GPIF><![CDATA[ never closed").error == LoadError::MalformedXml);
    CHECK(GpifParser::parse("<GPIF><?pi never closed").error == LoadError::MalformedXml);
    CHECK(GpifParser::parse("<GPIF").error == LoadError::MalformedXml);
    CHECK(GpifParser::parse("<GPIF></GPIF").error == LoadError::MalformedXml);
    CHECK(GpifParser::parse("<GPIF><a></GPIF></a>").error == LoadError::MalformedXml);
    // Attribute values may contain '>' and quotes of the other kind.
    CHECK(GpifParser::parse("<GPIF a=\">>>\" b='\"'><c d='>'/></GPIF>").error == LoadError::EmptyScore);
}

TEST_CASE("character reference misparses cannot bypass the XML limits", "[gpif][robustness]")
{
    const auto start = std::chrono::steady_clock::now();
    // juce::XmlDocument reads "&#x" + '"' as one escape and carries on inside the value.
    CHECK(GpifParser::parse("<GPIF><x v=\"&#x\"/>" + repeated("&amp;", 2'000'000) + "</GPIF>").error ==
          LoadError::MalformedXml);
    std::string flood = "<GPIF>&#x<!--";
    for (int i = 0; i < 100'000; ++i)
        flood += "<a" + std::to_string(i) + "/>";
    flood += "--></GPIF>";
    CHECK(GpifParser::parse(flood).error == LoadError::MalformedXml);
    CHECK(GpifParser::parse("<GPIF>&#1<a/><a/>;</GPIF>").error == LoadError::MalformedXml);
    CHECK(GpifParser::parse("<GPIF>&foo<a/>;</GPIF>").error == LoadError::MalformedXml);
    // Well-formed references still load.
    CHECK(GpifParser::parse("<GPIF a=\"&amp;&#65;&#x41;\">&lt;&gt;&quot;&apos;</GPIF>").error == LoadError::EmptyScore);
    CHECK(std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() < 5.0);
}

TEST_CASE("the XML node budget applies to the whole load", "[gpif][robustness]")
{
    // CDATA sections and text runs are covered with small limits in XmlPrescanTests.cpp; here only the
    // default budget is shown to be wired into the loader.
    const std::size_t count = GpifParser::kMaxXmlNodes + 1000;
    CHECK(GpifParser::parse("<GPIF>" + repeated("<a/>", count) + "</GPIF>").error == LoadError::TooComplex);
    // Well below the budget the same shapes are fine.
    CHECK(GpifParser::parse("<GPIF>" + repeated("<a/>", 1000) + "</GPIF>").error == LoadError::EmptyScore);
}

TEST_CASE("valid XML that is not GPIF is rejected", "[gpif][robustness]")
{
    CHECK(GpifParser::parse("<foo/>").error == LoadError::NotGpif);
    CHECK(GpifParser::parse("<?xml version=\"1.0\"?><svg><g/></svg>").error == LoadError::NotGpif);
    CHECK(loadFromZip("<html><body>hello</body></html>").error == LoadError::NotGpif);
}

TEST_CASE("a GPIF without master bars is an empty score", "[gpif][robustness]")
{
    CHECK(GpifParser::parse("<GPIF></GPIF>").error == LoadError::EmptyScore);
    CHECK(GpifParser::parse("<GPIF><MasterBars/></GPIF>").error == LoadError::EmptyScore);
}

TEST_CASE("deeply nested XML is rejected before it is parsed recursively", "[gpif][robustness]")
{
    const auto nested = [](int depth)
    {
        std::string s;
        for (int i = 0; i < depth; ++i)
            s += "<a>";
        for (int i = 0; i < depth; ++i)
            s += "</a>";
        return s;
    };

    CHECK(GpifParser::parse("<GPIF>" + nested(200) + "</GPIF>").error == LoadError::TooComplex);
    CHECK(GpifParser::parse("<GPIF>" + nested(100000) + "</GPIF>").error == LoadError::TooComplex);
    CHECK(GpifParser::parse("<GPIF>" + nested(30) + "</GPIF>").error == LoadError::EmptyScore);
    // A comment inside a start tag must not hide the nesting from the pre-scan.
    CHECK(GpifParser::parse("<GPIF <!-- ' -->>" + nested(250) + "</GPIF>").error == LoadError::MalformedXml);
    // Unterminated nesting.
    CHECK(GpifParser::parse("<GPIF>" + repeated("<x>", 1000)).error == LoadError::TooComplex);
    // Also reachable through a real archive.
    CHECK(loadFromZip("<GPIF>" + nested(500) + "</GPIF>").error == LoadError::TooComplex);
}

TEST_CASE("dangling id references are skipped with warnings", "[gpif][robustness]")
{
    GpifBuilder g;
    g.masterBars = "<MasterBar><Time>4/4</Time><Bars>0 7</Bars></MasterBar>"
                   "<MasterBar><Time>4/4</Time><Bars>5</Bars></MasterBar>";
    g.bars = "<Bar id=\"0\"><Clef>G2</Clef><Voices>0 9 -1 -1</Voices></Bar>";
    g.voices = "<Voice id=\"0\"><Beats>0 99 1 2 3</Beats></Voice>";
    g.beats = "<Beat id=\"0\"><Rhythm ref=\"0\"/><Notes>0 77</Notes></Beat>"
              "<Beat id=\"1\"><Rhythm ref=\"55\"/><Notes>0</Notes></Beat>"
              "<Beat id=\"2\"><Notes>0</Notes></Beat>"
              "<Beat id=\"3\"><Rhythm ref=\"0\"/><Notes>0</Notes></Beat>";
    g.tracks = "<Track id=\"0\"><Name>G</Name></Track><Track id=\"9\"><Name>H</Name></Track>";
    g.automations = "<Automation><Type>Tempo</Type><Bar>0</Bar><Position>0</Position><Value>100 2</Value></Automation>";

    const auto r = loadFromZip(g.str());
    REQUIRE(r.ok());
    checkConsistent(r);
    CHECK_FALSE(r.warnings.empty());
    CHECK(anyWarningContains(r, "unknown beat 99"));
    CHECK(anyWarningContains(r, "unknown note 77"));
    CHECK(anyWarningContains(r, "unknown voice 9"));
    CHECK(anyWarningContains(r, "unknown bar 5"));
    CHECK(anyWarningContains(r, "Beat 1 has no valid rhythm"));
    CHECK(anyWarningContains(r, "Beat 2 has no rhythm"));
    const auto& score = *r.score;
    REQUIRE(score.masterBars.size() == 2);
    // Beats with an unknown rhythm are dropped; the rest of the voice survives.
    const auto& beats = voiceOf(score, 0, 0).beats;
    REQUIRE(beats.size() == 2);
    CHECK(beats[0].start == Rational(0));
    CHECK(beats[1].start == Rational(1, 4));
    // The second bar refers to a bar that does not exist: an empty bar is created.
    CHECK(score.tracks[0].staves[0].bars[1].voices.empty());
    // Track 9 appears in the track table but not in MasterTrack: it is appended with a warning.
    CHECK(anyWarningContains(r, "not listed in MasterTrack"));
    CHECK(score.tracks.size() == 2);
}

TEST_CASE("unresolved references cost nothing in the second pass", "[gpif][robustness]")
{
    // 10,000 master bars x 16 voice slots that all point at one voice listing a million unknown
    // beat ids used to take hours: every unknown id was revisited for every bar and slot.
    GpifBuilder g;
    g.masterBars = repeated("<MasterBar><Time>4/4</Time><Bars>0</Bars></MasterBar>", 10000);
    g.bars = "<Bar id=\"0\"><Voices>" + repeated("0 ", 16) + "</Voices></Bar>";
    g.voices = "<Voice id=\"0\"><Beats>" + repeated("7 ", 1000000) + "</Beats></Voice>";
    const auto r = loadFromZip(g.str());
    REQUIRE(r.ok());
    checkConsistent(r);
    CHECK(r.score->masterBars.size() == 10000);
    CHECK(r.score->tracks[0].staves[0].bars[9999].voices.empty()); // empty trailing voices are trimmed
    CHECK(anyWarningContains(r, "too many beats"));
}

TEST_CASE("unresolved note and rhythm references are dropped once", "[gpif][robustness]")
{
    GpifBuilder g;
    g.masterBars = repeated("<MasterBar><Time>4/4</Time><Bars>0</Bars></MasterBar>", 20);
    g.voices = "<Voice id=\"0\"><Beats>" + repeated("0 ", 2000) + "</Beats></Voice>";
    g.beats = "<Beat id=\"0\"><Rhythm ref=\"0\"/><Notes>" + repeated("7 ", 100000) + "</Notes></Beat>";
    const auto r = loadFromZip(g.str());
    REQUIRE(r.ok());
    checkConsistent(r);
    CHECK(anyWarningContains(r, "too many notes"));
    CHECK(voiceOf(*r.score, 0, 19).beats.front().isRest);
    // The unknown note ids were reported once for the beat, not once per use.
    CHECK(std::count_if(r.warnings.begin(), r.warnings.end(),
                        [](const std::string& w) { return w.find("unknown note 7") != std::string::npos; }) == 1);
}

TEST_CASE("free text is truncated so that shared beats cannot multiply it", "[gpif][robustness]")
{
    // One beat with a 1 MiB text referenced 2000 times by 20 bars: 40 GB if copied verbatim.
    GpifBuilder g;
    g.masterBars = repeated("<MasterBar><Time>4/4</Time><Bars>0</Bars></MasterBar>", 20);
    g.voices = "<Voice id=\"0\"><Beats>" + repeated("0 ", 2000) + "</Beats></Voice>";
    g.beats = "<Beat id=\"0\"><Rhythm ref=\"0\"/><FreeText>" + std::string(1 << 20, 'A') + "</FreeText></Beat>";
    const auto r = loadFromZip(g.str());
    REQUIRE(r.ok());
    checkConsistent(r);
    for (const std::size_t bar : {std::size_t{0}, std::size_t{19}})
        for (const auto& beat : voiceOf(*r.score, 0, bar).beats)
            CHECK(beat.effects.text.size() == GpifParser::kMaxFreeTextBytes);
}

TEST_CASE("free text is cut on a UTF-8 character boundary", "[gpif][robustness]")
{
    GpifBuilder g;
    g.beats = "<Beat id=\"0\"><Rhythm ref=\"0\"/><FreeText>" + repeated("\xE3\x81\x82", 200) + "</FreeText></Beat>" +
              "<Beat id=\"1\"><Rhythm ref=\"0\"/><FreeText>short</FreeText></Beat>";
    g.voices = "<Voice id=\"0\"><Beats>0 1</Beats></Voice>";
    const auto r = loadFromZip(g.str());
    REQUIRE(r.ok());
    const auto& text = beatOf(*r.score, 0, 0, 0).effects.text;
    CHECK(text.size() <= GpifParser::kMaxFreeTextBytes);
    CHECK(text.size() % 3 == 0); // whole three-byte characters only
    CHECK(text.size() >= GpifParser::kMaxFreeTextBytes - 3);
    CHECK(isValidUtf8(text));
    CHECK(beatOf(*r.score, 0, 0, 1).effects.text == "short");
}

TEST_CASE("the model size budget stops oversized expansion", "[gpif][robustness]")
{
    // A beat with 64 notes referenced 4000 times per bar: the model would need gigabytes.
    GpifBuilder g;
    std::string noteIds;
    g.notes.clear();
    for (int i = 0; i < 64; ++i)
    {
        g.notes += GpifBuilder::note(i, 3, i % 20);
        noteIds += std::to_string(i) + " ";
    }
    g.beats = "<Beat id=\"0\"><Rhythm ref=\"0\"/><Notes>" + noteIds + "</Notes></Beat>";
    g.voices = "<Voice id=\"0\"><Beats>" + repeated("0 ", 4000) + "</Beats></Voice>";
    g.masterBars = repeated("<MasterBar><Time>4/4</Time><Bars>0</Bars></MasterBar>", 100);
    const auto r = loadFromZip(g.str());
    CHECK(r.error == LoadError::TooComplex);
    checkConsistent(r);
}

TEST_CASE("empty voice slots and bars count towards the model size", "[gpif][robustness]")
{
    // 256 tracks x 8 staves x 10,000 bars of (mostly empty) bars would need over a gigabyte.
    GpifBuilder g;
    g.tracks.clear();
    for (int t = 0; t < 256; ++t)
    {
        g.tracks += "<Track id=\"" + std::to_string(t) + "\"><Name>T</Name><Staves>" + repeated("<Staff/>", 8) +
                    "</Staves></Track>";
    }
    g.masterBars = repeated("<MasterBar><Time>4/4</Time><Bars>0</Bars></MasterBar>", 10000);
    const auto r = loadFromZip(g.str());
    CHECK(r.error == LoadError::TooComplex);
    checkConsistent(r);
}

TEST_CASE("absurd numbers are clamped or skipped", "[gpif][robustness]")
{
    GpifBuilder g;
    g.masterBars = "<MasterBar><Time>0/0</Time><Key><AccidentalCount>9999999999</AccidentalCount></Key>"
                   "<Repeat start=\"true\" end=\"true\" count=\"99999999999999\"/><Bars>0</Bars></MasterBar>"
                   "<MasterBar><Time>1/3</Time><Bars>0</Bars>"
                   "<AlternateEndings>0 33 -4 x 99999999999999999999 2</AlternateEndings></MasterBar>"
                   "<MasterBar><Time>-4/4</Time><Bars>0</Bars></MasterBar>"
                   "<MasterBar><Time>abc</Time><Bars>x y -z 99999999999999999999</Bars></MasterBar>";
    g.voices = "<Voice id=\"0\"><Beats>0 1 2 3 4 5 6 7 8 9 99999999999999999999 -1</Beats></Voice>";
    g.beats.clear();
    for (int i = 0; i < 10; ++i)
        g.beats += "<Beat id=\"" + std::to_string(i) + "\"><Rhythm ref=\"" + std::to_string(i) + "\"/><Notes>" +
                   std::to_string(i) + "</Notes></Beat>";
    // Rhythms: tuplet 0:0, huge tuplet, negative tuplet, many dots, unknown note value, huge dot count.
    g.rhythms = "<Rhythm id=\"0\"><NoteValue>Quarter</NoteValue><PrimaryTuplet num=\"0\" den=\"0\"/></Rhythm>"
                "<Rhythm id=\"1\"><NoteValue>Quarter</NoteValue><PrimaryTuplet num=\"99999999\" den=\"3\"/></Rhythm>"
                "<Rhythm id=\"2\"><NoteValue>Quarter</NoteValue><PrimaryTuplet num=\"-3\" den=\"2\"/></Rhythm>"
                "<Rhythm id=\"3\"><NoteValue>Quarter</NoteValue><AugmentationDot count=\"99\"/></Rhythm>"
                "<Rhythm id=\"4\"><NoteValue>Seventeenth</NoteValue></Rhythm>"
                "<Rhythm id=\"5\"><NoteValue>256th</NoteValue><AugmentationDot count=\"-5\"/></Rhythm>"
                "<Rhythm id=\"6\"><NoteValue>Whole</NoteValue><AugmentationDot count=\"99999999999999999999\"/>"
                "<PrimaryTuplet num=\"99\" den=\"1\"/></Rhythm>"
                "<Rhythm id=\"7\"><NoteValue>Whole</NoteValue></Rhythm>"
                "<Rhythm id=\"8\"><NoteValue>Whole</NoteValue></Rhythm>"
                "<Rhythm id=\"9\"><NoteValue>Whole</NoteValue></Rhythm>";
    // Notes: negative / huge frets, strings far outside the tuning.
    g.notes = GpifBuilder::note(0, 3, -5) + GpifBuilder::note(1, 3, 999999999) + GpifBuilder::note(2, 99, 3) +
              GpifBuilder::note(3, -1, 3) + GpifBuilder::note(4, 3, 3) + GpifBuilder::note(5, 2147483647, 0) +
              GpifBuilder::note(6, 3, 5) + GpifBuilder::note(7, 3, 128) + GpifBuilder::note(8, 3, 127) +
              "<Note id=\"9\"><Properties><Property name=\"String\"><String>3</String></Property>"
              "<Property name=\"Fret\"><Fret>x</Fret></Property>"
              "<Property name=\"Midi\"><Number>-9</Number></Property></Properties></Note>";
    g.tracks = "<Track id=\"0\"><Name>G</Name><InstrumentSet><Type>steelGuitar</Type></InstrumentSet>"
               "<Staves><Staff><Properties><Property name=\"CapoFret\"><Fret>-100</Fret></Property>"
               "<Property name=\"Tuning\"><Pitches>999 -5 40 x 99999999999999999999 1 2 3 4 5 6 7 8 9 10 11 12 13 14"
               "</Pitches></Property></Properties></Staff></Staves></Track>";
    g.automations = "<Automation><Type>Tempo</Type><Linear>true</Linear><Bar>9999</Bar><Position>0</Position>"
                    "<Value>100 2</Value></Automation>"
                    "<Automation><Type>Tempo</Type><Bar>-3</Bar><Position>0</Position><Value>100 2</Value></Automation>"
                    "<Automation><Type>Tempo</Type><Bar>99999999999999999999</Bar><Value>100 2</Value></Automation>"
                    "<Automation><Type>Tempo</Type><Bar>0</Bar><Position>nan</Position><Value>0 2</Value></Automation>"
                    "<Automation><Type>Tempo</Type><Bar>0</Bar><Position>5</Position><Value>1e99 2</Value></Automation>"
                    "<Automation><Type>Tempo</Type><Bar>0</Bar><Position>-5</Position><Value>abc</Value></Automation>"
                    "<Automation><Type>Tempo</Type><Bar>1</Bar><Position>7</Position><Value>150 99</Value></Automation>"
                    "<Automation><Type>Tempo</Type><Bar>0</Bar><Value></Value></Automation>"
                    "<Automation><Type>Tempo</Type></Automation>"
                    "<Automation/>";

    const auto r = loadFromZip(g.str());
    REQUIRE(r.ok());
    checkConsistent(r);
    const auto& score = *r.score;
    CHECK_FALSE(r.warnings.empty());

    // Time signatures fall back to 4/4; key and repeat values are clamped.
    REQUIRE(score.masterBars.size() == 4);
    for (const auto& mb : score.masterBars)
    {
        CHECK(mb.timeSig.numerator == 4);
        CHECK(mb.timeSig.denominator == 4);
    }
    CHECK(score.masterBars[0].keySig.accidentalCount == 7);
    CHECK(score.masterBars[0].repeatEndCount == 999);
    CHECK(score.masterBars[1].alternateEndingsMask == 0b10);
    CHECK(score.tracks[0].capo == 0);
    CHECK(score.tracks[0].tuningMidi.size() == static_cast<std::size_t>(GpifParser::kMaxStrings));
    for (const int pitch : score.tracks[0].tuningMidi)
    {
        CHECK(pitch >= 0);
        CHECK(pitch <= 127);
    }

    // Only the one valid tempo (bar 2, position clamped to 1, unit 99 treated as quarter) survives.
    REQUIRE(score.tempos.size() == 1);
    CHECK(score.tempos[0].barIndex == 1);
    CHECK(score.tempos[0].positionRatio == 1.0);
    CHECK(score.tempos[0].bpmQuarter == 150.0);

    // Notes: only plausible ones are kept.
    for (std::size_t bar = 0; bar < score.masterBars.size(); ++bar)
    {
        for (const auto& voice : score.tracks[0].staves[0].bars[bar].voices)
        {
            for (const auto& beat : voice.beats)
            {
                CHECK_FALSE(beat.start.isNegative());
                CHECK(beat.duration > Rational());
                for (const auto& note : beat.notes)
                {
                    CHECK(note.fret >= 0);
                    CHECK(note.fret <= 127);
                    CHECK(note.string >= 1);
                    CHECK(note.midiPitch >= 0);
                    CHECK(note.midiPitch <= 127);
                }
            }
        }
    }
    // Rhythm 0 (tuplet 0:0) is a plain quarter note; its note (fret -5) is dropped.
    const auto& bar0 = score.tracks[0].staves[0].bars[0].voices.at(0).beats;
    REQUIRE_FALSE(bar0.empty());
    CHECK(bar0[0].duration == Rational(1, 4));
    CHECK(bar0[0].tupletNumerator == 1);
    CHECK(bar0[0].isRest);
}

TEST_CASE("degenerate numbers are rejected instead of read as zero", "[gpif][robustness]")
{
    GpifBuilder g;
    for (const char* bad : {"e 2", "- 2", ". 2", "1e 2", "1e+ 2", "+ 2", "-.e3 2", "0x10 2", "1,5 2", "nan 2", "inf 2"})
        g.automations +=
            std::string("<Automation><Type>Tempo</Type><Bar>0</Bar><Value>") + bad + "</Value></Automation>";
    // Valid spellings are accepted.
    g.automations += "<Automation><Type>Tempo</Type><Bar>0</Bar><Position>.5</Position><Value>1.5e2 2</Value>"
                     "</Automation>";
    g.automations += "<Automation><Type>Tempo</Type><Bar>0</Bar><Position>+0.25</Position><Value> 90. 2</Value>"
                     "</Automation>";
    const auto r = loadFromZip(g.str());
    REQUIRE(r.ok());
    REQUIRE(r.score->tempos.size() == 2);
    CHECK(r.score->tempos[0].positionRatio == 0.25);
    CHECK(r.score->tempos[0].bpmQuarter == 90.0);
    CHECK(r.score->tempos[1].positionRatio == 0.5);
    CHECK(r.score->tempos[1].bpmQuarter == 150.0);
}

TEST_CASE("invalid UTF-8 produced by character references is replaced", "[gpif][robustness]")
{
    GpifBuilder g;
    g.title = "x";
    std::string xml = g.str();
    const std::string marker = "<![CDATA[x]]>";
    const auto at = xml.find(marker);
    REQUIRE(at != std::string::npos);
    // Valid references and text survive.
    auto good = xml;
    good.replace(at, marker.size(), "a\xC3\xA9&#x41;b&#10;c&#x10FFFF;d");
    const auto r = loadFromZip(good);
    REQUIRE(r.ok());
    const auto& title = r.score->metadata.title;
    CHECK(isValidUtf8(title));
    CHECK(title.find(char(0)) == std::string::npos);
    CHECK(title.front() == 'a');
    CHECK(title.find("\xC3\xA9") != std::string::npos); // valid text survives
    CHECK(title.find("Ab") != std::string::npos);

    // References that would put invalid text (NUL, surrogates, beyond Unicode) into the DOM are refused by the pre-scan.
    for (const char* bad : {"&#xD800;", "&#x110000;", "&#0;", "&#99999999999;", "&#xFFFFFFFF;"})
    {
        CAPTURE(bad);
        auto hostile = xml;
        hostile.replace(at, marker.size(), std::string("a\xC3\xA9") + bad + "b");
        CHECK(loadFromZip(hostile).error == LoadError::MalformedXml);
    }
    // (a noncharacter is valid Unicode and is made safe by the text sanitizer)
    auto nonCharacter = xml;
    nonCharacter.replace(at, marker.size(), "a&#xFFFE;f");
    const auto n = loadFromZip(nonCharacter);
    REQUIRE(n.ok());
    CHECK(isValidUtf8(n.score->metadata.title));
}

TEST_CASE("duplicate ids keep the first definition", "[gpif][robustness]")
{
    GpifBuilder g;
    g.voices = "<Voice id=\"0\"><Beats>0 0</Beats></Voice><Voice id=\"0\"><Beats>1 1 1 1</Beats></Voice>";
    g.beats = "<Beat id=\"0\"><Rhythm ref=\"0\"/><Notes>0</Notes></Beat>"
              "<Beat id=\"0\"><Rhythm ref=\"0\"/><Notes>1</Notes></Beat>";
    g.notes = GpifBuilder::note(0, 3, 1) + GpifBuilder::note(0, 3, 9);
    g.rhythms = "<Rhythm id=\"0\"><NoteValue>Half</NoteValue></Rhythm>"
                "<Rhythm id=\"0\"><NoteValue>Whole</NoteValue></Rhythm>";
    const auto r = loadFromZip(g.str());
    REQUIRE(r.ok());
    CHECK(anyWarningContains(r, "Duplicate"));
    const auto& beats = voiceOf(*r.score, 0, 0).beats;
    REQUIRE(beats.size() == 2);
    CHECK(beats[0].duration == Rational(1, 2));
    CHECK(beats[1].start == Rational(1, 2));
    REQUIRE(beats[0].notes.size() == 1);
    CHECK(beats[0].notes[0].fret == 1);
}

TEST_CASE("a beat referenced many times is expanded within the work budget", "[gpif][robustness]")
{
    // GP deduplicates, so the model may legitimately be larger than the file; a modest amount of
    // sharing must keep working.
    GpifBuilder g;
    g.voices = "<Voice id=\"0\"><Beats>" + repeated("2 ", 2000) + "</Beats></Voice>"; // beat 2 is a rest
    g.masterBars = repeated("<MasterBar><Time>4/4</Time><Bars>0</Bars></MasterBar>", 100);
    const auto r = loadFromZip(g.str());
    REQUIRE(r.ok());
    CHECK(voiceOf(*r.score, 0, 99).beats.size() == 2000);
    checkConsistent(r);
}

TEST_CASE("unknown elements and properties produce aggregated warnings", "[gpif][robustness]")
{
    GpifBuilder g;
    g.notes = "<Note id=\"0\"><Mystery/><Properties><Property name=\"Zzz\"><Number>1</Number></Property>"
              "</Properties></Note>"
              "<Note id=\"1\"><Mystery/><Properties><Property name=\"Zzz\"><Number>1</Number></Property>"
              "<Property name=\"String\"><String>3</String></Property>"
              "<Property name=\"Fret\"><Fret>2</Fret></Property></Properties></Note>";
    const auto r = loadFromZip(g.str());
    REQUIRE(r.ok());
    const auto count = [&](const std::string& text)
    {
        return std::count_if(r.warnings.begin(), r.warnings.end(),
                             [&](const std::string& w) { return w.find(text) != std::string::npos; });
    };
    CHECK(count("note element 'Mystery'") == 1); // one aggregated line, not one per occurrence
    CHECK(count("note property 'Zzz'") == 1);
}

TEST_CASE("the warning list has a hard upper bound", "[gpif][robustness]")
{
    // Hundreds of distinct unknown names (below the distinct-name limit) plus thousands of dangling references.
    GpifBuilder g;
    g.notes.clear();
    for (int i = 0; i < 3000; ++i)
        g.notes += "<Note id=\"" + std::to_string(i) + "\"><X" + std::to_string(i % 600) + "/></Note>";
    g.beats.clear();
    for (int i = 0; i < 3000; ++i)
        g.beats += "<Beat id=\"" + std::to_string(i) + "\"><Rhythm ref=\"9" + std::to_string(i) + "\"/></Beat>";
    g.masterBars = repeated("<MasterBar><Time>x</Time><Bars>5</Bars></MasterBar>", 500);
    const auto r = loadFromZip(g.str());
    REQUIRE(r.ok());
    CHECK(r.warnings.size() <= GpifParser::kMaxWarnings);
    CHECK(r.warnings.size() > 100); // the cap was actually reached
    CHECK(anyWarningContains(r, "further warnings were suppressed"));
}

TEST_CASE("alternate endings are read as a list of pass numbers", "[gpif][robustness]")
{
    GpifBuilder g;
    g.masterBars = "<MasterBar><Time>4/4</Time><Bars>0</Bars><AlternateEndings>1 2</AlternateEndings></MasterBar>"
                   "<MasterBar><Time>4/4</Time><Bars>0</Bars><AlternateEndings>3</AlternateEndings></MasterBar>"
                   "<MasterBar><Time>4/4</Time><Bars>0</Bars>"
                   "<AlternateEndings>32 33 0 -1 abc</AlternateEndings></MasterBar>";
    const auto r = loadFromZip(g.str());
    REQUIRE(r.ok());
    CHECK(r.score->masterBars[0].alternateEndingsMask == 0b011);
    CHECK(r.score->masterBars[1].alternateEndingsMask == 0b100);
    CHECK(r.score->masterBars[2].alternateEndingsMask == (std::uint32_t{1} << 31));
    CHECK(anyWarningContains(r, "alternate ending"));
}

TEST_CASE("unknown directions are skipped, known ones kept", "[gpif][robustness]")
{
    GpifBuilder g;
    g.masterBars = "<MasterBar><Time>4/4</Time><Bars>0</Bars><Directions><Target>Segno</Target>"
                   "<Target>Nope</Target><Jump>DaCapo</Jump><Jump>Nope</Jump><Jump>DaDoubleCoda</Jump></Directions>"
                   "<Section><Letter>A</Letter><Text>Intro</Text></Section>"
                   "<TripletFeel>Dotted16th</TripletFeel></MasterBar>";
    const auto r = loadFromZip(g.str());
    REQUIRE(r.ok());
    const auto& mb = r.score->masterBars[0];
    CHECK(mb.targets == std::vector<DirectionTarget>{DirectionTarget::Segno});
    CHECK(mb.jumps == std::vector<DirectionJump>{DirectionJump::DaCapo, DirectionJump::DaDoubleCoda});
    REQUIRE(mb.section.has_value());
    CHECK(mb.section->letter == "A");
    CHECK(mb.section->text == "Intro");
    CHECK(mb.tripletFeel == TripletFeel::Dotted16th);
    CHECK(anyWarningContains(r, "Nope"));
}

TEST_CASE("a multi-staff track consumes one bar per staff", "[gpif][robustness]")
{
    GpifBuilder g;
    g.tracks = "<Track id=\"0\"><Name>Piano</Name><InstrumentSet><Type>piano</Type></InstrumentSet><Staves>"
               "<Staff><Properties/></Staff><Staff><Properties/></Staff></Staves></Track>"
               "<Track id=\"1\"><Name>G</Name><InstrumentSet><Type>steelGuitar</Type></InstrumentSet><Staves>"
               "<Staff><Properties><Property name=\"Tuning\"><Pitches>40 45 50 55 59 64</Pitches></Property>"
               "</Properties></Staff></Staves></Track>";
    g.automations = "";
    g.masterBars = "<MasterBar><Time>4/4</Time><Bars>0 1 2</Bars></MasterBar>";
    g.bars = "<Bar id=\"0\"><Voices>0 -1</Voices></Bar><Bar id=\"1\"><Clef>F4</Clef><Voices>1 -1</Voices></Bar>"
             "<Bar id=\"2\"><Voices>2 -1</Voices></Bar>";
    g.voices = "<Voice id=\"0\"><Beats>0</Beats></Voice><Voice id=\"1\"><Beats>1</Beats></Voice>"
               "<Voice id=\"2\"><Beats>2</Beats></Voice>";
    g.beats = "<Beat id=\"0\"><Rhythm ref=\"0\"/><Notes>0</Notes></Beat><Beat id=\"1\"><Rhythm ref=\"0\"/></Beat>"
              "<Beat id=\"2\"><Rhythm ref=\"0\"/><Notes>1</Notes></Beat>";
    g.notes = "<Note id=\"0\"><Properties><Property name=\"Midi\"><Number>60</Number></Property></Properties>"
              "</Note>" +
              GpifBuilder::note(1, 0, 0);
    // The master track lists only track 0; the second track is appended in document order.
    const auto r = loadFromZip(g.str());
    REQUIRE(r.ok());
    const auto& score = *r.score;
    REQUIRE(score.tracks.size() == 2);
    CHECK(score.tracks[0].instrument == InstrumentKind::Other);
    REQUIRE(score.tracks[0].staves.size() == 2);
    CHECK(score.tracks[0].staves[1].bars[0].clef == Clef::F4);
    CHECK(score.tracks[0].staves[0].bars[0].voices.at(0).beats.at(0).notes.at(0).midiPitch == 60);
    CHECK(score.tracks[0].staves[1].bars[0].voices.at(0).beats.at(0).isRest);
    // The guitar track received the third bar of the master bar (id 2), not the second.
    CHECK(score.tracks[1].staves[0].bars[0].voices.at(0).beats.at(0).notes.at(0).string == 6);
}

TEST_CASE("mutated documents never crash the parser", "[gpif][robustness][mutation]")
{
    // Deterministic: fixed seed, fixed number of rounds. Only "no crash" (and no hang) is asserted,
    // plus the invariants of LoadResult and of the beat positions.
    const std::vector<std::string> snippets = {"<Beat id=\"0\">",
                                               "</Notes>",
                                               "-1",
                                               "99999999999",
                                               "0",
                                               "<Rhythm ref=\"7\"/>",
                                               "\"\"",
                                               "<",
                                               ">",
                                               "/>",
                                               "&",
                                               "<![CDATA[",
                                               "]]>",
                                               "<MasterBar>",
                                               "</Bars>",
                                               "1e400",
                                               "-0",
                                               " ",
                                               "4/0",
                                               "Quarter",
                                               "<Note id=\"1\">"};

    struct Target
    {
        const char* name;
        int rounds;
    };
    for (const Target target :
         {Target{"simple_44", 150}, Target{"techniques", 150}, Target{"multitrack", 60}, Target{"tempo", 120}})
    {
        CAPTURE(target.name);
        const std::string original = fixtureXml(target.name);
        REQUIRE_FALSE(original.empty());

        std::mt19937 rng(0xC0FFEEu);
        for (int round = 0; round < target.rounds; ++round)
        {
            std::string text = original;
            const int edits = 1 + static_cast<int>(rng() % 4);
            for (int e = 0; e < edits && !text.empty(); ++e)
            {
                const auto pos = static_cast<std::size_t>(rng() % text.size());
                switch (rng() % 7)
                {
                case 0: // flip a byte
                    text[pos] = static_cast<char>(rng() & 0xFF);
                    break;
                case 1: // delete a range
                    text.erase(pos, static_cast<std::size_t>(1 + rng() % 60));
                    break;
                case 2: // duplicate a range
                {
                    const auto len = static_cast<std::size_t>(1 + rng() % 200);
                    text.insert(pos, text.substr(pos, len));
                    break;
                }
                case 3: // insert a snippet
                    text.insert(pos, snippets[rng() % snippets.size()]);
                    break;
                case 4: // truncate
                    text.resize(pos);
                    break;
                default: // replace a number: keeps the XML well-formed, so the content logic is exercised
                {
                    static const char* const kNumbers[] = {"0", "-1", "7", "99999999999", "255", "127", "1000"};
                    const auto digit = text.find_first_of("0123456789", pos);
                    if (digit != std::string::npos)
                    {
                        auto end = digit;
                        while (end < text.size() && text[end] >= '0' && text[end] <= '9')
                            ++end;
                        text.replace(digit, end - digit, kNumbers[rng() % 7]);
                    }
                    break;
                }
                }
            }

            const auto r = GpifParser::parse(text);
            checkConsistent(r);
            if (r.ok())
            {
                for (const auto& track : r.score->tracks)
                    for (const auto& staff : track.staves)
                        for (const auto& bar : staff.bars)
                            for (const auto& voice : bar.voices)
                                for (const auto& beat : voice.beats)
                                {
                                    REQUIRE_FALSE(beat.start.isNegative());
                                    REQUIRE(beat.duration > Rational());
                                }
            }
        }
    }
}

TEST_CASE("many distinct XML names are rejected quickly", "[gpif][robustness]")
{
    // juce::XmlDocument interns every element and attribute name in a global sorted array with O(n)
    // insertion. With a million unique names that takes minutes, so the pre-scan limits them.
    std::string elements = "<GPIF>";
    std::string attributes = "<GPIF>";
    for (int i = 0; i < 5000; ++i)
    {
        elements += "<e" + std::to_string(i) + "/>";
        attributes += "<y a" + std::to_string(5000 - i) + "=\"\"/>";
    }
    elements += "</GPIF>";
    attributes += "</GPIF>";
    CHECK(GpifParser::parse(elements).error == LoadError::TooComplex);
    CHECK(GpifParser::parse(attributes).error == LoadError::TooComplex);

    // Many attributes on one element, and many repeated uses of the same few names, are different.
    std::string wide = "<GPIF><y";
    for (int i = 0; i < GpifParser::kMaxAttributesPerElement + 1; ++i)
        wide += " a" + std::to_string(i) + "=\"\"";
    CHECK(GpifParser::parse(wide + "/></GPIF>").error == LoadError::TooComplex);
    CHECK(GpifParser::parse("<GPIF>" + repeated("<y a=\"1\" b=\"2\"/>", 50000) + "</GPIF>").error ==
          LoadError::EmptyScore);
}

TEST_CASE("NUL bytes are rejected up front", "[gpif][robustness]")
{
    const std::string xml = GpifBuilder().str();
    for (const std::size_t at : {std::size_t{0}, xml.size() / 2, xml.size() - 1})
    {
        std::string withNul = xml;
        withNul.insert(at, 1, '\0');
        const auto r = GpifParser::parse(withNul);
        CAPTURE(at);
        CHECK(r.error == LoadError::MalformedXml);
        CHECK(r.message.find("NUL") != std::string::npos);
    }
}

TEST_CASE("file-controlled text is truncated in the model and in warnings", "[gpif][robustness]")
{
    const std::string huge(1 << 20, 'x');
    GpifBuilder g;
    g.title = huge;
    g.tracks = "<Track id=\"0\"><Name>" + huge + "</Name><ShortName>" + huge + "</ShortName></Track>";
    g.masterBars = "<MasterBar><Time>" + huge + "</Time><Bars>0</Bars><Section><Letter>" + huge + "</Letter><Text>" +
                   huge + "</Text></Section><Directions><Target>" + huge + "</Target></Directions></MasterBar>";
    g.automations = "<Automation><Type>Tempo</Type><Bar>0</Bar><Value>" + huge + "</Value></Automation>";
    const auto r = loadFromZip(g.str());
    REQUIRE(r.ok());

    CHECK(r.score->metadata.title.size() == GpifParser::kMaxMetadataBytes);
    CHECK(r.score->tracks[0].name.size() == GpifParser::kMaxNameBytes);
    CHECK(r.score->tracks[0].shortName.size() == GpifParser::kMaxNameBytes);
    REQUIRE(r.score->masterBars[0].section.has_value());
    CHECK(r.score->masterBars[0].section->text.size() == GpifParser::kMaxNameBytes);
    CHECK(r.score->masterBars[0].section->letter.size() <= 32);

    CHECK_FALSE(r.warnings.empty());
    for (const auto& warning : r.warnings)
        CHECK(warning.size() < 300);
    CHECK(anyWarningContains(r, "no staff"));
}

TEST_CASE("truncation never splits a multi-byte character in names", "[gpif][robustness]")
{
    GpifBuilder g;
    g.tracks = "<Track id=\"0\"><Name>" + repeated("\xF0\x9F\x8E\xB8", 300) + "</Name></Track>"; // 4-byte characters
    const auto r = loadFromZip(g.str());
    REQUIRE(r.ok());
    const auto& name = r.score->tracks[0].name;
    CHECK(name.size() == GpifParser::kMaxNameBytes); // 256 is a multiple of 4
    CHECK(isValidUtf8(name));
    for (const auto& warning : r.warnings)
        CHECK(isValidUtf8(warning));
}

TEST_CASE("duplicate jumps and targets of a master bar are collapsed", "[gpif][robustness]")
{
    GpifBuilder g;
    g.masterBars = "<MasterBar><Time>4/4</Time><Bars>0</Bars><Directions>"
                   "<Target>Segno</Target><Target>Coda</Target><Target>Segno</Target><Target>Coda</Target>"
                   "<Jump>DaCapo</Jump><Jump>DaCoda</Jump><Jump>DaCapo</Jump><Jump>DaSegno</Jump><Jump>DaCoda</Jump>"
                   "</Directions></MasterBar>";
    const auto r = loadFromZip(g.str());
    REQUIRE(r.ok());
    const auto& mb = r.score->masterBars[0];
    // First-occurrence order is kept.
    CHECK(mb.targets == std::vector<DirectionTarget>{DirectionTarget::Segno, DirectionTarget::Coda});
    CHECK(mb.jumps == std::vector<DirectionJump>{DirectionJump::DaCapo, DirectionJump::DaCoda, DirectionJump::DaSegno});
}

TEST_CASE("hundreds of thousands of repeated jumps neither bloat the model nor slow the expansion",
          "[gpif][robustness]")
{
    GpifBuilder g;
    g.masterBars = "<MasterBar><Time>4/4</Time><Bars>0</Bars><Directions>" + repeated("<Jump>DaCoda</Jump>", 200000) +
                   repeated("<Target>Coda</Target>", 200000) + "</Directions></MasterBar>" +
                   "<MasterBar><Time>4/4</Time><Bars>0</Bars></MasterBar>";

    const auto start = std::chrono::steady_clock::now();
    const auto r = loadFromZip(g.str());
    REQUIRE(r.ok());
    CHECK(r.score->masterBars[0].jumps == std::vector<DirectionJump>{DirectionJump::DaCoda});
    CHECK(r.score->masterBars[0].targets == std::vector<DirectionTarget>{DirectionTarget::Coda});

    const auto expansion = expandRepeats(*r.score);
    CHECK_FALSE(expansion.truncated);
    CHECK(expansion.bars.size() == 2);

    // The unfixed code needed seconds for 1.4M entries; allow a very generous bound for slow CI.
    const auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - start);
    CHECK(elapsed.count() < 20);
}

TEST_CASE("an attribute made of entities is rejected before juce::XmlDocument sees it", "[gpif][robustness][xml]")
{
    // juce::XmlDocument parses such a value in quadratic time (about 4 s for 2 MiB, tens of minutes
    // for 32 MiB) and cannot be cancelled, so the pre-scan has to refuse it quickly.
    for (const std::size_t mib : {std::size_t{1}, std::size_t{30}})
    {
        const std::string xml = "<GPIF><a b=\"" + repeated("&amp;", mib * 1024 * 1024 / 5) + "\"/></GPIF>";
        const auto start = std::chrono::steady_clock::now();
        const auto result = GpifParser::parse(xml);
        const auto seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        CAPTURE(mib, seconds);
        CHECK(result.error == LoadError::TooComplex);
        CHECK(seconds < 2.0);
    }

    // A plain oversize value (no entities) is refused as well.
    const std::string longValue = "<GPIF><a b=\"" + std::string(1024 * 1024, 'x') + "\"/></GPIF>";
    CHECK(GpifParser::parse(longValue).error == LoadError::TooComplex);
}
