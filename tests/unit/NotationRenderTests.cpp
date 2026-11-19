// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// Tests of the notation that Phase 3b draws: rhythm below the staff, symbols and techniques above it,
// spans across bar lines and systems, the variable height of systems and the limits.

#include "TestSupport.h"

#include "core/layout/CursorMapping.h"
#include "core/layout/FontMetrics.h"
#include "core/layout/LayoutDump.h"
#include "core/layout/LayoutEngine.h"
#include "core/layout/PinnedHeader.h"
#include "core/layout/SmuflMetrics.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <optional>
#include <random>
#include <string>
#include <variant>

using namespace tss::test;
using Catch::Approx;

namespace
{

const FontMetrics kMetrics = FontMetrics::nominal();

// Code points used by the layout.
constexpr std::uint32_t kFlag8th = 0xE241;
constexpr std::uint32_t kFlag16th = 0xE243;
constexpr std::uint32_t kFlag32nd = 0xE245;
constexpr std::uint32_t kAugDot = 0xE1E7;
constexpr std::uint32_t kTuplet3 = 0xE883;
constexpr std::uint32_t kTuplet5 = 0xE885;
constexpr std::uint32_t kQuarterNoteMark = 0xECA5;
constexpr std::uint32_t kVibrato = 0xEAB2;
constexpr std::uint32_t kWideVibrato = 0xEAB3;
constexpr std::uint32_t kRestQuarter = 0xE4E5;

LayoutSettings settingsFor(double width, int track = 0)
{
    LayoutSettings settings;
    settings.trackIndex = track;
    settings.availableWidth = width;
    return settings;
}

LayoutResult mustLayout(const ScoreModel& score, const LayoutSettings& settings)
{
    auto result = layoutScore(score, settings, kMetrics);
    REQUIRE(result.has_value());
    return std::move(*result);
}

Track makeGuitarTrack(int strings = 6)
{
    Track track;
    track.name = "Guitar";
    track.instrument = InstrumentKind::Guitar;
    const int open[] = {64, 59, 55, 50, 45, 40, 35, 30, 25, 20, 15, 10, 5, 0};
    for (int s = 0; s < strings; ++s)
        track.tuningMidi.push_back(open[s % 14]);
    track.staves.emplace_back();
    return track;
}

Note makeNote(int string, int fret)
{
    Note note;
    note.string = string;
    note.fret = fret;
    return note;
}

/** A beat of base value 1/valueDen with `dots` dots and an optional tuplet ratio. */
Beat makeBeat(Rational start, int valueDen, std::vector<Note> notes, int dots = 0, int tupletNum = 1, int tupletDen = 1,
              bool rest = false)
{
    Beat beat;
    beat.start = start;
    beat.noteValue = Rational(1, valueDen);
    Rational duration = beat.noteValue;
    Rational add = beat.noteValue;
    for (int d = 0; d < dots; ++d)
    {
        add = add / Rational(2, 1);
        duration += add;
    }
    beat.dots = dots;
    beat.tupletNumerator = tupletNum;
    beat.tupletDenominator = tupletDen;
    if (tupletNum > 1)
        duration = duration * Rational(tupletDen, tupletNum);
    beat.duration = duration;
    beat.isRest = rest;
    beat.notes = std::move(notes);
    return beat;
}

/** Eight eighth notes in 4/4 on string 3, as a voice. */
Voice eighthsVoice()
{
    Voice voice;
    for (int i = 0; i < 8; ++i)
        voice.beats.push_back(makeBeat(Rational(i, 8), 8, {makeNote(3, i)}));
    return voice;
}

/** A score of the given bars (each a vector of voices) in 4/4 unless `masters` says otherwise. */
ScoreModel buildScore(std::vector<std::vector<Voice>> bars, std::vector<MasterBar> masters = {}, int strings = 6)
{
    ScoreModel score;
    Track track = makeGuitarTrack(strings);
    for (std::size_t b = 0; b < bars.size(); ++b)
    {
        score.masterBars.push_back(b < masters.size() ? masters[b] : MasterBar{});
        Bar bar;
        bar.voices = std::move(bars[b]);
        track.staves[0].bars.push_back(std::move(bar));
    }
    score.tracks.push_back(std::move(track));
    return score;
}

ScoreModel oneBar(std::vector<Voice> voices, MasterBar master = {})
{
    std::vector<std::vector<Voice>> bars;
    bars.push_back(std::move(voices));
    return buildScore(std::move(bars), {master});
}

template<typename T> std::size_t countOf(const LayoutResult& layout)
{
    std::size_t total = 0;
    for (const auto& system : layout.systems)
        for (const auto& primitive : system.primitives)
            if (std::holds_alternative<T>(primitive))
                ++total;
    return total;
}

std::size_t countGlyph(const LayoutResult& layout, std::uint32_t codepoint)
{
    std::size_t total = 0;
    for (const auto& system : layout.systems)
        for (const auto& primitive : system.primitives)
            if (const auto* glyph = std::get_if<Glyph>(&primitive))
                if (glyph->codepoint == codepoint)
                    ++total;
    return total;
}

std::vector<std::string> textsOf(const LayoutResult& layout, TextRole role)
{
    std::vector<std::string> out;
    for (const auto& system : layout.systems)
        for (const auto& primitive : system.primitives)
            if (const auto* text = std::get_if<Text>(&primitive))
                if (text->role == role)
                    out.push_back(text->utf8);
    return out;
}

/** Filled rectangles (beams): the Fill rectangles of the layout. */
std::size_t countFillRects(const LayoutResult& layout)
{
    std::size_t total = 0;
    for (const auto& system : layout.systems)
        for (const auto& primitive : system.primitives)
            if (const auto* rect = std::get_if<Rect>(&primitive))
                if (rect->role == RectRole::Fill)
                    ++total;
    return total;
}

/** Vertical lines below the staff: the stems. */
std::vector<Line> stemsOf(const LayoutResult& layout)
{
    std::vector<Line> out;
    for (const auto& system : layout.systems)
        for (const auto& primitive : system.primitives)
            if (const auto* line = std::get_if<Line>(&primitive))
                if (line->x1 == line->x2 && line->y1 > system.staffBottom + 0.5f)
                    out.push_back(*line);
    return out;
}

std::size_t countPaths(const LayoutResult& layout, bool fill, bool dashed = false)
{
    std::size_t total = 0;
    for (const auto& system : layout.systems)
        for (const auto& primitive : system.primitives)
            if (const auto* path = std::get_if<Path>(&primitive))
                if (path->fill == fill && (path->dashOn > 0.0f) == dashed)
                    ++total;
    return total;
}

ScoreModel loadFixtureModel(const std::string& name)
{
    auto loaded = loadFixture(name);
    REQUIRE(loaded.ok());
    return std::move(*loaded.score);
}

constexpr double kUnit = 11.0;

} // namespace

// ---------------------------------------------------------------------------------------------
// Rhythm
// ---------------------------------------------------------------------------------------------

TEST_CASE("Rhythm: stems follow the note value, a rest has none", "[layout][notation][rhythm]")
{
    Voice voice;
    voice.beats.push_back(makeBeat(Rational(0, 1), 2, {makeNote(3, 1)}));              // half: short stem
    voice.beats.push_back(makeBeat(Rational(1, 2), 4, {makeNote(3, 2)}));              // quarter: full stem
    voice.beats.push_back(makeBeat(Rational(3, 4), 4, {}, 0, 1, 1, true));             // rest
    const auto layout = mustLayout(oneBar({voice}), settingsFor(900.0));

    const auto stems = stemsOf(layout);
    REQUIRE(stems.size() == 2);
    const double half = std::abs(stems[0].y2 - stems[0].y1);
    const double quarter = std::abs(stems[1].y2 - stems[1].y1);
    CHECK(half == Approx(1.5 * kUnit).margin(0.1));
    CHECK(quarter == Approx(2.6 * kUnit).margin(0.1));
    // Stems start below the bottom line and point down.
    for (const auto& stem : stems)
        CHECK(std::min(stem.y1, stem.y2) > layout.systems[0].staffBottom);
    CHECK(countGlyph(layout, kRestQuarter) == 1);
}

TEST_CASE("Rhythm: a whole note has no stem", "[layout][notation][rhythm]")
{
    Voice voice;
    voice.beats.push_back(makeBeat(Rational(0, 1), 1, {makeNote(3, 1)}));
    const auto layout = mustLayout(oneBar({voice}), settingsFor(900.0));
    CHECK(stemsOf(layout).empty());
    CHECK(countFillRects(layout) == 0);
}

TEST_CASE("Rhythm: beamed eighths have stems and one beam per group, a lone eighth has a flag", "[layout][notation][rhythm]")
{
    const auto beamed = mustLayout(oneBar({eighthsVoice()}), settingsFor(900.0));
    CHECK(stemsOf(beamed).size() == 8);
    CHECK(countFillRects(beamed) == 4); // 4/4: a group per beat
    CHECK(countGlyph(beamed, kFlag8th) == 0);

    // One eighth between rests: it is alone and gets a flag.
    Voice voice;
    voice.beats.push_back(makeBeat(Rational(0, 1), 8, {}, 0, 1, 1, true));
    voice.beats.push_back(makeBeat(Rational(1, 8), 8, {makeNote(3, 5)}));
    voice.beats.push_back(makeBeat(Rational(1, 4), 4, {}, 0, 1, 1, true));
    const auto lone = mustLayout(oneBar({voice}), settingsFor(900.0));
    CHECK(stemsOf(lone).size() == 1);
    CHECK(countFillRects(lone) == 0);
    CHECK(countGlyph(lone, kFlag8th) == 1);
}

TEST_CASE("Rhythm: sixteenths and thirty-seconds get two and three flags", "[layout][notation][rhythm]")
{
    Voice voice;
    voice.beats.push_back(makeBeat(Rational(0, 1), 16, {makeNote(3, 1)}));
    voice.beats.push_back(makeBeat(Rational(1, 4), 32, {makeNote(3, 2)}));
    const auto layout = mustLayout(oneBar({voice}), settingsFor(900.0));
    CHECK(countGlyph(layout, kFlag16th) == 1);
    CHECK(countGlyph(layout, kFlag32nd) == 1);
    CHECK(countGlyph(layout, kFlag8th) == 0);
}

TEST_CASE("Rhythm: secondary beams and stubs for a dotted eighth and a sixteenth", "[layout][notation][rhythm]")
{
    Voice voice;
    voice.beats.push_back(makeBeat(Rational(0, 1), 8, {makeNote(3, 1)}, 1));    // dotted eighth, 3/16
    voice.beats.push_back(makeBeat(Rational(3, 16), 16, {makeNote(3, 2)}));     // sixteenth
    const auto layout = mustLayout(oneBar({voice}), settingsFor(900.0));
    // The primary beam joins them; the sixteenth has a stub of the second beam (the dotted note has none).
    CHECK(countFillRects(layout) == 2);
    CHECK(countGlyph(layout, kAugDot) == 1);

    // Two sixteenths: a full second beam.
    Voice pair;
    pair.beats.push_back(makeBeat(Rational(0, 1), 16, {makeNote(3, 1)}));
    pair.beats.push_back(makeBeat(Rational(1, 16), 16, {makeNote(3, 2)}));
    CHECK(countFillRects(mustLayout(oneBar({pair}), settingsFor(900.0))) == 2);
}

TEST_CASE("Rhythm: the beam groups of the bar decide where beams break", "[layout][notation][rhythm]")
{
    MasterBar master;
    master.timeSig = {7, 8};
    Voice voice;
    for (int i = 0; i < 7; ++i)
        voice.beats.push_back(makeBeat(Rational(i, 8), 8, {makeNote(3, i)}));

    // Default for 7/8: 2+2+3.
    const auto plain = mustLayout(oneBar({voice}, master), settingsFor(900.0));
    CHECK(countFillRects(plain) == 3);
    CHECK(countGlyph(plain, kFlag8th) == 0);

    // The bar's own groups win: 4+3 is two beams.
    master.beamGroups = {4, 3};
    master.beamGroupUnit = 8;
    const auto grouped = mustLayout(oneBar({voice}, master), settingsFor(900.0));
    CHECK(countFillRects(grouped) == 2);
    CHECK(countGlyph(grouped, kFlag8th) == 0);

    // A group list that does not add up to the bar is ignored: back to the default.
    master.beamGroups = {4, 4};
    const auto broken = mustLayout(oneBar({voice}, master), settingsFor(900.0));
    CHECK(countFillRects(broken) == 3);
}

TEST_CASE("Rhythm: dots are drawn next to the stem", "[layout][notation][rhythm]")
{
    Voice voice;
    voice.beats.push_back(makeBeat(Rational(0, 1), 4, {makeNote(3, 1)}, 2)); // double dotted quarter
    voice.beats.push_back(makeBeat(Rational(7, 8), 8, {}, 1, 1, 1, true));   // dotted rest
    const auto layout = mustLayout(oneBar({voice}), settingsFor(900.0));
    CHECK(countGlyph(layout, kAugDot) == 3);
}

TEST_CASE("Rhythm: a tuplet always has its number and its bracket, also under one beam", "[layout][notation][rhythm]")
{
    // Eighth triplets in one beat: one beam covers the three notes: the number and the bracket (4 lines) as well.
    Voice beamed;
    for (int i = 0; i < 3; ++i)
        beamed.beats.push_back(makeBeat(Rational(i, 12), 8, {makeNote(3, i)}, 0, 3, 2));
    const auto layoutBeamed = mustLayout(oneBar({beamed}), settingsFor(900.0));
    CHECK(countGlyph(layoutBeamed, kTuplet3) == 1);
    CHECK(countFillRects(layoutBeamed) == 1);
    Voice plainBeamed;
    for (int i = 0; i < 3; ++i)
        plainBeamed.beats.push_back(makeBeat(Rational(i, 8), 8, {makeNote(3, i)}));
    CHECK(countOf<Line>(layoutBeamed) == countOf<Line>(mustLayout(oneBar({plainBeamed}), settingsFor(900.0))) + 4);

    // Quarter triplets: no beam, so there is a bracket (lines besides the stems).
    Voice quarters;
    for (int i = 0; i < 3; ++i)
        quarters.beats.push_back(makeBeat(Rational(i, 6), 4, {makeNote(3, i)}, 0, 3, 2));
    const auto layoutQuarters = mustLayout(oneBar({quarters}), settingsFor(900.0));
    CHECK(countGlyph(layoutQuarters, kTuplet3) == 1);
    const std::size_t lines = countOf<Line>(layoutQuarters);
    Voice plainQuarters;
    for (int i = 0; i < 3; ++i)
        plainQuarters.beats.push_back(makeBeat(Rational(i, 4), 4, {makeNote(3, i)}));
    CHECK(lines == countOf<Line>(mustLayout(oneBar({plainQuarters}), settingsFor(900.0))) + 4);

    // Quintuplet sixteenths: number 5.
    Voice five;
    for (int i = 0; i < 5; ++i)
        five.beats.push_back(makeBeat(Rational(i, 20), 16, {makeNote(3, i)}, 0, 5, 4));
    const auto layoutFive = mustLayout(oneBar({five}), settingsFor(900.0));
    CHECK(countGlyph(layoutFive, kTuplet5) == 1);
    // A quintuplet under one beam has its bracket like a triplet (4 lines more than five plain sixteenths).
    Voice plainFive;
    for (int i = 0; i < 5; ++i)
        plainFive.beats.push_back(makeBeat(Rational(i, 16), 16, {makeNote(3, i)}));
    CHECK(countOf<Line>(layoutFive) == countOf<Line>(mustLayout(oneBar({plainFive}), settingsFor(900.0))) + 4);
}

TEST_CASE("Rhythm: only the first voice has a rhythm, fret numbers of all voices are drawn", "[layout][notation][rhythm]")
{
    Voice second;
    for (int i = 0; i < 4; ++i)
        second.beats.push_back(makeBeat(Rational(i, 4), 4, {makeNote(5, i)}));
    Voice first;
    first.beats.push_back(makeBeat(Rational(0, 1), 1, {makeNote(2, 1)}));
    const auto layout = mustLayout(oneBar({first, second}), settingsFor(900.0));
    CHECK(stemsOf(layout).empty()); // the whole note of voice 1 has none and voice 2 draws no rhythm
    CHECK(textsOf(layout, TextRole::FretNumber).size() == 5);
}

TEST_CASE("Rhythm: a rhythm needs room: the bar is deeper than one without stems", "[layout][notation][rhythm]")
{
    Voice whole;
    whole.beats.push_back(makeBeat(Rational(0, 1), 1, {makeNote(3, 1)}));
    const auto flat = mustLayout(oneBar({whole}), settingsFor(900.0));
    const auto stemmed = mustLayout(oneBar({eighthsVoice()}), settingsFor(900.0));
    CHECK(stemmed.systems[0].bounds.h > flat.systems[0].bounds.h + 2.0f * kUnit);
}

// ---------------------------------------------------------------------------------------------
// Fret text: ties, dead notes, harmonics, grace notes
// ---------------------------------------------------------------------------------------------

TEST_CASE("Notes: a tie destination is in parentheses, a dead note is an x, a natural harmonic is in angle brackets",
          "[layout][notation][frets]")
{
    Note tied = makeNote(2, 7);
    tied.tie = TieState::Destination;
    Note dead = makeNote(3, 0);
    dead.effects.deadNote = true;
    Note harmonic = makeNote(4, 12);
    harmonic.effects.harmonic = HarmonicType::Natural;
    harmonic.effects.harmonicFret = 12.0;
    Note artificial = makeNote(5, 5);
    artificial.effects.harmonic = HarmonicType::Artificial;
    Note both = makeNote(1, 9);
    both.tie = TieState::Both;

    Voice voice;
    voice.beats.push_back(makeBeat(Rational(0, 1), 4, {tied, dead, harmonic, artificial, both}));
    const auto layout = mustLayout(oneBar({voice}), settingsFor(900.0));
    const auto frets = textsOf(layout, TextRole::FretNumber);
    REQUIRE(frets.size() == 5);
    CHECK(frets[0] == "(9)");  // string 1
    CHECK(frets[1] == "(7)");  // string 2
    CHECK(frets[2] == "x");    // string 3
    CHECK(frets[3] == "<12>"); // string 4
    CHECK(frets[4] == "5");    // string 5: shown normally, the label is above the staff
    CHECK(textsOf(layout, TextRole::TechniqueLabel) == std::vector<std::string>{"A.H."});
}

TEST_CASE("Notes: grace notes are drawn small before the beat, without a stem, and take room", "[layout][notation][grace]")
{
    const auto build = [](bool withGrace)
    {
        Voice voice;
        voice.beats.push_back(makeBeat(Rational(0, 1), 4, {makeNote(3, 0)}));
        if (withGrace)
        {
            Beat grace = makeBeat(Rational(1, 4), 8, {makeNote(3, 7)});
            grace.grace = GraceType::BeforeBeat;
            voice.beats.push_back(grace);
        }
        voice.beats.push_back(makeBeat(Rational(1, 4), 4, {makeNote(3, 2)}));
        voice.beats.push_back(makeBeat(Rational(1, 2), 2, {makeNote(3, 4)}));
        return oneBar({voice});
    };
    const auto plain = mustLayout(build(false), settingsFor(20000.0));
    const auto graced = mustLayout(build(true), settingsFor(20000.0));
    // On a page too narrow for the natural spacing the bar is packed: the grace note then adds width.
    const auto packedPlain = mustLayout(build(false), settingsFor(LayoutSettings::kMinWidth));
    const auto packedGraced = mustLayout(build(true), settingsFor(LayoutSettings::kMinWidth));

    CHECK(textsOf(graced, TextRole::GraceFret) == std::vector<std::string>{"7"});
    CHECK(textsOf(graced, TextRole::FretNumber).size() == 3);
    CHECK(stemsOf(graced).size() == stemsOf(plain).size()); // no stem for the grace note
    CHECK(graced.systems[0].bars[0].beats.size() == plain.systems[0].bars[0].beats.size()); // no new position
    // The room of the grace note widens the packed bar.
    CHECK(packedGraced.systems[0].bars[0].rect.w > packedPlain.systems[0].bars[0].rect.w);

    // It sits left of its main note, which is at the same x as without it only when stretched.
    float graceX = 0.0f;
    float mainX = 0.0f;
    for (const auto& primitive : graced.systems[0].primitives)
        if (const auto* text = std::get_if<Text>(&primitive))
        {
            if (text->role == TextRole::GraceFret)
                graceX = text->x;
            if (text->role == TextRole::FretNumber && text->utf8 == "2")
                mainX = text->x;
        }
    CHECK(graceX < mainX);
    CHECK(mainX - graceX < 2.5f * static_cast<float>(kUnit));
}

// ---------------------------------------------------------------------------------------------
// Symbols above the staff
// ---------------------------------------------------------------------------------------------

TEST_CASE("Symbols: a section is a box with the letter and the name", "[layout][notation][symbols]")
{
    MasterBar master;
    master.section = Section{"A", "Intro"};
    const auto layout = mustLayout(oneBar({eighthsVoice()}, master), settingsFor(900.0));
    CHECK(textsOf(layout, TextRole::SectionLetter) == std::vector<std::string>{"A"});
    CHECK(textsOf(layout, TextRole::SectionText) == std::vector<std::string>{"Intro"});
    CHECK(countPaths(layout, false) == 1); // the box

    // Above the staff: a taller system than without it.
    const auto without = mustLayout(oneBar({eighthsVoice()}), settingsFor(900.0));
    CHECK(layout.systems[0].bounds.h > without.systems[0].bounds.h);
    CHECK(textsOf(without, TextRole::SectionLetter).empty());
}

TEST_CASE("Symbols: a tempo mark shows a quarter note and the integer BPM at the position of the change",
          "[layout][notation][symbols]")
{
    auto score = buildScore({{eighthsVoice()}, {eighthsVoice()}});
    score.tempos = {{0, 0.0, 120.0, 2, false}, {1, 0.5, 90.4, 2, true}};
    const auto layout = mustLayout(score, settingsFor(900.0));
    CHECK(textsOf(layout, TextRole::TempoValue) == std::vector<std::string>{"= 120", "= 90"});
    CHECK(countGlyph(layout, kQuarterNoteMark) == 2);

    // The mark of the second change is at the middle of bar 2.
    float markX = 0.0f;
    for (const auto& primitive : layout.systems[0].primitives)
        if (const auto* glyph = std::get_if<Glyph>(&primitive))
            if (glyph->codepoint == kQuarterNoteMark)
                markX = glyph->x;
    const auto& bar = layout.systems[0].bars[1];
    const auto cursor = locateCursor(layout, 1, 2.0);
    REQUIRE(cursor.has_value());
    CHECK(markX == Approx(cursor->x).margin(0.5));
    CHECK(markX > bar.rect.x);

    // Nonsense values are not drawn.
    score.tempos = {{0, 0.0, std::nan(""), 2, false}, {0, 0.0, -5.0, 2, false}, {0, 0.0, 5000.0, 2, false}};
    CHECK(textsOf(mustLayout(score, settingsFor(900.0)), TextRole::TempoValue).empty());
}

TEST_CASE("Symbols: one bracket spans the bars that share an alternate ending", "[layout][notation][symbols]")
{
    std::vector<MasterBar> masters(6);
    masters[1].alternateEndingsMask = 1;
    masters[2].alternateEndingsMask = 1;
    masters[3].alternateEndingsMask = 2;
    masters[4].alternateEndingsMask = 0b110;
    std::vector<std::vector<Voice>> bars;
    for (int b = 0; b < 6; ++b)
        bars.push_back({eighthsVoice()});
    const auto layout = mustLayout(buildScore(std::move(bars), masters), settingsFor(2000.0));
    REQUIRE(layout.systems.size() == 1);
    CHECK(textsOf(layout, TextRole::EndingLabel) == std::vector<std::string>{"1.", "2.", "2., 3."});
    CHECK(countPaths(layout, false) == 3);
}

TEST_CASE("Symbols: a bracket that crosses a system break continues without a hook", "[layout][notation][symbols]")
{
    std::vector<MasterBar> masters(8);
    for (int b = 0; b < 8; ++b)
        masters[static_cast<std::size_t>(b)].alternateEndingsMask = 1;
    std::vector<std::vector<Voice>> bars;
    for (int b = 0; b < 8; ++b)
        bars.push_back({eighthsVoice()});
    const auto layout = mustLayout(buildScore(std::move(bars), masters), settingsFor(520.0));
    REQUIRE(layout.systems.size() > 1);
    // A piece of the bracket in every system; each is labelled.
    CHECK(textsOf(layout, TextRole::EndingLabel).size() == layout.systems.size());
    CHECK(countPaths(layout, false) == layout.systems.size());
}

