// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "TestSupport.h"

#include "core/layout/CursorMapping.h"
#include "core/layout/FontMetrics.h"
#include "core/layout/LayoutDump.h"
#include "core/layout/LayoutEngine.h"
#include "core/layout/ScrollPolicy.h"
#include "core/sync/SyncMapper.h"
#include "core/timeline/PlaybackTimeline.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <limits>
#include <sstream>
#include <string>
#include <variant>

using namespace tss::test;
using Catch::Approx;

namespace
{

const FontMetrics kMetrics = FontMetrics::nominal();

LayoutSettings settingsFor(double width, double zoom = 1.0, int track = 0)
{
    LayoutSettings settings;
    settings.trackIndex = track;
    settings.zoom = zoom;
    settings.availableWidth = width;
    return settings;
}

Beat makeBeat(int numerator, int denominator, Rational start, std::vector<Note> notes = {}, bool rest = false)
{
    Beat beat;
    beat.start = start;
    beat.duration = Rational(numerator, denominator);
    beat.noteValue = Rational(numerator, denominator);
    beat.isRest = rest;
    beat.notes = std::move(notes);
    return beat;
}

Note makeNote(int string, int fret)
{
    Note note;
    note.string = string;
    note.fret = fret;
    return note;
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

/** A score of `barCount` 4/4 bars with four quarter notes on string (bar % strings) + 1. */
ScoreModel makeScore(int barCount, int strings = 6)
{
    ScoreModel score;
    Track track = makeGuitarTrack(strings);
    for (int b = 0; b < barCount; ++b)
    {
        MasterBar master;
        score.masterBars.push_back(master);

        Bar bar;
        Voice voice;
        for (int i = 0; i < 4; ++i)
            voice.beats.push_back(makeBeat(1, 4, Rational(i, 4), {makeNote(b % strings + 1, (b + i) % 22)}));
        bar.voices.push_back(std::move(voice));
        track.staves[0].bars.push_back(std::move(bar));
    }
    score.tracks.push_back(std::move(track));
    return score;
}

LayoutResult mustLayout(const ScoreModel& score, const LayoutSettings& settings)
{
    auto result = layoutScore(score, settings, kMetrics);
    REQUIRE(result.has_value());
    return std::move(*result);
}

std::size_t countPrimitives(const LayoutResult& layout)
{
    std::size_t total = 0;
    for (const auto& system : layout.systems)
        total += system.primitives.size();
    return total;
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

std::size_t countText(const LayoutResult& layout, TextRole role)
{
    std::size_t total = 0;
    for (const auto& system : layout.systems)
        for (const auto& primitive : system.primitives)
            if (const auto* text = std::get_if<Text>(&primitive))
                if (text->role == role)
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

/** Every structural property that must hold for any successful layout. */
void checkInvariants(const ScoreModel& score, const LayoutResult& layout, bool expectAllBars = true)
{
    REQUIRE(layout.ok());
    int expected = 0;
    for (const auto& system : layout.systems)
    {
        REQUIRE_FALSE(system.bars.empty());
        for (const auto& bar : system.bars)
        {
            if (expectAllBars)
                REQUIRE(bar.masterBarIndex == expected);
            ++expected;

            REQUIRE_FALSE(bar.beats.empty());
            REQUIRE(bar.beats.front().offsetPpqInBar == 0.0);
            REQUIRE(bar.lengthPpq > 0.0);
            for (std::size_t i = 0; i < bar.beats.size(); ++i)
            {
                REQUIRE(bar.beats[i].x >= bar.rect.x);
                REQUIRE(bar.beats[i].x < bar.endX);
                REQUIRE(bar.beats[i].offsetPpqInBar < bar.lengthPpq);
                if (i > 0)
                {
                    REQUIRE(bar.beats[i].x > bar.beats[i - 1].x);
                    REQUIRE(bar.beats[i].offsetPpqInBar > bar.beats[i - 1].offsetPpqInBar);
                }
            }
            REQUIRE(bar.endX == Approx(bar.rect.right()).margin(0.01));
        }
        for (std::size_t i = 1; i < system.bars.size(); ++i)
            REQUIRE(system.bars[i].rect.x == Approx(system.bars[i - 1].rect.right()).margin(0.01));
    }
    if (expectAllBars)
        REQUIRE(static_cast<std::size_t>(expected) == score.masterBars.size());
}

std::string readTextFile(const juce::File& file)
{
    std::ifstream in(file.getFullPathName().toStdString(), std::ios::binary);
    std::ostringstream out;
    out << in.rdbuf();
    return out.str();
}

std::string normaliseNewlines(std::string text)
{
    std::string out;
    out.reserve(text.size());
    for (const char c : text)
        if (c != '\r')
            out += c;
    return out;
}

ScoreModel loadFixtureModel(const std::string& name)
{
    auto loaded = loadFixture(name);
    REQUIRE(loaded.ok());
    return std::move(*loaded.score);
}

} // namespace

// ---------------------------------------------------------------------------------------------
// Font metrics
// ---------------------------------------------------------------------------------------------

TEST_CASE("FontMetrics: text advance handles ASCII, UTF-8 and bad input", "[layout][fontmetrics]")
{
    FontMetrics m = FontMetrics::nominal();
    m.asciiAdvance['A' - FontMetrics::kFirstAscii] = 0.75f;
    m.fallbackAdvance = 0.9f;

    CHECK(m.textAdvance("") == 0.0f);
    CHECK(m.textAdvance("A") == Approx(0.75f));
    CHECK(m.textAdvance("12") == Approx(1.0f));
    CHECK(m.textAdvance("\xE3\x81\x82") == Approx(1.0f));      // one wide (kana) character: one em
    CHECK(m.textAdvance("\xF0\x9F\x98\x80") == Approx(0.9f));  // an emoji (not allowed): the fallback advance
    CHECK(m.textAdvance("\xEF\xBD\xB1") == Approx(1.0f));      // half width katakana: allowed, measured as 1 em (never too narrow)
    CHECK(m.textAdvance("\xE3\x81") == Approx(1.8f));          // truncated: two fallback characters
    CHECK(m.textAdvance("\xFF") == Approx(0.9f));              // invalid lead byte
    CHECK(m.textAdvance("\xC3") == Approx(0.9f));              // truncated at the very end
}

TEST_CASE("FontMetrics: sanitized replaces non-finite and absurd values", "[layout][fontmetrics]")
{
    FontMetrics bad;
    bad.digitAdvance.fill(std::numeric_limits<float>::quiet_NaN());
    bad.asciiAdvance.fill(-4.0f);
    bad.fallbackAdvance = std::numeric_limits<float>::infinity();
    bad.digitHeight = 1.0e9f;

    const FontMetrics fixed = bad.sanitized();
    for (const float v : fixed.digitAdvance)
    {
        CHECK(std::isfinite(v));
        CHECK(v > 0.0f);
    }
    CHECK(fixed.asciiAdvance['5' - FontMetrics::kFirstAscii] == fixed.digitAdvance[5]);
    CHECK(fixed.asciiAdvance['a' - FontMetrics::kFirstAscii] == 0.0f);
    CHECK(fixed.digitHeight <= 1.5f);
    CHECK(std::isfinite(fixed.fallbackAdvance));
}

// ---------------------------------------------------------------------------------------------
// Layout structure
// ---------------------------------------------------------------------------------------------

TEST_CASE("Layout: the same input gives an identical dump", "[layout]")
{
    const auto score = makeScore(40);
    const auto settings = settingsFor(700.0);
    const auto first = dumpLayout(mustLayout(score, settings));
    const auto second = dumpLayout(mustLayout(score, settings));
    CHECK(first == second);
    CHECK(first.size() > 1000);

    // The helper type behaves like the free function.
    const auto viaEngine = LayoutEngine::layout(score, settings, kMetrics);
    REQUIRE(viaEngine.has_value());
    CHECK(dumpLayout(*viaEngine) == first);
}

TEST_CASE("Layout: every master bar appears exactly once, in order", "[layout]")
{
    for (const int bars : {1, 2, 7, 33, 200})
    {
        const auto score = makeScore(bars);
        for (const double width : {300.0, 640.0, 1400.0})
        {
            INFO("bars=" << bars << " width=" << width);
            checkInvariants(score, mustLayout(score, settingsFor(width)));
        }
    }
}

TEST_CASE("Layout: the fixtures lay out with every invariant", "[layout][fixtures]")
{
    for (const char* name : {"simple_44", "rhythm", "repeats", "alternate_endings", "ds_al_coda", "dc_al_fine", "tempo",
                             "techniques", "multitrack"})
    {
        INFO(name);
        const auto score = loadFixtureModel(name);
        for (const double width : {400.0, 900.0})
            checkInvariants(score, mustLayout(score, settingsFor(width, 1.0, firstTabTrackIndex(score))));
    }
}

TEST_CASE("Layout: systems fit the page width", "[layout]")
{
    const auto score = makeScore(120);
    for (const double width : {260.0, 500.0, 900.0, 1600.0})
    {
        INFO("width=" << width);
        const auto layout = mustLayout(score, settingsFor(width));
        const double unit = 11.0;
        for (const auto& system : layout.systems)
        {
            REQUIRE(system.bars.back().endX <= width - 1.5 * unit + 0.05);
            for (const auto& primitive : system.primitives)
            {
                if (const auto* line = std::get_if<Line>(&primitive))
                {
                    REQUIRE(line->x1 >= -0.01f);
                    REQUIRE(line->x2 <= width + 0.05);
                }
                else if (const auto* text = std::get_if<Text>(&primitive))
                {
                    REQUIRE(text->x >= 0.0f);
                    REQUIRE(text->x <= width);
                }
            }
        }
    }
}

TEST_CASE("Layout: all systems except the last use the whole width", "[layout]")
{
    const auto layout = mustLayout(makeScore(60), settingsFor(800.0));
    REQUIRE(layout.systems.size() > 2);
    for (std::size_t i = 0; i + 1 < layout.systems.size(); ++i)
        CHECK(layout.systems[i].bars.back().endX == Approx(800.0 - 16.5).margin(0.05));
}

TEST_CASE("Layout: a short last system is not stretched", "[layout]")
{
    // Find a bar count whose last system holds several bars but fills less than 70% of the width.
    const double width = 800.0;
    bool checked = false;
    for (int bars = 10; bars < 60 && !checked; ++bars)
    {
        const auto score = makeScore(bars);
        const auto layout = mustLayout(score, settingsFor(width));
        const auto& last = layout.systems.back();
        if (layout.systems.size() < 2 || last.bars.size() < 2)
            continue;
        const double avail = width - 16.5 - last.bars.front().rect.x;
        if (last.bars.back().endX - last.bars.front().rect.x >= 0.7 * avail)
            continue;

        // The same bar on a page wide enough for one system is also unstretched (a short last system).
        const auto wide = mustLayout(score, settingsFor(20000.0));
        const int index = last.bars.front().masterBarIndex;
        const auto located = locateCursor(wide, index, 0.0);
        REQUIRE(located.has_value());
        CHECK(last.bars.front().rect.w == Approx(located->barRect.w).epsilon(1.0e-4));
        checked = true;
    }
    CHECK(checked);
}

TEST_CASE("Layout: the staff ends at the last bar line of every system", "[layout]")
{
    const auto staffEnds = [](const SystemLayout& system)
    {
        std::vector<float> ends;
        for (const auto& primitive : system.primitives)
            if (const auto* line = std::get_if<Line>(&primitive))
                if (line->y1 == line->y2)
                    ends.push_back(line->x2);
        return ends;
    };

    for (const double width : {260.0, 500.0, 800.0})
        for (const int bars : {3, 17, 40})
        {
            INFO("width=" << width << " bars=" << bars);
            const auto layout = mustLayout(makeScore(bars), settingsFor(width));
            for (const auto& system : layout.systems)
            {
                const auto ends = staffEnds(system);
                REQUIRE(ends.size() == 6);
                for (const float end : ends)
                    CHECK(end == Approx(system.bars.back().endX).margin(0.01));
            }
        }

    // A single bar that is wider than the page is compressed (or overflows): staff and bar line agree.
    ScoreModel score;
    score.masterBars.emplace_back();
    Track track = makeGuitarTrack();
    Bar bar;
    Voice voice;
    for (int i = 0; i < 64; ++i)
        voice.beats.push_back(makeBeat(1, 16, Rational(i, 64), {makeNote(1, i % 25)}));
    bar.voices.push_back(std::move(voice));
    track.staves[0].bars.push_back(std::move(bar));
    score.tracks.push_back(std::move(track));
    const auto wide = mustLayout(score, settingsFor(300.0));
    for (const float end : staffEnds(wide.systems[0]))
        CHECK(end == Approx(wide.systems[0].bars.back().endX).margin(0.01));
}

TEST_CASE("Layout: a narrower page gives at least as many systems", "[layout]")
{
    const auto score = makeScore(90);
    std::size_t previous = 0;
    for (const double width : {2400.0, 1600.0, 1000.0, 700.0, 450.0, 300.0})
    {
        const auto layout = mustLayout(score, settingsFor(width));
        CHECK(layout.systems.size() >= previous);
        previous = layout.systems.size();
    }
    CHECK(mustLayout(score, settingsFor(300.0)).systems.size() > mustLayout(score, settingsFor(2400.0)).systems.size());
}

TEST_CASE("Layout: the zoom scales every size", "[layout]")
{
    const auto score = makeScore(50);
    const auto base = mustLayout(score, settingsFor(800.0, 1.0));
    const auto doubled = mustLayout(score, settingsFor(1600.0, 2.0));

    REQUIRE(base.systems.size() == doubled.systems.size());
    CHECK(doubled.totalHeight == Approx(base.totalHeight * 2.0).epsilon(1.0e-4));
    for (std::size_t s = 0; s < base.systems.size(); ++s)
    {
        REQUIRE(base.systems[s].bars.size() == doubled.systems[s].bars.size());
        CHECK(doubled.systems[s].bounds.h == Approx(base.systems[s].bounds.h * 2.0).epsilon(1.0e-4));
        for (std::size_t b = 0; b < base.systems[s].bars.size(); ++b)
        {
            const auto& a = base.systems[s].bars[b];
            const auto& d = doubled.systems[s].bars[b];
            CHECK(d.rect.x == Approx(a.rect.x * 2.0).epsilon(1.0e-4).margin(0.01));
            CHECK(d.rect.w == Approx(a.rect.w * 2.0).epsilon(1.0e-4));
            REQUIRE(a.beats.size() == d.beats.size());
            for (std::size_t i = 0; i < a.beats.size(); ++i)
                CHECK(d.beats[i].x == Approx(a.beats[i].x * 2.0).epsilon(1.0e-4).margin(0.01));
        }
    }
    CHECK(doubled.zoom == 2.0);

    // The same page width at a higher zoom needs more systems.
    const auto zoomedIn = mustLayout(score, settingsFor(800.0, 2.0));
    CHECK(zoomedIn.systems.size() > base.systems.size());
}

TEST_CASE("Layout: a staff spacing setting scales like the zoom", "[layout]")
{
    const auto score = makeScore(20);
    auto settings = settingsFor(800.0);
    settings.staffSpacing = 22.0;
    const auto big = mustLayout(score, settings);
    const auto normal = mustLayout(score, settingsFor(800.0));
    CHECK(big.totalHeight > normal.totalHeight);
}

// ---------------------------------------------------------------------------------------------
// Content
// ---------------------------------------------------------------------------------------------

TEST_CASE("Layout: draws staff lines, clef, tuning names and bar numbers", "[layout][content]")
{
    const auto score = makeScore(4);
    const auto layout = mustLayout(score, settingsFor(900.0));
    REQUIRE(layout.systems.size() == 1);
    CHECK(layout.stringCount == 6);

    const auto& system = layout.systems[0];
    CHECK(system.staffBottom - system.staffTop == Approx(5.0 * 11.0));

    // Six staff lines; this is the last (and only) system, so they end at its last bar line.
    std::size_t staffLines = 0;
    for (const auto& primitive : system.primitives)
        if (const auto* line = std::get_if<Line>(&primitive))
            if (line->y1 == line->y2)
            {
                ++staffLines;
                CHECK(line->x2 == Approx(system.bars.back().endX).margin(0.01));
            }
    CHECK(staffLines == 6);

    CHECK(countGlyph(layout, 0xE06D) == 1);
    CHECK(countText(layout, TextRole::TuningName) == 6);
    CHECK(countText(layout, TextRole::BarNumber) == 4);
    CHECK(countText(layout, TextRole::FretNumber) == 16);
    CHECK(countOf<Rect>(layout) == 16); // one knockout per fret number

    // Tuning names of 64 59 55 50 45 40 are E B G D A E from the top line down.
    std::string names;
    for (const auto& primitive : system.primitives)
        if (const auto* text = std::get_if<Text>(&primitive))
            if (text->role == TextRole::TuningName)
                names += text->utf8;
    CHECK(names == "EBGDAE");
}

TEST_CASE("Layout: a four string track gets the four string clef and four lines", "[layout][content]")
{
    const auto layout = mustLayout(makeScore(3, 4), settingsFor(800.0));
    CHECK(layout.stringCount == 4);
    CHECK(countGlyph(layout, 0xE06E) == 1);
    CHECK(countGlyph(layout, 0xE06D) == 0);
    CHECK(layout.systems[0].staffBottom - layout.systems[0].staffTop == Approx(3.0 * 11.0));
}

TEST_CASE("Layout: the clef is drawn at the start of every system, tuning names only in the first", "[layout][content]")
{
    const auto layout = mustLayout(makeScore(40), settingsFor(500.0));
    REQUIRE(layout.systems.size() > 2);
    CHECK(countGlyph(layout, 0xE06D) == layout.systems.size());
    CHECK(countText(layout, TextRole::TuningName) == 6);
    CHECK(countText(layout, TextRole::BarNumber) == 40);
}

TEST_CASE("Layout: the time signature is drawn at the first bar and where it changes", "[layout][content]")
{
    auto score = makeScore(6);
    score.masterBars[3].timeSig = {3, 4};
    score.masterBars[4].timeSig = {3, 4};
    const auto layout = mustLayout(score, settingsFor(1600.0));
    // 4/4 at bar 1, 3/4 at bar 4, 4/4 again at bar 6: three signatures of two digits each.
    std::size_t digitGlyphs = 0;
    for (std::uint32_t cp = 0xE080; cp <= 0xE089; ++cp)
        digitGlyphs += countGlyph(layout, cp);
    CHECK(digitGlyphs == 6);
    CHECK(countGlyph(layout, 0xE084) == 5); // 4/4 at bar 1 (two), 3/4 at bar 4 (denominator), 4/4 at bar 6 (two)
    CHECK(countGlyph(layout, 0xE083) == 1); // the numerator of 3/4
}

TEST_CASE("Layout: repeat signs, count text and double bars", "[layout][content]")
{
    auto score = makeScore(8);
    score.masterBars[1].repeatStart = true;
    score.masterBars[3].repeatEndCount = 3;
    score.masterBars[5].repeatEndCount = 2;
    score.masterBars[6].section = Section{"A", "Verse"};
    const auto layout = mustLayout(score, settingsFor(1600.0));
    checkInvariants(score, layout);

    // Dots: two for the start, two for each end.
    CHECK(countGlyph(layout, 0xE044) == 6);
    // "3x" only for a count above two.
    std::size_t repeatTexts = 0;
    for (const auto& system : layout.systems)
        for (const auto& primitive : system.primitives)
            if (const auto* text = std::get_if<Text>(&primitive))
                if (text->role == TextRole::RepeatCount)
                {
                    CHECK(text->utf8 == "3x");
                    ++repeatTexts;
                }
    CHECK(repeatTexts == 1);
}

TEST_CASE("Layout: rests are drawn centred on the staff, not when another voice has notes", "[layout][content]")
{
    ScoreModel score;
    score.masterBars.emplace_back();
    Track track = makeGuitarTrack();
    Bar bar;
    Voice v1;
    v1.beats.push_back(makeBeat(1, 4, Rational(0, 1), {}, true));
    v1.beats.push_back(makeBeat(1, 2, Rational(1, 4), {}, true));
    v1.beats.push_back(makeBeat(1, 8, Rational(3, 4), {}, true)); // has notes in voice 2: no rest drawn
    v1.beats.push_back(makeBeat(1, 8, Rational(7, 8), {}, true));
    Voice v2;
    v2.beats.push_back(makeBeat(1, 8, Rational(3, 4), {makeNote(2, 3)}));
    bar.voices.push_back(std::move(v1));
    bar.voices.push_back(std::move(v2));
    track.staves[0].bars.push_back(std::move(bar));
    score.tracks.push_back(std::move(track));

    const auto layout = mustLayout(score, settingsFor(900.0));
    CHECK(countGlyph(layout, 0xE4E5) == 1); // quarter rest
    CHECK(countGlyph(layout, 0xE4E4) == 1); // half rest
    CHECK(countGlyph(layout, 0xE4E6) == 1); // 8th rest (the one at 7/8; the one at 3/4 is replaced by the note)
    CHECK(countText(layout, TextRole::FretNumber) == 1);

    // The quarter rest sits on the vertical middle of the staff (bounding box centred).
    const auto& system = layout.systems[0];
    const float centre = (system.staffTop + system.staffBottom) * 0.5f;
    for (const auto& primitive : system.primitives)
        if (const auto* glyph = std::get_if<Glyph>(&primitive))
            if (glyph->codepoint == 0xE4E5)
                CHECK(glyph->y == Approx(centre).margin(0.1)); // the box of the quarter rest is centred on its baseline
}

TEST_CASE("Layout: a rest that fills the bar is a whole rest", "[layout][content]")
{
    ScoreModel score;
    MasterBar master;
    master.timeSig = {3, 4};
    score.masterBars.push_back(master);
    Track track = makeGuitarTrack();
    Bar bar;
    Voice voice;
    Beat rest = makeBeat(3, 4, Rational(0, 1), {}, true);
    rest.noteValue = Rational(1, 2); // dotted half
    voice.beats.push_back(rest);
    bar.voices.push_back(std::move(voice));
    track.staves[0].bars.push_back(std::move(bar));
    score.tracks.push_back(std::move(track));

    const auto layout = mustLayout(score, settingsFor(900.0));
    CHECK(countGlyph(layout, 0xE4E3) == 1);
}

TEST_CASE("Layout: the same string at the same onset from two voices is drawn once", "[layout][content]")
{
    ScoreModel score;
    score.masterBars.emplace_back();
    Track track = makeGuitarTrack();
    Bar bar;
    Voice v1;
    v1.beats.push_back(makeBeat(1, 4, Rational(0, 1), {makeNote(3, 5), makeNote(4, 7)}));
    Voice v2;
    v2.beats.push_back(makeBeat(1, 4, Rational(0, 1), {makeNote(3, 9), makeNote(5, 2)}));
    bar.voices.push_back(std::move(v1));
    bar.voices.push_back(std::move(v2));
    track.staves[0].bars.push_back(std::move(bar));
    score.tracks.push_back(std::move(track));

    const auto layout = mustLayout(score, settingsFor(900.0));
    CHECK(countText(layout, TextRole::FretNumber) == 3); // strings 3, 4 and 5
    std::string frets;
    for (const auto& primitive : layout.systems[0].primitives)
        if (const auto* text = std::get_if<Text>(&primitive))
            if (text->role == TextRole::FretNumber)
                frets += text->utf8 + ",";
    CHECK(frets == "5,7,2,"); // the first voice wins on string 3
}

TEST_CASE("Layout: the onsets of all voices share one position list", "[layout][content]")
{
    ScoreModel score;
    score.masterBars.emplace_back();
    Track track = makeGuitarTrack();
    Bar bar;
    Voice v1;
    v1.beats.push_back(makeBeat(1, 2, Rational(0, 1), {makeNote(1, 0)}));
    v1.beats.push_back(makeBeat(1, 2, Rational(1, 2), {makeNote(1, 3)}));
    Voice v2;
    v2.beats.push_back(makeBeat(1, 4, Rational(0, 1), {makeNote(6, 1)}));
    v2.beats.push_back(makeBeat(1, 4, Rational(1, 4), {makeNote(6, 2)}));
    v2.beats.push_back(makeBeat(1, 2, Rational(1, 2), {makeNote(6, 3)}));
    bar.voices.push_back(std::move(v1));
    bar.voices.push_back(std::move(v2));
    track.staves[0].bars.push_back(std::move(bar));
    score.tracks.push_back(std::move(track));

    const auto layout = mustLayout(score, settingsFor(900.0));
    const auto& beats = layout.systems[0].bars[0].beats;
    REQUIRE(beats.size() == 3);
    CHECK(beats[0].offsetPpqInBar == 0.0);
    CHECK(beats[1].offsetPpqInBar == 1.0);
    CHECK(beats[2].offsetPpqInBar == 2.0);
}

TEST_CASE("Layout: grace beats and beats outside the bar are ignored", "[layout][content]")
{
    ScoreModel score;
    score.masterBars.emplace_back();
    Track track = makeGuitarTrack();
    Bar bar;
    Voice voice;
    voice.beats.push_back(makeBeat(1, 4, Rational(0, 1), {makeNote(1, 0)}));
    Beat grace = makeBeat(1, 8, Rational(1, 4), {makeNote(1, 7)});
    grace.grace = GraceType::BeforeBeat;
    voice.beats.push_back(grace);
    voice.beats.push_back(makeBeat(1, 4, Rational(1, 4), {makeNote(1, 2)}));
    voice.beats.push_back(makeBeat(1, 4, Rational(5, 1), {makeNote(1, 9)}));  // far beyond the bar
    voice.beats.push_back(makeBeat(1, 4, Rational(-1, 4), {makeNote(1, 9)})); // negative start
    bar.voices.push_back(std::move(voice));
    track.staves[0].bars.push_back(std::move(bar));
    score.tracks.push_back(std::move(track));

    const auto layout = mustLayout(score, settingsFor(900.0));
    CHECK(countText(layout, TextRole::FretNumber) == 2);
    CHECK(layout.systems[0].bars[0].beats.size() == 2);
}

TEST_CASE("Layout: notes on strings the track does not have are skipped", "[layout][content]")
{
    ScoreModel score;
    score.masterBars.emplace_back();
    Track track = makeGuitarTrack(4);
    Bar bar;
    Voice voice;
    voice.beats.push_back(makeBeat(1, 4, Rational(0, 1), {makeNote(0, 1), makeNote(5, 2), makeNote(-3, 3), makeNote(4, 4)}));
    bar.voices.push_back(std::move(voice));
    track.staves[0].bars.push_back(std::move(bar));
    score.tracks.push_back(std::move(track));

    const auto layout = mustLayout(score, settingsFor(900.0));
    CHECK(countText(layout, TextRole::FretNumber) == 1);
}

TEST_CASE("Layout: a wider fret number needs a wider onset", "[layout][content]")
{
    const auto build = [](int fret)
    {
        ScoreModel score;
        score.masterBars.emplace_back();
        Track track = makeGuitarTrack();
        Bar bar;
        Voice voice;
        for (int i = 0; i < 16; ++i)
            voice.beats.push_back(makeBeat(1, 16, Rational(i, 16), {makeNote(1, fret)}));
        bar.voices.push_back(std::move(voice));
        track.staves[0].bars.push_back(std::move(bar));
        score.tracks.push_back(std::move(track));
        return score;
    };
    const auto narrow = mustLayout(build(3), settingsFor(2000.0));
    const auto wide = mustLayout(build(22), settingsFor(2000.0));
    // Not stretched (a single short last system), so the natural widths are visible.
    const auto widthOf = [](const LayoutResult& layout) { return layout.systems[0].bars[0].rect.w; };
    CHECK(widthOf(wide) > widthOf(narrow));
}

// ---------------------------------------------------------------------------------------------
// Status and robustness
// ---------------------------------------------------------------------------------------------

TEST_CASE("Layout: unusable input gives a status instead of a crash", "[layout][robustness]")
{
    SECTION("empty score")
    {
        ScoreModel score;
        const auto layout = mustLayout(score, settingsFor(800.0));
        CHECK(layout.status == LayoutStatus::EmptyScore);
        CHECK(layout.systems.empty());
        CHECK(layout.totalHeight == 0.0f);
        CHECK_FALSE(layout.ok());
        CHECK_FALSE(locateCursor(layout, 0, 0.0).has_value());
    }
    SECTION("bars without tracks")
    {
        ScoreModel score;
        score.masterBars.emplace_back();
        CHECK(mustLayout(score, settingsFor(800.0)).status == LayoutStatus::EmptyScore);
    }
    SECTION("bad track index")
    {
        const auto score = makeScore(3);
        CHECK(mustLayout(score, settingsFor(800.0, 1.0, 1)).status == LayoutStatus::InvalidTrack);
        CHECK(mustLayout(score, settingsFor(800.0, 1.0, -1)).status == LayoutStatus::InvalidTrack);
        CHECK(mustLayout(score, settingsFor(800.0, 1.0, std::numeric_limits<int>::max())).status ==
              LayoutStatus::InvalidTrack);
    }
    SECTION("drum track and track without tuning")
    {
        auto score = makeScore(3);
        score.tracks[0].instrument = InstrumentKind::Drums;
        auto layout = mustLayout(score, settingsFor(800.0));
        // A drum kit is drawn on a percussion staff (Phase 6c); only a track without a staff is unsupported.
        CHECK(layout.status == LayoutStatus::Ok);
        REQUIRE_FALSE(layout.systems.empty());
        REQUIRE(layout.systems.front().staves.size() == 1);
        CHECK(layout.systems.front().staves.front().kind == StaffKind::Percussion);
        score.tracks[0].staves.clear();
        layout = mustLayout(score, settingsFor(800.0));
        CHECK(layout.status == LayoutStatus::UnsupportedTrack);
        CHECK(layout.systems.empty());
        CHECK(layout.totalHeight == 0.0f);
        score = makeScore(3);

        // A pitched track without a tuning has no tab: it is drawn as standard notation (Phase 6a).
        score.tracks[0].instrument = InstrumentKind::Other;
        score.tracks[0].tuningMidi.clear();
        layout = mustLayout(score, settingsFor(800.0));
        CHECK(layout.status == LayoutStatus::Ok);
        CHECK(layout.stringCount == 0);
        REQUIRE_FALSE(layout.systems.empty());
        REQUIRE(layout.systems.front().staves.size() == 1);
        CHECK(layout.systems.front().staves.front().kind == StaffKind::Standard);
        CHECK(firstTabTrackIndex(score) == 0);
    }
    SECTION("a staff with fewer bars than master bars and a track without staves")
    {
        auto score = makeScore(6);
        score.tracks[0].staves[0].bars.resize(2);
        const auto layout = mustLayout(score, settingsFor(800.0));
        checkInvariants(score, layout);

        // A track without staves has nothing to draw: it is reported, not drawn.
        score.tracks[0].staves.clear();
        const auto empty = mustLayout(score, settingsFor(800.0));
        CHECK(empty.status == LayoutStatus::UnsupportedTrack);
        CHECK(empty.systems.empty());
    }
}

TEST_CASE("Layout: the default track is the first pitched track", "[layout]")
{
    ScoreModel score = makeScore(2);
    Track drums;
    drums.instrument = InstrumentKind::Drums;
    score.tracks.insert(score.tracks.begin(), drums);
    CHECK(firstTabTrackIndex(score) == 1);

    const auto multi = loadFixtureModel("multitrack");
    const int index = firstTabTrackIndex(multi);
    CHECK(multi.tracks[static_cast<std::size_t>(index)].stringCount() > 0);
}

TEST_CASE("Layout: absurd settings are clamped", "[layout][robustness]")
{
    const auto score = makeScore(10);
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();

    for (const double zoom : {nan, inf, -3.0, 0.0, 1.0e9})
        for (const double width : {nan, inf, -1.0, 0.0, 1.0e12})
        {
            LayoutSettings settings;
            settings.zoom = zoom;
            settings.availableWidth = width;
            settings.staffSpacing = nan;
            const auto layout = mustLayout(score, settings);
            CHECK(layout.ok());
            CHECK(std::isfinite(layout.totalHeight));
            CHECK(layout.zoom >= LayoutSettings::kMinZoom);
            CHECK(layout.zoom <= LayoutSettings::kMaxZoom);
            CHECK(layout.pageWidth >= LayoutSettings::kMinWidth);
            CHECK(layout.pageWidth <= LayoutSettings::kMaxWidth);
        }
}

TEST_CASE("Layout: huge fret values, string numbers and time signatures do not crash", "[layout][robustness]")
{
    ScoreModel score;
    MasterBar master;
    master.timeSig = {std::numeric_limits<int>::max(), 0};
    score.masterBars.push_back(master);
    MasterBar negative;
    negative.timeSig = {-5, -4};
    score.masterBars.push_back(negative);
    score.masterBars.back().repeatEndCount = std::numeric_limits<int>::max();

    Track track = makeGuitarTrack();
    for (int b = 0; b < 2; ++b)
    {
        Bar bar;
        Voice voice;
        voice.beats.push_back(makeBeat(1, 4, Rational(0, 1),
                                       {makeNote(1, std::numeric_limits<int>::max()), makeNote(2, -7),
                                        makeNote(std::numeric_limits<int>::min(), 1)}));
        bar.voices.push_back(std::move(voice));
        track.staves[0].bars.push_back(std::move(bar));
    }
    score.tracks.push_back(std::move(track));

    const auto layout = mustLayout(score, settingsFor(800.0));
    CHECK(layout.ok());
    for (const auto& system : layout.systems)
        for (const auto& primitive : system.primitives)
            if (const auto* text = std::get_if<Text>(&primitive))
                if (text->role == TextRole::FretNumber)
                    CHECK(text->utf8.size() <= 3);
}

TEST_CASE("Layout: many strings are clamped to the maximum", "[layout][robustness]")
{
    ScoreModel score = makeScore(3);
    score.tracks[0].tuningMidi.assign(40, 50);
    const auto layout = mustLayout(score, settingsFor(800.0));
    CHECK(layout.stringCount == kMaxLayoutStrings);
    CHECK(countText(layout, TextRole::TuningName) == static_cast<std::size_t>(kMaxLayoutStrings));
}

TEST_CASE("Layout: a score bigger than the bar limit is cut off and flagged", "[layout][robustness]")
{
    ScoreModel score = makeScore(1);
    score.masterBars.resize(kMaxLayoutBars + 5);
    score.tracks[0].staves[0].bars.resize(kMaxLayoutBars + 5);
    const auto layout = mustLayout(score, settingsFor(2000.0));
    CHECK(layout.truncated);
    std::size_t bars = 0;
    for (const auto& system : layout.systems)
        bars += system.bars.size();
    CHECK(bars <= kMaxLayoutBars);
    CHECK(bars > 0);
    // The truncated tail cannot be located.
    CHECK_FALSE(locateCursor(layout, static_cast<int>(kMaxLayoutBars) + 1, 0.0).has_value());
}

TEST_CASE("Layout: the page height is capped and the rest is flagged as truncated", "[layout][robustness][zoom]")
{
    // At a zoom of 8 on a page as narrow as it gets, every bar is a system of several hundred pixels: 4000 bars
    // would be taller than kMaxLayoutPageHeight, a page of 100 bars at a zoom of 3 is nowhere near it.
    const ScoreModel score = makeScore(4000);
    const auto layout = mustLayout(score, settingsFor(LayoutSettings::kMinWidth, LayoutSettings::kMaxZoom));
    REQUIRE(layout.ok());
    CHECK(layout.truncated);
    REQUIRE(layout.systems.size() > 100);
    REQUIRE(layout.systems.size() < 4000);

    // No system starts below the limit, and the page ends one system after it at the most.
    for (const auto& system : layout.systems)
        CHECK(static_cast<double>(system.bounds.y) <= kMaxLayoutPageHeight);
    CHECK(static_cast<double>(layout.totalHeight) <= kMaxLayoutPageHeight + 2.0 * layout.tallestSystemHeight());
    CHECK(static_cast<double>(layout.totalHeight) > kMaxLayoutPageHeight * 0.9);

    // The systems are a prefix of the score: bars in order, none missing.
    int expected = 0;
    for (const auto& system : layout.systems)
        for (const auto& bar : system.bars)
            CHECK(bar.masterBarIndex == expected++);
    CHECK(expected < 4000);
    CHECK_FALSE(layout.systems.back().bars.empty());
    CHECK(locateCursor(layout, expected, 0.0).has_value() == false); // the cut-off bars cannot be located
    CHECK(locateCursor(layout, expected - 1, 0.0).has_value());

    // Float precision at the end of the page: the last system's top and the next one do not collapse.
    const auto& last = layout.systems.back();
    const auto& before = layout.systems[layout.systems.size() - 2];
    CHECK(last.bounds.y > before.bounds.y);
    CHECK(before.bounds.bottom() <= last.bounds.y + 0.5f);

    SECTION("a normal page at the largest UI zoom is not cut")
    {
        const auto normal = mustLayout(makeScore(100), settingsFor(900.0, 3.0));
        CHECK_FALSE(normal.truncated);
        CHECK(static_cast<double>(normal.totalHeight) < kMaxLayoutPageHeight);
    }
    SECTION("the first system is always there")
    {
        const auto one = mustLayout(makeScore(3), settingsFor(LayoutSettings::kMinWidth, LayoutSettings::kMaxZoom));
        CHECK_FALSE(one.truncated);
        CHECK(one.systems.size() == 3);
    }
}

TEST_CASE("Layout: a single bar wider than the page is compressed, not dropped", "[layout][robustness]")
{
    ScoreModel score;
    score.masterBars.emplace_back();
    Track track = makeGuitarTrack();
    Bar bar;
    Voice voice;
    for (int i = 0; i < 64; ++i)
        voice.beats.push_back(makeBeat(1, 16, Rational(i, 64), {makeNote(1, i % 25)}));
    bar.voices.push_back(std::move(voice));
    track.staves[0].bars.push_back(std::move(bar));
    score.tracks.push_back(std::move(track));

    const auto layout = mustLayout(score, settingsFor(300.0));
    REQUIRE(layout.systems.size() == 1);
    checkInvariants(score, layout);
}

namespace
{

/** The shape of a crafted file: one very long bar, 12 strings, 16 voices of 4096 beats, 12 notes each. */
ScoreModel makeCraftedScore(int barCount, int voices, int beatsPerVoice)
{
    ScoreModel score;
    Track track = makeGuitarTrack(12);
    for (int b = 0; b < barCount; ++b)
    {
        MasterBar master;
        master.timeSig = {255, 1};
        score.masterBars.push_back(master);

        Bar bar;
        for (int v = 0; v < voices; ++v)
        {
            Voice voice;
            for (int i = 0; i < beatsPerVoice; ++i)
            {
                std::vector<Note> notes;
                for (int s = 1; s <= 12; ++s)
                    notes.push_back(makeNote(s, (i + s) % 24));
                // Staggered onsets: every beat of every voice starts at its own position.
                voice.beats.push_back(makeBeat(1, 1024, Rational(i * voices + v, 1024), std::move(notes)));
            }
            bar.voices.push_back(std::move(voice));
        }
        track.staves[0].bars.push_back(std::move(bar));
    }
    score.tracks.push_back(std::move(track));
    return score;
}

} // namespace

TEST_CASE("Layout: a crafted bar with tens of thousands of onsets stays under the caps", "[layout][robustness]")
{
    const auto score = makeCraftedScore(1, 16, 4096);
    REQUIRE(score.tracks[0].staves[0].bars[0].voices.size() == 16);

    const auto start = std::chrono::steady_clock::now();
    const auto layout = mustLayout(score, settingsFor(900.0));
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();

    CHECK(layout.ok());
    CHECK(layout.truncated);
    REQUIRE(layout.systems.size() == 1);
    CHECK(layout.systems[0].bars[0].beats.size() <= kMaxLayoutOnsetsPerBar);
    CHECK(layout.systems[0].primitives.size() <= kMaxLayoutSystemPrimitives);
    CHECK(countPrimitives(layout) <= kMaxLayoutPrimitives);
    INFO("crafted bar: " << ms << " ms");
#ifdef NDEBUG
    CHECK(ms < 500.0);
#else
    CHECK(ms < 5000.0);
#endif
}

TEST_CASE("Layout: dense bars never put more than the cap into one system", "[layout][robustness]")
{
    // 40 bars that each have 1024 onsets of 12 notes: about 25,000 primitives per bar, one bar at a time.
    const auto score = makeCraftedScore(40, 1, 1024);
    const auto layout = mustLayout(score, settingsFor(100000.0));
    CHECK_FALSE(layout.truncated); // 1024 onsets is within the limit: nothing was cut
    CHECK(layout.systems.size() >= 40);
    for (const auto& system : layout.systems)
        CHECK(system.primitives.size() <= kMaxLayoutSystemPrimitives);
    checkInvariants(score, layout);
}

TEST_CASE("Layout: the global primitive cap cannot be overshot by a whole system", "[layout][robustness]")
{
    // 80 bars x about 25,000 primitives would be 2 million: the layout stops before the 1.5 million cap.
    const auto score = makeCraftedScore(80, 1, 1024);
    const auto layout = mustLayout(score, settingsFor(2000.0));
    CHECK(layout.truncated);
    CHECK(countPrimitives(layout) <= kMaxLayoutPrimitives);
    checkInvariants(score, layout, false); // a prefix of the bars, in order
    int expected = 0;
    for (const auto& system : layout.systems)
        for (const auto& bar : system.bars)
            CHECK(bar.masterBarIndex == expected++);
}

TEST_CASE("Layout: the onset cap is exact, also when the first beat is not at 0", "[layout][robustness]")
{
    ScoreModel score;
    score.masterBars.emplace_back();
    Track track = makeGuitarTrack();
    Bar bar;
    Voice voice;
    // 2000 beats that start at a quarter of the bar or later: the engine adds an onset at 0.
    for (int i = 0; i < 2000; ++i)
        voice.beats.push_back(makeBeat(1, 4096, Rational(1024 + i, 4096), {makeNote(1 + i % 6, i % 20)}));
    bar.voices.push_back(std::move(voice));
    track.staves[0].bars.push_back(std::move(bar));
    score.tracks.push_back(std::move(track));

    const auto layout = mustLayout(score, settingsFor(900.0));
    REQUIRE(layout.ok());
    CHECK(layout.truncated);
    const auto& beats = layout.systems[0].bars[0].beats;
    CHECK(beats.size() == kMaxLayoutOnsetsPerBar);
    CHECK(beats.front().offsetPpqInBar == 0.0);
    checkInvariants(score, layout);

    // Exactly at the limit nothing is cut: 1023 beats after an empty start plus the onset at 0.
    ScoreModel exact = score;
    exact.tracks[0].staves[0].bars[0].voices[0].beats.resize(kMaxLayoutOnsetsPerBar - 1);
    const auto exactLayout = mustLayout(exact, settingsFor(900.0));
    CHECK_FALSE(exactLayout.truncated);
    CHECK(exactLayout.systems[0].bars[0].beats.size() == kMaxLayoutOnsetsPerBar);
}

TEST_CASE("Layout: dropping beats because of the per bar beat limit is reported", "[layout][robustness]")
{
    // Three voices of 6000 beats on only 100 different starts: few onsets, but 18000 beats > 16384.
    ScoreModel score;
    score.masterBars.emplace_back();
    Track track = makeGuitarTrack();
    Bar bar;
    for (int v = 0; v < 3; ++v)
    {
        Voice voice;
        for (int i = 0; i < 6000; ++i)
            voice.beats.push_back(makeBeat(1, 128, Rational(i % 100, 128), {makeNote(1 + v, i % 20)}));
        bar.voices.push_back(std::move(voice));
    }
    track.staves[0].bars.push_back(std::move(bar));
    score.tracks.push_back(std::move(track));

    const auto layout = mustLayout(score, settingsFor(2000.0));
    REQUIRE(layout.ok());
    CHECK(layout.truncated);
    CHECK(layout.systems[0].bars[0].beats.size() <= 100);
}

TEST_CASE("Layout: a one string track gets a signature of a sane size", "[layout][robustness]")
{
    const auto layout = mustLayout(makeScore(2, 1), settingsFor(800.0));
    REQUIRE(layout.ok());
    for (const auto& primitive : layout.systems[0].primitives)
        if (const auto* glyph = std::get_if<Glyph>(&primitive))
            CHECK(glyph->size > 1.0f);
}

TEST_CASE("Layout: cancellation stops the work", "[layout][robustness]")
{
    const auto score = makeScore(5000);

    SECTION("already cancelled")
    {
        CancellationToken token;
        token.cancel();
        CHECK_FALSE(layoutScore(score, settingsFor(800.0), kMetrics, &token).has_value());
    }
    SECTION("cancelled in the middle")
    {
        for (const std::uint64_t polls : {2u, 5u, 20u, 100u})
        {
            CancellationToken token;
            token.cancelAfterPolls(polls);
            INFO("polls=" << polls);
            CHECK_FALSE(layoutScore(score, settingsFor(800.0), kMetrics, &token).has_value());
        }
    }
    SECTION("a token that never fires")
    {
        CancellationToken token;
        CHECK(layoutScore(makeScore(30), settingsFor(800.0), kMetrics, &token).has_value());
    }
}

TEST_CASE("Layout: 1000 bars lay out quickly", "[layout][performance]")
{
    const auto score = makeScore(1000);
    const auto settings = settingsFor(1200.0);

    double best = std::numeric_limits<double>::max();
    std::size_t systems = 0;
    for (int run = 0; run < 3; ++run)
    {
        const auto start = std::chrono::steady_clock::now();
        auto layout = layoutScore(score, settings, kMetrics);
        const auto end = std::chrono::steady_clock::now();
        REQUIRE(layout.has_value());
        systems = layout->systems.size();
        best = std::min(best, std::chrono::duration<double, std::milli>(end - start).count());
    }
    WARN("1000 bars, best of 3: " << best << " ms, " << systems << " systems");
    CHECK(systems > 50);
#ifdef NDEBUG
    CHECK(best < 200.0);
#else
    CHECK(best < 3000.0); // unoptimised builds are an order of magnitude slower
#endif
}

// ---------------------------------------------------------------------------------------------
// Cursor mapping
// ---------------------------------------------------------------------------------------------

TEST_CASE("Cursor mapping: x is interpolated between onsets and up to the bar line", "[layout][cursor]")
{
    const auto score = makeScore(12);
    const auto layout = mustLayout(score, settingsFor(700.0));

    for (int barIndex = 0; barIndex < 12; ++barIndex)
    {
        const auto onset0 = locateCursor(layout, barIndex, 0.0);
        REQUIRE(onset0.has_value());
        const auto& system = layout.systems[onset0->systemIndex];
        const auto& bar = system.bars[onset0->barIndexInSystem];
        REQUIRE(bar.masterBarIndex == barIndex);
        REQUIRE(bar.beats.size() == 4);

        // On an onset the cursor is exactly at the beat.
        for (const auto& beat : bar.beats)
            CHECK(locateCursor(layout, barIndex, beat.offsetPpqInBar)->x == Approx(beat.x).margin(1.0e-3));

        // Halfway between two onsets.
        for (std::size_t i = 0; i + 1 < bar.beats.size(); ++i)
        {
            const double ppq = (bar.beats[i].offsetPpqInBar + bar.beats[i + 1].offsetPpqInBar) * 0.5;
            const float expected = (bar.beats[i].x + bar.beats[i + 1].x) * 0.5f;
            CHECK(locateCursor(layout, barIndex, ppq)->x == Approx(expected).margin(1.0e-3));
        }

        // Halfway between the last onset and the end of the bar.
        const double lastOffset = bar.beats.back().offsetPpqInBar;
        const double middle = (lastOffset + bar.lengthPpq) * 0.5;
        CHECK(locateCursor(layout, barIndex, middle)->x == Approx((bar.beats.back().x + bar.endX) * 0.5f).margin(1.0e-3));
        CHECK(locateCursor(layout, barIndex, bar.lengthPpq)->x == Approx(bar.endX).margin(1.0e-3));

        const auto placement = locateCursor(layout, barIndex, 1.5);
        CHECK(placement->barRect == bar.rect);
        CHECK(placement->lineTop == system.staffTop);
        CHECK(placement->lineBottom == system.staffBottom);
        CHECK(placement->systemBounds == system.bounds);
    }
}

TEST_CASE("Cursor mapping: x never decreases inside a bar", "[layout][cursor]")
{
    const auto score = loadFixtureModel("rhythm");
    const auto layout = mustLayout(score, settingsFor(800.0, 1.0, firstTabTrackIndex(score)));
    for (const auto& system : layout.systems)
        for (const auto& bar : system.bars)
        {
            float previous = -1.0f;
            for (int step = 0; step <= 64; ++step)
            {
                const double ppq = bar.lengthPpq * step / 64.0;
                const auto placement = locateCursor(layout, bar.masterBarIndex, ppq);
                REQUIRE(placement.has_value());
                CHECK(placement->x >= previous);
                CHECK(placement->x >= bar.rect.x);
                CHECK(placement->x <= bar.endX + 0.001f);
                previous = placement->x;
            }
        }
}

TEST_CASE("Cursor mapping: edge cases", "[layout][cursor]")
{
    const auto score = makeScore(5);
    const auto layout = mustLayout(score, settingsFor(700.0));

    SECTION("out of range and clamped")
    {
        CHECK_FALSE(locateCursor(layout, -1, 0.0).has_value());
        CHECK_FALSE(locateCursor(layout, 5, 0.0).has_value());
        CHECK_FALSE(locateCursor(layout, std::numeric_limits<int>::max(), 0.0).has_value());

        const auto start = locateCursor(layout, 2, 0.0);
        const auto before = locateCursor(layout, 2, -100.0);
        const auto nan = locateCursor(layout, 2, std::numeric_limits<double>::quiet_NaN());
        REQUIRE(start.has_value());
        CHECK(before->x == start->x);
        CHECK(nan->x == start->x);

        const auto end = locateCursor(layout, 2, 4.0);
        CHECK(locateCursor(layout, 2, 1.0e9)->x == end->x);
        CHECK(locateCursor(layout, 2, std::numeric_limits<double>::infinity())->x == end->x);
        CHECK(locateCursor(layout, 2, -std::numeric_limits<double>::infinity())->x == start->x);
    }
    SECTION("the first bar of a system and the last bar of a system")
    {
        for (const auto& system : layout.systems)
        {
            CHECK(locateCursor(layout, system.bars.front().masterBarIndex, 0.0)->barIndexInSystem == 0);
            CHECK(locateCursor(layout, system.bars.back().masterBarIndex, 0.0)->barIndexInSystem == system.bars.size() - 1);
        }
    }
    SECTION("a layout that is not ok has no cursor")
    {
        LayoutResult empty;
        empty.status = LayoutStatus::UnsupportedTrack;
        CHECK_FALSE(locateCursor(empty, 0, 0.0).has_value());
        LayoutResult noSystems;
        CHECK_FALSE(locateCursor(noSystems, 0, 0.0).has_value());
    }
}

TEST_CASE("Cursor mapping: a ScorePosition of the sync mapper", "[layout][cursor]")
{
    auto score = makeScore(6);
    score.masterBars[2].repeatStart = true;
    score.masterBars[4].repeatEndCount = 2;
    const PlaybackTimeline timeline(score, expandRepeats(score).bars);
    const SyncSettings settings;
    const SyncMapper mapper(timeline, score, settings);
    const auto layout = mustLayout(score, settingsFor(900.0));

    // The repeated bars (2..4) are played twice but exist once in the layout: both passes land on the
    // same place.
    const double firstPassStart = timeline.entries()[2].startPpq;
    const double secondPass = timeline.entries()[5].startPpq;
    REQUIRE(timeline.entries()[5].masterBarIndex == 2);
    const auto a = locateCursor(layout, mapper.map(firstPassStart + 1.0));
    const auto b = locateCursor(layout, mapper.map(secondPass + 1.0));
    REQUIRE(a.has_value());
    REQUIRE(b.has_value());
    CHECK(a->x == b->x);
    CHECK(a->barRect == b->barRect);

    // Before the start and after the end keep a valid place.
    const auto before = locateCursor(layout, mapper.map(-50.0));
    const auto after = locateCursor(layout, mapper.map(1.0e6));
    REQUIRE(before.has_value());
    REQUIRE(after.has_value());
    CHECK(before->x == locateCursor(layout, 0, 0.0)->x);
    CHECK(after->x == locateCursor(layout, 5, 4.0)->x);

    ScorePosition none;
    CHECK_FALSE(locateCursor(layout, none).has_value());
}

// ---------------------------------------------------------------------------------------------
// Scrolling policy
// ---------------------------------------------------------------------------------------------

TEST_CASE("Scroll policy: page mode jumps when the system nears the bottom", "[layout][scroll]")
{
    ScrollGeometry g;
    g.viewTop = 0.0;
    g.viewHeight = 600.0;
    g.contentHeight = 5000.0;

    SECTION("a system well inside the view: stay")
    {
        g.systemTop = 100.0;
        g.systemBottom = 220.0;
        CHECK_FALSE(autoScrollTarget(AutoScrollMode::Page, g).has_value());
    }
    SECTION("a system within half its height of the bottom: put it at the top")
    {
        g.systemTop = 440.0;
        g.systemBottom = 560.0;
        const auto target = autoScrollTarget(AutoScrollMode::Page, g);
        REQUIRE(target.has_value());
        CHECK(*target == Approx(440.0 - kPageScrollTopMargin));
    }
    SECTION("a system below the view")
    {
        g.systemTop = 1000.0;
        g.systemBottom = 1120.0;
        CHECK(*autoScrollTarget(AutoScrollMode::Page, g) == Approx(1000.0 - kPageScrollTopMargin));
    }
    SECTION("a system above the view")
    {
        g.viewTop = 2000.0;
        g.systemTop = 100.0;
        g.systemBottom = 220.0;
        CHECK(*autoScrollTarget(AutoScrollMode::Page, g) == Approx(100.0 - kPageScrollTopMargin));
    }
    SECTION("the target is clamped to the content")
    {
        g.contentHeight = 700.0;
        g.systemTop = 560.0;
        g.systemBottom = 690.0;
        CHECK(*autoScrollTarget(AutoScrollMode::Page, g) == Approx(100.0));
    }
    SECTION("a view that cannot show the system does not re-trigger once it is at the top")
    {
        g.viewHeight = 100.0;
        g.systemTop = 8.0;
        g.systemBottom = 128.0;
        g.viewTop = 0.0;
        CHECK_FALSE(autoScrollTarget(AutoScrollMode::Page, g).has_value());
        g.systemTop = 500.0;
        g.systemBottom = 620.0;
        g.viewTop = 492.0;
        CHECK_FALSE(autoScrollTarget(AutoScrollMode::Page, g).has_value());
    }
}

TEST_CASE("Scroll policy: smooth mode centres the system", "[layout][scroll]")
{
    ScrollGeometry g;
    g.viewTop = 0.0;
    g.viewHeight = 600.0;
    g.contentHeight = 5000.0;
    g.systemTop = 1000.0;
    g.systemBottom = 1120.0;

    const auto target = autoScrollTarget(AutoScrollMode::Smooth, g);
    REQUIRE(target.has_value());
    CHECK(*target == Approx(1060.0 - 300.0));

    // Already there: no jitter.
    g.viewTop = *target;
    CHECK_FALSE(autoScrollTarget(AutoScrollMode::Smooth, g).has_value());
    g.viewTop = *target + 0.4;
    CHECK_FALSE(autoScrollTarget(AutoScrollMode::Smooth, g).has_value());

    // The first system cannot be centred: clamped to the top.
    g.systemTop = 0.0;
    g.systemBottom = 120.0;
    g.viewTop = 0.0;
    CHECK_FALSE(autoScrollTarget(AutoScrollMode::Smooth, g).has_value());
}

TEST_CASE("Scroll policy: smooth mode puts a system taller than the view at the top", "[layout][scroll][multitrack]")
{
    ScrollGeometry g;
    g.viewTop = 0.0;
    g.viewHeight = 400.0;
    g.contentHeight = 5000.0;
    g.systemTop = 1000.0;
    g.systemBottom = 1600.0; // 600 high: several tracks in a small window

    // Centring would put the middle of the system in the middle of the view and hide
    // both of its ends: the top is aligned.
    const auto target = autoScrollTarget(AutoScrollMode::Smooth, g);
    REQUIRE(target.has_value());
    CHECK(*target == Approx(1000.0 - kPageScrollTopMargin));

    // It depends on the system only: the view does not move once it is there, wherever the cursor is inside the system.
    g.viewTop = *target;
    CHECK_FALSE(autoScrollTarget(AutoScrollMode::Smooth, g).has_value());
    g.viewTop = *target + 0.4;
    CHECK_FALSE(autoScrollTarget(AutoScrollMode::Smooth, g).has_value());

    // A system that fits is centred as before, including one exactly as high as the view.
    g.viewTop = 0.0;
    g.systemBottom = 1400.0; // 400 high
    CHECK(*autoScrollTarget(AutoScrollMode::Smooth, g) == Approx(1200.0 - 200.0));
    g.systemBottom = 1300.0;
    CHECK(*autoScrollTarget(AutoScrollMode::Smooth, g) == Approx(1150.0 - 200.0));

    // The first system of the page is clamped to the top.
    g.systemTop = 0.0;
    g.systemBottom = 600.0;
    g.viewTop = 0.0;
    CHECK_FALSE(autoScrollTarget(AutoScrollMode::Smooth, g).has_value());

    // The end of the page clamps the target.
    g.contentHeight = 1500.0;
    g.systemTop = 1300.0;
    g.systemBottom = 1500.0;
    CHECK(*autoScrollTarget(AutoScrollMode::Smooth, g) == Approx(1100.0)); // contentHeight - viewHeight
}

TEST_CASE("Scroll policy: invalid geometry never scrolls", "[layout][scroll]")
{
    ScrollGeometry g;
    g.viewHeight = 0.0;
    g.systemBottom = 10.0;
    CHECK_FALSE(autoScrollTarget(AutoScrollMode::Page, g).has_value());
    g.viewHeight = 100.0;
    g.systemTop = std::numeric_limits<double>::quiet_NaN();
    CHECK_FALSE(autoScrollTarget(AutoScrollMode::Smooth, g).has_value());
    g.systemTop = 20.0;
    g.systemBottom = 10.0; // inverted
    CHECK_FALSE(autoScrollTarget(AutoScrollMode::Page, g).has_value());
}

TEST_CASE("Scroll policy: smooth steps converge monotonically without overshoot", "[layout][scroll]")
{
    double position = 0.0;
    const double target = 400.0;
    double previous = position;
    int frames = 0;
    while (position != target && frames < 600)
    {
        position = smoothScrollStep(position, target, 1.0 / 60.0);
        CHECK(position >= previous);
        CHECK(position <= target);
        previous = position;
        ++frames;
    }
    CHECK(position == target);
    CHECK(frames < 120);

    // Frame rate independence: two half steps are the same as one whole step.
    const double whole = smoothScrollStep(0.0, 100.0, 0.032);
    const double halves = smoothScrollStep(smoothScrollStep(0.0, 100.0, 0.016), 100.0, 0.016);
    CHECK(whole == Approx(halves).epsilon(1.0e-9));

    // Degenerate input.
    CHECK(smoothScrollStep(10.0, 50.0, 0.0) == 10.0);
    CHECK(smoothScrollStep(10.0, 50.0, -1.0) == 10.0);
    CHECK(smoothScrollStep(10.0, 50.0, std::numeric_limits<double>::quiet_NaN()) == 10.0);
    CHECK(smoothScrollStep(10.0, 10.3, 0.016) == 10.3);
    CHECK(smoothScrollStep(0.0, 100.0, 1.0, 0.0) == 100.0); // zero time constant: immediate
    CHECK(smoothScrollStep(std::numeric_limits<double>::quiet_NaN(), 5.0, 0.016) == 5.0);
}

// ---------------------------------------------------------------------------------------------
// Golden snapshot
// ---------------------------------------------------------------------------------------------

TEST_CASE("Layout: simple_44 matches the golden snapshot", "[layout][golden]")
{
    const auto score = loadFixtureModel("simple_44");
    const auto layout = mustLayout(score, settingsFor(520.0, 1.0, firstTabTrackIndex(score)));
    const std::string actual = dumpLayout(layout);

    const auto golden = juce::File(juce::String::fromUTF8(TSS_FIXTURES_DIR)).getChildFile("simple_44.layout.txt");

    // Set TSS_UPDATE_GOLDEN=1 to rewrite the file after a deliberate layout change; review the diff.
    if (juce::SystemStats::getEnvironmentVariable("TSS_UPDATE_GOLDEN", {}) == "1")
    {
        std::ofstream out(golden.getFullPathName().toStdString(), std::ios::binary | std::ios::trunc);
        out << actual;
    }

    REQUIRE(golden.existsAsFile());
    CHECK(normaliseNewlines(readTextFile(golden)) == actual);
}