TEST_CASE("Symbols: free text is drawn above the staff and long text is shortened", "[layout][notation][symbols]")
{
    Voice voice = eighthsVoice();
    voice.beats[0].effects.text = "Verse";
    voice.beats[4].effects.text = "A very very very very long text that cannot fit anywhere near the right edge of this page at all";
    const auto layout = mustLayout(oneBar({voice}), settingsFor(520.0));
    const auto texts = textsOf(layout, TextRole::FreeText);
    REQUIRE(texts.size() == 2);
    CHECK(texts[0] == "Verse");
    CHECK(texts[1].size() < 90);
    CHECK(texts[1].substr(texts[1].size() - 3) == "...");

    // Controls are made harmless; a text of only blanks is not drawn.
    voice.beats[0].effects.text = "a\nb";
    voice.beats[4].effects.text = " \t ";
    const auto cleaned = textsOf(mustLayout(oneBar({voice}), settingsFor(520.0)), TextRole::FreeText);
    REQUIRE(cleaned.size() == 1);
    CHECK(cleaned[0] == "a b");
}

// ---------------------------------------------------------------------------------------------
// Techniques
// ---------------------------------------------------------------------------------------------

namespace
{

/** Two eighth notes on string 2: the first with `origin` set up, the second at `secondFret`. */
ScoreModel legatoScore(int firstFret, int secondFret, const std::function<void(Note&)>& configure)
{
    Voice voice;
    Note first = makeNote(2, firstFret);
    configure(first);
    voice.beats.push_back(makeBeat(Rational(0, 1), 8, {first}));
    voice.beats.push_back(makeBeat(Rational(1, 8), 8, {makeNote(2, secondFret)}));
    return oneBar({voice});
}

} // namespace

TEST_CASE("Techniques: hammer-on and pull-off get an arc and the letter H or P", "[layout][notation][techniques]")
{
    const auto hammer = mustLayout(legatoScore(5, 7, [](Note& n) { n.effects.hammerOnOrigin = true; }), settingsFor(900.0));
    CHECK(textsOf(hammer, TextRole::TechniqueLabel) == std::vector<std::string>{"H"});
    CHECK(countPaths(hammer, true) == 1);

    const auto pull = mustLayout(legatoScore(7, 5, [](Note& n) { n.effects.hammerOnOrigin = true; }), settingsFor(900.0));
    CHECK(textsOf(pull, TextRole::TechniqueLabel) == std::vector<std::string>{"P"});

    const auto same = mustLayout(legatoScore(5, 5, [](Note& n) { n.effects.hammerOnOrigin = true; }), settingsFor(900.0));
    CHECK(textsOf(same, TextRole::TechniqueLabel).empty()); // an arc without a letter
    CHECK(countPaths(same, true) == 1);

    // The arc leads to the next note on the SAME string: another string gives nothing.
    Voice voice;
    Note first = makeNote(2, 5);
    first.effects.hammerOnOrigin = true;
    voice.beats.push_back(makeBeat(Rational(0, 1), 8, {first}));
    voice.beats.push_back(makeBeat(Rational(1, 8), 8, {makeNote(3, 7)}));
    CHECK(countPaths(mustLayout(oneBar({voice}), settingsFor(900.0)), true) == 0);
}

TEST_CASE("Techniques: a hammer-on that crosses a bar line is drawn in the same system", "[layout][notation][techniques]")
{
    Voice a;
    Note origin = makeNote(2, 5);
    origin.effects.hammerOnOrigin = true;
    a.beats.push_back(makeBeat(Rational(0, 1), 2, {makeNote(2, 1)}));
    a.beats.push_back(makeBeat(Rational(1, 2), 2, {origin}));
    Voice b;
    b.beats.push_back(makeBeat(Rational(0, 1), 2, {makeNote(2, 8)}));
    const auto layout = mustLayout(buildScore({{a}, {b}}), settingsFor(900.0));
    REQUIRE(layout.systems.size() == 1);
    CHECK(textsOf(layout, TextRole::TechniqueLabel) == std::vector<std::string>{"H"});

    // The arc spans from the first note to beyond the bar line.
    float xa = 0.0f;
    float xb = 0.0f;
    for (const auto& primitive : layout.systems[0].primitives)
        if (const auto* path = std::get_if<Path>(&primitive))
            if (path->fill && path->segments.size() >= 2)
            {
                xa = path->segments[0].x1;
                xb = path->segments[1].x2;
            }
    CHECK(xa < layout.systems[0].bars[0].endX);
    CHECK(xb > layout.systems[0].bars[1].rect.x);
}

TEST_CASE("Techniques: a span that crosses a system break is drawn up to the edge and from the start", "[layout][notation][techniques]")
{
    // Find a width where the origin bar ends a system and the destination starts the next one.
    std::vector<std::vector<Voice>> bars;
    for (int b = 0; b < 10; ++b)
    {
        Voice voice;
        Note last = makeNote(2, 5);
        last.effects.hammerOnOrigin = true;
        voice.beats.push_back(makeBeat(Rational(0, 1), 2, {makeNote(2, 1)}));
        voice.beats.push_back(makeBeat(Rational(1, 2), 2, {last}));
        bars.push_back({voice});
    }
    const auto score = buildScore(std::move(bars));
    const auto layout = mustLayout(score, settingsFor(420.0));
    REQUIRE(layout.systems.size() >= 3);

    // Every bar has an arc to the first note of the next bar: 9 spans. The ones across a system break give
    // one arc in each of the two systems: 9 + (system breaks) arcs in total.
    const std::size_t breaks = layout.systems.size() - 1;
    CHECK(countPaths(layout, true) == 9 + breaks);
    // The letters: one per span.
    CHECK(textsOf(layout, TextRole::TechniqueLabel).size() == 9);
    // The first piece in a later system starts at its left edge: an arc whose start x is near the bar's x.
    const auto& second = layout.systems[1];
    bool incoming = false;
    for (const auto& primitive : second.primitives)
        if (const auto* path = std::get_if<Path>(&primitive))
            if (path->fill && path->segments[0].x1 < second.bars[0].rect.x + 0.3f * static_cast<float>(kUnit))
                incoming = true;
    CHECK(incoming);
}

TEST_CASE("Techniques: slides are lines between the numbers, and marks into and out of a note", "[layout][notation][techniques]")
{
    const auto plain = mustLayout(legatoScore(5, 7, [](Note&) {}), settingsFor(900.0));
    const auto shift = mustLayout(legatoScore(5, 7, [](Note& n) { n.effects.slides = SlideFlag::kShift; }), settingsFor(900.0));
    const auto legato = mustLayout(legatoScore(7, 5, [](Note& n) { n.effects.slides = SlideFlag::kLegato; }), settingsFor(900.0));
    CHECK(countOf<Line>(shift) == countOf<Line>(plain) + 1);
    CHECK(countOf<Line>(legato) == countOf<Line>(plain) + 1);

    // A line that rises for a higher fret (y decreases) and falls for a lower one.
    const auto slideLine = [](const LayoutResult& layout)
    {
        const auto& prims = layout.systems[0].primitives;
        for (auto it = prims.rbegin(); it != prims.rend(); ++it)
            if (const auto* line = std::get_if<Line>(&*it))
                if (line->y1 != line->y2 && line->x1 != line->x2 && line->y1 < layout.systems[0].staffBottom)
                    return *line;
        return Line{};
    };
    const Line rising = slideLine(shift);
    const Line falling = slideLine(legato);
    CHECK(rising.y2 < rising.y1);
    CHECK(falling.y2 > falling.y1);

    for (const std::uint32_t flag : {SlideFlag::kOutDown, SlideFlag::kOutUp, SlideFlag::kInFromBelow, SlideFlag::kInFromAbove})
    {
        const auto marked = mustLayout(legatoScore(5, 7, [flag](Note& n) { n.effects.slides = flag; }), settingsFor(900.0));
        CHECK(countOf<Line>(marked) == countOf<Line>(plain) + 1);
    }
}

TEST_CASE("Techniques: bends get an arrow and the amount", "[layout][notation][techniques]")
{
    const auto build = [](BendKind kind, double quarterTones)
    {
        return mustLayout(legatoScore(7, 7, [=](Note& n)
                                      {
                                          n.effects.bendKind = kind;
                                          n.effects.bendPoints = {{0.0, 0.0}, {0.5, quarterTones}, {1.0, kind == BendKind::BendRelease ? 0.0 : quarterTones}};
                                      }),
                          settingsFor(900.0));
    };
    const auto labelOf = [](const LayoutResult& layout) { return textsOf(layout, TextRole::TechniqueLabel); };

    CHECK(labelOf(build(BendKind::Bend, 4.0)) == std::vector<std::string>{"full"});
    CHECK(labelOf(build(BendKind::Bend, 1.0)) == std::vector<std::string>{"\xC2\xBC"});
    CHECK(labelOf(build(BendKind::Bend, 2.0)) == std::vector<std::string>{"\xC2\xBD"});
    CHECK(labelOf(build(BendKind::BendRelease, 6.0)) == std::vector<std::string>{"1\xC2\xBD"});
    CHECK(labelOf(build(BendKind::PreBend, 4.0)) == std::vector<std::string>{"full"});
    CHECK(labelOf(build(BendKind::PreBendRelease, 8.0)) == std::vector<std::string>{"2"});
    CHECK(labelOf(build(BendKind::Custom, 4.0)) == std::vector<std::string>{"full"});

    // Arrow heads (filled paths): one for an up arrow, two when released.
    CHECK(countPaths(build(BendKind::Bend, 4.0), true) == 1);
    CHECK(countPaths(build(BendKind::BendRelease, 4.0), true) == 2);
    CHECK(countPaths(build(BendKind::PreBend, 4.0), true) == 1);
    CHECK(countPaths(build(BendKind::PreBendRelease, 4.0), true) == 2);
    // No amount, no bend.
    CHECK(labelOf(build(BendKind::Bend, 0.0)).empty());
}

TEST_CASE("Techniques: palm mute and let ring get a label and a dashed line", "[layout][notation][techniques]")
{
    Voice voice = eighthsVoice();
    for (int i = 0; i < 4; ++i)
        voice.beats[static_cast<std::size_t>(i)].notes[0].effects.palmMute = true;
    for (int i = 5; i < 8; ++i)
        voice.beats[static_cast<std::size_t>(i)].notes[0].effects.letRing = true;
    const auto layout = mustLayout(oneBar({voice}), settingsFor(900.0));
    CHECK(textsOf(layout, TextRole::TechniqueLabel) == std::vector<std::string>{"P.M.", "let ring"});
    CHECK(countPaths(layout, false, true) == 2); // two dashed lines
}

TEST_CASE("Techniques: a palm mute run continues across the bar line", "[layout][notation][techniques]")
{
    Voice a = eighthsVoice();
    for (int i = 4; i < 8; ++i)
        a.beats[static_cast<std::size_t>(i)].notes[0].effects.palmMute = true;
    Voice b = eighthsVoice();
    for (int i = 0; i < 4; ++i)
        b.beats[static_cast<std::size_t>(i)].notes[0].effects.palmMute = true;

    const auto layout = mustLayout(buildScore({{a}, {b}}), settingsFor(2000.0));
    REQUIRE(layout.systems.size() == 1);
    CHECK(textsOf(layout, TextRole::TechniqueLabel) == std::vector<std::string>{"P.M."}); // one run, one label
    CHECK(countPaths(layout, false, true) == 2);                                           // a piece in each bar

    // In a narrow page the bars are in two systems: the continuation has a line but no label.
    const auto split = mustLayout(buildScore({{a}, {b}}), settingsFor(300.0));
    REQUIRE(split.systems.size() == 2);
    CHECK(textsOf(split, TextRole::TechniqueLabel) == std::vector<std::string>{"P.M."});
    CHECK(countPaths(split, false, true) == 2);
}

TEST_CASE("Techniques: vibrato is one repeated wiggle glyph per run", "[layout][notation][techniques]")
{
    Voice voice;
    for (int i = 0; i < 4; ++i)
    {
        Note note = makeNote(2, 7);
        note.effects.vibrato = i < 2 ? Vibrato::Slight : Vibrato::Wide;
        voice.beats.push_back(makeBeat(Rational(i, 4), 4, {note}));
    }
    const auto layout = mustLayout(oneBar({voice}), settingsFor(900.0));
    REQUIRE(countGlyph(layout, kVibrato) == 1);
    REQUIRE(countGlyph(layout, kWideVibrato) == 1);
    for (const auto& primitive : layout.systems[0].primitives)
        if (const auto* glyph = std::get_if<Glyph>(&primitive))
            if (glyph->codepoint == kVibrato || glyph->codepoint == kWideVibrato)
            {
                CHECK(glyph->repeat > 3);
                CHECK(glyph->step > 0.0f);
            }
}

TEST_CASE("Techniques: harmonics other than natural get a label above the staff", "[layout][notation][techniques]")
{
    std::vector<std::string> labels;
    for (const auto type : {HarmonicType::Artificial, HarmonicType::Pinch, HarmonicType::Tap, HarmonicType::Semi, HarmonicType::Feedback})
    {
        const auto layout = mustLayout(legatoScore(5, 5, [type](Note& n) { n.effects.harmonic = type; }), settingsFor(900.0));
        const auto found = textsOf(layout, TextRole::TechniqueLabel);
        REQUIRE(found.size() == 1);
        labels.push_back(found[0]);
    }
    CHECK(labels == std::vector<std::string>{"A.H.", "P.H.", "T.H.", "S.H.", "Fb."});

    // A natural harmonic is "<n>" and needs no label.
    const auto natural = mustLayout(legatoScore(12, 12, [](Note& n) { n.effects.harmonic = HarmonicType::Natural; }), settingsFor(900.0));
    CHECK(textsOf(natural, TextRole::TechniqueLabel).empty());
    CHECK(textsOf(natural, TextRole::FretNumber)[0] == "<12>");
}

// ---------------------------------------------------------------------------------------------
// Variable system height
// ---------------------------------------------------------------------------------------------

TEST_CASE("Height: systems use only the rows they need, and everything stays consistent", "[layout][notation][height]")
{
    // Bar 1 (system 1) has a section and a tempo; later bars have nothing: system 2 is lower.
    std::vector<MasterBar> masters(12);
    masters[0].section = Section{"A", "Intro"};
    std::vector<std::vector<Voice>> bars;
    for (int b = 0; b < 12; ++b)
        bars.push_back({eighthsVoice()});
    auto score = buildScore(std::move(bars), masters);
    score.tempos = {{0, 0.0, 120.0, 2, false}};
    const auto layout = mustLayout(score, settingsFor(520.0));
    REQUIRE(layout.systems.size() >= 3);

    CHECK(layout.systems[0].bounds.h > layout.systems[1].bounds.h + 2.0f * static_cast<float>(kUnit));
    CHECK(layout.systems[1].bounds.h == Approx(layout.systems[2].bounds.h).margin(0.01));
    CHECK(layout.tallestSystemHeight() == layout.systems[0].bounds.h);

    float expectedY = layout.systems[0].bounds.y;
    for (const auto& system : layout.systems)
    {
        // Systems follow each other without overlap, a gap apart.
        CHECK(system.bounds.y >= expectedY - 0.01f);
        expectedY = system.bounds.bottom() + 1.5f * static_cast<float>(kUnit);

        CHECK(system.staffTop > system.bounds.y);
        CHECK(system.staffBottom < system.bounds.bottom());
        for (const auto& bar : system.bars)
        {
            // The bar rectangle covers the staff and the band above and below it, inside the system band.
            CHECK(bar.rect.y <= system.staffTop - 1.0f * static_cast<float>(kUnit));
            CHECK(bar.rect.bottom() >= system.staffBottom + 2.0f * static_cast<float>(kUnit));
            CHECK(bar.rect.y >= system.bounds.y - 0.01f);
            CHECK(bar.rect.bottom() <= system.bounds.bottom() + 0.01f);
            CHECK(bar.rect.y == Approx(system.bars[0].rect.y).margin(0.01));
            CHECK(bar.rect.h == Approx(system.bars[0].rect.h).margin(0.01));
        }
    }
    CHECK(layout.totalHeight == Approx(layout.systems.back().bounds.bottom() + 1.2f * static_cast<float>(kUnit)).margin(0.05));

    // The cursor mapping reports the band and the staff of its own system.
    for (const auto& system : layout.systems)
    {
        const auto placement = locateCursor(layout, system.bars.front().masterBarIndex, 0.0);
        REQUIRE(placement.has_value());
        CHECK(placement->systemBounds == system.bounds);
        CHECK(placement->lineTop == system.staffTop);
        CHECK(placement->lineBottom == system.staffBottom);
        CHECK(placement->barRect == system.bars.front().rect);
    }
}

TEST_CASE("Height: a hammer-on on the top string reserves room above the staff, one on a low string does not",
          "[layout][notation][height]")
{
    const auto build = [](int string)
    {
        Voice voice;
        Note first = makeNote(string, 5);
        first.effects.hammerOnOrigin = true;
        voice.beats.push_back(makeBeat(Rational(0, 1), 2, {first}));
        voice.beats.push_back(makeBeat(Rational(1, 2), 2, {makeNote(string, 7)}));
        return oneBar({voice});
    };
    const auto top = mustLayout(build(1), settingsFor(900.0));
    const auto low = mustLayout(build(6), settingsFor(900.0));
    CHECK(top.systems[0].bounds.h > low.systems[0].bounds.h);
    // The arc and its letter are inside the band of the system.
    for (const auto& primitive : top.systems[0].primitives)
        if (const auto* text = std::get_if<Text>(&primitive))
            if (text->role == TextRole::TechniqueLabel)
                CHECK(text->y - text->size * 0.8f >= top.systems[0].bounds.y - 0.01f);
}

TEST_CASE("Height: every primitive of a system is inside its band", "[layout][notation][height]")
{
    for (const char* name : {"notation", "techniques", "rhythm"})
    {
        INFO(name);
        const auto score = loadFixtureModel(name);
        const auto layout = mustLayout(score, settingsFor(700.0, firstTabTrackIndex(score)));
        for (const auto& system : layout.systems)
            for (const auto& primitive : system.primitives)
            {
                float top = 0.0f;
                float bottom = 0.0f;
                if (const auto* line = std::get_if<Line>(&primitive))
                {
                    top = std::min(line->y1, line->y2);
                    bottom = std::max(line->y1, line->y2);
                }
                else if (const auto* rect = std::get_if<Rect>(&primitive))
                {
                    top = rect->rect.y;
                    bottom = rect->rect.bottom();
                }
                else if (const auto* path = std::get_if<Path>(&primitive))
                {
                    top = 1.0e9f;
                    bottom = -1.0e9f;
                    for (const auto& s : path->segments)
                        if (s.kind != PathSegmentKind::Close)
                        {
                            top = std::min(top, s.y1);
                            bottom = std::max(bottom, s.y1);
                        }
                }
                else if (const auto* text = std::get_if<Text>(&primitive))
                {
                    top = text->y - text->size * 0.75f;
                    bottom = text->y;
                }
                else if (const auto* ellipse = std::get_if<Ellipse>(&primitive))
                {
                    top = ellipse->rect.y;
                    bottom = ellipse->rect.bottom();
                }
                else
                {
                    continue; // glyphs: their boxes are not measured here
                }
                CHECK(top >= system.bounds.y - 0.5f);
                CHECK(bottom <= system.bounds.bottom() + 0.5f);
            }
    }
}

// ---------------------------------------------------------------------------------------------
// Fixtures
// ---------------------------------------------------------------------------------------------

TEST_CASE("Fixture rhythm.gp: stems, beams, flags, dots and tuplets per bar", "[layout][notation][fixtures]")
{
    const auto score = loadFixtureModel("rhythm");
    // Wide enough for one system, so that the primitives of the bars are in order.
    const auto layout = mustLayout(score, settingsFor(6000.0, firstTabTrackIndex(score)));
    REQUIRE(layout.systems.size() == 1);

    // Every note of voice 1 except the whole note has a stem: 16 + 4 + 3 + 6 + 7 + 12 + 7 + 2 = 57. The two
    // upright ticks of the bracket of every tuplet look like stems to this count (a bracket is always drawn, also where
    // a beam covers the group: 4 more groups than the one that has a bracket without that): 59 + 8 = 67.
    CHECK(stemsOf(layout).size() == 67);
    // Beams (primary and secondary, stubs included): bar 1 four groups of two levels = 8, bar 4 two, bar 5
    // three (2+2+3), bar 6 four, bar 7 two dotted pairs of a beam and a stub = 4.
    CHECK(countFillRects(layout) == 8 + 2 + 3 + 4 + 4);
    // Beams: bar 1 has four groups of four sixteenths (2 beams each), bar 2 none (quarter, dotted quarter,
    // eighth with a flag, quarter), bar 4 (6/8) two groups, bar 5 (2+2+3) three, bar 6 twelve triplet
    // eighths in four groups, bar 7 three triplet eighths and two dotted pairs.
    CHECK(countGlyph(layout, kFlag8th) == 1);  // bar 2: the single eighth
    CHECK(countGlyph(layout, kAugDot) == 3);   // bar 2 and the two dotted eighths of bar 7
    CHECK(countGlyph(layout, kTuplet3) == 4 + 1 + 0 + 0); // bar 6: four groups, bar 7: one
    // Bar 6: exactly covered by beams, bar 7's quarter-note-free triplet is also beamed: no bracket lines
    // beyond the stems, the dotted pair has the secondary stubs.
}

TEST_CASE("Fixture techniques.gp: letters, slide lines and the other marks", "[layout][notation][fixtures]")
{
    const auto score = loadFixtureModel("techniques");
    const auto layout = mustLayout(score, settingsFor(6000.0, firstTabTrackIndex(score)));
    REQUIRE(layout.systems.size() == 1);

    // Bar 1: H P H P (the letters in the order they are drawn; other labels are in between).
    const auto labels = textsOf(layout, TextRole::TechniqueLabel);
    std::vector<std::string> letters;
    for (const auto& label : labels)
        if (label == "H" || label == "P")
            letters.push_back(label);
    CHECK(letters == std::vector<std::string>{"H", "P", "H", "P"});
    CHECK(countPaths(layout, true) >= 4 + 4); // four arcs and the arrow heads of the bends

    // Bar 3: four bends, all "full".
    std::size_t full = 0;
    for (const auto& label : labels)
        if (label == "full")
            ++full;
    CHECK(full == 4);

    // Harmonics: "<12>", "<7>" in bar 6, and the labels A.H. and P.H.
    const auto frets = textsOf(layout, TextRole::FretNumber);
    CHECK(std::count(frets.begin(), frets.end(), "<12>") == 1);
    CHECK(std::count(frets.begin(), frets.end(), "<7>") == 1);
    CHECK(std::count(labels.begin(), labels.end(), "A.H.") == 1);
    CHECK(std::count(labels.begin(), labels.end(), "P.H.") == 1);
    // Dead notes, palm mute, let ring.
    CHECK(std::count(frets.begin(), frets.end(), "x") == 4);
    CHECK(std::count(labels.begin(), labels.end(), "P.M.") == 1);
    CHECK(std::count(labels.begin(), labels.end(), "let ring") == 1);
    // Grace notes of bar 8.
    CHECK(textsOf(layout, TextRole::GraceFret) == std::vector<std::string>{"2", "7"});
    // Vibrato: slight, wide, slight, wide in bar 5: four runs.
    CHECK(countGlyph(layout, kVibrato) == 2);
    CHECK(countGlyph(layout, kWideVibrato) == 2);
}

TEST_CASE("Fixture notation.gp: sections, tempo, endings, text, spans across bars", "[layout][notation][fixtures]")
{
    const auto score = loadFixtureModel("notation");
    const auto layout = mustLayout(score, settingsFor(6000.0, firstTabTrackIndex(score)));
    REQUIRE(layout.systems.size() == 1);

    CHECK(textsOf(layout, TextRole::SectionLetter) == std::vector<std::string>{"A", "B"});
    CHECK(textsOf(layout, TextRole::SectionText) == std::vector<std::string>{"Intro", "Verse"});
    CHECK(textsOf(layout, TextRole::TempoValue) == std::vector<std::string>{"= 120", "= 90", "= 100"});

    // Endings: "1." spans bars 10 and 11 as ONE bracket, "2." is bar 12.
    CHECK(textsOf(layout, TextRole::EndingLabel) == std::vector<std::string>{"1.", "2."});

    // Free text: two texts; the long one is kept whole on a page this wide.
    const auto texts = textsOf(layout, TextRole::FreeText);
    REQUIRE(texts.size() == 2);
    CHECK(texts[0] == "Free text");
    CHECK(texts[1].rfind("A much longer free text", 0) == 0);

    // Bends of bar 13: 1/4, 1/2 and 1 1/2 as confirmed in Guitar Pro 8.
    const auto labels = textsOf(layout, TextRole::TechniqueLabel);
    std::vector<std::string> bends;
    for (const auto& label : labels)
        if (label == "\xC2\xBC" || label == "\xC2\xBD" || label == "1\xC2\xBD")
            bends.push_back(label);
    CHECK(bends == std::vector<std::string>{"\xC2\xBC", "\xC2\xBD", "1\xC2\xBD"});

    // Bar 21's tie destination.
    const auto frets = textsOf(layout, TextRole::FretNumber);
    CHECK(std::count(frets.begin(), frets.end(), "(7)") == 1);

    // Palm mute over bars 15-16 and let ring over bars 19-20 are one run each: one label each, and a
    // dashed line in each of the two bars.
    CHECK(std::count(labels.begin(), labels.end(), "P.M.") == 1);
    CHECK(std::count(labels.begin(), labels.end(), "let ring") == 1);
    CHECK(countPaths(layout, false, true) >= 4);
}

TEST_CASE("Fixture notation.gp: the spans lay out at any width with every invariant", "[layout][notation][fixtures]")
{
    const auto score = loadFixtureModel("notation");
    for (const double width : {320.0, 520.0, 900.0, 2400.0})
    {
        INFO("width=" << width);
        const auto layout = mustLayout(score, settingsFor(width, firstTabTrackIndex(score)));
        CHECK_FALSE(layout.truncated);
        CHECK_FALSE(layout.decorationsDropped);
        int expected = 0;
        for (const auto& system : layout.systems)
            for (const auto& bar : system.bars)
                CHECK(bar.masterBarIndex == expected++);
        CHECK(expected == 25); // the fixture has 25 bars (bar 24 is a tied chord, bar 25 is empty)
        CHECK(layout.tallestSystemHeight() > 0.0f);
    }
    // The same input gives the same output.
    const auto a = dumpLayout(mustLayout(score, settingsFor(900.0, firstTabTrackIndex(score))));
    const auto b = dumpLayout(mustLayout(score, settingsFor(900.0, firstTabTrackIndex(score))));
    CHECK(a == b);
    CHECK(a.find("\n  P ") != std::string::npos); // paths are in the dump
}

TEST_CASE("Fixture notation.gp: bar 7 beams 3+2+2 as the bar says", "[layout][notation][fixtures]")
{
    const auto score = loadFixtureModel("notation");
    REQUIRE(score.masterBars[6].beamGroups == std::vector<int>({3, 2, 2}));
    REQUIRE(score.masterBars[6].beamGroupUnit == 8);

    // Bar 7 alone (a score of just that bar): three beams, no flag.
    ScoreModel one = score;
    one.masterBars = {score.masterBars[6]};
    for (auto& track : one.tracks)
        for (auto& staff : track.staves)
            staff.bars = {staff.bars[6]};
    one.tempos.clear();
    const auto layout = mustLayout(one, settingsFor(900.0, firstTabTrackIndex(one)));
    CHECK(countFillRects(layout) == 3);
    CHECK(countGlyph(layout, kFlag8th) == 0);
}

// ---------------------------------------------------------------------------------------------
// Limits and hostile input
// ---------------------------------------------------------------------------------------------

namespace
{

/**
 * One bar that asks for everything on every one of 12 strings at 1024 onsets: hammer-ons, slides, bends,
 * harmonics, dots, tuplets, ties, text, palm mute, let ring and vibrato, plus a voice of grace notes.
 */
ScoreModel makeWorstCaseScore(int barCount)
{
    std::vector<std::vector<Voice>> bars;
    for (int b = 0; b < barCount; ++b)
    {
        Voice voice;
        for (int i = 0; i < 1024; ++i)
        {
            std::vector<Note> notes;
            for (int s = 1; s <= 12; ++s)
            {
                Note note = makeNote(s, (i + s) % 30);
                note.effects.hammerOnOrigin = true;
                note.effects.slides = SlideFlag::kLegato | SlideFlag::kInFromBelow | SlideFlag::kOutUp;
                note.effects.bendKind = BendKind::BendRelease;
                note.effects.bendPoints = {{0.0, 0.0}, {0.5, 8.0}, {1.0, 0.0}};
                note.effects.harmonic = HarmonicType::Artificial;
                note.effects.palmMute = (i / 3) % 2 == 0;
                note.effects.letRing = (i / 5) % 2 == 0;
                note.effects.vibrato = (i % 2) == 0 ? Vibrato::Slight : Vibrato::Wide;
                note.tie = TieState::Both;
                notes.push_back(note);
            }
            Beat beat = makeBeat(Rational(i, 1024), 128, std::move(notes), 3, 3, 2);
            beat.effects.text = std::string(256, 'w');
            voice.beats.push_back(std::move(beat));
        }
        Voice graces;
        for (int g = 0; g < 300; ++g)
        {
            Beat grace = makeBeat(Rational(g * 3, 1024), 8, {makeNote(1 + g % 12, g % 24)});
            grace.grace = GraceType::BeforeBeat;
            graces.beats.push_back(grace);
        }
        bars.push_back({voice, graces});
    }
    auto score = buildScore(std::move(bars), {}, 12);
    for (auto& master : score.masterBars)
    {
        master.alternateEndingsMask = 0xFFFFFFFFu;
        master.section = Section{std::string(200, 'S'), std::string(200, 'T')};
    }
    for (int i = 0; i < 100; ++i)
        score.tempos.push_back({0, i / 100.0, 100.0 + i, 2, false});
    return score;
}

} // namespace

TEST_CASE("Limits: the worst case bar fits into one system with every new element", "[layout][notation][robustness]")
{
    static_assert(kMaxLayoutBarPrimitives + kMaxSystemFixedPrimitives <= kMaxLayoutSystemPrimitives);

    const auto score = makeWorstCaseScore(3);
    const auto start = std::chrono::steady_clock::now();
    const auto layout = mustLayout(score, settingsFor(1000.0));
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    WARN("worst case (3 bars): " << ms << " ms");

    CHECK(layout.ok());
    // Every bar is alone in its system (each needs far more than half of the system budget) and no system
    // exceeds the cap; the decorations beyond their budget are dropped and reported.
    CHECK(layout.systems.size() == 3);
    for (const auto& system : layout.systems)
    {
        CHECK(system.primitives.size() <= kMaxLayoutSystemPrimitives);
        CHECK(system.primitives.size() <= kMaxLayoutBarPrimitives + kMaxSystemFixedPrimitives);
    }
    CHECK(layout.decorationsDropped);
    CHECK_FALSE(layout.truncated); // the bars are all there
#ifdef NDEBUG
    CHECK(ms < 1500.0);
#else
    CHECK(ms < 20000.0);
#endif
}

TEST_CASE("Limits: a bar with 16384 legato beats on 64 notes each is searched in bounded time", "[layout][notation][robustness]")
{
    // Every beat of one voice is a hammer-on origin with 64 notes on 12 strings: finding the destination
    // must not look at more than a few beats, and not at every note of them for every note.
    Voice voice;
    for (int i = 0; i < 4096; ++i)
    {
        std::vector<Note> notes;
        for (int n = 0; n < 64; ++n)
        {
            Note note = makeNote(1 + n % 12, n % 20);
            note.effects.hammerOnOrigin = true;
            note.effects.slides = SlideFlag::kShift;
            notes.push_back(note);
        }
        voice.beats.push_back(makeBeat(Rational(i, 4096), 4096, std::move(notes)));
    }
    std::vector<Voice> voices(4, voice);
    const auto score = oneBar(voices);
    // The model of a crafted file has 12 strings here.
    ScoreModel twelve = score;
    twelve.tracks[0] = makeGuitarTrack(12);
    twelve.tracks[0].staves[0].bars = score.tracks[0].staves[0].bars;

    const auto start = std::chrono::steady_clock::now();
    const auto layout = mustLayout(twelve, settingsFor(900.0));
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    WARN("legato flood: " << ms << " ms");
    CHECK(layout.ok());
    CHECK(layout.systems[0].primitives.size() <= kMaxLayoutSystemPrimitives);
#ifdef NDEBUG
    CHECK(ms < 1500.0);
#else
    CHECK(ms < 20000.0);
#endif
}

TEST_CASE("Limits: the bar budget covers all the new elements", "[layout][notation][robustness]")
{
    CHECK(kMaxBarDecorationPrimitives == 4096);
    CHECK(kMaxBarGraceMarks == 256);
    CHECK(kMaxLayoutBarPrimitives == 40 + 1024 * 25 + 15 * 1024 + 512 + 4096);
    CHECK(kMaxLayoutBarPrimitives <= kMaxLayoutSystemPrimitives - kMaxSystemFixedPrimitives);
}

TEST_CASE("Limits: odd notation input does not crash", "[layout][notation][robustness]")
{
    Voice voice;
    // Zero and huge dots, absurd tuplets, zero note values, negative durations.
    voice.beats.push_back(makeBeat(Rational(0, 1), 4, {makeNote(3, 1)}, 9));
    Beat odd = makeBeat(Rational(1, 4), 4, {makeNote(3, 2)}, 0, 77, 0);
    odd.noteValue = Rational();
    odd.duration = Rational(-1, 4);
    voice.beats.push_back(odd);
    Beat huge = makeBeat(Rational(1, 2), 4, {makeNote(3, 3)}, 0, 200, 3);
    huge.noteValue = Rational(1000000007, 3);
    voice.beats.push_back(huge);
    Beat blank;
    blank.start = Rational(3, 4);
    voice.beats.push_back(blank);

    MasterBar master;
    master.beamGroups = {1, 1, 1, 1};
    master.beamGroupUnit = 4;
    master.alternateEndingsMask = 0xFFFFFFFFu;
    master.section = Section{"\xE2\x80\xAE", ""};
    auto score = oneBar({voice}, master);
    score.tempos = {{5, 0.0, 120.0, 2, false}, {0, std::nan(""), 120.0, 2, true}, {-1, 0.0, 90.0, 2, false}};
    const auto layout = mustLayout(score, settingsFor(900.0));
    CHECK(layout.ok());
}

// ---------------------------------------------------------------------------------------------
// Review round 1: text, rows, estimates, thickness
// ---------------------------------------------------------------------------------------------

namespace
{

std::string repeatText(const std::string& unit, int times)
{
    std::string out;
    for (int i = 0; i < times; ++i)
        out += unit;
    return out;
}

/** Right edge (page x) of a text primitive measured with the nominal metrics (bold is 1.12 times wider). */
double rightEdgeOf(const Text& text)
{
    const bool bold = text.role == TextRole::SectionLetter || text.role == TextRole::TuningName;
    const double width = static_cast<double>(kMetrics.textAdvance(text.utf8)) * text.size * (bold ? 1.12 : 1.0);
    return text.align == TextAlign::Left ? text.x + width : (text.align == TextAlign::Centre ? text.x + 0.5 * width : text.x);
}

} // namespace

TEST_CASE("Text: the box of a Japanese section name encloses the letter and the text", "[layout][notation][text]")
{
    MasterBar master;
    master.section = Section{"\xE3\x81\x82", repeatText("\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E", 12)}; // 36 wide characters
    for (const double width : {1200.0, 700.0, 300.0, 160.0})
    {
        INFO("width=" << width);
        const auto layout = mustLayout(oneBar({eighthsVoice()}, master), settingsFor(width));
        const Path* box = nullptr;
        for (const auto& primitive : layout.systems[0].primitives)
            if (const auto* path = std::get_if<Path>(&primitive))
                if (!path->fill)
                    box = path;
        REQUIRE(box != nullptr);
        const float right = box->segments[1].x1;
        const float left = box->segments[0].x1;
        CHECK(right <= static_cast<float>(width) - 1.0f * static_cast<float>(kUnit));

        for (const auto& primitive : layout.systems[0].primitives)
            if (const auto* text = std::get_if<Text>(&primitive))
                if (text->role == TextRole::SectionLetter || text->role == TextRole::SectionText)
                {
                    CHECK(text->x >= left);
                    CHECK(rightEdgeOf(*text) <= static_cast<double>(right) + 0.5);
                }
    }

    // A long text shows as much as fits and ends with an ellipsis; a short one is whole.
    const auto narrow = mustLayout(oneBar({eighthsVoice()}, master), settingsFor(300.0));
    const auto shown = textsOf(narrow, TextRole::SectionText);
    REQUIRE(shown.size() == 1);
    CHECK(shown[0].size() > 3);
    CHECK(shown[0].substr(shown[0].size() - 3) == "...");
    master.section = Section{"A", "\xE5\xA7\x8B\xE3\x82\x81"};
    CHECK(textsOf(mustLayout(oneBar({eighthsVoice()}, master), settingsFor(900.0)), TextRole::SectionText) ==
          std::vector<std::string>{"\xE5\xA7\x8B\xE3\x82\x81"});

    // A letter that is too long is cut as well.
    master.section = Section{repeatText("W", 200), "x"};
    CHECK(mustLayout(oneBar({eighthsVoice()}, master), settingsFor(300.0)).ok());
}

TEST_CASE("Text: Japanese free text neither crosses the next text nor the page edge", "[layout][notation][text]")
{
    Voice voice = eighthsVoice();
    const std::string japanese = repeatText("\xE3\x81\x82\xE3\x81\x84\xE3\x81\x86\xE3\x81\x88\xE3\x81\x8A", 8);
    voice.beats[0].effects.text = japanese;
    voice.beats[3].effects.text = japanese;
    voice.beats[6].effects.text = japanese;
    for (const double width : {900.0, 400.0})
    {
        INFO("width=" << width);
        const auto layout = mustLayout(oneBar({voice}), settingsFor(width));
        std::vector<Text> texts;
        for (const auto& primitive : layout.systems[0].primitives)
            if (const auto* text = std::get_if<Text>(&primitive))
                if (text->role == TextRole::FreeText)
                    texts.push_back(*text);
        REQUIRE(texts.size() == 3);
        for (std::size_t i = 0; i < texts.size(); ++i)
        {
            const double limit = i + 1 < texts.size() ? static_cast<double>(texts[i + 1].x) : width - 1.5 * kUnit;
            CHECK(rightEdgeOf(texts[i]) <= limit + 0.5);
        }
    }
}

TEST_CASE("Text: emoji and symbols of the score never reach the layout", "[layout][notation][text]")
{
    const std::string smile = "\xF0\x9F\x98\x80";
    MasterBar master;
    master.section = Section{smile, "Intro " + smile + smile + " end \xE2\x98\x85"};
    Voice voice = eighthsVoice();
    voice.beats[0].effects.text = "Hi " + smile + " there";
    const auto layout = mustLayout(oneBar({voice}, master), settingsFor(900.0));
    CHECK(textsOf(layout, TextRole::SectionLetter) == std::vector<std::string>{"?"});
    CHECK(textsOf(layout, TextRole::SectionText) == std::vector<std::string>{"Intro ? end ?"});
    CHECK(textsOf(layout, TextRole::FreeText) == std::vector<std::string>{"Hi ? there"});
}

TEST_CASE("Rows: symbols keep their content when the decorations of the notes use up the budget", "[layout][notation][limits]")
{
    const auto score = makeWorstCaseScore(2);
    const auto layout = mustLayout(score, settingsFor(1000.0));
    REQUIRE(layout.systems.size() == 2);
    CHECK(layout.decorationsDropped);
    for (std::size_t s = 0; s < layout.systems.size(); ++s)
    {
        INFO("system " << s);
        std::size_t letters = 0;
        std::size_t endings = 0;
        std::size_t freeTexts = 0;
        std::size_t tempos = 0;
        for (const auto& primitive : layout.systems[s].primitives)
            if (const auto* text = std::get_if<Text>(&primitive))
            {
                letters += text->role == TextRole::SectionLetter ? 1 : 0;
                endings += text->role == TextRole::EndingLabel ? 1 : 0;
                freeTexts += text->role == TextRole::FreeText ? 1 : 0;
                tempos += text->role == TextRole::TempoValue ? 1 : 0;
            }
        CHECK(letters == 1);
        CHECK(endings == 1);
        CHECK(freeTexts >= 1);
        // The 100 tempo changes of bar 1 are capped at 8 per bar, and the ones that would overlap the mark
        // before them are not drawn: some of them are, and only in the system of bar 1.
        if (s == 0)
        {
            CHECK(tempos >= 1);
            CHECK(tempos <= 8);
        }
        else
        {
            CHECK(tempos == 0);
        }
    }
}

TEST_CASE("Thickness: no line or stroked path is thinner than one pixel, at any zoom", "[layout][notation][thickness]")
{
    const auto score = loadFixtureModel("notation");
    for (const double zoom : {0.25, 0.5, 1.0})
    {
        LayoutSettings settings = settingsFor(4000.0, firstTabTrackIndex(score));
        settings.zoom = zoom;
        settings.staffSpacing = 4.0;
        const auto layout = mustLayout(score, settings);
        for (const auto& system : layout.systems)
            for (const auto& primitive : system.primitives)
            {
                if (const auto* line = std::get_if<Line>(&primitive))
                    CHECK(line->thickness >= 0.999f);
                else if (const auto* path = std::get_if<Path>(&primitive))
                    if (!path->fill)
                        CHECK(path->thickness >= 0.999f);
            }
    }
}

TEST_CASE("Rows: a tall rest stays inside the band on a short staff", "[layout][notation][height]")
{
    for (const int strings : {1, 4, 6})
    {
        INFO("strings=" << strings);
        Voice voice;
        voice.beats.push_back(makeBeat(Rational(0, 1), 128, {}, 0, 1, 1, true));
        voice.beats.push_back(makeBeat(Rational(1, 2), 1, {makeNote(1, 1)}));
        const auto layout = mustLayout(buildScore({{voice}}, {}, strings), settingsFor(900.0));
        bool found = false;
        for (const auto& primitive : layout.systems[0].primitives)
            if (const auto* glyph = std::get_if<Glyph>(&primitive))
                if (glyph->codepoint == 0xE4EA)
                {
                    found = true;
                    const double scale = static_cast<double>(glyph->size) / 4.0;
                    CHECK(glyph->y + 3.0 * scale <= layout.systems[0].bounds.bottom() + 0.01);
                    CHECK(glyph->y - 2.756 * scale >= layout.systems[0].bounds.y - 0.01);
                    CHECK(glyph->y + 3.0 * scale <= layout.systems[0].bars[0].rect.bottom() + 0.01);
                }
        CHECK(found);
    }
}

TEST_CASE("Rows: a tempo mark near the end of the page is moved left to stay inside", "[layout][notation][symbols]")
{
    auto score = oneBar({eighthsVoice()});
    score.tempos = {{0, 0.0, 100.0, 2, false}, {0, 0.99, 123.0, 2, false}};
    for (const double width : {300.0, 220.0})
    {
        INFO("width=" << width);
        const auto layout = mustLayout(score, settingsFor(width));
        std::size_t seen = 0;
        for (const auto& primitive : layout.systems[0].primitives)
            if (const auto* text = std::get_if<Text>(&primitive))
                if (text->role == TextRole::TempoValue)
                {
                    ++seen;
                    CHECK(rightEdgeOf(*text) <= width - 1.5 * kUnit + 0.5);
                }
        CHECK(seen == 2);
    }
}

// ---------------------------------------------------------------------------------------------
// The estimate of the primitives of a system is an upper bound
// ---------------------------------------------------------------------------------------------

namespace
{

/** A random but valid-looking score; every random number is drawn into a local first (order of evaluation). */
ScoreModel makeRandomScore(std::uint32_t seed)
{
    std::mt19937 rng(seed);
    const auto pick = [&rng](int lo, int hi)
    {
        // Not std::uniform_int_distribution: its numbers differ between standard libraries.
        return lo + static_cast<int>(rng() % static_cast<std::uint32_t>(hi - lo + 1));
    };

    const int strings = pick(1, 8);
    const int barCount = pick(1, 6);
    std::vector<MasterBar> masters;
    std::vector<std::vector<Voice>> bars;
    for (int b = 0; b < barCount; ++b)
    {
        MasterBar master;
        const int numerator = pick(1, 9);
        const int denominator = pick(0, 3) == 0 ? 8 : 4;
        master.timeSig = {numerator, denominator};
        const int sectionDice = pick(0, 3);
        if (sectionDice == 0)
            master.section = Section{"S", "Section"};
        const int endingDice = pick(0, 3);
        if (endingDice == 0)
            master.alternateEndingsMask = static_cast<std::uint32_t>(pick(1, 7));
        masters.push_back(master);

        std::vector<Voice> voices;
        const int voiceCount = pick(1, 3);
        for (int v = 0; v < voiceCount; ++v)
        {
            Voice voice;
            const int beatCount = pick(0, 40);
            for (int i = 0; i < beatCount; ++i)
            {
                const int startNumerator = pick(0, 63);
                const int valueExponent = pick(0, 6);
                const int dots = pick(0, 3);
                const int tupletDice = pick(0, 4);
                const int restDice = pick(0, 4);
                const int graceDice = pick(0, 9);
                const int textDice = pick(0, 9);
                const int noteCount = pick(0, 6);
                std::vector<Note> notes;
                for (int n = 0; n < noteCount; ++n)
                {
                    const int string = pick(0, strings + 1);
                    const int fret = pick(0, 30);
                    Note note = makeNote(string, fret);
                    const int effects = pick(0, 255);
                    note.effects.hammerOnOrigin = (effects & 1) != 0;
                    note.effects.palmMute = (effects & 2) != 0;
                    note.effects.letRing = (effects & 4) != 0;
                    note.effects.deadNote = (effects & 8) != 0;
                    const int slideDice = pick(0, 63);
                    note.effects.slides = static_cast<std::uint32_t>(slideDice); // every combination of the six flags
                    note.effects.vibrato = (effects & 128) != 0 ? Vibrato::Wide : Vibrato::None;
                    const int bendDice = pick(0, 7);
                    if (bendDice <= 5)
                    {
                        note.effects.bendKind = static_cast<BendKind>(bendDice);
                        const int quarterTones = pick(0, 14);
                        note.effects.bendPoints = {{0.0, 0.0}, {0.5, static_cast<double>(quarterTones)}};
                    }
                    const int harmonicDice = pick(0, 6);
                    note.effects.harmonic = static_cast<HarmonicType>(harmonicDice);
                    note.tie = static_cast<TieState>(pick(0, 3));
                    notes.push_back(note);
                }
                Beat beat = makeBeat(Rational(startNumerator, 64), 1 << valueExponent, std::move(notes), dots,
                                     tupletDice == 0 ? 3 : 1, tupletDice == 0 ? 2 : 1, restDice == 0);
                if (graceDice == 0)
                    beat.grace = GraceType::BeforeBeat;
                if (textDice == 0)
                    beat.effects.text = "text";
                voice.beats.push_back(std::move(beat));
            }
            voices.push_back(std::move(voice));
        }
        bars.push_back(std::move(voices));
    }
    auto score = buildScore(std::move(bars), masters, strings);
    const int tempoCount = pick(0, 3);
    for (int i = 0; i < tempoCount; ++i)
    {
        const int bar = pick(0, barCount - 1);
        const int bpm = pick(40, 240);
        score.tempos.push_back({bar, 0.5, static_cast<double>(bpm), 2, false});
    }
    std::stable_sort(score.tempos.begin(), score.tempos.end(),
                     [](const TempoChange& a, const TempoChange& b) { return a.barIndex < b.barIndex; });
    return score;
}

void checkEstimates(const ScoreModel& score, double width)
{
    const auto layout = mustLayout(score, settingsFor(width, firstTabTrackIndex(score)));
    for (const auto& system : layout.systems)
    {
        CHECK(system.primitives.size() <= system.primitiveEstimate);
        CHECK(system.primitiveEstimate <= kMaxLayoutSystemPrimitives);
    }
}

} // namespace

TEST_CASE("Estimate: the primitives of a system never exceed the estimate of the system", "[layout][notation][limits]")
{
    SECTION("the fixtures")
    {
        for (const char* name : {"simple_44", "rhythm", "repeats", "alternate_endings", "tempo", "techniques", "multitrack",
                                 "notation"})
        {
            INFO(name);
            const auto score = loadFixtureModel(name);
            for (const double width : {260.0, 700.0, 3000.0})
                checkEstimates(score, width);
        }
    }
    SECTION("the worst case bar and the legato flood")
    {
        for (const double width : {400.0, 3000.0})
            checkEstimates(makeWorstCaseScore(2), width);
    }
    SECTION("random scores with a fixed seed")
    {
        for (std::uint32_t seed = 1; seed <= 120; ++seed)
        {
            INFO("seed=" << seed);
            const auto score = makeRandomScore(seed);
            for (const double width : {260.0, 900.0})
                checkEstimates(score, width);
        }
    }
}

TEST_CASE("Rows: tempo marks close together do not overlap", "[layout][notation][symbols]")
{
    auto score = oneBar({eighthsVoice()});
    score.tempos = {{0, 0.0, 100.0, 2, false}, {0, 0.02, 110.0, 2, false}, {0, 0.04, 120.0, 2, false}, {0, 0.9, 130.0, 2, false}};
    const auto layout = mustLayout(score, settingsFor(900.0));

    std::vector<float> glyphXs;
    std::vector<Text> values;
    for (const auto& primitive : layout.systems[0].primitives)
    {
        if (const auto* glyph = std::get_if<Glyph>(&primitive))
            if (glyph->codepoint == kQuarterNoteMark)
                glyphXs.push_back(glyph->x);
        if (const auto* text = std::get_if<Text>(&primitive))
            if (text->role == TextRole::TempoValue)
                values.push_back(*text);
    }
    REQUIRE(glyphXs.size() == values.size());
    REQUIRE(values.size() >= 3);
    CHECK(values[0].utf8 == "= 100"); // the first mark of a crowd is where it belongs
    for (std::size_t i = 0; i + 1 < values.size(); ++i)
        CHECK(static_cast<double>(glyphXs[i + 1]) >= rightEdgeOf(values[i]) - 0.01); // right of the mark before it
}

TEST_CASE("Thickness: beams are at least one pixel high at any zoom", "[layout][notation][thickness]")
{
    const auto score = loadFixtureModel("rhythm");
    LayoutSettings settings = settingsFor(4000.0, firstTabTrackIndex(score));
    settings.zoom = 0.25;
    settings.staffSpacing = 4.0; // one unit = one pixel
    const auto layout = mustLayout(score, settings);
    std::size_t beams = 0;
    for (const auto& system : layout.systems)
        for (const auto& primitive : system.primitives)
            if (const auto* rect = std::get_if<Rect>(&primitive))
                if (rect->role == RectRole::Fill)
                {
                    ++beams;
                    CHECK(rect->rect.h >= 0.999f);
                    CHECK(rect->rect.w >= 0.999f);
                }
    CHECK(beams > 10);
}

// ---------------------------------------------------------------------------------------------
// Ties drawn as arcs, legato slides ("sl."), circles around the numbers of half and longer notes
// ---------------------------------------------------------------------------------------------

namespace
{

std::vector<Ellipse> ellipsesOf(const LayoutResult& layout)
{
    std::vector<Ellipse> out;
    for (const auto& system : layout.systems)
        for (const auto& primitive : system.primitives)
            if (const auto* ellipse = std::get_if<Ellipse>(&primitive))
                out.push_back(*ellipse);
    return out;
}

/** The filled paths (arcs) of a layout, in drawing order. */
std::vector<Path> arcsOf(const LayoutResult& layout)
{
    std::vector<Path> out;
    for (const auto& system : layout.systems)
        for (const auto& primitive : system.primitives)
            if (const auto* path = std::get_if<Path>(&primitive))
                if (path->fill)
                    out.push_back(*path);
    return out;
}

/** The highest point of an arc (a crescent of two quadratic curves; y grows downwards, so this is the smallest y). */
float arcTop(const Path& arc)
{
    return 0.5f * (arc.segments[0].y1 + arc.segments[1].y1);
}

/** Two eighth notes (not circled) on string 2, each set up by a function. */
ScoreModel eighthPair(int firstFret, int secondFret, const std::function<void(Note&)>& first,
                      const std::function<void(Note&)>& second)
{
    Voice voice;
    Note a = makeNote(2, firstFret);
    first(a);
    Note b = makeNote(2, secondFret);
    second(b);
    voice.beats.push_back(makeBeat(Rational(0, 1), 8, {a}));
    voice.beats.push_back(makeBeat(Rational(1, 8), 8, {b}));
    return oneBar({voice});
}

void tieOrigin(Note& n)
{
    n.tie = TieState::Origin;
}
void tieDestination(Note& n)
{
    n.tie = TieState::Destination;
}
void nothing(Note&) {}

/** Ten bars of two quarter notes on string 2; every span (slide or tie) goes from the last note to the first of the next bar. */
ScoreModel spanChain(const std::function<void(Note&)>& origin, const std::function<void(Note&)>& destination)
{
    std::vector<std::vector<Voice>> bars;
    for (int b = 0; b < 10; ++b)
    {
        Voice voice;
        Note first = makeNote(2, 1);
        if (b > 0)
            destination(first);
        Note last = makeNote(2, 5);
        if (b < 9)
            origin(last);
        voice.beats.push_back(makeBeat(Rational(0, 1), 4, {first}));
        voice.beats.push_back(makeBeat(Rational(1, 2), 4, {last}));
        bars.push_back({voice});
    }
    return buildScore(std::move(bars));
}

/** A beat of the given base value with one note, as a one bar score. */
ScoreModel singleNote(int valueDen, int dots, int tupletNum, int tupletDen, const std::function<void(Note&)>& configure,
                      int fret = 7)
{
    Voice voice;
    Note note = makeNote(3, fret);
    configure(note);
    voice.beats.push_back(makeBeat(Rational(0, 1), valueDen, {note}, dots, tupletNum, tupletDen));
    return oneBar({voice});
}

double textWidthU(const std::string& text, double size)
{
    return static_cast<double>(kMetrics.textAdvance(text)) * size;
}


} // namespace

namespace
{

/** One bar of one voice: a single beat of the given base value with a note on each of the given strings. */
ScoreModel chordScore(int valueDen, const std::vector<int>& strings, int strCount = 6,
                      const std::function<void(Note&, int)>& configure = [](Note&, int) {})
{
    Voice voice;
    std::vector<Note> notes;
    for (const int string : strings)
    {
        Note note = makeNote(string, 3 + string);
        configure(note, string);
        notes.push_back(note);
    }
    voice.beats.push_back(makeBeat(Rational(0, 1), valueDen, std::move(notes)));
    return buildScore({{voice}}, {}, strCount);
}

/** The knockout rectangles of a system, in drawing order. */
std::vector<RectF> knockoutsOf(const SystemLayout& system)
{
    std::vector<RectF> out;
    for (const auto& primitive : system.primitives)
        if (const auto* rect = std::get_if<Rect>(&primitive))
            if (rect->role == RectRole::Knockout)
                out.push_back(rect->rect);
    return out;
}

/** y of the staff line of a string (1 = top). */
float lineY(const SystemLayout& system, int string)
{
    return system.staffTop + static_cast<float>((string - 1) * kUnit);
}

bool coversY(const RectF& rect, float y)
{
    return rect.y <= y && rect.bottom() >= y;
}

/** True when the corner of a box (centre, half width, half height) enlarged by `pad` is inside the ellipse (stroke centre line). */
bool cornersInside(const Ellipse& e, float cx, float cy, float halfWidth, float halfHeight, float pad)
{
    const float ex = e.rect.x + 0.5f * e.rect.w;
    const float ey = e.rect.y + 0.5f * e.rect.h;
    const float x = std::abs(cx - ex) + halfWidth + pad;
    const float y = std::abs(cy - ey) + halfHeight + pad;
    const float a = 0.5f * e.rect.w;
    const float b = 0.5f * e.rect.h;
    return (x / a) * (x / a) + (y / b) * (y / b) <= 1.0f + 1.0e-4f;
}

} // namespace

TEST_CASE("Ties: a side tie leaves the right of the origin number and ends left of the destination number, at the string",
          "[layout][notation][tie]")
{
    const auto tie = mustLayout(eighthPair(5, 5, tieOrigin, tieDestination), settingsFor(900.0));
    const auto plain = mustLayout(eighthPair(5, 5, nothing, nothing), settingsFor(900.0));

    // The destination keeps its parentheses and the arc has no letter.
    CHECK(textsOf(tie, TextRole::FretNumber) == std::vector<std::string>{"5", "(5)"});
    CHECK(textsOf(tie, TextRole::TechniqueLabel).empty());
    CHECK(countPaths(plain, true) == 0);
    REQUIRE(arcsOf(tie).size() == 1);

    const auto& system = tie.systems[0];
    const auto& beats = system.bars[0].beats;
    const auto arc = arcsOf(tie)[0];
    const float y = lineY(system, 2);
    const double size = 1.25;
    const float originInkRight = beats[0].x + 0.5f * static_cast<float>(textWidthU("5", size) * kUnit);
    const float destinationInkLeft = beats[1].x - 0.5f * static_cast<float>(textWidthU("(5)", size) * kUnit);

    // Starts right of the ink of the origin and ends left of the ink of the destination, both at the height of the string.
    CHECK(arc.segments[0].x1 > originInkRight);
    CHECK(arc.segments[0].x1 < originInkRight + 0.5f * static_cast<float>(kUnit));
    CHECK(arc.segments[0].y1 == Approx(y).margin(0.01));
    CHECK(arc.segments[1].x2 < destinationInkLeft);
    CHECK(arc.segments[1].x2 > destinationInkLeft - 0.5f * static_cast<float>(kUnit));
    CHECK(arc.segments[1].y2 == Approx(y).margin(0.01));
    // A single tie curves up (y grows downwards) and stays shallow: well inside the neighbourhood of the string.
    CHECK(arc.segments[1].y1 < y);
    CHECK(arcTop(arc) > y - 0.5f * static_cast<float>(kUnit));
    CHECK(arcTop(arc) < y - 0.1f * static_cast<float>(kUnit));
    // It needs no room above the staff for a lift: the band is that of a score without the tie.
    CHECK(system.bounds.h == Approx(plain.systems[0].bounds.h));
}

TEST_CASE("Ties: a tie on the lowest string stays above the stems and a tie on the top string inside the band", "[layout][notation][tie]")
{
    for (const int string : {1, 6})
    {
        Voice voice;
        Note a = makeNote(string, 5);
        a.tie = TieState::Origin;
        Note b = makeNote(string, 5);
        b.tie = TieState::Destination;
        voice.beats.push_back(makeBeat(Rational(0, 1), 4, {a}));
        voice.beats.push_back(makeBeat(Rational(1, 4), 4, {b}));
        const auto layout = mustLayout(oneBar({voice}), settingsFor(900.0));
        const auto& system = layout.systems[0];
        const auto arc = arcsOf(layout)[0];
        // y grows downwards: the up arc of the top string ends above the top line, inside the band.
        CHECK(arcTop(arc) >= system.bounds.y - 0.01f);
        CHECK(arc.segments[1].y1 < lineY(system, string)); // a single tie curves up
        // The stems start 0.7 u below the bottom line, below everything of the tie.
        for (const auto& stem : stemsOf(layout))
            CHECK(stem.y1 >= std::max(arc.segments[0].y1, arc.segments[1].y1) - 0.01f);
    }
}

TEST_CASE("Ties: the ties of a chord hug their strings, the upper half up and the lower half down, the outer ones more",
          "[layout][notation][tie]")
{
    const auto build = [](const std::vector<int>& strings)
    {
        Voice voice;
        std::vector<Note> first;
        std::vector<Note> second;
        for (const int string : strings)
        {
            Note a = makeNote(string, 3);
            a.tie = TieState::Origin;
            Note b = makeNote(string, 3);
            b.tie = TieState::Destination;
            first.push_back(a);
            second.push_back(b);
        }
        voice.beats.push_back(makeBeat(Rational(0, 1), 4, std::move(first)));
        voice.beats.push_back(makeBeat(Rational(1, 4), 4, std::move(second)));
        return mustLayout(oneBar({voice}), settingsFor(900.0));
    };

    // Four strings: 1 and 2 up, 3 and 4 down; the arcs are in the order of drawing (the order of the notes).
    const auto four = build({1, 2, 3, 4});
    const auto arcs = arcsOf(four);
    REQUIRE(arcs.size() == 4);
    const auto& system = four.systems[0];
    for (std::size_t i = 0; i < 4; ++i)
    {
        INFO("string " << i + 1);
        const float y = lineY(system, static_cast<int>(i) + 1);
        CHECK(arcs[i].segments[0].y1 == Approx(y).margin(0.01));
        CHECK(arcs[i].segments[1].y2 == Approx(y).margin(0.01));
        const float controlY = arcs[i].segments[1].y1;
        if (i < 2)
            CHECK(controlY < y); // curves up
        else
            CHECK(controlY > y); // curves down
        // Hugs the string: the middle of the arc is less than half a string away from the line.
        CHECK(std::abs(0.5f * (arcs[i].segments[0].y1 + controlY) - y) < 0.5f * static_cast<float>(kUnit));
    }
    // The outer ties (strings 1 and 4) bulge more than the inner ones (2 and 3).
    const auto bulge = [&](std::size_t i) { return std::abs(0.5f * (arcs[i].segments[0].y1 + arcs[i].segments[1].y1) - lineY(system, static_cast<int>(i) + 1)); };
    CHECK(bulge(0) > bulge(1));
    CHECK(bulge(3) > bulge(2));
    CHECK(bulge(0) == Approx(bulge(3)));

    // Three strings: the middle one curves up as well (1 and 2 up, 3 down).
    const auto three = arcsOf(build({2, 3, 4}));
    REQUIRE(three.size() == 3);
    CHECK(three[0].segments[1].y1 < three[0].segments[0].y1);
    CHECK(three[1].segments[1].y1 < three[1].segments[0].y1);
    CHECK(three[2].segments[1].y1 > three[2].segments[0].y1);

    // Two strings: one up, one down. One string: up.
    const auto two = arcsOf(build({3, 4}));
    REQUIRE(two.size() == 2);
    CHECK(two[0].segments[1].y1 < two[0].segments[0].y1);
    CHECK(two[1].segments[1].y1 > two[1].segments[0].y1);
    const auto one = arcsOf(build({3}));
    REQUIRE(one.size() == 1);
    CHECK(one[0].segments[1].y1 < one[0].segments[0].y1);
}

TEST_CASE("Ties: the ties of different voices are separate groups", "[layout][notation][tie]")
{
    // Two voices each with one tied note: both curve up (a group of one each), not up and down.
    Voice first;
    Voice second;
    for (const auto& [voice, string] : {std::pair<Voice*, int>{&first, 2}, std::pair<Voice*, int>{&second, 5}})
    {
        Note a = makeNote(string, 3);
        a.tie = TieState::Origin;
        Note b = makeNote(string, 3);
        b.tie = TieState::Destination;
        voice->beats.push_back(makeBeat(Rational(0, 1), 4, {a}));
        voice->beats.push_back(makeBeat(Rational(1, 4), 4, {b}));
    }
    const auto arcs = arcsOf(mustLayout(oneBar({first, second}), settingsFor(900.0)));
    REQUIRE(arcs.size() == 2);
    for (const auto& arc : arcs)
        CHECK(arc.segments[1].y1 < arc.segments[0].y1);
}

TEST_CASE("Ties: the tie of a circled origin starts at the edge of its circle or ellipse at the height of the string",
          "[layout][notation][tie]")
{
    // Half notes: the origin is circled, the destination (a tie destination) is not.
    Voice voice;
    Note a = makeNote(2, 5);
    a.tie = TieState::Origin;
    Note b = makeNote(2, 5);
    b.tie = TieState::Destination;
    voice.beats.push_back(makeBeat(Rational(0, 1), 2, {a}));
    voice.beats.push_back(makeBeat(Rational(1, 2), 2, {b}));
    const auto layout = mustLayout(oneBar({voice}), settingsFor(900.0));
    const auto ellipses = ellipsesOf(layout);
    REQUIRE(ellipses.size() == 1); // the destination is never circled
    REQUIRE(arcsOf(layout).size() == 1);
    const auto arc = arcsOf(layout)[0];
    CHECK(arc.segments[0].x1 >= ellipses[0].rect.right() + 0.5f * ellipses[0].thickness - 0.01f);
    CHECK(arc.segments[0].x1 < ellipses[0].rect.right() + static_cast<float>(kUnit));

    // A chord of tied half notes: each tie starts at the edge of the ellipse at its own string, which is
    // nearer to the centre for the outer strings.
    Voice chord;
    std::vector<Note> origin;
    std::vector<Note> destination;
    for (const int string : {1, 2, 3, 4})
    {
        Note o = makeNote(string, 3);
        o.tie = TieState::Origin;
        Note d = makeNote(string, 3);
        d.tie = TieState::Destination;
        origin.push_back(o);
        destination.push_back(d);
    }
    chord.beats.push_back(makeBeat(Rational(0, 1), 2, std::move(origin)));
    chord.beats.push_back(makeBeat(Rational(1, 2), 2, std::move(destination)));
    const auto chordLayout = mustLayout(oneBar({chord}), settingsFor(900.0));
    const auto chordEllipses = ellipsesOf(chordLayout);
    REQUIRE(chordEllipses.size() == 1);
    const Ellipse& e = chordEllipses[0];
    const auto arcs = arcsOf(chordLayout);
    REQUIRE(arcs.size() == 4);
    const float cx = e.rect.x + 0.5f * e.rect.w;
    const float cy = e.rect.y + 0.5f * e.rect.h;
    for (std::size_t i = 0; i < 4; ++i)
    {
        const float y = lineY(chordLayout.systems[0], static_cast<int>(i) + 1);
        const float dy = (y - cy) / (0.5f * e.rect.h);
        const float edge = cx + 0.5f * e.rect.w * std::sqrt(1.0f - dy * dy);
        CHECK(arcs[i].segments[0].x1 >= edge - 0.01f); // outside the ellipse
        CHECK(arcs[i].segments[0].x1 <= edge + e.thickness + 0.3f * static_cast<float>(kUnit)); // and close to it
    }
    // The outer ones start nearer to the centre than the inner ones.
    CHECK(arcs[0].segments[0].x1 < arcs[1].segments[0].x1);
    CHECK(arcs[3].segments[0].x1 < arcs[2].segments[0].x1);
}

TEST_CASE("Ties: a tie that continues in the next system is cut at the edge, resumed at the head, and keeps its direction",
          "[layout][notation][tie]")
{
    // Ten bars of a chord of two tied half notes (strings 2 and 3: one up, one down) tied to the next bar.
    std::vector<std::vector<Voice>> bars;
    for (int b = 0; b < 10; ++b)
    {
        Voice voice;
        std::vector<Note> first;
        std::vector<Note> last;
        for (const int string : {2, 3})
        {
            Note f = makeNote(string, 1);
            if (b > 0)
                f.tie = TieState::Destination;
            Note l = makeNote(string, 5);
            if (b < 9)
                l.tie = TieState::Origin;
            first.push_back(f);
            last.push_back(l);
        }
        voice.beats.push_back(makeBeat(Rational(0, 1), 4, std::move(first)));
        voice.beats.push_back(makeBeat(Rational(1, 2), 4, std::move(last)));
        bars.push_back({voice});
    }
    const auto layout = mustLayout(buildScore(std::move(bars)), settingsFor(300.0));
    REQUIRE(layout.systems.size() >= 3);
    const std::size_t breaks = layout.systems.size() - 1;
    CHECK(arcsOf(layout).size() == 2 * (9 + breaks));

    for (std::size_t s = 0; s < layout.systems.size(); ++s)
    {
        const auto& system = layout.systems[s];
        std::size_t up = 0;
        std::size_t down = 0;
        for (const auto& primitive : system.primitives)
            if (const auto* path = std::get_if<Path>(&primitive))
                if (path->fill)
                {
                    CHECK(path->segments[1].x2 <= system.bars.back().endX + 0.01f);
                    CHECK(path->segments[0].x1 >= system.bars[0].rect.x - 0.01f);
                    if (path->segments[1].y1 < path->segments[0].y1)
                        ++up;
                    else
                        ++down;
                }
        CHECK(up == down); // every tie of the chord has its partner, in every system
    }
    // The resumed arcs start at the head of the system.
    const auto& second = layout.systems[1];
    std::size_t resumed = 0;
    for (const auto& primitive : second.primitives)
        if (const auto* path = std::get_if<Path>(&primitive))
            if (path->fill && path->segments[0].x1 < second.bars[0].rect.x + 0.3f * static_cast<float>(kUnit))
                ++resumed;
    CHECK(resumed == 2);
}

TEST_CASE("Circles: a tie destination is shown in parentheses and never circled, whatever its length", "[layout][notation][circle][tie]")
{
    for (const TieState state : {TieState::Destination, TieState::Both})
    {
        const auto layout = mustLayout(singleNote(2, 0, 1, 1, [state](Note& n) { n.tie = state; }, 5), settingsFor(900.0));
        CHECK(textsOf(layout, TextRole::FretNumber) == std::vector<std::string>{"(5)"});
        CHECK(ellipsesOf(layout).empty());
        // Its knockout is the plain one of a number.
        const auto knockouts = knockoutsOf(layout.systems[0]);
        REQUIRE(knockouts.size() == 1);
        CHECK(knockouts[0].h == Approx(static_cast<float>((0.75 * 1.25 + 0.2) * kUnit)).margin(0.01));
    }
    // The tied natural harmonic too.
    const auto harmonic = mustLayout(singleNote(1, 0, 1, 1,
                                                [](Note& n)
                                                {
                                                    n.tie = TieState::Destination;
                                                    n.effects.harmonic = HarmonicType::Natural;
                                                },
                                                7),
                                     settingsFor(900.0));
    CHECK(textsOf(harmonic, TextRole::FretNumber) == std::vector<std::string>{"(<7>)"});
    CHECK(ellipsesOf(harmonic).empty());

    // The origin of a tie of half notes is circled, the destination (even a middle note of a chain) is not.
    Voice voice;
    const TieState states[] = {TieState::Origin, TieState::Both, TieState::Destination};
    for (int i = 0; i < 3; ++i)
    {
        Note n = makeNote(3, 5);
        n.tie = states[i];
        voice.beats.push_back(makeBeat(Rational(i, 2), 2, {n}));
    }
    voice.beats.resize(2); // 4/4 holds two half notes: the chain Origin, Both
    const auto chain = mustLayout(oneBar({voice}), settingsFor(900.0));
    CHECK(textsOf(chain, TextRole::FretNumber) == std::vector<std::string>{"5", "(5)"});
    CHECK(ellipsesOf(chain).size() == 1);
}

TEST_CASE("Chords: only the notes that are not tie destinations are grouped", "[layout][notation][circle][chord][tie]")
{
    const auto destinationOn = [](std::vector<int> strings)
    {
        return [strings](Note& n, int string)
        {
            if (std::find(strings.begin(), strings.end(), string) != strings.end())
                n.tie = TieState::Destination;
        };
    };

    // A chord of which every note is a tie destination: no shape at all, the numbers are plain "(..)".
    const auto all = mustLayout(chordScore(2, {1, 2, 3}, 6, destinationOn({1, 2, 3})), settingsFor(900.0));
    CHECK(ellipsesOf(all).empty());
    CHECK(textsOf(all, TextRole::FretNumber) == std::vector<std::string>{"(4)", "(5)", "(6)"});

    // Strings 1 and 4 are plain, 2 and 3 are destinations: one ellipse around 1 and 4, which also encloses the
    // destinations between them (they get no shape of their own).
    const auto mixed = mustLayout(chordScore(2, {1, 2, 3, 4}, 6, destinationOn({2, 3})), settingsFor(900.0));
    const auto mixedEllipses = ellipsesOf(mixed);
    REQUIRE(mixedEllipses.size() == 1);
    const auto& system = mixed.systems[0];
    CHECK(mixedEllipses[0].rect.y + 0.5f * mixedEllipses[0].rect.h ==
          Approx(0.5f * (lineY(system, 1) + lineY(system, 4))).margin(0.01));
    // All four rows are knocked out like the rows of a chord (thin), none has the plain knockout of a number.
    const float plainHeight = static_cast<float>((0.75 * 1.25 + 0.2) * kUnit);
    std::size_t rows = 0;
    for (const RectF& rect : knockoutsOf(system))
    {
        CHECK(std::abs(rect.h - plainHeight) > 0.5f);
        ++rows;
    }
    CHECK(rows == 4);

    // Only one note that is not a destination: a single circle (the size of the circle of a note alone).
    const auto one = mustLayout(chordScore(2, {1, 2, 3}, 6, destinationOn({1, 3})), settingsFor(900.0));
    const auto single = ellipsesOf(mustLayout(chordScore(2, {2}), settingsFor(900.0)));
    const auto oneEllipses = ellipsesOf(one);
    REQUIRE(oneEllipses.size() == 1);
    REQUIRE(single.size() == 1);
    CHECK(oneEllipses[0].rect.w == Approx(single[0].rect.w));
    CHECK(oneEllipses[0].rect.h == Approx(single[0].rect.h));

    // The spacing follows: a destination takes only the room of its text.
    Voice voice;
    for (int i = 0; i < 4; ++i)
    {
        Note n = makeNote(2, 10 + i);
        n.tie = TieState::Destination;
        voice.beats.push_back(makeBeat(Rational(i, 4), 2, {n}));
    }
    Voice plainVoice;
    for (int i = 0; i < 4; ++i)
        plainVoice.beats.push_back(makeBeat(Rational(i, 4), 2, {makeNote(2, 10 + i)}));
    const auto destinations = mustLayout(oneBar({voice}), settingsFor(LayoutSettings::kMinWidth));
    const auto circled = mustLayout(oneBar({plainVoice}), settingsFor(LayoutSettings::kMinWidth));
    CHECK(destinations.systems[0].bars[0].rect.w < circled.systems[0].bars[0].rect.w + 6.0f * static_cast<float>(kUnit));
}

TEST_CASE("Chords: the stems move down for a shape that reaches below the stem gap (tall digits)", "[layout][notation][circle][chord]")
{
    // A font with tall digits makes the chord ellipse reach lower than 0.7 u below the bottom line.
    FontMetrics tall = FontMetrics::nominal();
    tall.digitHeight = 1.0f;
    const auto score = chordScore(2, {1, 2, 3, 4, 5, 6});
    auto result = layoutScore(score, settingsFor(900.0), tall);
    REQUIRE(result.has_value());
    const auto& system = result->systems[0];
    const auto ellipses = ellipsesOf(*result);
    REQUIRE(ellipses.size() == 1);
    const auto stems = stemsOf(*result);
    REQUIRE(stems.size() == 1);
    CHECK(stems[0].y1 >= ellipses[0].rect.bottom() + 0.5f * ellipses[0].thickness - 0.01f);
    CHECK(stems[0].y1 - system.staffBottom > 0.7f * static_cast<float>(kUnit));
    CHECK(ellipses[0].rect.bottom() + 0.5f * ellipses[0].thickness <= system.bounds.bottom() + 0.01f);
}
TEST_CASE("Ties: a chain of ties has an arc for every link", "[layout][notation][tie]")
{
    Voice voice;
    const TieState states[] = {TieState::Origin, TieState::Both, TieState::Both, TieState::Destination};
    for (int i = 0; i < 4; ++i)
    {
        Note note = makeNote(4, 3);
        note.tie = states[i];
        voice.beats.push_back(makeBeat(Rational(i, 4), 4, {note}));
    }
    const auto layout = mustLayout(oneBar({voice}), settingsFor(900.0));
    CHECK(arcsOf(layout).size() == 3);
    CHECK(textsOf(layout, TextRole::FretNumber) == std::vector<std::string>{"3", "(3)", "(3)", "(3)"});
}

TEST_CASE("Ties: no arc without an origin, without a destination, or on another string", "[layout][notation][tie]")
{
    // Destination only: the parentheses stay, there is nothing to draw an arc from.
    const auto noOrigin = mustLayout(eighthPair(5, 5, nothing, tieDestination), settingsFor(900.0));
    CHECK(arcsOf(noOrigin).empty());
    CHECK(textsOf(noOrigin, TextRole::FretNumber) == std::vector<std::string>{"5", "(5)"});

    // Origin only.
    CHECK(arcsOf(mustLayout(eighthPair(5, 5, tieOrigin, nothing), settingsFor(900.0))).empty());

    // A destination on another string, and an origin on the last note of the last bar.
    Voice voice;
    Note origin = makeNote(2, 5);
    origin.tie = TieState::Origin;
    Note other = makeNote(3, 5);
    other.tie = TieState::Destination;
    voice.beats.push_back(makeBeat(Rational(0, 1), 4, {origin}));
    voice.beats.push_back(makeBeat(Rational(1, 4), 4, {other}));
    voice.beats.push_back(makeBeat(Rational(3, 4), 4, {origin}));
    CHECK(arcsOf(mustLayout(oneBar({voice}), settingsFor(900.0))).empty());
}

TEST_CASE("Ties: the fret numbers of every voice get their arcs", "[layout][notation][tie]")
{
    Voice first;
    first.beats.push_back(makeBeat(Rational(0, 1), 2, {makeNote(1, 0)}));
    first.beats.push_back(makeBeat(Rational(1, 2), 2, {makeNote(1, 2)}));
    Voice second;
    Note a = makeNote(5, 3);
    a.tie = TieState::Origin;
    Note b = makeNote(5, 3);
    b.tie = TieState::Destination;
    second.beats.push_back(makeBeat(Rational(0, 1), 4, {a}));
    second.beats.push_back(makeBeat(Rational(1, 4), 4, {b}));
    const auto layout = mustLayout(oneBar({first, second}), settingsFor(900.0));
    CHECK(arcsOf(layout).size() == 1);
    const auto frets = textsOf(layout, TextRole::FretNumber);
    CHECK(std::count(frets.begin(), frets.end(), "(3)") == 1);
}

TEST_CASE("Ties: a tie across a bar line is one arc in the same system", "[layout][notation][tie]")
{
    Voice a;
    Note origin = makeNote(2, 5);
    origin.tie = TieState::Origin;
    a.beats.push_back(makeBeat(Rational(0, 1), 4, {makeNote(2, 1)}));
    a.beats.push_back(makeBeat(Rational(1, 2), 4, {origin}));
    Voice b;
    Note destination = makeNote(2, 5);
    destination.tie = TieState::Destination;
    b.beats.push_back(makeBeat(Rational(0, 1), 4, {destination}));
    const auto layout = mustLayout(buildScore({{a}, {b}}), settingsFor(900.0));
    REQUIRE(layout.systems.size() == 1);
    REQUIRE(arcsOf(layout).size() == 1);
    const auto arc = arcsOf(layout)[0];
    CHECK(arc.segments[0].x1 < layout.systems[0].bars[0].endX);
    CHECK(arc.segments[1].x2 > layout.systems[0].bars[1].rect.x);
    CHECK(textsOf(layout, TextRole::FretNumber).back() == "(5)");
}

TEST_CASE("Ties: a tie across a system break is cut at the right edge and resumed at the next system", "[layout][notation][tie]")
{
    const auto layout = mustLayout(spanChain(tieOrigin, tieDestination), settingsFor(300.0));
    REQUIRE(layout.systems.size() >= 3);
    const std::size_t breaks = layout.systems.size() - 1;
    // Nine ties; each break in the middle of one gives one arc in each of the two systems. No letters.
    CHECK(arcsOf(layout).size() == 9 + breaks);
    CHECK(textsOf(layout, TextRole::TechniqueLabel).empty());

    for (std::size_t s = 0; s < layout.systems.size(); ++s)
    {
        const auto& system = layout.systems[s];
        float rightmost = 0.0f;
        for (const auto& primitive : system.primitives)
            if (const auto* path = std::get_if<Path>(&primitive))
                if (path->fill)
                {
                    // Every arc is inside the staff of its system.
                    CHECK(path->segments[0].x1 >= system.bars[0].rect.x - 0.01f);
                    CHECK(path->segments[1].x2 <= system.bars.back().endX + 0.01f);
                    rightmost = std::max(rightmost, path->segments[1].x2);
                }
        if (s + 1 < layout.systems.size())
            CHECK(rightmost > system.bars.back().endX - 0.5f * static_cast<float>(kUnit)); // cut at the right edge
    }
    // The first arc of a later system starts at its left edge.
    const auto& second = layout.systems[1];
    bool resumed = false;
    for (const auto& primitive : second.primitives)
        if (const auto* path = std::get_if<Path>(&primitive))
            if (path->fill && path->segments[0].x1 < second.bars[0].rect.x + 0.3f * static_cast<float>(kUnit))
                resumed = true;
    CHECK(resumed);
}

TEST_CASE("Slides: a shift slide is a line, a legato slide adds an arc and the label sl.", "[layout][notation][slide]")
{
    const auto plain = mustLayout(legatoScore(5, 7, [](Note&) {}), settingsFor(900.0));
    const auto shift = mustLayout(legatoScore(5, 7, [](Note& n) { n.effects.slides = SlideFlag::kShift; }), settingsFor(900.0));
    const auto legato = mustLayout(legatoScore(5, 7, [](Note& n) { n.effects.slides = SlideFlag::kLegato; }), settingsFor(900.0));
    const auto both = mustLayout(
        legatoScore(5, 7, [](Note& n) { n.effects.slides = SlideFlag::kShift | SlideFlag::kLegato; }), settingsFor(900.0));

    // Shift: the diagonal line and the label "sl." over it (no arc).
    CHECK(countOf<Line>(shift) == countOf<Line>(plain) + 1);
    CHECK(countPaths(shift, true) == 0);
    CHECK(textsOf(shift, TextRole::TechniqueLabel) == std::vector<std::string>{"sl."});

    // Legato: the line, an arc and "sl.".
    CHECK(countOf<Line>(legato) == countOf<Line>(plain) + 1);
    CHECK(countPaths(legato, true) == 1);
    CHECK(textsOf(legato, TextRole::TechniqueLabel) == std::vector<std::string>{"sl."});

    // Both flags: legato.
    CHECK(countOf<Line>(both) == countOf<Line>(legato));
    CHECK(countPaths(both, true) == 1);
    CHECK(textsOf(both, TextRole::TechniqueLabel) == std::vector<std::string>{"sl."});

    // The label is where the letter of a hammer-on is, and the arc is the arc of a hammer-on.
    const auto hammer = mustLayout(legatoScore(5, 7, [](Note& n) { n.effects.hammerOnOrigin = true; }), settingsFor(900.0));
    const auto labelPosition = [](const LayoutResult& layout)
    {
        for (const auto& primitive : layout.systems[0].primitives)
            if (const auto* text = std::get_if<Text>(&primitive))
                if (text->role == TextRole::TechniqueLabel)
                    return std::make_pair(text->x, text->y);
        return std::make_pair(0.0f, 0.0f);
    };
    CHECK(labelPosition(legato).first == Approx(labelPosition(hammer).first));
    CHECK(labelPosition(legato).second == Approx(labelPosition(hammer).second));
    CHECK(arcsOf(legato)[0].segments[1].y1 == Approx(arcsOf(hammer)[0].segments[1].y1));

    // The label is drawn on a knockout so that no staff line crosses it.
    const float labelY = labelPosition(legato).second;
    bool knocked = false;
    for (const auto& primitive : legato.systems[0].primitives)
        if (const auto* rect = std::get_if<Rect>(&primitive))
            if (rect->role == RectRole::Knockout && rect->rect.y < labelY && rect->rect.bottom() > labelY - 0.4f * static_cast<float>(kUnit))
                knocked = true;
    CHECK(knocked);

    // The same fret: the legato slide still has its arc and label.
    const auto flat = mustLayout(legatoScore(5, 5, [](Note& n) { n.effects.slides = SlideFlag::kLegato; }), settingsFor(900.0));
    CHECK(textsOf(flat, TextRole::TechniqueLabel) == std::vector<std::string>{"sl."});
    CHECK(countPaths(flat, true) == 1);
}

TEST_CASE("Slides: a legato slide needs room above the staff for the arc and the label", "[layout][notation][slide]")
{
    const auto build = [](int string, std::uint32_t flag)
    {
        Voice voice;
        Note first = makeNote(string, 5);
        first.effects.slides = flag;
        voice.beats.push_back(makeBeat(Rational(0, 1), 4, {first}));
        voice.beats.push_back(makeBeat(Rational(1, 4), 4, {makeNote(string, 7)}));
        return oneBar({voice});
    };
    const auto legato = mustLayout(build(1, SlideFlag::kLegato), settingsFor(900.0));
    const auto shift = mustLayout(build(1, SlideFlag::kShift), settingsFor(900.0));
    CHECK(legato.systems[0].bounds.h > shift.systems[0].bounds.h);
    for (const auto& primitive : legato.systems[0].primitives)
        if (const auto* text = std::get_if<Text>(&primitive))
            if (text->role == TextRole::TechniqueLabel)
                CHECK(text->y - text->size * 0.8f >= legato.systems[0].bounds.y - 0.01f);
}

TEST_CASE("Slides: a legato slide across a bar line is one line, one arc and one label", "[layout][notation][slide]")
{
    Voice a;
    Note origin = makeNote(2, 5);
    origin.effects.slides = SlideFlag::kLegato;
    a.beats.push_back(makeBeat(Rational(0, 1), 4, {makeNote(2, 1)}));
    a.beats.push_back(makeBeat(Rational(1, 2), 4, {origin}));
    Voice b;
    b.beats.push_back(makeBeat(Rational(0, 1), 4, {makeNote(2, 9)}));
    const auto layout = mustLayout(buildScore({{a}, {b}}), settingsFor(900.0));
    REQUIRE(layout.systems.size() == 1);
    CHECK(textsOf(layout, TextRole::TechniqueLabel) == std::vector<std::string>{"sl."});
    REQUIRE(arcsOf(layout).size() == 1);
    CHECK(arcsOf(layout)[0].segments[1].x2 > layout.systems[0].bars[1].rect.x);
}

TEST_CASE("Slides: a legato slide across a system break keeps its label on the first side only", "[layout][notation][slide]")
{
    const auto shiftChain = mustLayout(spanChain([](Note& n) { n.effects.slides = SlideFlag::kShift; }, nothing), settingsFor(300.0));
    const auto legatoChain =
        mustLayout(spanChain([](Note& n) { n.effects.slides = SlideFlag::kLegato; }, nothing), settingsFor(300.0));
    REQUIRE(legatoChain.systems.size() >= 3);
    const std::size_t breaks = legatoChain.systems.size() - 1;

    // Shift slides: lines only (one per span and a short one on each side of a break) and the label "sl." of each slide on its
    // first side only, no arcs.
    CHECK(countPaths(shiftChain, true) == 0);
    CHECK(textsOf(shiftChain, TextRole::TechniqueLabel).size() == 9);
    // Legato slides: the same lines, one label per slide, an arc per slide plus one for each break.
    CHECK(countOf<Line>(legatoChain) == countOf<Line>(shiftChain));
    CHECK(textsOf(legatoChain, TextRole::TechniqueLabel).size() == 9);
    CHECK(arcsOf(legatoChain).size() == 9 + breaks);
}

TEST_CASE("Circles: half notes and longer get a circle, judged by the base note value", "[layout][notation][circle]")
{
    const auto circles = [](int valueDen, int dots, int tupletNum = 1, int tupletDen = 1)
    {
        return ellipsesOf(mustLayout(singleNote(valueDen, dots, tupletNum, tupletDen, nothing), settingsFor(900.0))).size();
    };
    CHECK(circles(1, 0) == 1);       // whole
    CHECK(circles(1, 1) == 1);       // dotted whole
    CHECK(circles(2, 0) == 1);       // half
    CHECK(circles(2, 1) == 1);       // dotted half
    CHECK(circles(2, 2) == 1);       // double dotted half
    CHECK(circles(2, 0, 3, 2) == 1); // a half note of a triplet is still a half note
    CHECK(circles(4, 0) == 0);       // quarter
    CHECK(circles(4, 1) == 0);       // dotted quarter
    CHECK(circles(8, 0) == 0);
    CHECK(circles(16, 0) == 0);
    CHECK(circles(4, 0, 3, 2) == 0); // quarter triplet

    // A double whole note (base value 2) too.
    Voice voice;
    Beat beat = makeBeat(Rational(0, 1), 1, {makeNote(3, 7)});
    beat.noteValue = Rational(2, 1);
    voice.beats.push_back(beat);
    CHECK(ellipsesOf(mustLayout(oneBar({voice}), settingsFor(900.0))).size() == 1);

    // A rest has no number and no circle.
    Voice rest;
    rest.beats.push_back(makeBeat(Rational(0, 1), 2, {}, 0, 1, 1, true));
    CHECK(ellipsesOf(mustLayout(oneBar({rest}), settingsFor(900.0))).empty());
}

TEST_CASE("Circles: grace notes are never circled", "[layout][notation][circle]")
{
    Voice voice;
    voice.beats.push_back(makeBeat(Rational(0, 1), 4, {makeNote(3, 0)}));
    Beat grace = makeBeat(Rational(1, 4), 2, {makeNote(3, 7)}); // a grace note whose base value is a half note
    grace.grace = GraceType::BeforeBeat;
    voice.beats.push_back(grace);
    voice.beats.push_back(makeBeat(Rational(1, 4), 4, {makeNote(3, 2)}));
    const auto layout = mustLayout(oneBar({voice}), settingsFor(900.0));
    CHECK(textsOf(layout, TextRole::GraceFret) == std::vector<std::string>{"7"});
    CHECK(ellipsesOf(layout).empty());

    // With a half note as the main note: one circle, not two.
    Voice withHalf;
    withHalf.beats.push_back(makeBeat(Rational(0, 1), 4, {makeNote(3, 0)}));
    Beat grace2 = makeBeat(Rational(1, 4), 2, {makeNote(3, 7)});
    grace2.grace = GraceType::BeforeBeat;
    withHalf.beats.push_back(grace2);
    withHalf.beats.push_back(makeBeat(Rational(1, 4), 2, {makeNote(3, 2)}));
    CHECK(ellipsesOf(mustLayout(oneBar({withHalf}), settingsFor(900.0))).size() == 1);
}

TEST_CASE("Circles: every note is judged by its own beat, in every voice", "[layout][notation][circle]")
{
    Voice first; // quarter notes
    for (int i = 0; i < 4; ++i)
        first.beats.push_back(makeBeat(Rational(i, 4), 4, {makeNote(1, i)}));
    Voice second; // two half notes
    second.beats.push_back(makeBeat(Rational(0, 1), 2, {makeNote(5, 3)}));
    second.beats.push_back(makeBeat(Rational(1, 2), 2, {makeNote(5, 5)}));
    const auto layout = mustLayout(oneBar({first, second}), settingsFor(900.0));
    const auto ellipses = ellipsesOf(layout);
    // The two half notes of voice 2 are circled and the quarter notes of voice 1 are not.
    REQUIRE(ellipses.size() == 2);
    const auto& system = layout.systems[0];
    for (const auto& ellipse : ellipses)
        CHECK(ellipse.rect.y + 0.5f * ellipse.rect.h == Approx(system.staffTop + 4.0f * static_cast<float>(kUnit)).margin(0.5));

    // And the other way round: the first voice has the whole note.
    Voice whole;
    whole.beats.push_back(makeBeat(Rational(0, 1), 1, {makeNote(2, 3)}));
    Voice quarters;
    for (int i = 0; i < 4; ++i)
        quarters.beats.push_back(makeBeat(Rational(i, 4), 4, {makeNote(4, i)}));
    CHECK(ellipsesOf(mustLayout(oneBar({whole, quarters}), settingsFor(900.0))).size() == 1);
}

TEST_CASE("Circles: everything shown for the note is circled, and the circle fits the text", "[layout][notation][circle]")
{
    const double fretSize = 1.25; // staff units
    const auto build = [](const std::function<void(Note&)>& configure, int fret)
    { return mustLayout(singleNote(2, 0, 1, 1, configure, fret), settingsFor(900.0)); };

    struct Case
    {
        const char* name;
        std::function<void(Note&)> configure;
        int fret;
        const char* shown;
    };
    const Case cases[] = {
        {"plain", nothing, 7, "7"},
        {"two digits", nothing, 12, "12"},
        {"dead note", [](Note& n) { n.effects.deadNote = true; }, 3, "x"},
        {"natural harmonic", [](Note& n) { n.effects.harmonic = HarmonicType::Natural; }, 12, "<12>"},
    };
    for (const Case& c : cases)
    {
        INFO(c.name);
        const auto layout = build(c.configure, c.fret);
        REQUIRE(textsOf(layout, TextRole::FretNumber) == std::vector<std::string>{c.shown});
        const auto ellipses = ellipsesOf(layout);
        REQUIRE(ellipses.size() == 1);
        const Ellipse& e = ellipses[0];

        // Centred on the text, wide enough for the text and high enough for the digits.
        const Text* text = nullptr;
        for (const auto& primitive : layout.systems[0].primitives)
            if (const auto* t = std::get_if<Text>(&primitive))
                if (t->role == TextRole::FretNumber)
                    text = t;
        REQUIRE(text != nullptr);
        CHECK(e.rect.x + 0.5f * e.rect.w == Approx(text->x).margin(0.01));
        CHECK(e.rect.w >= static_cast<float>(textWidthU(c.shown, fretSize) * kUnit));
        CHECK(e.rect.h >= static_cast<float>(0.75 * fretSize * kUnit)); // the nominal digit height is 0.75 em
        CHECK(e.rect.h <= 1.5f * static_cast<float>(kUnit));            // never a tall oval
        CHECK(e.thickness >= 1.0f);

        // The staff lines are knocked out behind the whole circle (the outer edge of the stroke).
        const float left = e.rect.x - 0.5f * e.thickness;
        const float right = e.rect.right() + 0.5f * e.thickness;
        const float top = e.rect.y - 0.5f * e.thickness;
        const float bottom = e.rect.bottom() + 0.5f * e.thickness;
        bool covered = false;
        for (const auto& primitive : layout.systems[0].primitives)
            if (const auto* rect = std::get_if<Rect>(&primitive))
                if (rect->role == RectRole::Knockout && rect->rect.x <= left + 0.01f && rect->rect.right() >= right - 0.01f &&
                    rect->rect.y <= top + 0.01f && rect->rect.bottom() >= bottom - 0.01f)
                    covered = true;
        CHECK(covered);
    }

    // A plain number of a quarter note has no circle.
    const auto quarter = mustLayout(singleNote(4, 0, 1, 1, nothing, 12), settingsFor(900.0));
    CHECK(ellipsesOf(quarter).empty());
}

TEST_CASE("Circles: neighbouring circles and numbers keep apart, even on a packed page", "[layout][notation][circle]")
{
    // Six half-note-valued beats with big numbers at positions that are close together: the page is too
    // narrow for the natural spacing, so the bar is packed to its minimum.
    Voice voice;
    for (int i = 0; i < 6; ++i)
        voice.beats.push_back(makeBeat(Rational(i, 16), 2, {makeNote(2, 12 + i), makeNote(3, 10 + i)}));
    const auto layout = mustLayout(oneBar({voice}), settingsFor(LayoutSettings::kMinWidth));
    auto ellipses = ellipsesOf(layout);
    REQUIRE(ellipses.size() == 6); // one ellipse around the two numbers of each beat
    std::stable_sort(ellipses.begin(), ellipses.end(), [](const Ellipse& a, const Ellipse& b) { return a.rect.x < b.rect.x; });
    for (std::size_t i = 0; i + 1 < ellipses.size(); ++i)
    {
        // The next onset is to the right of the stroke of this one.
        const Ellipse& here = ellipses[i];
        const Ellipse& next = ellipses[i + 1];
        CHECK(here.rect.right() + here.thickness <= next.rect.x + 0.01f);
    }

    // Circled numbers take more room than plain ones: the same bar with quarter values is narrower when packed.
    Voice plain;
    for (int i = 0; i < 6; ++i)
        plain.beats.push_back(makeBeat(Rational(i, 16), 4, {makeNote(2, 12 + i), makeNote(3, 10 + i)}));
    const auto packedPlain = mustLayout(oneBar({plain}), settingsFor(LayoutSettings::kMinWidth));
    CHECK(layout.systems[0].bars[0].rect.w > packedPlain.systems[0].bars[0].rect.w);
}

TEST_CASE("Circles: the arc of a hammer-on is lifted clear of a circled number", "[layout][notation][circle]")
{
    const auto build = [](int valueDen)
    {
        Voice voice;
        Note a = makeNote(1, 5);
        a.effects.hammerOnOrigin = true;
        Note b = makeNote(1, 5);
        voice.beats.push_back(makeBeat(Rational(0, 1), valueDen, {a}));
        voice.beats.push_back(makeBeat(Rational(1, 2), valueDen, {b}));
        return mustLayout(oneBar({voice}), settingsFor(900.0));
    };
    const auto halves = build(2);
    const auto quarters = build(4);
    REQUIRE(arcsOf(halves).size() == 1);
    REQUIRE(arcsOf(quarters).size() == 1);

    // The arc starts above the circle (y grows downwards: smaller y = higher), relative to its own staff line.
    const float startHalves = arcsOf(halves)[0].segments[0].y1 - halves.systems[0].staffTop;
    const float startQuarters = arcsOf(quarters)[0].segments[0].y1 - quarters.systems[0].staffTop;
    CHECK(startHalves < startQuarters - 0.05f * static_cast<float>(kUnit));
    const Ellipse circle = ellipsesOf(halves)[0];
    CHECK(arcsOf(halves)[0].segments[0].y1 < circle.rect.y - 0.5f * circle.thickness);

    // And the top of the arc stays inside the band of the system, on the top string where room is tight.
    for (const auto* layout : {&halves, &quarters})
        CHECK(arcTop(arcsOf(*layout)[0]) >= layout->systems[0].bounds.y - 0.01f);
}

TEST_CASE("Circles: a legato slide between half notes is inside the band and keeps clear of the circles",
          "[layout][notation][circle]")
{
    Voice voice;
    Note a = makeNote(1, 5);
    a.effects.slides = SlideFlag::kLegato;
    voice.beats.push_back(makeBeat(Rational(0, 1), 2, {a}));
    voice.beats.push_back(makeBeat(Rational(1, 2), 2, {makeNote(1, 9)}));
    const auto layout = mustLayout(oneBar({voice}), settingsFor(900.0));
    REQUIRE(layout.systems.size() == 1);
    const auto& system = layout.systems[0];
    const auto ellipses = ellipsesOf(layout);
    REQUIRE(ellipses.size() == 2);
    CHECK(textsOf(layout, TextRole::TechniqueLabel) == std::vector<std::string>{"sl."});
    for (const auto& primitive : system.primitives)
    {
        if (const auto* text = std::get_if<Text>(&primitive))
            if (text->role == TextRole::TechniqueLabel)
                CHECK(text->y - text->size * 0.8f >= system.bounds.y - 0.01f);
    }
    CHECK(arcTop(arcsOf(layout)[0]) >= system.bounds.y - 0.01f);
    // The slide line starts right of the first circle and ends left of the second one.
    std::size_t slideLines = 0;
    for (const auto& primitive : system.primitives)
        if (const auto* line = std::get_if<Line>(&primitive))
            if (line->x1 != line->x2 && line->y1 != line->y2 && line->y1 < system.staffBottom)
            {
                ++slideLines;
                CHECK(std::min(line->x1, line->x2) >= ellipses[0].rect.right() - 0.01f);
                CHECK(std::max(line->x1, line->x2) <= ellipses[1].rect.x + 0.01f);
            }
    CHECK(slideLines == 1);
}

TEST_CASE("Circles: slides into and out of a circled note start outside the circle", "[layout][notation][circle]")
{
    Voice voice;
    Note a = makeNote(3, 5);
    a.effects.slides = SlideFlag::kOutUp | SlideFlag::kInFromBelow;
    voice.beats.push_back(makeBeat(Rational(0, 1), 1, {a}));
    const auto layout = mustLayout(oneBar({voice}), settingsFor(900.0));
    const auto ellipses = ellipsesOf(layout);
    REQUIRE(ellipses.size() == 1);
    std::size_t marks = 0;
    for (const auto& primitive : layout.systems[0].primitives)
        if (const auto* line = std::get_if<Line>(&primitive))
            if (line->x1 != line->x2 && line->y1 != line->y2 && line->y1 < layout.systems[0].staffBottom &&
                line->y1 > layout.systems[0].staffTop)
            {
                ++marks;
                const float lo = std::min(line->x1, line->x2);
                const float hi = std::max(line->x1, line->x2);
                const bool leftOfCircle = hi <= ellipses[0].rect.x + 0.01f;
                const bool rightOfCircle = lo >= ellipses[0].rect.right() - 0.01f;
                CHECK((leftOfCircle || rightOfCircle));
            }
    CHECK(marks == 2);
}

TEST_CASE("Estimate: ties, legato slides and circles stay inside the estimate and the caps", "[layout][notation][limits]")
{
    // 1024 onsets on 12 strings, every note a half note with a tie chain, a legato slide and a hammer-on.
    std::vector<std::vector<Voice>> bars;
    for (int b = 0; b < 3; ++b)
    {
        Voice voice;
        for (int i = 0; i < 1024; ++i)
        {
            std::vector<Note> notes;
            for (int s = 1; s <= 12; ++s)
            {
                Note note = makeNote(s, (i + s) % 30);
                note.tie = TieState::Both;
                note.effects.slides = SlideFlag::kLegato;
                note.effects.hammerOnOrigin = (s % 2) == 0;
                notes.push_back(note);
            }
            voice.beats.push_back(makeBeat(Rational(i, 1024), 2, std::move(notes)));
        }
        bars.push_back({voice});
    }
    const auto score = buildScore(std::move(bars), {}, 12);
    for (const double width : {400.0, 3000.0})
    {
        const auto layout = mustLayout(score, settingsFor(width));
        CHECK(layout.decorationsDropped);
        CHECK_FALSE(layout.truncated);
        for (const auto& system : layout.systems)
        {
            CHECK(system.primitives.size() <= system.primitiveEstimate);
            CHECK(system.primitives.size() <= kMaxLayoutSystemPrimitives);
            CHECK(system.primitives.size() <= kMaxLayoutBarPrimitives + kMaxSystemFixedPrimitives);
            // The circles share the decoration budget of their bar.
            std::size_t circles = 0;
            for (const auto& primitive : system.primitives)
                if (std::holds_alternative<Ellipse>(primitive))
                    ++circles;
            CHECK(circles <= kMaxBarDecorationPrimitives * system.bars.size());
        }
    }
}

TEST_CASE("Estimate: circled notes with spans that cross system breaks stay inside the estimate", "[layout][notation][limits]")
{
    // Half notes with ties and legato or shift slides over many bars at several widths: the pieces that
    // continue in the next system count too.
    std::vector<std::vector<Voice>> bars;
    for (int b = 0; b < 12; ++b)
    {
        Voice voice;
        for (int i = 0; i < 2; ++i)
        {
            Note note = makeNote(1 + (b % 3), 2 + i);
            note.tie = TieState::Both;
            note.effects.slides = (b % 2) == 0 ? SlideFlag::kLegato : SlideFlag::kShift;
            voice.beats.push_back(makeBeat(Rational(i, 2), 2, {note}));
        }
        bars.push_back({voice});
    }
    const auto score = buildScore(std::move(bars));
    for (const double width : {120.0, 200.0, 300.0, 520.0, 900.0, 3000.0})
        checkEstimates(score, width);
}

// ---------------------------------------------------------------------------------------------
// Precedence of arcs on one note, the budget of a bar, ties into rests and grace notes
// ---------------------------------------------------------------------------------------------

TEST_CASE("Spans: one arc per note and destination: hammer-on, then legato slide, then tie", "[layout][notation][precedence]")
{
    const auto hammerOn = [](Note& n) { n.effects.hammerOnOrigin = true; };
    const auto legatoSlide = [](Note& n) { n.effects.slides = SlideFlag::kLegato; };
    const auto shiftSlide = [](Note& n) { n.effects.slides = SlideFlag::kShift; };
    const auto both = [](std::function<void(Note&)> a, std::function<void(Note&)> b)
    {
        return [a, b](Note& n)
        {
            a(n);
            b(n);
        };
    };
    const auto build = [](const std::function<void(Note&)>& configure)
    { return mustLayout(eighthPair(5, 7, configure, tieDestination), settingsFor(900.0)); };
    const auto plainLines = countOf<Line>(build(nothing));

    // Hammer-on + legato slide + tie: the arc and the letter of the hammer-on, the slide as a plain line.
    const auto all = build(both(hammerOn, both(legatoSlide, tieOrigin)));
    CHECK(arcsOf(all).size() == 1);
    CHECK(textsOf(all, TextRole::TechniqueLabel) == std::vector<std::string>{"H"});
    CHECK(countOf<Line>(all) == plainLines + 1);

    // Hammer-on + tie: one arc, the letter.
    const auto hammerTie = build(both(hammerOn, tieOrigin));
    CHECK(arcsOf(hammerTie).size() == 1);
    CHECK(textsOf(hammerTie, TextRole::TechniqueLabel) == std::vector<std::string>{"H"});
    CHECK(countOf<Line>(hammerTie) == plainLines);

    // Hammer-on + legato slide: one arc, the letter, the line.
    const auto hammerSlide = build(both(hammerOn, legatoSlide));
    CHECK(arcsOf(hammerSlide).size() == 1);
    CHECK(textsOf(hammerSlide, TextRole::TechniqueLabel) == std::vector<std::string>{"H"});
    CHECK(countOf<Line>(hammerSlide) == plainLines + 1);

    // Legato slide + tie (no hammer-on): the legato slide as always, no separate tie arc.
    const auto slideTie = build(both(legatoSlide, tieOrigin));
    CHECK(arcsOf(slideTie).size() == 1);
    CHECK(textsOf(slideTie, TextRole::TechniqueLabel) == std::vector<std::string>{"sl."});
    CHECK(countOf<Line>(slideTie) == plainLines + 1);

    // Shift slide + tie: the line and the tie arc, no label.
    const auto shiftTie = build(both(shiftSlide, tieOrigin));
    CHECK(arcsOf(shiftTie).size() == 1);
    CHECK(textsOf(shiftTie, TextRole::TechniqueLabel).empty());
    CHECK(countOf<Line>(shiftTie) == plainLines + 1);

    // The same across system breaks: one arc per span and break, one letter per span, never an "sl.".
    const auto chain = mustLayout(spanChain(both(hammerOn, both(legatoSlide, tieOrigin)), tieDestination), settingsFor(300.0));
    REQUIRE(chain.systems.size() >= 3);
    CHECK(arcsOf(chain).size() == 9 + (chain.systems.size() - 1));
    CHECK(textsOf(chain, TextRole::TechniqueLabel).size() == 9);
    for (const auto& label : textsOf(chain, TextRole::TechniqueLabel))
        CHECK(label == "P"); // the last note of a bar (fret 5) leads to the first note of the next one (fret 1)

    // The estimate follows what is drawn, in all of these, at several widths.
    for (const double width : {120.0, 300.0, 900.0})
    {
        checkEstimates(eighthPair(5, 7, both(hammerOn, both(legatoSlide, tieOrigin)), tieDestination), width);
        checkEstimates(eighthPair(5, 7, both(legatoSlide, tieOrigin), tieDestination), width);
        checkEstimates(spanChain(both(hammerOn, both(legatoSlide, tieOrigin)), tieDestination), width);
        checkEstimates(spanChain(both(legatoSlide, tieOrigin), tieDestination), width);
    }
}

TEST_CASE("Ties: a tie into a rest or into a grace note draws no arc", "[layout][notation][tie]")
{
    Note origin = makeNote(2, 5);
    origin.tie = TieState::Origin;

    // Into a rest.
    Voice rest;
    rest.beats.push_back(makeBeat(Rational(0, 1), 4, {origin}));
    rest.beats.push_back(makeBeat(Rational(1, 4), 4, {}, 0, 1, 1, true));
    CHECK(arcsOf(mustLayout(oneBar({rest}), settingsFor(900.0))).empty());

    // A grace note flagged as a destination on the same string is skipped: the next real beat has another string.
    Voice grace;
    Note graceNote = makeNote(2, 5);
    graceNote.tie = TieState::Destination;
    Beat graceBeat = makeBeat(Rational(1, 4), 8, {graceNote});
    graceBeat.grace = GraceType::BeforeBeat;
    grace.beats.push_back(makeBeat(Rational(0, 1), 4, {origin}));
    grace.beats.push_back(graceBeat);
    grace.beats.push_back(makeBeat(Rational(1, 4), 4, {makeNote(3, 5)}));
    const auto layout = mustLayout(oneBar({grace}), settingsFor(900.0));
    CHECK(arcsOf(layout).empty());
    CHECK(textsOf(layout, TextRole::TechniqueLabel).empty());

    // A tie whose destination is the last note of the next bar's first voice, with an empty next bar: no arc, no crash.
    Voice a;
    a.beats.push_back(makeBeat(Rational(3, 4), 4, {origin}));
    CHECK(arcsOf(mustLayout(buildScore({{a}, {Voice{}}}), settingsFor(900.0))).empty());
}

TEST_CASE("Circles: a hammer-on whose destination only is circled still lifts its arc", "[layout][notation][circle]")
{
    const auto build = [](int originValue, int destinationValue)
    {
        Voice voice;
        Note a = makeNote(1, 5);
        a.effects.hammerOnOrigin = true;
        Note b = makeNote(1, 5);
        voice.beats.push_back(makeBeat(Rational(0, 1), originValue, {a}));
        voice.beats.push_back(makeBeat(Rational(1, 2), destinationValue, {b}));
        return mustLayout(oneBar({voice}), settingsFor(900.0));
    };
    const auto quarters = build(4, 4);
    const auto destinationOnly = build(4, 2);
    const auto originOnly = build(2, 4);
    REQUIRE(ellipsesOf(destinationOnly).size() == 1);
    REQUIRE(ellipsesOf(originOnly).size() == 1);
    REQUIRE(arcsOf(destinationOnly).size() == 1);

    const auto start = [](const LayoutResult& layout) { return arcsOf(layout)[0].segments[0].y1 - layout.systems[0].staffTop; };
    const float lift = 0.05f * static_cast<float>(kUnit);
    CHECK(start(destinationOnly) < start(quarters) - lift);
    CHECK(start(originOnly) < start(quarters) - lift);
    for (const auto* layout : {&destinationOnly, &originOnly})
        CHECK(arcTop(arcsOf(*layout)[0]) >= layout->systems[0].bounds.y - 0.01f);
}


// ---------------------------------------------------------------------------------------------
// Chords of circled notes: one ellipse around all the numbers of a beat
// ---------------------------------------------------------------------------------------------


TEST_CASE("Chords: the circled notes of one beat share one tall ellipse, a lone circled note keeps its circle", "[layout][notation][circle][chord]")
{
    const auto single = ellipsesOf(mustLayout(chordScore(2, {3}), settingsFor(900.0)));
    REQUIRE(single.size() == 1);

    const auto layout = mustLayout(chordScore(2, {2, 3}), settingsFor(900.0));
    const auto ellipses = ellipsesOf(layout);
    REQUIRE(ellipses.size() == 1); // not one per number
    const Ellipse& e = ellipses[0];
    const auto& system = layout.systems[0];

    // Centred between the two strings, taller than two numbers and wider than a single circle.
    CHECK(e.rect.y + 0.5f * e.rect.h == Approx(0.5f * (lineY(system, 2) + lineY(system, 3))).margin(0.01));
    CHECK(e.rect.h > single[0].rect.h + 0.9f * static_cast<float>(kUnit));
    CHECK(e.rect.w >= single[0].rect.w);
    CHECK(e.rect.y < lineY(system, 2) - 0.5f * single[0].rect.h + 0.01f); // reaches above the top number

    // The number boxes (with a little air) are inside the ellipse, whatever the text.
    const double size = 1.25;
    for (const auto& primitive : system.primitives)
        if (const auto* text = std::get_if<Text>(&primitive))
            if (text->role == TextRole::FretNumber)
            {
                const float halfWidth = 0.5f * static_cast<float>(textWidthU(text->utf8, size) * kUnit);
                const float halfHeight = 0.5f * static_cast<float>(0.75 * size * kUnit);
                const float centreY = text->y - halfHeight;
                CHECK(cornersInside(e, text->x, centreY, halfWidth, halfHeight, 0.05f * static_cast<float>(kUnit)));
            }

    // A group of one (the only circled note of its voice, here next to a quarter note of another voice at the same
    // onset) is exactly the circle of a note alone: same size, same place relative to its string.
    Voice halfNote;
    halfNote.beats.push_back(makeBeat(Rational(0, 1), 2, {makeNote(3, 6)})); // fret 3 + 3 as in chordScore
    Voice quarterNote;
    quarterNote.beats.push_back(makeBeat(Rational(0, 1), 4, {makeNote(1, 1)}));
    const auto withNeighbour = mustLayout(oneBar({halfNote, quarterNote}), settingsFor(900.0));
    const auto groupOfOne = ellipsesOf(withNeighbour);
    REQUIRE(groupOfOne.size() == 1);
    const auto alone = mustLayout(chordScore(2, {3}), settingsFor(900.0));
    CHECK(groupOfOne[0].rect.w == Approx(single[0].rect.w));
    CHECK(groupOfOne[0].rect.h == Approx(single[0].rect.h));
    CHECK(groupOfOne[0].thickness == Approx(single[0].thickness));
    CHECK(groupOfOne[0].rect.y + 0.5f * groupOfOne[0].rect.h - lineY(withNeighbour.systems[0], 3) ==
          Approx(single[0].rect.y + 0.5f * single[0].rect.h - lineY(alone.systems[0], 3)).margin(0.01));
}

TEST_CASE("Chords: every form of text is enclosed", "[layout][notation][circle][chord]")
{
    const auto layout = mustLayout(
        chordScore(2, {1, 2, 4, 5},
                   6,
                   [](Note& n, int string)
                   {
                       if (string == 1)
                           n.effects.harmonic = HarmonicType::Natural; // "<4>"
                       if (string == 2)
                           n.effects.deadNote = true; // "x"
                       if (string == 4)
                       {
                           n.effects.harmonic = HarmonicType::Natural; // "<7>"
                       }
                       if (string == 5)
                           n.fret = 12;
                   }),
        settingsFor(900.0));
    const auto ellipses = ellipsesOf(layout);
    REQUIRE(ellipses.size() == 1);
    const auto frets = textsOf(layout, TextRole::FretNumber);
    CHECK(frets == std::vector<std::string>{"<4>", "x", "<7>", "12"});
    const double size = 1.25;
    for (const auto& primitive : layout.systems[0].primitives)
        if (const auto* text = std::get_if<Text>(&primitive))
            if (text->role == TextRole::FretNumber)
            {
                const float halfWidth = 0.5f * static_cast<float>(textWidthU(text->utf8, size) * kUnit);
                const float halfHeight = 0.5f * static_cast<float>(0.75 * size * kUnit);
                CHECK(cornersInside(ellipses[0], text->x, text->y - halfHeight, halfWidth, halfHeight,
                                    0.05f * static_cast<float>(kUnit)));
            }
}

TEST_CASE("Chords: the staff lines of the note strings are knocked out inside the ellipse, the others stay",
          "[layout][notation][circle][chord]")
{
    // Strings 1 and 4: the lines of strings 2 and 3 pass through the ellipse.
    const auto layout = mustLayout(chordScore(2, {1, 4}), settingsFor(900.0));
    const auto& system = layout.systems[0];
    const auto ellipses = ellipsesOf(layout);
    REQUIRE(ellipses.size() == 1);
    const Ellipse& e = ellipses[0];
    const auto knockouts = knockoutsOf(system);

    const auto atX = [&](const RectF& rect) { return rect.x < e.rect.x + 0.5f * e.rect.w && rect.right() > e.rect.x + 0.5f * e.rect.w; };
    std::size_t onString1 = 0;
    std::size_t onString4 = 0;
    for (const RectF& rect : knockouts)
    {
        if (!atX(rect))
            continue;
        // No knockout touches the lines of strings 2 and 3 or the lines below.
        CHECK_FALSE(coversY(rect, lineY(system, 2)));
        CHECK_FALSE(coversY(rect, lineY(system, 3)));
        CHECK_FALSE(coversY(rect, lineY(system, 5)));
        CHECK_FALSE(coversY(rect, lineY(system, 6)));
        if (coversY(rect, lineY(system, 1)))
        {
            ++onString1;
            // The knockout reaches over the inside of the ellipse at that row, but not past its outer edge.
            CHECK(rect.x < e.rect.x + 0.5f * e.rect.w - 0.5f * static_cast<float>(kUnit));
            CHECK(rect.x >= e.rect.x - 0.01f);
            CHECK(rect.right() <= e.rect.right() + 0.01f);
        }
        if (coversY(rect, lineY(system, 4)))
            ++onString4;
    }
    CHECK(onString1 == 1);
    CHECK(onString4 == 1);

    // Every staff line is still there in full: the lines of strings 2 and 3 run through the ellipse.
    std::size_t fullLines = 0;
    for (const auto& primitive : system.primitives)
        if (const auto* line = std::get_if<Line>(&primitive))
            if (line->y1 == line->y2 && line->x2 - line->x1 > 100.0f)
                ++fullLines;
    CHECK(fullLines == 6);
}

TEST_CASE("Chords: the ellipse is drawn after every knockout that could erase it, and the numbers after the ellipse", "[layout][notation][circle][chord]")
{
    // Two onsets with chords next to each other: the knockouts of the second must not come after the ellipse of the first.
    Voice voice;
    voice.beats.push_back(makeBeat(Rational(0, 1), 2, {makeNote(2, 3), makeNote(3, 5)}));
    voice.beats.push_back(makeBeat(Rational(1, 2), 2, {makeNote(2, 3), makeNote(3, 5)}));
    const auto layout = mustLayout(oneBar({voice}), settingsFor(LayoutSettings::kMinWidth));
    const auto& prims = layout.systems[0].primitives;

    std::vector<std::size_t> ellipseAt;
    for (std::size_t i = 0; i < prims.size(); ++i)
        if (std::holds_alternative<Ellipse>(prims[i]))
            ellipseAt.push_back(i);
    REQUIRE(ellipseAt.size() == 2);
    for (std::size_t i = 0; i < prims.size(); ++i)
        if (const auto* rect = std::get_if<Rect>(&prims[i]))
            if (rect->role == RectRole::Knockout)
            {
                const auto& e = std::get<Ellipse>(prims[ellipseAt[0]]);
                const bool touches = rect->rect.x < e.rect.right() + e.thickness && rect->rect.right() > e.rect.x - e.thickness &&
                                     rect->rect.y < e.rect.bottom() + e.thickness && rect->rect.bottom() > e.rect.y - e.thickness;
                if (touches)
                    CHECK(i < ellipseAt[0]); // everything that could erase the first ellipse comes before it
            }
    // The numbers come after the ellipse.
    for (std::size_t i = 0; i < prims.size(); ++i)
        if (const auto* text = std::get_if<Text>(&prims[i]))
            if (text->role == TextRole::FretNumber && text->x < std::get<Ellipse>(prims[ellipseAt[0]]).rect.right())
                CHECK(i > ellipseAt[0]);

    // And the second ellipse is right of the first, outer edges apart.
    const auto ellipses = ellipsesOf(layout);
    CHECK(ellipses[0].rect.right() + ellipses[0].thickness <= ellipses[1].rect.x + 0.01f);
}

TEST_CASE("Chords: voices are grouped separately, and only circled notes belong to a group", "[layout][notation][circle][chord]")
{
    // Two voices of half notes at the same onset: two ellipses.
    Voice first;
    first.beats.push_back(makeBeat(Rational(0, 1), 2, {makeNote(1, 3), makeNote(2, 5)}));
    Voice second;
    second.beats.push_back(makeBeat(Rational(0, 1), 2, {makeNote(5, 3), makeNote(6, 5)}));
    const auto two = ellipsesOf(mustLayout(oneBar({first, second}), settingsFor(900.0)));
    CHECK(two.size() == 2);

    // A voice with a quarter note at the same onset adds no shape.
    Voice quarter;
    quarter.beats.push_back(makeBeat(Rational(0, 1), 4, {makeNote(4, 3)}));
    const auto layout = mustLayout(oneBar({first, quarter}), settingsFor(900.0));
    const auto mixed = ellipsesOf(layout);
    REQUIRE(mixed.size() == 1);
    // The ellipse encloses strings 1 and 2 only: it is centred between them.
    CHECK(mixed[0].rect.y + 0.5f * mixed[0].rect.h == Approx(0.5f * (lineY(layout.systems[0], 1) + lineY(layout.systems[0], 2))).margin(0.01));

    // A single circled note next to a chord of another voice: a circle and an ellipse.
    Voice lone;
    lone.beats.push_back(makeBeat(Rational(0, 1), 2, {makeNote(4, 3)}));
    CHECK(ellipsesOf(mustLayout(oneBar({first, lone}), settingsFor(900.0))).size() == 2);
}

TEST_CASE("Chords: the ellipse of a full chord stays inside the band and clear of the stems", "[layout][notation][circle][chord]")
{
    const auto layout = mustLayout(chordScore(2, {1, 2, 3, 4, 5, 6}), settingsFor(900.0));
    const auto ellipses = ellipsesOf(layout);
    REQUIRE(ellipses.size() == 1);
    const auto& system = layout.systems[0];
    const Ellipse& e = ellipses[0];
    CHECK(e.rect.y - 0.5f * e.thickness >= system.bounds.y);
    CHECK(e.rect.bottom() + 0.5f * e.thickness <= system.bounds.bottom());
    // The stem of the half note starts 0.7 u below the bottom line: the ellipse ends there at the latest.
    CHECK(e.rect.bottom() + 0.5f * e.thickness <= system.staffBottom + 0.71f * static_cast<float>(kUnit));
}

TEST_CASE("Chords: spacing leaves room for the ellipse so that neighbouring onsets keep apart", "[layout][notation][circle][chord]")
{
    Voice voice;
    for (int i = 0; i < 4; ++i)
        voice.beats.push_back(makeBeat(Rational(i, 4), 2, {makeNote(1, 10 + i), makeNote(6, 12 + i)}));
    const auto layout = mustLayout(oneBar({voice}), settingsFor(LayoutSettings::kMinWidth));
    auto ellipses = ellipsesOf(layout);
    REQUIRE(ellipses.size() == 4);
    std::stable_sort(ellipses.begin(), ellipses.end(), [](const Ellipse& a, const Ellipse& b) { return a.rect.x < b.rect.x; });
    for (std::size_t i = 0; i + 1 < ellipses.size(); ++i)
        CHECK(ellipses[i].rect.right() + ellipses[i].thickness <= ellipses[i + 1].rect.x + 0.01f);
}

TEST_CASE("Chords: arcs from the top number clear the ellipse", "[layout][notation][circle][chord]")
{
    // A tie from the top note of a chord of half notes to the same chord: the arc starts above the ellipse.
    Voice voice;
    Note a = makeNote(1, 5);
    a.effects.hammerOnOrigin = true;
    Note b = makeNote(1, 5);
    voice.beats.push_back(makeBeat(Rational(0, 1), 2, {a, makeNote(3, 7)}));
    voice.beats.push_back(makeBeat(Rational(1, 2), 2, {b, makeNote(3, 7)}));
    const auto layout = mustLayout(oneBar({voice}), settingsFor(900.0));
    const auto ellipses = ellipsesOf(layout);
    REQUIRE(ellipses.size() == 2);
    REQUIRE(arcsOf(layout).size() == 1);
    const auto arc = arcsOf(layout)[0];
    for (const auto& e : ellipses)
        CHECK(arc.segments[0].y1 < e.rect.y - 0.5f * e.thickness - 0.05f * static_cast<float>(kUnit));
    // The band takes it in.
    CHECK(arcTop(arc) >= layout.systems[0].bounds.y - 0.01f);

    // The lift is more than that of a single circle.
    Voice single;
    Note c = makeNote(1, 5);
    c.effects.hammerOnOrigin = true;
    Note d = makeNote(1, 5);
    single.beats.push_back(makeBeat(Rational(0, 1), 2, {c}));
    single.beats.push_back(makeBeat(Rational(1, 2), 2, {d}));
    const auto singleLayout = mustLayout(oneBar({single}), settingsFor(900.0));
    const float chordStart = arc.segments[0].y1 - layout.systems[0].staffTop;
    const float singleStart = arcsOf(singleLayout)[0].segments[0].y1 - singleLayout.systems[0].staffTop;
    CHECK(chordStart < singleStart);
}

TEST_CASE("Chords: a shape is drawn whole or not at all when the budget of the bar runs out", "[layout][notation][circle][chord][limits]")
{
    // Per onset: five single half notes (voices 1..5 on strings 1..5) and a chord of voice 0 on strings 6 and 7:
    // six shapes. 1024 onsets ask for 6144; the bar has room for 4096, which ends in the middle of onset 682.
    std::vector<Voice> voices(6);
    for (int i = 0; i < 1024; ++i)
    {
        voices[0].beats.push_back(makeBeat(Rational(i, 1024), 2, {makeNote(6, (i + 1) % 20), makeNote(7, (i + 2) % 20)}));
        for (int v = 1; v <= 5; ++v)
            voices[static_cast<std::size_t>(v)].beats.push_back(makeBeat(Rational(i, 1024), 2, {makeNote(v, (i + v) % 20)}));
    }
    const auto layout = mustLayout(buildScore({voices}, {}, 7), settingsFor(900.0));
    REQUIRE(layout.systems.size() == 1);
    CHECK(layout.decorationsDropped);
    CHECK_FALSE(layout.truncated);
    const auto ellipses = ellipsesOf(layout);
    CHECK(ellipses.size() == kMaxBarDecorationPrimitives);

    // Every chord ellipse is whole: no half-way state. They are drawn for the onsets 0..681 and not for onset 682.
    std::size_t chords = 0;
    for (const auto& e : ellipses)
        if (e.rect.h > 1.8f * static_cast<float>(kUnit))
            ++chords;
    CHECK(chords == 682);

    // At onset 682 the chord has no ellipse and its two numbers have plain knockouts.
    const auto& system = layout.systems[0];
    const float x = system.bars[0].beats[682].x;
    const float plainHeight = static_cast<float>((0.75 * 1.25 + 0.2) * kUnit);
    std::size_t plain = 0;
    for (const RectF& rect : knockoutsOf(system))
        if (std::abs(rect.x + 0.5f * rect.w - x) < 0.01f && (coversY(rect, lineY(system, 6)) || coversY(rect, lineY(system, 7))))
        {
            ++plain;
            CHECK(rect.h == Approx(plainHeight).margin(0.01));
        }
    CHECK(plain == 2);
    for (const auto& e : ellipses)
        CHECK_FALSE((std::abs(e.rect.x + 0.5f * e.rect.w - x) < 0.01f && e.rect.h > 1.8f * static_cast<float>(kUnit)));
}

TEST_CASE("Circles: when the budget of the bar is used up a note is left uncircled with its plain knockout",
          "[layout][notation][circle][limits]")
{
    // 1024 onsets of 12 voices with one half note each: 12288 circles are asked for, the bar has room for 4096.
    std::vector<Voice> voices(12);
    for (int i = 0; i < 1024; ++i)
        for (int v = 0; v < 12; ++v)
            voices[static_cast<std::size_t>(v)].beats.push_back(makeBeat(Rational(i, 1024), 2, {makeNote(v + 1, (i + v) % 30)}));
    const auto layout = mustLayout(buildScore({voices}, {}, 12), settingsFor(900.0));
    REQUIRE(layout.systems.size() == 1);
    CHECK(layout.decorationsDropped);
    CHECK_FALSE(layout.truncated);
    CHECK(ellipsesOf(layout).size() == kMaxBarDecorationPrimitives);

    // The first number has its circle and a knockout that covers it; the last one has neither, and its knockout
    // is the plain one of a number without a circle.
    const auto knockouts = knockoutsOf(layout.systems[0]);
    REQUIRE(knockouts.size() >= 12 * 1024);
    const float plainHeight = static_cast<float>((0.75 * 1.25 + 0.2) * kUnit);
    const RectF lastKnockout = knockouts.back();
    CHECK(lastKnockout.h == Approx(plainHeight).margin(0.01));
    CHECK(knockouts.front().h > plainHeight + 0.5f);
    // No circle belongs to the last onset: the last ellipse is left of the last knockout.
    const auto ellipses = ellipsesOf(layout);
    CHECK(ellipses.back().rect.right() <= lastKnockout.x + 0.01f);
}

TEST_CASE("Estimate: chords of circled notes with spans stay inside the estimate", "[layout][notation][limits][chord]")
{
    // Chords of half notes (two to six strings) tied and slid over many bars at several widths.
    std::vector<std::vector<Voice>> bars;
    for (int b = 0; b < 12; ++b)
    {
        Voice voice;
        for (int i = 0; i < 2; ++i)
        {
            std::vector<Note> notes;
            for (int s = 1; s <= 2 + (b % 5); ++s)
            {
                Note note = makeNote(s, 2 + i + s);
                note.tie = TieState::Both;
                note.effects.slides = (b % 2) == 0 ? SlideFlag::kLegato : SlideFlag::kShift;
                notes.push_back(note);
            }
            voice.beats.push_back(makeBeat(Rational(i, 2), 2, std::move(notes)));
        }
        bars.push_back({voice});
    }
    const auto score = buildScore(std::move(bars));
    for (const double width : {120.0, 200.0, 300.0, 520.0, 900.0, 3000.0})
        checkEstimates(score, width);
}

// ---------------------------------------------------------------------------------------------
// Chords: knockout without stubs, stems, bar numbers, arcs at the ends
// ---------------------------------------------------------------------------------------------

TEST_CASE("Chords: the knockout of a string reaches the inside edge of the ellipse at the line, so no stub is left",
          "[layout][notation][circle][chord]")
{
    // Wide text on the top and the bottom string of a tall chord: the ellipse is narrow near its ends, where
    // the line used to leave a stub between the knockout and the stroke.
    const auto layout = mustLayout(
        chordScore(2, {1, 3, 6}, 6,
                   [](Note& n, int string)
                   {
                       if (string == 1)
                           n.effects.harmonic = HarmonicType::Natural; // "<4>"
                       if (string == 6)
                       {
                           n.fret = 88;
                           n.effects.harmonic = HarmonicType::Natural; // "<88>"
                       }
                   }),
        settingsFor(900.0));
    const auto ellipses = ellipsesOf(layout);
    REQUIRE(ellipses.size() == 1);
    const Ellipse& e = ellipses[0];
    const auto& system = layout.systems[0];
    const float cx = e.rect.x + 0.5f * e.rect.w;
    const float cy = e.rect.y + 0.5f * e.rect.h;
    const float a = 0.5f * e.rect.w;
    const float b = 0.5f * e.rect.h;
    const float tolerance = 0.02f * static_cast<float>(kUnit);

    std::size_t rows = 0;
    for (const RectF& rect : knockoutsOf(system))
    {
        for (const int string : {1, 3, 6})
        {
            const float y = lineY(system, string);
            if (!coversY(rect, y) || std::abs(rect.x + 0.5f * rect.w - cx) > 0.01f)
                continue;
            ++rows;
            // The inside half width of the ellipse at the centre of the line.
            const float dy = (y - cy) / b;
            const float inside = a * std::sqrt(1.0f - dy * dy);
            // The knockout is symmetric, reaches the inside edge (within a small tolerance) and ends in the stroke.
            CHECK(rect.right() - cx >= inside - tolerance);
            CHECK(rect.right() - cx <= inside + e.thickness + tolerance);
            CHECK(cx - rect.x >= inside - tolerance);
            // It is only about as high as the line: the ellipse is not hollowed out.
            CHECK(rect.h <= 0.6f * static_cast<float>(kUnit));
        }
    }
    CHECK(rows == 3);
}

TEST_CASE("Chords: a shape never reaches a stem, down to the lowest string", "[layout][notation][circle][chord]")
{
    const auto tieDestination = [](Note&, int) {};
    struct Case
    {
        const char* name;
        std::vector<int> strings;
    };
    const Case cases[] = {{"one note", {6}}, {"two notes", {5, 6}}, {"six notes", {1, 2, 3, 4, 5, 6}}, {"far apart", {1, 6}}};
    for (const Case& c : cases)
    {
        INFO(c.name);
        const auto layout = mustLayout(chordScore(2, c.strings, 6, tieDestination), settingsFor(900.0));
        const auto ellipses = ellipsesOf(layout);
        REQUIRE(ellipses.size() == 1);
        const auto& system = layout.systems[0];
        const auto stems = stemsOf(layout);
        REQUIRE(stems.size() == 1);
        const Ellipse& e = ellipses[0];
        // The top of the stem is below the outer edge of the stroke, and the band holds both.
        CHECK(stems[0].y1 >= e.rect.bottom() + 0.5f * e.thickness - 0.01f);
        CHECK(e.rect.bottom() + 0.5f * e.thickness <= system.bounds.bottom() + 0.01f);
        CHECK(e.rect.y - 0.5f * e.thickness >= system.bounds.y - 0.01f);
    }

    // Without a shape that low the stems stay where they were (0.7 u below the bottom line).
    const auto plain = mustLayout(chordScore(2, {1, 2}), settingsFor(900.0));
    REQUIRE(stemsOf(plain).size() == 1);
    CHECK(stemsOf(plain)[0].y1 == Approx(plain.systems[0].staffBottom + 0.7f * static_cast<float>(kUnit)).margin(0.01));
    // A shape that reaches the stem start moves the stems and makes the system a little taller, no more.
    const auto low = mustLayout(chordScore(2, {6}, 6, tieDestination), settingsFor(900.0));
    REQUIRE(stemsOf(low).size() == 1);
    CHECK(stemsOf(low)[0].y1 - low.systems[0].staffBottom >= 0.7f * static_cast<float>(kUnit) - 0.01f);
    CHECK(stemsOf(low)[0].y1 - low.systems[0].staffBottom <= 0.8f * static_cast<float>(kUnit));
}

TEST_CASE("Chords: a shape on the top string stays inside the band and clear of the bar number", "[layout][notation][circle][chord]")
{
    // 120 bars, so that the numbers have two and three digits; every bar has a chord that includes the top string.
    std::vector<std::vector<Voice>> bars;
    for (int b = 0; b < 120; ++b)
    {
        Voice voice;
        Note top = makeNote(1, 5);
        voice.beats.push_back(makeBeat(Rational(0, 1), 2, {top, makeNote(2, 7)}));
        voice.beats.push_back(makeBeat(Rational(1, 2), 2, {makeNote(1, 3), makeNote(3, 5)}));
        bars.push_back({voice});
    }
    const auto layout = mustLayout(buildScore(std::move(bars)), settingsFor(700.0));
    std::size_t checkedNumbers = 0;
    for (const auto& system : layout.systems)
    {
        const auto numbers = [&]()
        {
            std::vector<Text> out;
            for (const auto& primitive : system.primitives)
                if (const auto* text = std::get_if<Text>(&primitive))
                    if (text->role == TextRole::BarNumber)
                        out.push_back(*text);
            return out;
        }();
        for (const auto& primitive : system.primitives)
            if (const auto* e = std::get_if<Ellipse>(&primitive))
            {
                CHECK(e->rect.y - 0.5f * e->thickness >= system.bounds.y - 0.01f);
                for (const Text& number : numbers)
                {
                    // The box of the number (width estimated from the nominal metrics) against the ellipse's outer box.
                    const float width = static_cast<float>(textWidthU(number.utf8, number.size));
                    const float left = number.x;
                    const float right = number.x + width;
                    const float top = number.y - 0.75f * number.size;
                    const float bottom = number.y;
                    // The point of the number's box nearest to the centre of the ellipse must be outside its outer edge.
                    const float cx = e->rect.x + 0.5f * e->rect.w;
                    const float cy = e->rect.y + 0.5f * e->rect.h;
                    const float nearestX = std::clamp(cx, left, right);
                    const float nearestY = std::clamp(cy, top, bottom);
                    const float ax = 0.5f * e->rect.w + 0.5f * e->thickness;
                    const float by = 0.5f * e->rect.h + 0.5f * e->thickness;
                    const float value = ((nearestX - cx) / ax) * ((nearestX - cx) / ax) + ((nearestY - cy) / by) * ((nearestY - cy) / by);
                    CHECK(value > 1.0f);
                    ++checkedNumbers;
                }
            }
    }
    CHECK(checkedNumbers > 100);
}

TEST_CASE("Chords: a hammer-on into a chord lifts its arc over the ellipse at the destination", "[layout][notation][circle][chord]")
{
    const auto build = [](int valueDen, bool chord)
    {
        Voice voice;
        Note a = makeNote(1, 5);
        a.effects.hammerOnOrigin = true;
        Note b = makeNote(1, 5);
        std::vector<Note> destination = {b};
        if (chord)
            destination.push_back(makeNote(3, 7));
        voice.beats.push_back(makeBeat(Rational(0, 1), 4, {a})); // the origin is a quarter note: no circle there
        voice.beats.push_back(makeBeat(Rational(1, 2), valueDen, std::move(destination)));
        return mustLayout(oneBar({voice}), settingsFor(900.0));
    };
    const auto plain = build(4, false);
    const auto single = build(2, false);
    const auto chord = build(2, true);
    REQUIRE(arcsOf(chord).size() == 1);
    REQUIRE(ellipsesOf(chord).size() == 1);

    const auto start = [](const LayoutResult& layout) { return arcsOf(layout)[0].segments[0].y1 - layout.systems[0].staffTop; };
    CHECK(start(single) < start(plain) - 0.05f * static_cast<float>(kUnit)); // a circle at the destination lifts it
    CHECK(start(chord) < start(single) - 0.05f * static_cast<float>(kUnit)); // an ellipse lifts it more
    const Ellipse e = ellipsesOf(chord)[0];
    CHECK(arcsOf(chord)[0].segments[0].y1 < e.rect.y - 0.5f * e.thickness - 0.05f * static_cast<float>(kUnit));
    CHECK(arcTop(arcsOf(chord)[0]) >= chord.systems[0].bounds.y - 0.01f);
    // The band grew with it.
    CHECK(chord.systems[0].bounds.h > plain.systems[0].bounds.h);
}

TEST_CASE("Chords: the continuation of a hammer-on in the next system is lifted too, and the band holds it", "[layout][notation][circle][chord]")
{
    // Bars of two half-note chords (strings 1 and 3); the top note of the last chord of a bar hammers on the next bar.
    const auto build = [](int valueDen)
    {
        std::vector<std::vector<Voice>> bars;
        for (int b = 0; b < 10; ++b)
        {
            Voice voice;
            Note first = makeNote(1, 1);
            Note last = makeNote(1, 5);
            if (b < 9)
                last.effects.hammerOnOrigin = true;
            voice.beats.push_back(makeBeat(Rational(0, 1), valueDen, {first, makeNote(3, 2)}));
            voice.beats.push_back(makeBeat(Rational(1, 2), valueDen, {last, makeNote(3, 4)}));
            bars.push_back({voice});
        }
        return mustLayout(buildScore(std::move(bars)), settingsFor(260.0));
    };
    const auto chords = build(2);
    const auto quarters = build(4);
    REQUIRE(chords.systems.size() >= 3);
    REQUIRE(quarters.systems.size() >= 3);

    // The arc that resumes at the left edge of a later system (an arc that starts left of the first number).
    const auto resumed = [](const LayoutResult& layout, std::size_t systemIndex) -> std::optional<Path>
    {
        const auto& system = layout.systems[systemIndex];
        for (const auto& primitive : system.primitives)
            if (const auto* path = std::get_if<Path>(&primitive))
                if (path->fill && path->segments[0].x1 < system.bars[0].rect.x + 0.3f * static_cast<float>(kUnit))
                    return *path;
        return std::nullopt;
    };
    const auto chordArc = resumed(chords, 1);
    const auto quarterArc = resumed(quarters, 1);
    REQUIRE(chordArc.has_value());
    REQUIRE(quarterArc.has_value());
    const float chordStart = chordArc->segments[0].y1 - chords.systems[1].staffTop;
    const float quarterStart = quarterArc->segments[0].y1 - quarters.systems[1].staffTop;
    CHECK(chordStart < quarterStart - 0.05f * static_cast<float>(kUnit));

    // Every arc of every system, resumed or not, is inside the band of its system.
    for (const auto& system : chords.systems)
        for (const auto& primitive : system.primitives)
            if (const auto* path = std::get_if<Path>(&primitive))
                if (path->fill && path->segments.size() >= 2)
                    CHECK(arcTop(*path) >= system.bounds.y - 0.01f);
    // The estimate still holds.
    for (const auto& system : chords.systems)
        CHECK(system.primitives.size() <= system.primitiveEstimate);
}

// ---------------------------------------------------------------------------------------------
// Side ties: destinations inside a chord ellipse, ties that cannot be side ties, extremes
// ---------------------------------------------------------------------------------------------

TEST_CASE("Chords: tie destinations inside the ellipse are enclosed, and the ties end at the edge of the ellipse",
          "[layout][notation][circle][chord][tie]")
{
    // Beat 0: quarter notes on strings 2 and 3 (tie origins, fret 12). Beat 1: a half note chord on strings 1..4 whose
    // strings 2 and 3 are the tie destinations "(12)", strings 1 and 4 plain.
    Voice voice;
    Note a2 = makeNote(2, 12);
    a2.tie = TieState::Origin;
    Note a3 = makeNote(3, 12);
    a3.tie = TieState::Origin;
    Note b2 = makeNote(2, 12);
    b2.tie = TieState::Destination;
    Note b3 = makeNote(3, 12);
    b3.tie = TieState::Destination;
    voice.beats.push_back(makeBeat(Rational(0, 1), 4, {a2, a3}));
    voice.beats.push_back(makeBeat(Rational(1, 4), 2, {makeNote(1, 5), b2, b3, makeNote(4, 8)}));
    const auto layout = mustLayout(oneBar({voice}), settingsFor(900.0));
    const auto& system = layout.systems[0];
    const auto ellipses = ellipsesOf(layout);
    REQUIRE(ellipses.size() == 1);
    const Ellipse& e = ellipses[0];

    // Every number box of the chord, the "(12)" ones included, is inside the ellipse.
    const double size = 1.25;
    std::size_t inside = 0;
    for (const auto& primitive : system.primitives)
        if (const auto* text = std::get_if<Text>(&primitive))
            if (text->role == TextRole::FretNumber && text->x > e.rect.x)
            {
                const float halfWidth = 0.5f * static_cast<float>(textWidthU(text->utf8, size) * kUnit);
                const float halfHeight = 0.5f * static_cast<float>(0.75 * size * kUnit);
                CHECK(cornersInside(e, text->x, text->y - halfHeight, halfWidth, halfHeight, 0.05f * static_cast<float>(kUnit)));
                ++inside;
            }
    CHECK(inside == 4);

    // No number of the chord has the plain knockout: the four rows are knocked out across the ellipse.
    const float plainHeight = static_cast<float>((0.75 * 1.25 + 0.2) * kUnit);
    for (const RectF& rect : knockoutsOf(system))
    {
        if (rect.x + 0.5f * rect.w < e.rect.x)
            continue; // the knockouts of beat 0
        CHECK(std::abs(rect.h - plainHeight) > 0.5f);
    }

    // The two ties (strings 2 and 3) end at the left edge of the ellipse at their own string, not on the text.
    const auto arcs = arcsOf(layout);
    REQUIRE(arcs.size() == 2);
    const float cx = e.rect.x + 0.5f * e.rect.w;
    const float cy = e.rect.y + 0.5f * e.rect.h;
    for (std::size_t i = 0; i < 2; ++i)
    {
        const float y = lineY(system, static_cast<int>(i) + 2);
        const float dy = (y - cy) / (0.5f * e.rect.h);
        const float edge = cx - 0.5f * e.rect.w * std::sqrt(1.0f - dy * dy) - 0.5f * e.thickness;
        CHECK(arcs[i].segments[1].x2 <= edge + 0.01f);
        CHECK(arcs[i].segments[1].x2 >= edge - 0.4f * static_cast<float>(kUnit));
    }
}

TEST_CASE("Ties: a note of another voice on the string between the ends makes the tie an arc above the numbers",
          "[layout][notation][tie]")
{
    const auto build = [](int otherString)
    {
        Voice first;
        Note a = makeNote(3, 5);
        a.tie = TieState::Origin;
        Note b = makeNote(3, 5);
        b.tie = TieState::Destination;
        first.beats.push_back(makeBeat(Rational(0, 1), 4, {a}));
        first.beats.push_back(makeBeat(Rational(1, 2), 4, {b}));
        Voice second;
        second.beats.push_back(makeBeat(Rational(1, 4), 4, {makeNote(otherString, 9)}));
        return mustLayout(oneBar({first, second}), settingsFor(900.0));
    };
    const auto blocked = build(3);
    const auto free = build(5);
    REQUIRE(arcsOf(blocked).size() == 1);
    REQUIRE(arcsOf(free).size() == 1);

    // Free: the side tie at the height of the string. Blocked: the arc above the numbers, 0.6 u above the line,
    // starting at the origin number like the arc of a hammer-on.
    CHECK(arcsOf(free)[0].segments[0].y1 == Approx(lineY(free.systems[0], 3)).margin(0.01));
    const auto arc = arcsOf(blocked)[0];
    CHECK(arc.segments[0].y1 == Approx(lineY(blocked.systems[0], 3) - 0.6f * static_cast<float>(kUnit)).margin(0.5));
    CHECK(arc.segments[0].x1 == Approx(blocked.systems[0].bars[0].beats[0].x).margin(0.01));
    CHECK(arc.segments[1].x2 == Approx(blocked.systems[0].bars[0].beats.back().x).margin(0.01));
    CHECK(textsOf(blocked, TextRole::TechniqueLabel).empty());
    // The room above the staff is accounted for: the arc is inside the band.
    CHECK(arcTop(arc) >= blocked.systems[0].bounds.y - 0.01f);
    // The estimate holds.
    CHECK(blocked.systems[0].primitives.size() <= blocked.systems[0].primitiveEstimate);

    // Across a bar line: a note of another voice in the next bar before the destination.
    Voice a;
    Note origin = makeNote(3, 5);
    origin.tie = TieState::Origin;
    a.beats.push_back(makeBeat(Rational(3, 4), 4, {origin}));
    Voice b;
    Note destination = makeNote(3, 5);
    destination.tie = TieState::Destination;
    b.beats.push_back(makeBeat(Rational(1, 4), 4, {destination}));
    Voice other;
    other.beats.push_back(makeBeat(Rational(0, 1), 4, {makeNote(3, 9)}));
    const auto crossBar = mustLayout(buildScore({{a}, {b, other}}), settingsFor(900.0));
    REQUIRE(arcsOf(crossBar).size() == 1);
    CHECK(arcsOf(crossBar)[0].segments[0].y1 < lineY(crossBar.systems[0], 3) - 0.3f * static_cast<float>(kUnit));
}

TEST_CASE("Ties: a grace note on the string before the destination makes the tie an arc above the numbers",
          "[layout][notation][tie]")
{
    const auto build = [](int graceString)
    {
        Voice voice;
        Note a = makeNote(3, 5);
        a.tie = TieState::Origin;
        Note b = makeNote(3, 5);
        b.tie = TieState::Destination;
        Beat grace = makeBeat(Rational(1, 4), 8, {makeNote(graceString, 2)});
        grace.grace = GraceType::BeforeBeat;
        voice.beats.push_back(makeBeat(Rational(0, 1), 4, {a}));
        voice.beats.push_back(grace);
        voice.beats.push_back(makeBeat(Rational(1, 4), 4, {b}));
        return mustLayout(oneBar({voice}), settingsFor(900.0));
    };
    const auto blocked = build(3);
    const auto free = build(5);
    REQUIRE(arcsOf(blocked).size() == 1);
    REQUIRE(arcsOf(free).size() == 1);
    CHECK(arcsOf(free)[0].segments[0].y1 == Approx(lineY(free.systems[0], 3)).margin(0.01));
    CHECK(arcsOf(blocked)[0].segments[0].y1 < lineY(blocked.systems[0], 3) - 0.3f * static_cast<float>(kUnit));
    CHECK(arcTop(arcsOf(blocked)[0]) >= blocked.systems[0].bounds.y - 0.01f);
    CHECK(textsOf(blocked, TextRole::GraceFret) == std::vector<std::string>{"2"});

    // A grace note on the string BEFORE the origin is not between the ends.
    Voice voice;
    Note a = makeNote(3, 5);
    a.tie = TieState::Origin;
    Note b = makeNote(3, 5);
    b.tie = TieState::Destination;
    Beat grace = makeBeat(Rational(0, 1), 8, {makeNote(3, 2)});
    grace.grace = GraceType::BeforeBeat;
    voice.beats.push_back(grace);
    voice.beats.push_back(makeBeat(Rational(0, 1), 4, {a}));
    voice.beats.push_back(makeBeat(Rational(1, 4), 4, {b}));
    const auto before = mustLayout(oneBar({voice}), settingsFor(900.0));
    REQUIRE(arcsOf(before).size() == 1);
    CHECK(arcsOf(before)[0].segments[0].y1 == Approx(lineY(before.systems[0], 3)).margin(0.01));
}

TEST_CASE("Ties: a tie next to a shift slide on the same note is an arc above the numbers", "[layout][notation][tie]")
{
    const auto shiftTie = mustLayout(eighthPair(5, 7, [](Note& n) { n.tie = TieState::Origin; n.effects.slides = SlideFlag::kShift; }, tieDestination),
                                     settingsFor(900.0));
    const auto plain = mustLayout(eighthPair(5, 7, nothing, tieDestination), settingsFor(900.0));
    REQUIRE(arcsOf(shiftTie).size() == 1);
    CHECK(arcsOf(shiftTie)[0].segments[0].y1 < lineY(shiftTie.systems[0], 2) - 0.3f * static_cast<float>(kUnit)); // above
    CHECK(countOf<Line>(shiftTie) == countOf<Line>(plain) + 1); // the slide line is there too
    CHECK(shiftTie.systems[0].bounds.h >= plain.systems[0].bounds.h);
}

TEST_CASE("Ties: the ties that are drawn as side ties are ranked without those that are not", "[layout][notation][tie]")
{
    // A chord of four tied strings; the note on string 2 is also a hammer-on: H/P wins, its tie is not drawn. The
    // remaining three ties (strings 1, 3 and 4) are a group of three: 1 and 3 up, 4 down.
    Voice voice;
    std::vector<Note> first;
    std::vector<Note> second;
    for (const int string : {1, 2, 3, 4})
    {
        Note a = makeNote(string, 3);
        a.tie = TieState::Origin;
        if (string == 2)
            a.effects.hammerOnOrigin = true;
        Note b = makeNote(string, 3);
        b.tie = TieState::Destination;
        first.push_back(a);
        second.push_back(b);
    }
    voice.beats.push_back(makeBeat(Rational(0, 1), 4, std::move(first)));
    voice.beats.push_back(makeBeat(Rational(1, 4), 4, std::move(second)));
    const auto layout = mustLayout(oneBar({voice}), settingsFor(900.0));
    const auto& system = layout.systems[0];
    const auto arcs = arcsOf(layout);
    REQUIRE(arcs.size() == 4); // 3 side ties and the arc of the hammer-on
    std::vector<std::pair<int, bool>> sideTies; // string, curves up
    std::size_t above = 0;
    for (const auto& arc : arcs)
    {
        bool matched = false;
        for (int string = 1; string <= 4; ++string)
            if (std::abs(arc.segments[0].y1 - lineY(system, string)) < 0.01f)
            {
                sideTies.emplace_back(string, arc.segments[1].y1 < arc.segments[0].y1);
                matched = true;
            }
        if (!matched)
            ++above;
    }
    CHECK(above == 1);
    REQUIRE(sideTies.size() == 3);
    CHECK(sideTies[0] == std::make_pair(1, true));
    CHECK(sideTies[1] == std::make_pair(3, true));
    CHECK(sideTies[2] == std::make_pair(4, false));
}

TEST_CASE("Ties: a chain of ties inside a chord has a side tie for every link and string", "[layout][notation][tie]")
{
    Voice voice;
    const TieState states[] = {TieState::Origin, TieState::Both, TieState::Destination};
    for (int i = 0; i < 3; ++i)
    {
        std::vector<Note> notes;
        for (const int string : {2, 3})
        {
            Note n = makeNote(string, 4);
            n.tie = states[i];
            notes.push_back(n);
        }
        voice.beats.push_back(makeBeat(Rational(i, 4), 4, std::move(notes)));
    }
    const auto layout = mustLayout(oneBar({voice}), settingsFor(900.0));
    const auto arcs = arcsOf(layout);
    REQUIRE(arcs.size() == 4); // two links, two strings
    for (std::size_t link = 0; link < 2; ++link)
    {
        const auto& upper = arcs[2 * link];
        const auto& lower = arcs[2 * link + 1];
        CHECK(upper.segments[1].y1 < upper.segments[0].y1); // string 2: up
        CHECK(lower.segments[1].y1 > lower.segments[0].y1); // string 3: down
    }
    // Each link starts where the one before ended: left to right.
    CHECK(arcs[0].segments[1].x2 < arcs[2].segments[0].x1);
    CHECK(textsOf(layout, TextRole::FretNumber) == std::vector<std::string>{"4", "4", "(4)", "(4)", "(4)", "(4)"});
}

TEST_CASE("Ties: the down arcs of the lowest strings end above the stems", "[layout][notation][tie]")
{
    // A chord on the four lowest strings of a six string staff: strings 5 and 6 curve down.
    Voice voice;
    std::vector<Note> first;
    std::vector<Note> second;
    for (const int string : {3, 4, 5, 6})
    {
        Note a = makeNote(string, 3);
        a.tie = TieState::Origin;
        Note b = makeNote(string, 3);
        b.tie = TieState::Destination;
        first.push_back(a);
        second.push_back(b);
    }
    voice.beats.push_back(makeBeat(Rational(0, 1), 4, std::move(first)));
    voice.beats.push_back(makeBeat(Rational(1, 4), 4, std::move(second)));
    const auto layout = mustLayout(oneBar({voice}), settingsFor(900.0));
    const auto& system = layout.systems[0];
    const auto arcs = arcsOf(layout);
    REQUIRE(arcs.size() == 4);
    const auto stems = stemsOf(layout);
    REQUIRE(!stems.empty());
    float stemStart = 1.0e9f;
    for (const auto& stem : stems)
        stemStart = std::min(stemStart, stem.y1);
    // The lowest point of the curve (the middle of the quadratic curve) of each arc stays above the start of the stems
    // and inside the band.
    for (const auto& arc : arcs)
    {
        const float middle = 0.25f * arc.segments[0].y1 + 0.5f * arc.segments[1].y1 + 0.25f * arc.segments[1].y2;
        const float lowest = std::max(middle, std::max(arc.segments[0].y1, arc.segments[1].y2));
        CHECK(lowest < stemStart);
        CHECK(lowest <= system.bounds.bottom());
    }
    // The curve of the lowest string is the one that goes furthest down, and it is below the bottom line.
    const auto& lowestArc = arcs[3];
    const float lowestMiddle = 0.25f * lowestArc.segments[0].y1 + 0.5f * lowestArc.segments[1].y1 + 0.25f * lowestArc.segments[1].y2;
    CHECK(lowestMiddle > system.staffBottom);
    CHECK(lowestMiddle < system.staffBottom + 0.5f * static_cast<float>(kUnit));
}

TEST_CASE("Ties: crowded and tiny layouts give no empty or backward tie arcs", "[layout][notation][tie]")
{
    // Thirty-second notes tied one to the next on the narrowest page, at the smallest zoom: where a tie would be
    // shorter than 0.4 u it is not drawn, and every arc that is drawn runs left to right.
    Voice voice;
    for (int i = 0; i < 24; ++i)
    {
        Note n = makeNote(2, 12);
        n.tie = i == 0 ? TieState::Origin : (i == 23 ? TieState::Destination : TieState::Both);
        voice.beats.push_back(makeBeat(Rational(i, 32), 32, {n}));
    }
    for (const double zoom : {0.25, 1.0})
    {
        LayoutSettings settings = settingsFor(LayoutSettings::kMinWidth);
        settings.zoom = zoom;
        const auto layout = mustLayout(oneBar({voice}), settings);
        for (const auto& system : layout.systems)
        {
            for (const auto& primitive : system.primitives)
                if (const auto* path = std::get_if<Path>(&primitive))
                    if (path->fill && path->segments.size() >= 2)
                        CHECK(path->segments[1].x2 > path->segments[0].x1);
            CHECK(system.primitives.size() <= system.primitiveEstimate);
        }
    }
}

// ---------------------------------------------------------------------------------------------
// Fixes after the first check in a DAW (Phase 4c): rests on the tab, shift slides, line thickness
// ---------------------------------------------------------------------------------------------

namespace
{

std::vector<Glyph> glyphsWith(const LayoutResult& layout, std::uint32_t codepoint)
{
    std::vector<Glyph> out;
    for (const auto& system : layout.systems)
        for (const auto& primitive : system.primitives)
            if (const auto* glyph = std::get_if<Glyph>(&primitive))
                if (glyph->codepoint == codepoint)
                    out.push_back(*glyph);
    return out;
}

} // namespace

TEST_CASE("Rests: on the tab staff the whole rest hangs from a line and the half rest sits on a line", "[layout][notation][rest]")
{
    constexpr std::uint32_t kRestWholeCode = 0xE4E3;
    constexpr std::uint32_t kRestHalfCode = 0xE4E4;
    Voice voice;
    voice.beats.push_back(makeBeat(Rational(0, 1), 2, {}, 0, 1, 1, true));  // half rest
    voice.beats.push_back(makeBeat(Rational(1, 2), 4, {}, 0, 1, 1, true));  // quarter rest
    voice.beats.push_back(makeBeat(Rational(3, 4), 4, {}, 0, 1, 1, true));  // quarter rest
    Voice whole;
    whole.beats.push_back(makeBeat(Rational(0, 1), 1, {}, 0, 1, 1, true));  // whole rest
    const auto halfLayout = mustLayout(oneBar({voice}), settingsFor(900.0));
    const auto wholeLayout = mustLayout(oneBar({whole}), settingsFor(900.0));
    const auto& sys = halfLayout.systems[0];
    const double staffTop = sys.staffTop;
    const double spacing = (sys.staffBottom - sys.staffTop) / 5.0; // six strings

    // The glyph origin is on the line: the half rest's box is above it, the whole rest's below it.
    const auto halves = glyphsWith(halfLayout, kRestHalfCode);
    REQUIRE(halves.size() == 1);
    const double halfLine = (halves[0].y - staffTop) / spacing;
    CHECK(halfLine == Approx(3.0).margin(1.0e-3)); // the lower of the two middle lines of six
    const auto wholes = glyphsWith(wholeLayout, kRestWholeCode);
    REQUIRE(wholes.size() == 1);
    const double wholeLine = (wholes[0].y - wholeLayout.systems[0].staffTop) / spacing;
    CHECK(wholeLine == Approx(2.0).margin(1.0e-3)); // the upper one: the two are distinguishable and symmetric about the centre
    // The quarter rest stays centred as before.
    const auto quarters = glyphsWith(halfLayout, kRestQuarter);
    REQUIRE(quarters.size() == 2);
    const double centre = staffTop + 0.5 * (sys.staffBottom - sys.staffTop);
    CHECK(quarters[0].y == Approx(centre + 0.0).margin(spacing * 2.0));
    CHECK(quarters[0].y != Approx(halves[0].y));
}

TEST_CASE("Slides: the tab writes sl. over a shift slide, unless an arc is above the same number", "[layout][notation][slide]")
{
    const auto shift = mustLayout(legatoScore(5, 7, [](Note& n) { n.effects.slides = SlideFlag::kShift; }), settingsFor(900.0));
    CHECK(textsOf(shift, TextRole::TechniqueLabel) == std::vector<std::string>{"sl."});
    // The label is above the slide line and in a knockout box.
    float labelY = 0.0f;
    for (const auto& primitive : shift.systems[0].primitives)
        if (const auto* text = std::get_if<Text>(&primitive))
            if (text->role == TextRole::TechniqueLabel)
                labelY = text->y;
    float lineTop = 1.0e9f;
    for (const auto& primitive : shift.systems[0].primitives)
        if (const auto* line = std::get_if<Line>(&primitive))
            if (line->x1 != line->x2 && line->y1 != line->y2)
                lineTop = std::min({lineTop, line->y1, line->y2});
    CHECK(labelY < lineTop);
    // A hammer-on arc is above the same number: the letter only, no "sl." inside the arc.
    const auto tied = mustLayout(legatoScore(5, 7, [](Note& n) { n.effects.slides = SlideFlag::kShift; n.effects.hammerOnOrigin = true; }),
                                 settingsFor(900.0));
    CHECK(textsOf(tied, TextRole::TechniqueLabel) == std::vector<std::string>{"H"});
}

TEST_CASE("Staff lines: 0.08 of a space, never thinner than one pixel", "[layout][notation][thickness]")
{
    CHECK(smufl::kStaffLineThickness == Approx(0.08f));
    Voice voice;
    voice.beats.push_back(makeBeat(Rational(0, 1), 4, {makeNote(3, 1)}));
    const auto thicknessOfLongestLine = [&](double zoom)
    {
        LayoutSettings settings = settingsFor(2000.0);
        settings.zoom = zoom;
        const auto layout = mustLayout(oneBar({voice}), settings);
        float longest = 0.0f;
        float thickness = 0.0f;
        for (const auto& primitive : layout.systems[0].primitives)
            if (const auto* line = std::get_if<Line>(&primitive))
                if (line->y1 == line->y2 && std::abs(line->x2 - line->x1) > longest)
                {
                    longest = std::abs(line->x2 - line->x1);
                    thickness = line->thickness;
                }
        return std::make_pair(thickness, 11.0 * zoom);
    };
    const auto [thin, unitThin] = thicknessOfLongestLine(1.0);
    CHECK(thin == Approx(1.0f)); // 0.08 * 11 = 0.88: one pixel
    const auto [thick, unitThick] = thicknessOfLongestLine(4.0);
    CHECK(thick == Approx(0.08 * unitThick).margin(1.0e-3));
}

// ---------------------------------------------------------------------------------------------
// Review round 1 of the Phase 4c fixes: rests on 4 / 5 / 7 strings, dotted rests, "sl." omission, many pinned strips
// ---------------------------------------------------------------------------------------------

TEST_CASE("Rests: the whole and the half rest are on lines whatever the number of strings, dots in the space next to them",
          "[layout][notation][rest]")
{
    constexpr std::uint32_t kRestWholeCode = 0xE4E3;
    constexpr std::uint32_t kRestHalfCode = 0xE4E4;
    for (const int strings : {4, 5, 6, 7})
    {
        INFO("strings " << strings);
        const auto layoutOf = [&](int valueDen, int dots)
        {
            Voice voice;
            voice.beats.push_back(makeBeat(Rational(0, 1), valueDen, {}, dots, 1, 1, true));
            MasterBar master;
            master.timeSig = TimeSignature{6, 4};
            return mustLayout(buildScore({{voice}}, {master}, strings), settingsFor(900.0));
        };
        for (const int dots : {0, 1})
        {
            const auto half = layoutOf(2, dots);
            const auto whole = layoutOf(1, dots);
            const auto& sys = half.systems[0];
            const double spacing = (sys.staffBottom - sys.staffTop) / static_cast<double>(strings - 1);
            const int halfLine = strings / 2;
            const int wholeLine = halfLine - 1;

            const auto halves = glyphsWith(half, kRestHalfCode);
            REQUIRE(halves.size() == 1);
            CHECK((halves[0].y - sys.staffTop) / spacing == Approx(halfLine).margin(1.0e-3));
            const auto wholes = glyphsWith(whole, kRestWholeCode);
            REQUIRE(wholes.size() == 1);
            CHECK((wholes[0].y - whole.systems[0].staffTop) / spacing == Approx(wholeLine).margin(1.0e-3));

            const auto halfDots = glyphsWith(half, kAugDot);
            const auto wholeDots = glyphsWith(whole, kAugDot);
            REQUIRE(halfDots.size() == static_cast<std::size_t>(dots));
            REQUIRE(wholeDots.size() == static_cast<std::size_t>(dots));
            if (dots > 0)
            {
                // Half rest: the space above its line. Whole rest: the space below its line.
                CHECK((halfDots[0].y - sys.staffTop) / spacing == Approx(halfLine - 0.5).margin(1.0e-3));
                CHECK((wholeDots[0].y - whole.systems[0].staffTop) / spacing == Approx(wholeLine + 0.5).margin(1.0e-3));
            }
        }
    }
}

TEST_CASE("Slides: \"sl.\" over a shift slide is left out only where an arc is above the same number", "[layout][notation][slide]")
{
    // Two numbers on one beat: the hammer-on on string 2, the shift slide on string 3: the slide keeps its label.
    Voice voice;
    Note hammer = makeNote(2, 5);
    hammer.effects.hammerOnOrigin = true;
    Note slide = makeNote(3, 5);
    slide.effects.slides = SlideFlag::kShift;
    voice.beats.push_back(makeBeat(Rational(0, 1), 8, {hammer, slide}));
    voice.beats.push_back(makeBeat(Rational(1, 8), 8, {makeNote(2, 7), makeNote(3, 7)}));
    auto labels = textsOf(mustLayout(oneBar({voice}), settingsFor(900.0)), TextRole::TechniqueLabel);
    std::sort(labels.begin(), labels.end());
    CHECK(labels == std::vector<std::string>{"H", "sl."});

    // The same string: the hammer-on's arc is above the number: no label for the slide.
    CHECK(textsOf(mustLayout(legatoScore(5, 7,
                                         [](Note& n)
                                         {
                                             n.effects.slides = SlideFlag::kShift;
                                             n.effects.hammerOnOrigin = true;
                                         }),
                             settingsFor(900.0)),
                  TextRole::TechniqueLabel) == std::vector<std::string>{"H"});

    // Many slides in one bar (the omission is looked up, not scanned): every one has its label.
    Voice many;
    for (int i = 0; i < 64; ++i)
    {
        // Pairs on one string: the first of a pair slides to the second.
        Note n = makeNote(1 + (i / 2) % 6, i % 2 == 0 ? 5 : 7);
        if (i % 2 == 0)
            n.effects.slides = SlideFlag::kShift;
        many.beats.push_back(makeBeat(Rational(i, 64), 64, {n}));
    }
    MasterBar longBar;
    longBar.timeSig = TimeSignature{1, 1};
    const auto manyLayout = mustLayout(oneBar({many}, longBar), settingsFor(4000.0));
    CHECK(textsOf(manyLayout, TextRole::TechniqueLabel).size() == 32);
}

TEST_CASE("Pinned header: more than 64 distinct headers keep 64 strips, a truncated row stays consistent", "[layout][pinned]")
{
    const auto checkStrips = [](const LayoutResult& row)
    {
        CHECK(row.pinnedHeaders.size() <= 64);
        REQUIRE_FALSE(row.pinnedHeaders.empty());
        for (const auto& strip : row.pinnedHeaders)
            CHECK(strip.bounds.w == Approx(row.pinnedHeaderWidth));
        CHECK(row.pinnedHeaderWidth >= row.headerWidth);
        for (const auto& start : row.pinnedHeaderStarts)
        {
            CHECK(start.header < row.pinnedHeaders.size());
            CHECK(start.x < row.totalWidth);
        }
        for (const double x : {-1.0, 0.0, 100.0, row.totalWidth * 0.5, row.totalWidth, 1.0e9})
        {
            const auto index = pinnedHeaderIndexAt(row, x);
            REQUIRE(index.has_value());
            CHECK(*index < row.pinnedHeaders.size());
        }
    };

    // 15 keys x 6 time signatures = 90 different headers of the five-line staff, one per bar.
    std::vector<std::vector<Voice>> bars;
    std::vector<MasterBar> masters;
    const int denominators[] = {2, 4, 8, 16, 32, 64};
    for (int key = -7; key <= 7; ++key)
        for (const int den : denominators)
        {
            Voice voice;
            voice.beats.push_back(makeBeat(Rational(0, 1), 4, {makeNote(3, 2)}));
            bars.push_back({voice});
            MasterBar master;
            master.keySig.accidentalCount = key;
            master.timeSig = TimeSignature{1, den};
            masters.push_back(master);
        }
    LayoutSettings settings = settingsFor(900.0);
    settings.mode = LayoutMode::Horizontal;
    settings.notation = NotationMode::Standard;
    const auto many = mustLayout(buildScore(bars, masters), settings);
    CHECK(many.pinnedHeaders.size() == 64);
    checkStrips(many);
    // A bar past the 64th header has the last strip that was made (no crash, a valid index).
    const auto last = pinnedHeaderIndexForBar(many, 89);
    REQUIRE(last.has_value());
    CHECK(*last < 64);

    // A row that is cut by the width limit: the strips cover the bars that are there.
    std::vector<std::vector<Voice>> longBars;
    std::vector<MasterBar> longMasters;
    for (int b = 0; b < 1200; ++b)
    {
        longBars.push_back({eighthsVoice()});
        MasterBar master;
        master.timeSig = TimeSignature{4 + b % 3, 4};
        longMasters.push_back(master);
    }
    LayoutSettings wide = settingsFor(900.0);
    wide.mode = LayoutMode::Horizontal;
    wide.zoom = 8.0;
    const auto cut = mustLayout(buildScore(longBars, longMasters), wide);
    CHECK(cut.truncated);
    CHECK(cut.pinnedHeaders.size() <= 3);
    checkStrips(cut);
}
