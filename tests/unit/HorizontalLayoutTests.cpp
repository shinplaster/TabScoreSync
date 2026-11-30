// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// Tests of the row layout (Phase 4a): LayoutMode::Horizontal, one row of bars at their natural width, cut into
// segments (SystemLayout entries side by side) that join without a seam.

#include "TestSupport.h"

#include "core/layout/BarHitTest.h"
#include "core/layout/CursorMapping.h"
#include "core/layout/FontMetrics.h"
#include "core/layout/LayoutDump.h"
#include "core/layout/LayoutEngine.h"
#include "core/layout/PrimitiveBounds.h"
#include "core/layout/RowScrollAnchor.h"
#include "core/layout/SmuflMetrics.h"
#include "core/layout/ScrollPolicy.h"
#include "core/state/PluginState.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <variant>
#include <vector>

using namespace tss::test;
using Catch::Approx;

namespace
{

const FontMetrics kMetrics = FontMetrics::nominal();

LayoutSettings rowSettings(double zoom = 1.0, double width = 900.0)
{
    LayoutSettings settings;
    settings.zoom = zoom;
    settings.availableWidth = width;
    settings.mode = LayoutMode::Horizontal;
    return settings;
}

LayoutSettings pageSettings(double width)
{
    LayoutSettings settings;
    settings.availableWidth = width;
    return settings;
}

LayoutResult mustLayout(const ScoreModel& score, const LayoutSettings& settings)
{
    auto result = layoutScore(score, settings, kMetrics);
    REQUIRE(result.has_value());
    return std::move(*result);
}

Note makeNote(int string, int fret)
{
    Note note;
    note.string = string;
    note.fret = fret;
    return note;
}

Beat makeBeat(Rational start, int valueDen, std::vector<Note> notes)
{
    Beat beat;
    beat.start = start;
    beat.noteValue = Rational(1, valueDen);
    beat.duration = beat.noteValue;
    beat.notes = std::move(notes);
    return beat;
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

/** `barCount` bars of two quarter notes on string 2; `configure(bar, first, last)` may change the two notes. */
ScoreModel makeBars(int barCount, const std::function<void(int, Note&, Note&)>& configure = {},
                    const std::function<void(int, MasterBar&)>& configureMaster = {})
{
    ScoreModel score;
    Track track = makeGuitarTrack();
    for (int b = 0; b < barCount; ++b)
    {
        MasterBar master;
        if (configureMaster)
            configureMaster(b, master);
        score.masterBars.push_back(master);

        Note first = makeNote(2, 1 + b % 5);
        Note last = makeNote(2, 5);
        if (configure)
            configure(b, first, last);
        Voice voice;
        voice.beats.push_back(makeBeat(Rational(0, 1), 4, {first}));
        voice.beats.push_back(makeBeat(Rational(1, 2), 4, {last}));
        Bar bar;
        bar.voices.push_back(std::move(voice));
        track.staves[0].bars.push_back(std::move(bar));
    }
    score.tracks.push_back(std::move(track));
    return score;
}

/** Bars of 4/4 with four quarter notes. */
ScoreModel makeQuarters(int barCount)
{
    ScoreModel score;
    Track track = makeGuitarTrack();
    for (int b = 0; b < barCount; ++b)
    {
        score.masterBars.push_back(MasterBar{});
        Voice voice;
        for (int i = 0; i < 4; ++i)
            voice.beats.push_back(makeBeat(Rational(i, 4), 4, {makeNote(b % 6 + 1, (b + i) % 22)}));
        Bar bar;
        bar.voices.push_back(std::move(voice));
        track.staves[0].bars.push_back(std::move(bar));
    }
    score.tracks.push_back(std::move(track));
    return score;
}

std::size_t countPrimitives(const LayoutResult& layout)
{
    std::size_t total = 0;
    for (const auto& system : layout.systems)
        total += system.primitives.size();
    return total;
}

bool samePath(const Path& a, const Path& b)
{
    if (a.segments.size() != b.segments.size() || a.fill != b.fill || a.thickness != b.thickness || a.dashOn != b.dashOn)
        return false;
    for (std::size_t i = 0; i < a.segments.size(); ++i)
    {
        const auto& x = a.segments[i];
        const auto& y = b.segments[i];
        if (x.kind != y.kind || x.x1 != y.x1 || x.y1 != y.y1 || x.x2 != y.x2 || x.y2 != y.y2 || x.x3 != y.x3 || x.y3 != y.y3)
            return false;
    }
    return true;
}

/** A path of the row with the segments that hold a copy of it. */
struct DistinctPath
{
    Path path;
    std::vector<std::size_t> segments;
};

/** The filled (or the stroked) paths of a layout, each distinct path once. */
std::vector<DistinctPath> distinctPaths(const LayoutResult& layout, bool filled)
{
    std::vector<DistinctPath> out;
    for (std::size_t s = 0; s < layout.systems.size(); ++s)
        for (const auto& primitive : layout.systems[s].primitives)
            if (const auto* path = std::get_if<Path>(&primitive))
            {
                if (path->fill != filled)
                    continue;
                bool found = false;
                for (auto& known : out)
                    if (samePath(known.path, *path))
                    {
                        if (known.segments.back() != s)
                            known.segments.push_back(s);
                        found = true;
                        break;
                    }
                if (!found)
                    out.push_back({*path, {s}});
            }
    return out;
}

/** The texts of one role, each distinct (text, x, y) once, in drawing order. */
std::vector<std::string> distinctTexts(const LayoutResult& layout, TextRole role)
{
    std::set<std::tuple<std::string, float, float>> seen;
    std::vector<std::string> out;
    for (const auto& system : layout.systems)
        for (const auto& primitive : system.primitives)
            if (const auto* text = std::get_if<Text>(&primitive))
                if (hasRole(*text, role) && seen.insert({text->utf8, text->x, text->y}).second)
                    out.push_back(text->utf8);
    return out;
}

constexpr float kTol = 0.02f;

/** Tolerance at x: floats near a million px are 1/16 px apart. */
float tolAt(float x)
{
    return std::max(kTol, std::abs(x) * 4.0e-7f);
}

/** The invariants of a row: one band, contiguous segments, whole bars in order. */
void checkRow(const ScoreModel& score, const LayoutResult& layout, bool expectAllBars = true)
{
    REQUIRE(layout.ok());
    REQUIRE(layout.mode == LayoutMode::Horizontal);
    REQUIRE_FALSE(layout.systems.empty());
    CHECK(layout.pageWidth == layout.totalWidth);

    int expected = 0;
    float previousRight = 0.0f;
    for (std::size_t s = 0; s < layout.systems.size(); ++s)
    {
        const auto& segment = layout.systems[s];
        // The same band: one row.
        CHECK(segment.bounds.y == layout.systems[0].bounds.y);
        CHECK(segment.bounds.h == layout.systems[0].bounds.h);
        CHECK(segment.staffTop == layout.systems[0].staffTop);
        CHECK(segment.staffBottom == layout.systems[0].staffBottom);
        // Side by side.
        CHECK(segment.bounds.x == Approx(previousRight).margin(tolAt(previousRight)));
        previousRight = segment.bounds.right();
        CHECK(segment.bounds.w > 0.0f);
        CHECK(segment.primitiveEstimate >= segment.primitives.size());
        CHECK(segment.primitives.size() <= kMaxLayoutSystemPrimitives);

        REQUIRE_FALSE(segment.bars.empty());
        for (std::size_t i = 0; i < segment.bars.size(); ++i)
        {
            const auto& bar = segment.bars[i];
            if (expectAllBars)
                CHECK(bar.masterBarIndex == expected);
            ++expected;
            CHECK(bar.rect.x >= segment.bounds.x - tolAt(bar.rect.x));
            CHECK(bar.rect.right() <= segment.bounds.right() + tolAt(bar.rect.right()));
            if (i > 0)
                CHECK(bar.rect.x == Approx(segment.bars[i - 1].rect.right()).margin(tolAt(bar.rect.x)));
        }
    }
    CHECK(previousRight == Approx(static_cast<float>(layout.totalWidth)).margin(tolAt(previousRight)));
    if (expectAllBars)
        CHECK(static_cast<std::size_t>(expected) == score.masterBars.size());
}

} // namespace

// ---------------------------------------------------------------------------------------------
// Settings
// ---------------------------------------------------------------------------------------------

TEST_CASE("Row: the width is not part of a horizontal request, but of a page request", "[layout][row]")
{
    const LayoutSettings a = rowSettings(1.0, 640.0);
    const LayoutSettings b = rowSettings(1.0, 1920.0);
    CHECK_FALSE(a == b);
    CHECK(a.normalized() == b.normalized());
    CHECK_FALSE(a.normalized() == rowSettings(1.5, 640.0).normalized()); // the zoom still counts

    const LayoutSettings page1 = pageSettings(640.0);
    const LayoutSettings page2 = pageSettings(1920.0);
    CHECK_FALSE(page1.normalized() == page2.normalized());
    CHECK(page1.normalized() == page1);

    CHECK_FALSE(rowSettings().normalized() == pageSettings(LayoutSettings::kMinWidth).normalized()); // the mode counts
}

// ---------------------------------------------------------------------------------------------
// The shape of the row
// ---------------------------------------------------------------------------------------------

TEST_CASE("Row: bars lie in one band, in segments side by side that cover the whole width", "[layout][row]")
{
    const auto score = makeQuarters(300);
    const auto layout = mustLayout(score, rowSettings());
    checkRow(score, layout);
    REQUIRE(layout.systems.size() > 5);
    CHECK_FALSE(layout.truncated);
    CHECK(layout.systems[0].bounds.x == 0.0f);
    CHECK(layout.headerWidth == Approx(layout.systems[0].bars[0].rect.x).margin(kTol));
    CHECK(layout.headerWidth > 0.0f);
}

TEST_CASE("Row: segments are at most the target width, except a single bar", "[layout][row]")
{
    for (const double zoom : {0.5, 1.0, 2.0})
    {
        CAPTURE(zoom);
        const auto score = makeQuarters(400);
        const auto layout = mustLayout(score, rowSettings(zoom));
        checkRow(score, layout);
        for (const auto& segment : layout.systems)
            if (segment.bars.size() > 1)
                CHECK(segment.bounds.w <= static_cast<float>(kRowSegmentTargetWidth) + kTol);
        // And a segment is not closed early: adding the next bar would pass the target.
        for (std::size_t s = 0; s + 1 < layout.systems.size(); ++s)
        {
            const float withNext = layout.systems[s + 1].bars.front().rect.right() - layout.systems[s].bounds.x;
            CHECK(withNext > static_cast<float>(kRowSegmentTargetWidth));
        }
    }
}

TEST_CASE("Row: a bar wider than the target is a segment of its own", "[layout][row]")
{
    // Bars of 256 onsets are far wider than 2000 px.
    ScoreModel score;
    Track track = makeGuitarTrack();
    for (int b = 0; b < 5; ++b)
    {
        MasterBar master;
        master.timeSig = {64, 4};
        score.masterBars.push_back(master);
        Voice voice;
        for (int i = 0; i < 256; ++i)
            voice.beats.push_back(makeBeat(Rational(i, 64), 64, {makeNote(1 + i % 6, i % 20)}));
        Bar bar;
        bar.voices.push_back(std::move(voice));
        track.staves[0].bars.push_back(std::move(bar));
    }
    score.tracks.push_back(std::move(track));
    const auto layout = mustLayout(score, rowSettings());
    checkRow(score, layout);
    REQUIRE(layout.systems.size() == 5);
    for (const auto& segment : layout.systems)
    {
        CHECK(segment.bars.size() == 1);
        CHECK(segment.bounds.w > static_cast<float>(kRowSegmentTargetWidth));
    }
}

TEST_CASE("Row: bars keep their natural width whatever the window", "[layout][row]")
{
    const auto score = makeQuarters(30);
    const auto narrow = mustLayout(score, rowSettings(1.0, 200.0));
    const auto wide = mustLayout(score, rowSettings(1.0, 50000.0));
    CHECK(tss::core::dumpLayout(narrow) == tss::core::dumpLayout(wide)); // no justification, no wrapping

    // The natural width of a bar is what a page lays out when everything fits and nothing is stretched (the short last
    // system of a very wide page is not).
    const auto page = mustLayout(score, pageSettings(100000.0));
    REQUIRE(page.systems.size() == 1);
    std::vector<const BarLayout*> rowBars;
    for (const auto& segment : narrow.systems)
        for (const auto& bar : segment.bars)
            rowBars.push_back(&bar);
    REQUIRE(rowBars.size() == page.systems[0].bars.size());
    for (std::size_t i = 0; i < rowBars.size(); ++i)
        CHECK(rowBars[i]->rect.w == Approx(page.systems[0].bars[i].rect.w).margin(0.05));
}

TEST_CASE("Row: the staff runs from the start line to the last bar line, clef and names only at the start", "[layout][row]")
{
    const auto score = makeQuarters(120);
    const auto layout = mustLayout(score, rowSettings());
    checkRow(score, layout);
    REQUIRE(layout.systems.size() > 2);

    float lastBarEnd = 0.0f;
    for (const auto& segment : layout.systems)
        for (const auto& bar : segment.bars)
            lastBarEnd = std::max(lastBarEnd, bar.endX);

    float staffEnd = 0.0f;
    std::size_t clefs = 0;
    std::size_t tuningNames = 0;
    for (const auto& segment : layout.systems)
    {
        std::size_t staffLinesHere = 0;
        for (const auto& primitive : segment.primitives)
        {
            if (const auto* line = std::get_if<Line>(&primitive))
                if (line->y1 == line->y2 && line->x2 - line->x1 > 100.0f)
                {
                    ++staffLinesHere;
                    staffEnd = std::max(staffEnd, line->x2);
                    // One line over the whole row: every segment holds it, and it reaches through the segment.
                    CHECK(line->x1 <= std::max(segment.bounds.x, layout.headerWidth) + 1.0f);
                    CHECK(line->x2 >= segment.bounds.right() - 1.0f - static_cast<float>(layout.totalWidth - lastBarEnd));
                }
            if (const auto* glyph = std::get_if<Glyph>(&primitive))
                if (glyph->codepoint == 0xE06D) // the tab clef of 6 strings
                    ++clefs;
            if (const auto* text = std::get_if<Text>(&primitive))
                if (text->role == TextRole::TuningName)
                    ++tuningNames;
        }
        CHECK(staffLinesHere == 6);
    }
    CHECK(staffEnd == Approx(lastBarEnd).margin(0.1));
    CHECK(clefs == 1);
    CHECK(tuningNames == 6);
}

TEST_CASE("Row: the zoom scales the row like a page", "[layout][row][zoom]")
{
    const auto score = makeQuarters(60);
    const auto one = mustLayout(score, rowSettings(1.0));
    const auto two = mustLayout(score, rowSettings(2.0));
    CHECK(two.totalWidth == Approx(2.0 * one.totalWidth).margin(0.5));
    CHECK(two.totalHeight == Approx(2.0 * one.totalHeight).margin(0.5));
    CHECK(two.headerWidth == Approx(2.0 * one.headerWidth).margin(0.1));
}

TEST_CASE("Row: a page is still laid out as before", "[layout][row]")
{
    const auto score = makeQuarters(60);
    const auto page = mustLayout(score, pageSettings(900.0));
    CHECK(page.mode == LayoutMode::Page);
    CHECK(page.totalWidth == 900.0);
    CHECK(page.pageWidth == 900.0);
    for (const auto& system : page.systems)
        CHECK(system.bounds.x == 0.0f);
}

TEST_CASE("Row: every bar of the fixtures is in the row, in order", "[layout][row][fixtures]")
{
    for (const char* name : {"simple_44", "notation", "techniques", "rhythm", "repeats", "tempo", "alternate_endings", "multitrack"})
    {
        CAPTURE(name);
        auto loaded = loadFixture(name);
        REQUIRE(loaded.ok());
        LayoutSettings settings = rowSettings();
        settings.trackIndex = firstTabTrackIndex(*loaded.score);
        const auto layout = mustLayout(*loaded.score, settings);
        checkRow(*loaded.score, layout);
    }
}

TEST_CASE("Row: all segments have the height of the whole row", "[layout][row]")
{
    // A section name and a text only in the last bar: every segment still has room for them.
    const auto plain = mustLayout(makeQuarters(200), rowSettings());
    auto score = makeQuarters(200);
    score.masterBars.back().section = Section{"Z", "Outro"};
    score.tracks[0].staves[0].bars.back().voices[0].beats[0].effects.text = "Last bar text";
    const auto rich = mustLayout(score, rowSettings());
    checkRow(score, rich);
    REQUIRE(rich.systems.size() > 3);
    CHECK(rich.systems[0].bounds.h > plain.systems[0].bounds.h);
    for (const auto& segment : rich.systems)
    {
        CHECK(segment.bounds.h == rich.systems.back().bounds.h);
        CHECK(segment.staffTop == rich.systems.back().staffTop);
    }
    CHECK(rich.systems[0].staffTop > plain.systems[0].staffTop);
}

// ---------------------------------------------------------------------------------------------
// No seam at the edge of a segment
// ---------------------------------------------------------------------------------------------

TEST_CASE("Row: a primitive is in every segment that its ink can reach", "[layout][row][seam]")
{
    const auto score = makeQuarters(200);
    const auto layout = mustLayout(score, rowSettings());
    checkRow(score, layout);
    REQUIRE(layout.systems.size() > 3);

    std::size_t overEdge = 0;
    for (std::size_t s = 0; s < layout.systems.size(); ++s)
        for (const auto& primitive : layout.systems[s].primitives)
        {
            const RectF box = primitiveInkBounds(primitive);
            // It belongs to this segment: its box reaches the segment's range.
            CHECK(box.right() >= layout.systems[s].bounds.x - 4.0f);
            CHECK(box.x <= layout.systems[s].bounds.right() + 4.0f);
            if (s + 1 >= layout.systems.size())
                continue;
            const float edge = layout.systems[s].bounds.right();
            if (box.x < edge - 4.0f && box.right() > edge + 4.0f)
            {
                // A box over the edge: the next segment holds a copy (the same kind with the same box).
                ++overEdge;
                bool present = false;
                for (const auto& candidate : layout.systems[s + 1].primitives)
                    if (candidate.index() == primitive.index() && primitiveInkBounds(candidate) == box)
                    {
                        present = true;
                        break;
                    }
                CHECK(present);
            }
        }
    CHECK(overEdge > 0); // the staff lines at least
}

TEST_CASE("Row: a tie over a segment edge is one continuous arc, with no cut and no resumed number", "[layout][row][seam]")
{
    // Every bar ends with a tie to the first note of the next bar: one tie over every bar line, so one over every
    // segment edge as well.
    const auto score = makeBars(200,
                                [](int b, Note& first, Note& last)
                                {
                                    first.fret = 5;
                                    last.fret = 5;
                                    if (b > 0)
                                        first.tie = TieState::Destination;
                                    if (b < 199)
                                        last.tie = TieState::Origin;
                                });
    const auto layout = mustLayout(score, rowSettings());
    checkRow(score, layout);
    REQUIRE(layout.systems.size() > 2);

    const auto arcs = distinctPaths(layout, true);
    CHECK(arcs.size() == 199); // each tie once, whichever segment it is in
    std::size_t inTwoSegments = 0;
    for (const auto& arc : arcs)
    {
        // Every tie leaves the origin number (right of the middle of the bar that holds it) and arrives at the first
        // number of the next bar: none was cut at a bar line or resumed at the left edge of a bar.
        const float start = arc.path.segments[0].x1;
        const float end = arc.path.segments[1].x2;
        REQUIRE(end > start);
        bool startsAtOrigin = false;
        for (const auto& segment : layout.systems)
            for (const auto& bar : segment.bars)
                if (start > bar.rect.x + 0.5f * bar.rect.w && start < bar.endX)
                    startsAtOrigin = true;
        CHECK(startsAtOrigin);
        CHECK(end - start < 400.0f); // not a line across the row
        if (arc.segments.size() > 1)
        {
            ++inTwoSegments;
            for (std::size_t i = 1; i < arc.segments.size(); ++i)
                CHECK(arc.segments[i] == arc.segments[i - 1] + 1); // consecutive segments only
        }
    }
    // The ties that reach over an edge are in both of its segments (a tie ends right of the edge it starts left of
    // only when the edge is a bar line between its two bars: one per edge).
    CHECK(inTwoSegments >= layout.systems.size() - 1);
    // The destination number is in parentheses once per tie.
    const auto numbers = distinctTexts(layout, TextRole::FretNumber);
    CHECK(std::count(numbers.begin(), numbers.end(), "(5)") == 199);
}

TEST_CASE("Row: a legato slide over a segment edge has its label once, and its arc and line whole", "[layout][row][seam]")
{
    const auto score = makeBars(200,
                                [](int b, Note& first, Note& last)
                                {
                                    first.fret = 3;
                                    last.fret = 7;
                                    if (b < 199)
                                        last.effects.slides = SlideFlag::kLegato;
                                });
    const auto layout = mustLayout(score, rowSettings());
    checkRow(score, layout);
    REQUIRE(layout.systems.size() > 2);

    // One "sl." per slide: the label is not drawn again where a segment resumes the slide.
    const auto labels = distinctTexts(layout, TextRole::TechniqueLabel);
    CHECK(std::count(labels.begin(), labels.end(), "sl.") == 199);
    CHECK(distinctPaths(layout, true).size() == 199);
    // The diagonal slide lines: one per slide.
    std::set<std::tuple<float, float, float, float>> slides;
    for (const auto& segment : layout.systems)
        for (const auto& primitive : segment.primitives)
            if (const auto* line = std::get_if<Line>(&primitive))
                if (line->y1 != line->y2 && line->x1 != line->x2)
                    slides.insert({line->x1, line->y1, line->x2, line->y2});
    CHECK(slides.size() == 199);
}

TEST_CASE("Row: a palm mute run over many segments is one label and a dashed line in every bar", "[layout][row][seam]")
{
    const auto score = makeBars(250,
                                [](int, Note& first, Note& last)
                                {
                                    first.effects.palmMute = true;
                                    last.effects.palmMute = true;
                                });
    const auto layout = mustLayout(score, rowSettings());
    checkRow(score, layout);
    REQUIRE(layout.systems.size() > 3);

    const auto labels = distinctTexts(layout, TextRole::TechniqueLabel);
    CHECK(std::count(labels.begin(), labels.end(), "P.M.") == 1);
    // The run is a dashed line in every bar (as in a page); each is whole, in the one segment of its bar.
    std::size_t dashed = 0;
    for (const auto& path : distinctPaths(layout, false))
        if (path.path.dashOn > 0.0f)
        {
            ++dashed;
            CHECK(path.segments.size() <= 2);
        }
    CHECK(dashed == 250);
    // The end of the run (a short vertical hook) is drawn once, at its end only.
    std::set<std::tuple<float, float, float, float>> hooks;
    for (const auto& segment : layout.systems)
        for (const auto& primitive : segment.primitives)
            if (const auto* line = std::get_if<Line>(&primitive))
                if (line->x1 == line->x2 && line->y2 > line->y1 && line->y2 - line->y1 < 8.0f)
                    hooks.insert({line->x1, line->y1, line->x2, line->y2});
    CHECK(hooks.size() == 1);
}

TEST_CASE("Row: an alternate ending bracket over many segments is one bracket", "[layout][row][seam]")
{
    const auto score = makeBars(250, {}, [](int, MasterBar& master) { master.alternateEndingsMask = 1; });
    const auto layout = mustLayout(score, rowSettings());
    checkRow(score, layout);
    REQUIRE(layout.systems.size() > 3);

    const auto labels = distinctTexts(layout, TextRole::EndingLabel);
    CHECK(labels.size() == 1); // one label, not one per segment
    const auto brackets = distinctPaths(layout, false);
    REQUIRE(brackets.size() == 1);
    const auto& bracket = brackets[0];
    // A hook at the start and at the end (the last bar of the score closes it): move, line (the hook), line (along), line (the hook).
    CHECK(bracket.path.segments.size() == 4);
    CHECK(bracket.segments.size() == layout.systems.size()); // a copy in every segment that it crosses
    const float left = bracket.path.segments[0].x1;
    const float right = bracket.path.segments[2].x1;
    CHECK(left < layout.systems[0].bars.front().rect.x + 5.0f);
    CHECK(right > static_cast<float>(layout.totalWidth) - 40.0f);
}

TEST_CASE("Row: consecutive endings share one height, and a bracket stops before its closing repeat", "[layout][row][ending]")
{
    // Bar 1: ending "1." closed by a repeat; bar 2: ending "2." (no repeat); the next bars have none.
    const auto score = makeBars(4, {},
                                [](int b, MasterBar& master)
                                {
                                    if (b == 1)
                                    {
                                        master.alternateEndingsMask = 1;
                                        master.repeatEndCount = 2;
                                    }
                                    if (b == 2)
                                        master.alternateEndingsMask = 2;
                                });
    for (const auto& settings : {rowSettings(), pageSettings(900.0)})
    {
        const auto layout = mustLayout(score, settings);
        REQUIRE(layout.ok());
        const auto brackets = distinctPaths(layout, false);
        std::vector<DistinctPath> endings;
        for (const auto& path : brackets)
            if (path.path.segments.size() >= 3 && path.path.segments[1].x1 == path.path.segments[0].x1)
                endings.push_back(path);
        REQUIRE(endings.size() == 2);
        // The same height (the line along the top of the bracket).
        CHECK(endings[0].path.segments[2].y1 == Approx(endings[1].path.segments[2].y1));
        // "1.": closed by a hook, its right end left of the dots of the repeat sign. "2.": open.
        CHECK(endings[0].path.segments.size() == 4);
        CHECK(endings[1].path.segments.size() == 3);
        float firstDot = 1.0e9f;
        float barLine = 0.0f;
        for (const auto& system : layout.systems)
        {
            for (const auto& primitive : system.primitives)
                if (const auto* glyph = std::get_if<Glyph>(&primitive))
                    if (glyph->codepoint == smufl::kRepeatDot)
                        firstDot = std::min(firstDot, glyph->x);
            for (const auto& bar : system.bars)
                if (bar.masterBarIndex == 2)
                    barLine = bar.endX;
        }
        CHECK(endings[0].path.segments[2].x1 < firstDot);
        // "2." ends at its own bar line, a little short of it (nothing closes it).
        CHECK(barLine - endings[1].path.segments[2].x1 < 5.0f);
    }
}

TEST_CASE("Row: a long free text has the whole row, not the edge of a segment", "[layout][row][seam]")
{
    auto score = makeQuarters(120);
    score.tracks[0].staves[0].bars[0].voices[0].beats[0].effects.text =
        "A text that is longer than a few hundred pixels of a page line but that has the whole row to itself, so it is "
        "not cut short and never gets dots";
    const auto layout = mustLayout(score, rowSettings());
    const auto texts = distinctTexts(layout, TextRole::FreeText);
    REQUIRE(texts.size() == 1);
    CHECK(texts[0].find("...") == std::string::npos);
}

// ---------------------------------------------------------------------------------------------
// Limits
// ---------------------------------------------------------------------------------------------

TEST_CASE("Row: the width of the row is capped and the rest is flagged as truncated", "[layout][row][robustness]")
{
    const auto score = makeQuarters(1800);
    const auto layout = mustLayout(score, rowSettings(8.0));
    CHECK(layout.truncated);
    checkRow(score, layout, false);
    CHECK(layout.totalWidth <= kMaxLayoutRowWidth + 1.0);
    CHECK(layout.totalWidth > 0.9 * kMaxLayoutRowWidth);
    int expected = 0;
    for (const auto& segment : layout.systems)
        for (const auto& bar : segment.bars)
        {
            CHECK(bar.masterBarIndex == expected++);
            CHECK(bar.endX <= static_cast<float>(kMaxLayoutRowWidth));
        }
    CHECK(static_cast<std::size_t>(expected) < score.masterBars.size()); // a prefix of the bars
    CHECK(countPrimitives(layout) <= kMaxLayoutPrimitives);
}

namespace
{

/** `barCount` bars of 1024 onsets with a chord of 12 strings on each (about 25,000 primitives per bar). */
ScoreModel denseScore(int barCount)
{
    ScoreModel score;
    Track track = makeGuitarTrack(12);
    for (int b = 0; b < barCount; ++b)
    {
        MasterBar master;
        master.timeSig = {255, 1};
        score.masterBars.push_back(master);
        Voice voice;
        for (int i = 0; i < 1024; ++i)
        {
            std::vector<Note> notes;
            for (int s = 1; s <= 12; ++s)
                notes.push_back(makeNote(s, (i + s) % 24));
            voice.beats.push_back(makeBeat(Rational(i, 1024), 1024, std::move(notes)));
        }
        Bar bar;
        bar.voices.push_back(std::move(voice));
        track.staves[0].bars.push_back(std::move(bar));
    }
    score.tracks.push_back(std::move(track));
    return score;
}

} // namespace

TEST_CASE("Row: no segment holds more than the system cap and the sum stays under the global cap", "[layout][row][robustness]")
{
    const auto score = denseScore(40);
    const auto layout = mustLayout(score, rowSettings(0.25));
    REQUIRE(layout.ok());
    for (const auto& segment : layout.systems)
    {
        CHECK(segment.primitives.size() <= kMaxLayoutSystemPrimitives);
        CHECK(segment.primitiveEstimate >= segment.primitives.size());
    }
    CHECK(countPrimitives(layout) <= kMaxLayoutPrimitives);
    CHECK(layout.systems.size() >= 20); // a bar or two per segment
    checkRow(score, layout, !layout.truncated);
}

TEST_CASE("Row: the global primitive cap stops the row", "[layout][row][robustness]")
{
    const auto score = denseScore(80);
    const auto layout = mustLayout(score, rowSettings(0.25));
    CHECK(layout.truncated);
    CHECK(countPrimitives(layout) <= kMaxLayoutPrimitives);
    checkRow(score, layout, false);
    int expected = 0;
    for (const auto& segment : layout.systems)
        for (const auto& bar : segment.bars)
            CHECK(bar.masterBarIndex == expected++);
}

TEST_CASE("Row: unusable input gives a status, as for a page", "[layout][row][robustness]")
{
    const ScoreModel empty;
    CHECK(mustLayout(empty, rowSettings()).status == LayoutStatus::EmptyScore);
    const auto score = makeQuarters(3);
    LayoutSettings settings = rowSettings();
    settings.trackIndex = 4;
    CHECK(mustLayout(score, settings).status == LayoutStatus::InvalidTrack);
    settings = rowSettings();
    settings.zoom = std::nan("");
    settings.availableWidth = -5.0;
    const auto clamped = mustLayout(score, settings);
    CHECK(clamped.ok());
    CHECK(clamped.zoom == 1.0);
}

// ---------------------------------------------------------------------------------------------
// Hit testing and the cursor
// ---------------------------------------------------------------------------------------------

TEST_CASE("Row: a click finds the bar across the segments", "[layout][row][hittest]")
{
    const auto score = makeQuarters(200);
    const auto layout = mustLayout(score, rowSettings());
    REQUIRE(layout.systems.size() > 3);

    for (const auto& segment : layout.systems)
        for (const auto& bar : segment.bars)
        {
            const float y = segment.bounds.y + 0.5f * segment.bounds.h;
            CHECK(hitTestBar(layout, bar.rect.x + 0.5f * bar.rect.w, y) == bar.masterBarIndex);
            CHECK(hitTestBar(layout, bar.rect.x, y) == bar.masterBarIndex); // the left edge belongs to the bar
            CHECK(hitTestBar(layout, bar.rect.x + 1.0f, segment.bounds.y + 1.0f) == bar.masterBarIndex); // top of the band
        }

    const auto& first = layout.systems.front();
    const float y = first.bounds.y + 0.5f * first.bounds.h;
    CHECK_FALSE(hitTestBar(layout, 5.0f, y).has_value());                                         // the clef and names
    CHECK_FALSE(hitTestBar(layout, layout.headerWidth - 1.0f, y).has_value());                    // still the header
    CHECK_FALSE(hitTestBar(layout, static_cast<float>(layout.totalWidth) + 5.0f, y).has_value()); // past the end
    CHECK_FALSE(hitTestBar(layout, -3.0f, y).has_value());
    CHECK_FALSE(hitTestBar(layout, 400.0f, first.bounds.y - 1.0f).has_value());        // above the row
    CHECK_FALSE(hitTestBar(layout, 400.0f, first.bounds.bottom() + 1.0f).has_value()); // below it
}

TEST_CASE("Row: the cursor is found in the segment of its bar", "[layout][row][cursor]")
{
    const auto score = makeQuarters(200);
    const auto layout = mustLayout(score, rowSettings());
    REQUIRE(layout.systems.size() > 3);

    float previousX = -1.0f;
    for (int bar = 0; bar < 200; bar += 7)
    {
        const auto place = locateCursor(layout, bar, 2.0);
        REQUIRE(place.has_value());
        const auto& segment = layout.systems[place->systemIndex];
        CHECK(segment.bars[place->barIndexInSystem].masterBarIndex == bar);
        CHECK(place->barRect.x >= segment.bounds.x - kTol);
        CHECK(place->barRect.right() <= segment.bounds.right() + kTol);
        CHECK(place->x > place->barRect.x);
        CHECK(place->x < place->barRect.right());
        CHECK(place->x > previousX); // always to the right of the one before: one row
        previousX = place->x;
        CHECK(place->systemBounds == segment.bounds);
        CHECK(place->lineTop == layout.systems[0].staffTop);
        CHECK(place->lineBottom == layout.systems[0].staffBottom);
    }
    CHECK_FALSE(locateCursor(layout, 200, 0.0).has_value());
}

// ---------------------------------------------------------------------------------------------
// Scroll policy along x
// ---------------------------------------------------------------------------------------------

TEST_CASE("Scroll policy (row): page mode puts the bar at the left when the cursor nears the right edge",
          "[layout][scroll][row]")
{
    HorizontalScrollGeometry g;
    g.viewLeft = 1000.0;
    g.viewWidth = 800.0;
    g.contentWidth = 20000.0;

    SECTION("a cursor well inside the view: stay")
    {
        g.barLeft = 1200.0;
        g.barRight = 1500.0;
        g.cursorX = 1300.0;
        CHECK_FALSE(autoScrollTargetX(AutoScrollMode::Page, g).has_value());
    }
    SECTION("a cursor in the last part of the view: the bar goes to the left edge")
    {
        g.barLeft = 1550.0;
        g.barRight = 1850.0;
        g.cursorX = 1720.0;
        const auto target = autoScrollTargetX(AutoScrollMode::Page, g);
        REQUIRE(target.has_value());
        CHECK(*target == Approx(1550.0 - kRowScrollLeftPadding));
    }
    SECTION("a cursor beyond the right edge")
    {
        g.barLeft = 4000.0;
        g.barRight = 4300.0;
        g.cursorX = 4100.0;
        CHECK(*autoScrollTargetX(AutoScrollMode::Page, g) == Approx(4000.0 - kRowScrollLeftPadding));
    }
    SECTION("a cursor left of the view")
    {
        g.barLeft = 100.0;
        g.barRight = 400.0;
        g.cursorX = 200.0;
        CHECK(*autoScrollTargetX(AutoScrollMode::Page, g) == Approx(100.0 - kRowScrollLeftPadding));
    }
    SECTION("a pinned header: the bar lands right of it")
    {
        g.pinnedHeaderWidth = 120.0;
        g.barLeft = 1550.0;
        g.barRight = 1850.0;
        g.cursorX = 1720.0;
        CHECK(*autoScrollTargetX(AutoScrollMode::Page, g) == Approx(1550.0 - 120.0 - kRowScrollLeftPadding));
    }
    SECTION("a cursor under the pinned header counts as outside the view")
    {
        g.pinnedHeaderWidth = 120.0;
        g.barLeft = 1010.0;
        g.barRight = 1300.0;
        g.cursorX = 1060.0;
        CHECK(autoScrollTargetX(AutoScrollMode::Page, g).has_value());
        g.pinnedHeaderWidth = 0.0;
        CHECK_FALSE(autoScrollTargetX(AutoScrollMode::Page, g).has_value());
    }
    SECTION("clamped at both ends")
    {
        g.barLeft = 19900.0;
        g.barRight = 20000.0;
        g.cursorX = 19950.0;
        CHECK(*autoScrollTargetX(AutoScrollMode::Page, g) == Approx(20000.0 - 800.0));
        g.viewLeft = 500.0;
        g.barLeft = 4.0;
        g.barRight = 300.0;
        g.cursorX = 100.0;
        CHECK(*autoScrollTargetX(AutoScrollMode::Page, g) == 0.0);
    }
    SECTION("no scroll when the target is where the view already is")
    {
        g.barLeft = g.viewLeft + kRowScrollLeftPadding;
        g.barRight = g.barLeft + 700.0; // a bar that just fits: its cursor reaches the edge inside the view
        g.cursorX = g.viewLeft + 790.0;
        CHECK_FALSE(autoScrollTargetX(AutoScrollMode::Page, g).has_value());
        CHECK_FALSE(forcedPageTargetX(g).has_value());
    }
}

TEST_CASE("Scroll policy (row): smooth mode keeps the cursor a third of the way in", "[layout][scroll][row]")
{
    HorizontalScrollGeometry g;
    g.viewLeft = 0.0;
    g.viewWidth = 900.0;
    g.contentWidth = 30000.0;
    g.barLeft = 5000.0;
    g.barRight = 5300.0;
    g.cursorX = 5100.0;

    const auto target = autoScrollTargetX(AutoScrollMode::Smooth, g);
    REQUIRE(target.has_value());
    CHECK(*target == Approx(5100.0 - 300.0));

    g.pinnedHeaderWidth = 150.0;
    CHECK(*autoScrollTargetX(AutoScrollMode::Smooth, g) == Approx(5100.0 - 150.0 - (900.0 - 150.0) / 3.0));

    // It follows the cursor, not only the bar.
    g.cursorX = 5200.0;
    CHECK(*autoScrollTargetX(AutoScrollMode::Smooth, g) == Approx(5200.0 - 150.0 - 250.0));

    // Clamped at both ends.
    g.cursorX = 100.0;
    g.viewLeft = 300.0;
    CHECK(*autoScrollTargetX(AutoScrollMode::Smooth, g) == 0.0);
    g.cursorX = 29900.0;
    g.viewLeft = 0.0;
    CHECK(*autoScrollTargetX(AutoScrollMode::Smooth, g) == Approx(30000.0 - 900.0));

    // Nothing to do when it is there already.
    g.cursorX = 5100.0;
    g.pinnedHeaderWidth = 0.0;
    g.viewLeft = 4800.2;
    CHECK_FALSE(autoScrollTargetX(AutoScrollMode::Smooth, g).has_value());
}

TEST_CASE("Scroll policy (row): the forced target and invalid geometry", "[layout][scroll][row]")
{
    HorizontalScrollGeometry g;
    g.viewLeft = 0.0;
    g.viewWidth = 800.0;
    g.contentWidth = 10000.0;
    g.barLeft = 3000.0;
    g.barRight = 3300.0;
    g.cursorX = 3100.0;
    g.pinnedHeaderWidth = 100.0;

    CHECK(*forcedPageTargetX(g) == Approx(3000.0 - 100.0 - kRowScrollLeftPadding));
    g.viewLeft = 3000.0 - 100.0 - kRowScrollLeftPadding + 0.5;
    CHECK_FALSE(forcedPageTargetX(g).has_value()); // already there

    // A header that would leave no room is limited to half the view.
    g.viewLeft = 0.0;
    g.pinnedHeaderWidth = 5000.0;
    CHECK(*forcedPageTargetX(g) == Approx(3000.0 - 400.0 - kRowScrollLeftPadding));

    HorizontalScrollGeometry bad = g;
    bad.viewWidth = 0.0;
    CHECK_FALSE(autoScrollTargetX(AutoScrollMode::Page, bad).has_value());
    CHECK_FALSE(forcedPageTargetX(bad).has_value());
    bad = g;
    bad.cursorX = std::nan("");
    CHECK_FALSE(autoScrollTargetX(AutoScrollMode::Smooth, bad).has_value());
    bad = g;
    bad.barRight = bad.barLeft - 1.0;
    CHECK_FALSE(forcedPageTargetX(bad).has_value());
}

// ---------------------------------------------------------------------------------------------
// Strict limits (review round 1)
// ---------------------------------------------------------------------------------------------

namespace
{

/** `barCount` bars of 1024 onsets and 12 strings in which every note is tied to the next bar: thousands of arcs cross each bar line. */
ScoreModel tiedDenseScore(int barCount)
{
    auto score = denseScore(barCount);
    for (int b = 0; b < barCount; ++b)
        for (auto& beat : score.tracks[0].staves[0].bars[static_cast<std::size_t>(b)].voices[0].beats)
            for (auto& note : beat.notes)
                note.tie = b + 1 < barCount ? TieState::Origin : TieState::None;
    return score;
}

} // namespace

TEST_CASE("Row: the primitives that reach into a segment from the bars before count against its cap", "[layout][row][robustness]")
{
    const auto score = tiedDenseScore(24);
    const auto layout = mustLayout(score, rowSettings(0.25));
    REQUIRE(layout.ok());
    CHECK(layout.systems.size() >= 12);
    std::size_t total = 0;
    for (const auto& segment : layout.systems)
    {
        CHECK(segment.primitives.size() <= kMaxLayoutSystemPrimitives);
        CHECK(segment.primitiveEstimate == segment.primitives.size());
        total += segment.primitives.size();
    }
    CHECK(total <= kMaxLayoutPrimitives);
    checkRow(score, layout, !layout.truncated);
}

TEST_CASE("Row: the width cap holds for every bar after the first, also when the bars are wide", "[layout][row][robustness]")
{
    // Bars of 256 onsets (a few thousand px each): a row of them is cut by the width cap, never past it.
    ScoreModel score;
    Track track = makeGuitarTrack();
    for (int b = 0; b < 400; ++b)
    {
        MasterBar master;
        master.timeSig = {64, 4};
        score.masterBars.push_back(master);
        Voice voice;
        for (int i = 0; i < 256; ++i)
            voice.beats.push_back(makeBeat(Rational(i, 64), 64, {makeNote(1 + i % 6, i % 20)}));
        Bar bar;
        bar.voices.push_back(std::move(voice));
        track.staves[0].bars.push_back(std::move(bar));
    }
    score.tracks.push_back(std::move(track));
    for (const double zoom : {1.0, 3.0, 8.0})
    {
        CAPTURE(zoom);
        const auto layout = mustLayout(score, rowSettings(zoom));
        CHECK(layout.truncated);
        checkRow(score, layout, false);
        CHECK(layout.totalWidth <= kMaxLayoutRowWidth);
        for (const auto& segment : layout.systems)
            for (const auto& bar : segment.bars)
                CHECK(static_cast<double>(bar.endX) <= kMaxLayoutRowWidth);
    }

    // The first bar alone is kept even when it is wider than the cap (nothing else can be shown then).
    ScoreModel one;
    Track longTrack = makeGuitarTrack();
    one.masterBars.push_back(MasterBar{});
    Voice voice;
    for (int i = 0; i < 16; ++i)
        voice.beats.push_back(makeBeat(Rational(i, 16), 16, {makeNote(1, i)}));
    Bar bar;
    bar.voices.push_back(std::move(voice));
    longTrack.staves[0].bars.push_back(std::move(bar));
    one.tracks.push_back(std::move(longTrack));
    CHECK(mustLayout(one, rowSettings()).systems.size() == 1);
}

TEST_CASE("Pinned header: its width is limited to half the view, the same everywhere", "[layout][scroll][row]")
{
    CHECK(effectivePinnedHeaderWidth(120.0, 800.0) == 120.0);
    CHECK(effectivePinnedHeaderWidth(120.0, 200.0) == 100.0);
    CHECK(effectivePinnedHeaderWidth(5000.0, 800.0) == 400.0);
    CHECK(effectivePinnedHeaderWidth(0.0, 800.0) == 0.0);
    CHECK(effectivePinnedHeaderWidth(-3.0, 800.0) == 0.0);
    CHECK(effectivePinnedHeaderWidth(120.0, 0.0) == 0.0);
    CHECK(effectivePinnedHeaderWidth(std::nan(""), 800.0) == 0.0);
    CHECK(effectivePinnedHeaderWidth(120.0, std::nan("")) == 0.0);

    // The scroll policy uses it: a header wider than half the view lands the bar at half the view.
    HorizontalScrollGeometry g;
    g.viewWidth = 400.0;
    g.contentWidth = 10000.0;
    g.barLeft = 3000.0;
    g.barRight = 3100.0; // a bar that fits the 200 px that are left of the half-view header
    g.cursorX = 3050.0;
    g.pinnedHeaderWidth = 1000.0;
    CHECK(*forcedPageTargetX(g) == Approx(3000.0 - 200.0 - kRowScrollLeftPadding));
}

TEST_CASE("Pinned header: it is on by default, in the state and in the views", "[state][view][row]")
{
    // ScoreView and ScoreCanvas take their default from the same constant; a state that restores the default must agree.
    CHECK(kDefaultPinHeader);
    CHECK(ViewState{}.pinHeader == kDefaultPinHeader);
}

TEST_CASE("Scroll policy (row): a bar wider than the view is paged through by the cursor", "[layout][scroll][row]")
{
    // A dense bar at a high zoom in a narrow window: 3000 px wide, the usable part of the view 700 (800 less a header of
    // 100). Moving the cursor across it, auto-scroll must keep the cursor in the view all the time.
    for (const bool pinned : {false, true})
        for (const AutoScrollMode mode : {AutoScrollMode::Page, AutoScrollMode::Smooth})
        {
            CAPTURE(pinned);
            CAPTURE(static_cast<int>(mode));
            HorizontalScrollGeometry g;
            g.viewWidth = 800.0;
            g.contentWidth = 20000.0;
            g.pinnedHeaderWidth = pinned ? 100.0 : 0.0;
            g.barLeft = 5000.0;
            g.barRight = 8000.0;
            g.viewLeft = 5000.0 - g.pinnedHeaderWidth - kRowScrollLeftPadding; // just paged to the bar
            int scrolls = 0;
            for (double x = g.barLeft; x <= g.barRight; x += 3.0)
            {
                g.cursorX = x;
                // Smooth mode moves a little at a time: follow its target to the end.
                for (int step = 0; step < 4; ++step)
                    if (const auto target = autoScrollTargetX(mode, g))
                    {
                        g.viewLeft = *target;
                        ++scrolls;
                    }
                CHECK(g.cursorX >= g.viewLeft + g.pinnedHeaderWidth);
                CHECK(g.cursorX <= g.viewLeft + g.viewWidth);
            }
            CHECK(scrolls > 0);
        }

    // Page mode turns the page by about a view at a time (not every frame), with the cursor at the left of the usable part.
    HorizontalScrollGeometry g;
    g.viewLeft = 4992.0;
    g.viewWidth = 800.0;
    g.contentWidth = 20000.0;
    g.barLeft = 5000.0;
    g.barRight = 8000.0;
    g.cursorX = 5700.0; // in the last 15 % of the view
    const auto target = autoScrollTargetX(AutoScrollMode::Page, g);
    REQUIRE(target.has_value());
    CHECK(*target == Approx(5700.0 - kRowScrollLeftPadding));
    g.viewLeft = *target;
    g.cursorX = 5710.0;
    CHECK_FALSE(autoScrollTargetX(AutoScrollMode::Page, g).has_value()); // not again for a long while

    // The forced target (Back to cursor, a seek into the middle of such a bar) shows the cursor too.
    g.viewLeft = 0.0;
    g.cursorX = 6500.0;
    g.pinnedHeaderWidth = 100.0;
    const auto forced = forcedPageTargetX(g);
    REQUIRE(forced.has_value());
    CHECK(*forced == Approx(6500.0 - 100.0 - kRowScrollLeftPadding));
    CHECK(g.cursorX >= *forced + 100.0);
    CHECK(g.cursorX <= *forced + g.viewWidth);

    // A bar that fits is paged as before: by its left edge, whatever the cursor does inside it.
    g.barLeft = 6400.0;
    g.barRight = 6900.0;
    g.cursorX = 6500.0;
    CHECK(*forcedPageTargetX(g) == Approx(6400.0 - 100.0 - kRowScrollLeftPadding));
}

TEST_CASE("Scroll policy (row): the staff of the cursor is brought into view vertically", "[layout][scroll][row]")
{
    // Visible already: nothing.
    CHECK_FALSE(verticalRevealTarget(0.0, 300.0, 600.0, 100.0, 200.0).has_value());
    CHECK_FALSE(verticalRevealTarget(50.0, 300.0, 600.0, 50.0, 350.0).has_value());
    // Below the view: just enough to show it, with the margin.
    CHECK(*verticalRevealTarget(0.0, 300.0, 600.0, 320.0, 420.0) == Approx(420.0 + kRowRevealMargin - 300.0));
    // Above the view.
    CHECK(*verticalRevealTarget(300.0, 300.0, 600.0, 120.0, 220.0) == Approx(120.0 - kRowRevealMargin));
    // Clamped to the content.
    CHECK(*verticalRevealTarget(0.0, 300.0, 600.0, 560.0, 598.0) == Approx(300.0));
    CHECK(*verticalRevealTarget(200.0, 300.0, 600.0, 0.0, 40.0) == 0.0);
    // A content that fits the view has nothing to scroll.
    CHECK_FALSE(verticalRevealTarget(0.0, 300.0, 300.0, 320.0, 420.0).has_value());
    // Unusable input.
    CHECK_FALSE(verticalRevealTarget(0.0, 0.0, 600.0, 100.0, 200.0).has_value());
    CHECK_FALSE(verticalRevealTarget(0.0, 300.0, 600.0, 200.0, 100.0).has_value());
    CHECK_FALSE(verticalRevealTarget(std::nan(""), 300.0, 600.0, 100.0, 200.0).has_value());
}

TEST_CASE("Scroll policy (row): a view that shows part of a tall range stays where the user put it", "[layout][scroll][row][multitrack]")
{
    // A tall system (several tracks): 160 high in a view of 120.
    constexpr double kTop = 200.0;
    constexpr double kBottom = 360.0;
    constexpr double kViewHeight = 120.0;
    constexpr double kContent = 1000.0;

    // Any view that overlaps the range is left alone: the top, the middle, the bottom of the
    // range (a manual vertical scroll).
    for (const double viewTop : {120.0, 150.0, 200.0, 250.0, 300.0, 340.0, 359.0})
    {
        CAPTURE(viewTop);
        CHECK_FALSE(verticalRevealTarget(viewTop, kViewHeight, kContent, kTop, kBottom).has_value());
    }
    // A view that does not reach the range, from above or below, goes to its top (a margin above it) and then stays.
    for (const double viewTop : {0.0, 79.0, 360.0, 500.0, 880.0})
    {
        CAPTURE(viewTop);
        const auto target = verticalRevealTarget(viewTop, kViewHeight, kContent, kTop, kBottom);
        REQUIRE(target.has_value());
        CHECK(*target == Approx(kTop - kRowRevealMargin));
        CHECK_FALSE(verticalRevealTarget(*target, kViewHeight, kContent, kTop, kBottom).has_value());
    }

    // A range that fits is handled as before (shown whole, with the margin).
    CHECK(*verticalRevealTarget(0.0, 300.0, 600.0, 320.0, 420.0) == Approx(420.0 + kRowRevealMargin - 300.0));
    CHECK_FALSE(verticalRevealTarget(0.0, 300.0, 600.0, 100.0, 200.0).has_value());
}

TEST_CASE("Scroll policy (row): a range that fits but not with its margins is brought whole into view, stably",
          "[layout][scroll][row]")
{
    // 115 high in a view of 120: it fits, with 5 to spare; the usual margin is 8, which does
    // not fit beside it (115 + 8 > 120).
    constexpr double kViewHeight = 120.0;
    constexpr double kContent = 1000.0;
    constexpr double kTop = 300.0;
    constexpr double kBottom = 415.0;
    static_assert(kBottom - kTop <= kViewHeight && kViewHeight - (kBottom - kTop) < kRowRevealMargin);

    for (const double viewTop : {0.0, 150.0, 500.0, 800.0, 295.0, 305.0})
    {
        CAPTURE(viewTop);
        const bool whole = viewTop <= kTop && kBottom <= viewTop + kViewHeight;
        auto target = verticalRevealTarget(viewTop, kViewHeight, kContent, kTop, kBottom);
        CHECK(target.has_value() == !whole); // not moved when it is whole in view already, as before
        if (target)
        {
            // The range is whole in the view after the move (the old behaviour for ranges that fit) ...
            CHECK(*target <= kTop);
            CHECK(kBottom <= *target + kViewHeight);
            // ... and it stays there: no flip.
            CHECK_FALSE(verticalRevealTarget(*target, kViewHeight, kContent, kTop, kBottom).has_value());
        }
    }
    // Moving up from below puts it a margin (what there is of it) under the top edge; down
    // from above, over the bottom edge.
    CHECK(*verticalRevealTarget(500.0, kViewHeight, kContent, kTop, kBottom) == Approx(kTop - 5.0));
    CHECK(*verticalRevealTarget(0.0, kViewHeight, kContent, kTop, kBottom) == Approx(kBottom + 5.0 - kViewHeight));

    // A range exactly as high as the view: no room for a margin, and it is still whole in view and stable.
    const auto exact = verticalRevealTarget(0.0, 100.0, kContent, 300.0, 400.0);
    REQUIRE(exact.has_value());
    CHECK(*exact == Approx(300.0));
    CHECK_FALSE(verticalRevealTarget(*exact, 100.0, kContent, 300.0, 400.0).has_value());

    // One pixel more is a tall range: a view that overlaps it is left alone.
    CHECK_FALSE(verticalRevealTarget(310.0, 100.0, kContent, 300.0, 401.0).has_value());
}

namespace
{

/** Applies the reveal like ScoreView does: the target goes to the nearest position that the view can take (a multiple of `step`). */
int revealMoves(double viewTop, double viewHeight, double contentHeight, double top, double bottom, int step,
                double tolerance, double& finalTop)
{
    int moves = 0;
    for (; moves < 20; ++moves)
    {
        const auto target = verticalRevealTarget(viewTop, viewHeight, contentHeight, top, bottom, tolerance);
        if (!target)
            break;
        viewTop = static_cast<double>(std::lround(*target / step)) * step;
    }
    finalTop = viewTop;
    return moves;
}

} // namespace

TEST_CASE("Scroll policy (row): the reveal settles on the whole-pixel positions that the view takes",
          "[layout][scroll][row][multitrack]")
{
    // The run of the standalone app that showed it: a row of 6 tracks in a view of 1165 (the cursor line, with its overhang,
    // from y 70.92 to 1232.40: 1161.48 high, 3.52 to spare). The view takes whole pixels, and the targets are the two
    // edges of the positions that show the range whole: 67.40 (when the top is cut off) rounds to 67, which cuts the bottom
    // off by 0.4; 70.92 (when the bottom is cut off) rounds to 71, which cuts the top off by 0.08; and every frame asked
    // for the other one.
    constexpr double kViewHeight = 1165.0;
    constexpr double kContent = 1314.0;
    constexpr double kTop = 70.92;
    constexpr double kBottom = 1232.40;

    // Exact positions (the default): the two targets are as before, and each one is the answer for the other side.
    CHECK(*verticalRevealTarget(71.0, kViewHeight, kContent, kTop, kBottom) == Approx(kBottom - kViewHeight));
    CHECK(*verticalRevealTarget(67.0, kViewHeight, kContent, kTop, kBottom) == Approx(kTop));
    // Applied on whole pixels they never settle ...
    double finalTop = 0.0;
    CHECK(revealMoves(0.0, kViewHeight, kContent, kTop, kBottom, 1, 0.0, finalTop) == 20);
    // ... with the tolerance for the step the first move is the last, from wherever the view is.
    for (const double start : {0.0, 40.0, 67.0, 68.0, 70.0, 71.0, 72.0, 149.0})
    {
        CAPTURE(start);
        const int moves = revealMoves(start, kViewHeight, kContent, kTop, kBottom, 1, revealToleranceForStep(1), finalTop);
        CHECK(moves <= 1);
        CHECK(finalTop <= kTop + 0.5);
        CHECK(kBottom <= finalTop + kViewHeight + 0.5);
    }
}

TEST_CASE("Scroll policy (row): the reveal settles for every room to spare, position and step", "[layout][scroll][row][multitrack]")
{
    // A range that fits, that is a tall one, and the many alignments of both with the whole-pixel positions.
    constexpr double kContent = 5000.0;
    for (const int step : {1, 2, 4, 8})
    {
        for (double viewHeight = 400.0; viewHeight < 413.0; viewHeight += 0.37)
        {
            for (double top = 100.0; top < 102.0; top += 0.13)
            {
                // 1 px to 14 px more than the view down to 14 px less: fits, nearly fits, tall.
                for (double room = 14.0; room > -14.0; room -= 0.71)
                {
                    const double bottom = top + viewHeight - room;
                    CAPTURE(step, viewHeight, top, room);
                    for (const double start : {0.0, 90.0, 99.0, 103.0, 600.0})
                    {
                        CAPTURE(start);
                        double finalTop = 0.0;
                        // One move to bring the range into view, and then no more.
                        REQUIRE(revealMoves(start, viewHeight, kContent, top, bottom, step, revealToleranceForStep(step), finalTop) <= 1);
                        if (room >= 0.0)
                        {
                            // It fits: whole in the view but for what rounding to the step cuts off (half a step).
                            CHECK(finalTop <= top + 0.5 * step + 1.0e-9);
                            CHECK(bottom <= finalTop + viewHeight + 0.5 * step + 1.0e-9);
                        }
                        else
                        {
                            // Taller than the view: part of it is in sight.
                            CHECK(finalTop < bottom);
                            CHECK(finalTop + viewHeight > top);
                        }
                    }
                }
            }
        }
    }
}

TEST_CASE("Scroll policy (row): a manual vertical scroll keeps following only for a range taller than the view",
          "[layout][scroll][row][multitrack]")
{
    CHECK(rowVerticalScrollKeepsFollowing(120.0, 200.0, 360.0));  // 160 in 120: the lower tracks are out of sight
    CHECK(rowVerticalScrollKeepsFollowing(120.0, 200.0, 320.5));
    CHECK_FALSE(rowVerticalScrollKeepsFollowing(120.0, 200.0, 320.0)); // exactly as high: it fits
    CHECK_FALSE(rowVerticalScrollKeepsFollowing(120.0, 200.0, 280.0)); // one staff in a small window: the old behaviour
    CHECK_FALSE(rowVerticalScrollKeepsFollowing(120.0, 200.0, 320.0 - 1.0e-9));
    // No cursor (NaN) or nonsense: the scroll suspends as before.
    CHECK_FALSE(rowVerticalScrollKeepsFollowing(120.0, std::nan(""), std::nan("")));
    CHECK_FALSE(rowVerticalScrollKeepsFollowing(std::nan(""), 0.0, 500.0));
    CHECK_FALSE(rowVerticalScrollKeepsFollowing(120.0, 360.0, 200.0));
}

TEST_CASE("Row: a row that was cut ends at its last kept bar line", "[layout][row][robustness]")
{
    const auto score = makeQuarters(1800);
    const auto layout = mustLayout(score, rowSettings(8.0));
    REQUIRE(layout.truncated);
    float lastEnd = 0.0f;
    for (const auto& segment : layout.systems)
        for (const auto& bar : segment.bars)
            lastEnd = std::max(lastEnd, bar.endX);
    for (const auto& segment : layout.systems)
        for (const auto& primitive : segment.primitives)
        {
            const RectF box = primitiveInkBounds(primitive);
            CHECK(box.x < static_cast<float>(layout.totalWidth)); // nothing starts beyond the row
            if (const auto* line = std::get_if<Line>(&primitive))
                if (line->y1 == line->y2 && line->x2 - line->x1 > 100.0f)
                    CHECK(line->x2 <= lastEnd + 0.1f); // the staff stops at the last bar line
        }
}

TEST_CASE("Scroll policy (row): a staff taller than the view does not make the view flip", "[layout][scroll][row]")
{
    // Applies the target as the view does and asks again: the answer must be stable (nothing to do) from then on.
    const auto settle = [](double viewTop, double viewHeight, double contentHeight, double top, double bottom)
    {
        for (int step = 0; step < 4; ++step)
        {
            const auto target = verticalRevealTarget(viewTop, viewHeight, contentHeight, top, bottom);
            if (!target)
                return std::pair{viewTop, step};
            viewTop = *target;
        }
        return std::pair{viewTop, 99}; // it never settled
    };

    // Staff + margins taller than the view: from above and from below, the top is kept and the view settles at once.
    for (const double start : {0.0, 40.0, 400.0})
    {
        CAPTURE(start);
        const auto [viewTop, steps] = settle(start, 120.0, 1000.0, 200.0, 360.0); // 160 high in a view of 120
        CHECK(steps <= 1);
        CHECK(viewTop >= 200.0 - kRowRevealMargin - 0.5);
        CHECK(viewTop <= 200.0 + 0.5); // the top of the staff is in the view
    }
    // Two consecutive calls: the second one has nothing to do.
    const auto first = verticalRevealTarget(500.0, 120.0, 1000.0, 200.0, 360.0);
    REQUIRE(first.has_value());
    CHECK_FALSE(verticalRevealTarget(*first, 120.0, 1000.0, 200.0, 360.0).has_value());
    // Near the end of the content, where the target is clamped.
    const auto clamped = verticalRevealTarget(0.0, 120.0, 300.0, 250.0, 290.0 + 120.0);
    if (clamped)
        CHECK_FALSE(verticalRevealTarget(*clamped, 120.0, 300.0, 250.0, 410.0).has_value());

    // Exactly or nearly fitting: the staff is shown whole, once, and no flip.
    for (const double height : {100.0 + 2.0 * kRowRevealMargin, 100.0 + 2.0 * kRowRevealMargin + 1.0, 400.0})
    {
        CAPTURE(height);
        for (const double start : {0.0, 150.0, 600.0})
        {
            CAPTURE(start);
            const auto [viewTop, steps] = settle(start, height, 2000.0, 300.0, 400.0);
            CHECK(steps <= 1);
            CHECK(viewTop <= 300.0 + 0.5);
            CHECK(viewTop + height >= 400.0 - 0.5);
        }
    }
}

// ---------------------------------------------------------------------------------------------
// The rows above the staff are stacked bar by bar (skyline), not for the whole row
// ---------------------------------------------------------------------------------------------

namespace
{

constexpr float kU = 11.0f; // one staff space at zoom 1

/** The text of a role that is the only one of that text in the row: its y. */
float textY(const LayoutResult& layout, TextRole role, const std::string& utf8)
{
    for (const auto& segment : layout.systems)
        for (const auto& primitive : segment.primitives)
            if (const auto* text = std::get_if<Text>(&primitive))
                if (hasRole(*text, role) && text->utf8 == utf8)
                    return text->y;
    return std::nanf("");
}

/** A bar that uses many rows: a section name, an ending, a free text, let ring and vibrato. */
void makeBarDense(ScoreModel& score, int bar)
{
    score.masterBars[static_cast<std::size_t>(bar)].section = Section{"S", "Dense"};
    score.masterBars[static_cast<std::size_t>(bar)].alternateEndingsMask = 1;
    auto& beats = score.tracks[0].staves[0].bars[static_cast<std::size_t>(bar)].voices[0].beats;
    beats[0].effects.text = "dense text";
    beats[0].notes[0].effects.letRing = true;
    beats[1].notes[0].effects.vibrato = Vibrato::Slight;
}

ScoreModel palmMuteBar(int barCount, int pmBar)
{
    return makeBars(barCount,
                    [pmBar](int b, Note& first, Note&)
                    {
                        if (b == pmBar)
                            first.effects.palmMute = true;
                    });
}

} // namespace

TEST_CASE("Row: a bar that needs one row has it next to the staff, whatever other bars need", "[layout][row][bands]")
{
    // A palm mute in bar 100 only: its label sits right above the staff... in a row with and without a dense bar far away.
    const auto plain = mustLayout(palmMuteBar(300, 100), rowSettings());
    auto denseScore = palmMuteBar(300, 100);
    makeBarDense(denseScore, 220);
    const auto dense = mustLayout(denseScore, rowSettings());
    checkRow(denseScore, dense);

    const float plainDistance = plain.systems[0].staffTop - textY(plain, TextRole::TechniqueLabel, "P.M.");
    const float denseDistance = dense.systems[0].staffTop - textY(dense, TextRole::TechniqueLabel, "P.M.");
    REQUIRE(std::isfinite(plainDistance));
    CHECK(denseDistance == Approx(plainDistance).margin(0.01));
    CHECK(plainDistance < 5.0f * kU); // close to the staff

    // The dense bar's own rows stack up locally, so the row is as high as that bar needs, no higher than before.
    CHECK(dense.systems[0].staffTop > plain.systems[0].staffTop);
    for (const auto& segment : dense.systems)
    {
        CHECK(segment.bounds.h == dense.systems[0].bounds.h);
        CHECK(segment.staffTop == dense.systems[0].staffTop);
    }
    // Its section name is far above the staff in that bar (outside everything the bar stacks), unlike the label.
    CHECK(dense.systems[0].staffTop - textY(dense, TextRole::SectionLetter, "S") > 3.0f * kU);
    // And the section name of a bar that has nothing else is next to the staff, not above the rows of the dense bar.
    auto sectionOnly = makeBars(300);
    sectionOnly.masterBars[100].section = Section{"S", "Only"};
    auto sectionAndDense = sectionOnly;
    makeBarDense(sectionAndDense, 220);
    const auto onlyLayout = mustLayout(sectionOnly, rowSettings());
    const auto bothLayout = mustLayout(sectionAndDense, rowSettings());
    // (Bar 220 has an "S" too: take the one of bar 100, the first in drawing order.)
    const auto firstSectionY = [](const LayoutResult& layout)
    {
        for (const auto& segment : layout.systems)
            for (const auto& primitive : segment.primitives)
                if (const auto* text = std::get_if<Text>(&primitive))
                    if (text->role == TextRole::SectionLetter)
                        return layout.systems[0].staffTop - text->y;
        return std::nanf("");
    };
    CHECK(firstSectionY(bothLayout) == Approx(firstSectionY(onlyLayout)).margin(0.01));
}

TEST_CASE("Row: an item that spans bars keeps one height over its whole span", "[layout][row][bands][seam]")
{
    // A palm mute over bars 50..250 (several segments), and a bar in the middle with a vibrato under it (a row that is
    // inside the palm mute's): the whole run is as high as that bar needs.
    const auto runScore = [](bool withVibrato)
    {
        auto score = makeBars(300,
                              [](int b, Note& first, Note& last)
                              {
                                  if (b >= 50 && b <= 250)
                                  {
                                      first.effects.palmMute = true;
                                      last.effects.palmMute = true;
                                  }
                              });
        if (withVibrato)
            score.tracks[0].staves[0].bars[150].voices[0].beats[0].notes[0].effects.vibrato = Vibrato::Slight;
        return score;
    };
    const auto flat = mustLayout(runScore(false), rowSettings());
    const auto raised = mustLayout(runScore(true), rowSettings());
    checkRow(runScore(true), raised);
    REQUIRE(raised.systems.size() > 3);

    const auto dashedYs = [](const LayoutResult& layout)
    {
        std::set<float> ys;
        for (const auto& path : distinctPaths(layout, false))
            if (path.path.dashOn > 0.0f)
                ys.insert(layout.systems[0].staffTop - path.path.segments[0].y1);
        return ys;
    };
    const auto flatYs = dashedYs(flat);
    const auto raisedYs = dashedYs(raised);
    REQUIRE(flatYs.size() == 1);   // one height without anything under it
    CHECK(raisedYs.size() == 1);   // and still one height over the whole run, across segments
    // Raised by the vibrato row of the bar in the middle (1.1 u) over the whole run.
    CHECK(*raisedYs.begin() == Approx(*flatYs.begin() + 1.1f * kU).margin(0.05));
    // The label is at the same height as the line.
    const float labelDistance = raised.systems[0].staffTop - textY(raised, TextRole::TechniqueLabel, "P.M.");
    const float flatLabel = flat.systems[0].staffTop - textY(flat, TextRole::TechniqueLabel, "P.M.");
    CHECK(labelDistance == Approx(flatLabel + 1.1f * kU).margin(0.05));

    // Outside the run a palm mute of another bar is not raised.
    auto other = runScore(true);
    for (auto& beat : other.tracks[0].staves[0].bars[280].voices[0].beats)
        beat.notes[0].effects.palmMute = true;
    const auto otherLayout = mustLayout(other, rowSettings());
    const auto ys = dashedYs(otherLayout);
    CHECK(ys.size() == 2);
    CHECK(*ys.begin() == Approx(*flatYs.begin()).margin(0.05));
}

TEST_CASE("Row: an ending bracket over many bars is straight, above what is under it", "[layout][row][bands][seam]")
{
    auto plainScore = makeBars(250, {}, [](int b, MasterBar& master) { master.alternateEndingsMask = b >= 20 ? 1u : 0u; });
    auto textScore = plainScore;
    textScore.tracks[0].staves[0].bars[100].voices[0].beats[0].effects.text = "under the bracket";
    const auto plain = mustLayout(plainScore, rowSettings());
    const auto withText = mustLayout(textScore, rowSettings());
    checkRow(textScore, withText);
    const auto plainBrackets = distinctPaths(plain, false);
    const auto textBrackets = distinctPaths(withText, false);
    REQUIRE(plainBrackets.size() == 1);
    REQUIRE(textBrackets.size() == 1);
    const float plainY = plain.systems[0].staffTop - plainBrackets[0].path.segments[1].y1;
    const float textY1 = withText.systems[0].staffTop - textBrackets[0].path.segments[1].y1;
    // The free text row (1.3 u) is under the bracket in bar 100: the bracket is as high above the staff as that needs.
    CHECK(textY1 == Approx(plainY + 1.3f * kU).margin(0.05));
}

// ---------------------------------------------------------------------------------------------
// The scroll anchor of the smooth scroll of a row
// ---------------------------------------------------------------------------------------------

namespace
{

/** Bars that differ a lot in width and in the spacing of the notes: sparse quarters, dense sixteenths, a clustered bar. */
ScoreModel unevenScore(int barCount)
{
    ScoreModel score;
    Track track = makeGuitarTrack();
    for (int b = 0; b < barCount; ++b)
    {
        MasterBar master;
        if (b % 5 == 4)
            master.timeSig = {3, 4}; // another length too
        score.masterBars.push_back(master);
        Voice voice;
        const int kind = b % 3;
        if (kind == 0)
        {
            for (int i = 0; i < 4; ++i)
                voice.beats.push_back(makeBeat(Rational(i, 4), 4, {makeNote(1 + i % 6, i)}));
        }
        else if (kind == 1)
        {
            for (int i = 0; i < 16; ++i)
                voice.beats.push_back(makeBeat(Rational(i, 16), 16, {makeNote(1 + i % 6, 10 + i % 12)}));
        }
        else
        {
            // Notes close together at the start (wide chords), then a long gap: the drawn cursor is far from linear in time.
            voice.beats.push_back(makeBeat(Rational(0, 1), 16, {makeNote(1, 12), makeNote(2, 12), makeNote(3, 12)}));
            voice.beats.push_back(makeBeat(Rational(1, 16), 16, {makeNote(1, 10), makeNote(2, 10), makeNote(3, 10)}));
            voice.beats.push_back(makeBeat(Rational(1, 8), 8, {makeNote(4, 7)}));
            voice.beats.push_back(makeBeat(Rational(1, 4), 4, {makeNote(5, 0)}));
        }
        Bar bar;
        bar.voices.push_back(std::move(voice));
        track.staves[0].bars.push_back(std::move(bar));
    }
    score.tracks.push_back(std::move(track));
    return score;
}

} // namespace

TEST_CASE("Scroll anchor: the raw anchor is linear in time inside a bar and continuous over bar lines", "[layout][scroll][row][anchor]")
{
    const auto layout = mustLayout(unevenScore(30), rowSettings());
    const RowScrollAnchor anchor(layout);
    REQUIRE(anchor.valid());

    std::vector<const BarLayout*> bars;
    for (const auto& segment : layout.systems)
        for (const auto& bar : segment.bars)
            bars.push_back(&bar);
    REQUIRE(bars.size() == 30);

    for (std::size_t i = 0; i < bars.size(); ++i)
    {
        const BarLayout& bar = *bars[i];
        const int index = bar.masterBarIndex;
        // Constant speed inside the bar: equal steps of time are equal steps of x.
        const double step = bar.lengthPpq / 8.0;
        const double first = *anchor.rawX(index, step) - *anchor.rawX(index, 0.0);
        for (int k = 1; k < 8; ++k)
            CHECK(*anchor.rawX(index, step * (k + 1)) - *anchor.rawX(index, step * k) == Approx(first).margin(0.01));
        // The ends of the bar are its edges.
        CHECK(*anchor.rawX(index, 0.0) == Approx(bar.rect.x).margin(0.02));
        CHECK(*anchor.rawX(index, bar.lengthPpq) == Approx(bar.rect.right()).margin(0.02));
        // Continuous over the bar line: the end of this bar is the start of the next.
        if (i + 1 < bars.size())
            CHECK(*anchor.rawX(index, bar.lengthPpq) == Approx(*anchor.rawX(index + 1, 0.0)).margin(0.02));
    }
    CHECK_FALSE(anchor.rawX(30, 0.0).has_value());
    CHECK_FALSE(anchor.rawX(-1, 0.0).has_value());
    CHECK(*anchor.rawX(0, std::nan("")) == *anchor.rawX(0, 0.0));
}

TEST_CASE("Scroll anchor: the smoothed anchor is continuous and its speed changes gradually", "[layout][scroll][row][anchor]")
{
    const auto layout = mustLayout(unevenScore(40), rowSettings());
    const RowScrollAnchor anchor(layout);
    REQUIRE(anchor.valid());
    const double total = *anchor.timeOf(39, 0.0) + 4.0;
    const double dt = 0.01; // quarter notes
    const double window = anchor.windowPpq();
    CHECK(window >= 1.0);

    // The largest speed (px per quarter note) of the raw anchor and the largest change of it between two bars.
    double maxSpeed = 0.0;
    double maxSpeedJump = 0.0;
    double previousSpeed = -1.0;
    for (const auto& segment : layout.systems)
        for (const auto& bar : segment.bars)
        {
            const double speed = static_cast<double>(bar.rect.w) / bar.lengthPpq;
            maxSpeed = std::max(maxSpeed, speed);
            if (previousSpeed >= 0.0)
                maxSpeedJump = std::max(maxSpeedJump, std::abs(speed - previousSpeed));
            previousSpeed = speed;
        }
    REQUIRE(maxSpeedJump > 5.0); // the bars really differ

    double previousX = anchor.smoothedAtTime(0.0);
    double previousVelocity = 0.0;
    double largestVelocityStep = 0.0;
    double largestRawVelocityStep = 0.0;
    for (double t = dt; t < total; t += dt)
    {
        const double x = anchor.smoothedAtTime(t);
        const double velocity = (x - previousX) / dt;
        CHECK(std::abs(x - previousX) <= maxSpeed * dt * 1.001 + 1.0e-9); // continuous, never faster than the fastest bar
        if (t > 2.0 * dt)
            largestVelocityStep = std::max(largestVelocityStep, std::abs(velocity - previousVelocity));
        const double rawVelocity = (anchor.rawAtTime(t) - anchor.rawAtTime(t - dt)) / dt;
        const double rawPrevious = (anchor.rawAtTime(t - dt) - anchor.rawAtTime(t - 2.0 * dt)) / dt;
        largestRawVelocityStep = std::max(largestRawVelocityStep, std::abs(rawVelocity - rawPrevious));
        previousX = x;
        previousVelocity = velocity;
    }
    // The raw anchor changes its speed at once at a bar line (a step of about the difference of the two bars); the
    // smoothed one by at most that difference spread over the window: dt / window of it per sample.
    CHECK(largestRawVelocityStep > 0.5 * maxSpeedJump);
    CHECK(largestVelocityStep <= maxSpeedJump * dt / window * 1.05 + 1.0e-6);
}

TEST_CASE("Scroll anchor: the smoothed anchor of a row of equal bars moves at a constant speed", "[layout][scroll][row][anchor]")
{
    const auto score = makeQuarters(60);
    const auto layout = mustLayout(score, rowSettings());
    const RowScrollAnchor anchor(layout);
    REQUIRE(anchor.valid());
    // Away from the two ends the speed is the mean speed of the bars (their widths differ a little with the numbers),
    // at every point of every bar: no steps at the bar lines.
    std::vector<const BarLayout*> bars;
    for (const auto& segment : layout.systems)
        for (const auto& bar : segment.bars)
            bars.push_back(&bar);
    const double speed = static_cast<double>(bars[55]->rect.right() - bars[3]->rect.x) / (52.0 * 4.0);
    for (double t = 16.0; t < 220.0; t += 0.37)
        CHECK((anchor.smoothedAtTime(t + 0.1) - anchor.smoothedAtTime(t)) / 0.1 == Approx(speed).epsilon(0.04));
}

TEST_CASE("Scroll anchor: unusable layouts give no anchor", "[layout][scroll][row][anchor]")
{
    CHECK_FALSE(RowScrollAnchor().valid());
    CHECK_FALSE(RowScrollAnchor(mustLayout(makeQuarters(10), pageSettings(900.0))).valid()); // a page
    CHECK_FALSE(RowScrollAnchor(mustLayout(ScoreModel{}, rowSettings())).valid());
    CHECK_FALSE(RowScrollAnchor().smoothedX(0, 0.0).has_value());
}

TEST_CASE("Scroll anchor: the cursor stays in the view while the view follows the anchor", "[layout][scroll][row][anchor]")
{
    const auto score = unevenScore(60);
    for (const double zoom : {1.0, 2.0})
        for (const double viewWidth : {500.0, 900.0})
        {
            CAPTURE(zoom);
            CAPTURE(viewWidth);
            const auto layout = mustLayout(score, rowSettings(zoom));
            const RowScrollAnchor anchor(layout);
            REQUIRE(anchor.valid());
            for (int bar = 0; bar < 60; ++bar)
                for (double ppq = 0.0; ppq <= 4.0; ppq += 0.1)
                {
                    const auto place = locateCursor(layout, bar, ppq);
                    REQUIRE(place.has_value());
                    HorizontalScrollGeometry g;
                    g.viewWidth = viewWidth;
                    g.contentWidth = layout.totalWidth;
                    g.barLeft = place->barRect.x;
                    g.barRight = place->barRect.right();
                    g.cursorX = place->x;
                    g.pinnedHeaderWidth = layout.pinnedHeaderWidth;
                    g.headerWidth = layout.headerWidth;
                    g.anchorX = *anchor.smoothedX(place->masterBarIndex, place->inBarPpq);
                    const auto target = smoothTargetX(g);
                    REQUIRE(target.has_value());
                    const double header = effectivePinnedHeaderWidth(layout.pinnedHeaderWidth, viewWidth);
                    // Visible, and clear of the pinned header when the view is scrolled.
                    CHECK(place->x <= *target + viewWidth);
                    CHECK(place->x >= *target + (*target > 0.0 ? header : 0.0));
                }
        }
}

TEST_CASE("Scroll anchor: an anchor far from the cursor does not take the cursor out of the view", "[layout][scroll][row][anchor]")
{
    HorizontalScrollGeometry g;
    g.viewWidth = 800.0;
    g.contentWidth = 50000.0;
    g.pinnedHeaderWidth = 100.0;
    g.cursorX = 10000.0;
    // An anchor 600 px behind and 600 px ahead of the cursor (it never is, but the cursor must not leave).
    for (const double offset : {-600.0, -300.0, 0.0, 300.0, 600.0})
    {
        g.anchorX = g.cursorX + offset;
        const auto target = smoothTargetX(g);
        REQUIRE(target.has_value());
        CHECK(g.cursorX >= *target + 100.0 + kRowSmoothCursorMargin - 0.01);
        CHECK(g.cursorX <= *target + 800.0 - kRowSmoothCursorMargin + 0.01);
    }
    // With the anchor near the cursor it is at the third of the usable width.
    g.anchorX = g.cursorX;
    CHECK(*smoothTargetX(g) == Approx(10000.0 - 100.0 - (800.0 - 100.0) / 3.0));
}

TEST_CASE("Smooth follower: no lag behind a target that moves steadily, a bounded one at a change of speed", "[layout][scroll][row][follower]")
{
    const double dt = 1.0 / 60.0;
    SmoothFollower follower;
    double position = 0.0;
    double time = 0.0;
    const auto run = [&](double speed, double seconds, double& worstError)
    {
        const double end = time + seconds;
        for (; time < end; time += dt)
        {
            const double target = 1000.0 + speed * time;
            position = follower.step(position, target, dt);
            worstError = std::max(worstError, std::abs(position - target));
        }
    };
    double warmup = 0.0;
    run(600.0, 1.0, warmup);
    // Steady: the position is the target (a plain exponential step would be 72 px behind).
    double steady = 0.0;
    run(600.0, 2.0, steady);
    CHECK(steady < 1.0);
    // A change of the speed (the next bar is twice as fast): the error stays small and goes away.
    const double base = 1000.0 + 600.0 * time;
    double transient = 0.0;
    const double changeTime = time;
    for (; time < changeTime + 0.6; time += dt)
    {
        const double target = base + 1200.0 * (time - changeTime);
        position = follower.step(position, target, dt);
        transient = std::max(transient, std::abs(position - target));
    }
    CHECK(transient < 0.5 * 0.12 * 600.0); // less than half the lag of a plain exponential step
    double after = 0.0;
    for (const double end = time + 1.0; time < end; time += dt)
    {
        const double target = base + 1200.0 * (time - changeTime);
        position = follower.step(position, target, dt);
        after = std::max(after, std::abs(position - target));
    }
    CHECK(after < 2.0);
}

TEST_CASE("Smooth follower: a jump of the target is approached without overshoot and the speed estimate is dropped", "[layout][scroll][row][follower]")
{
    const double dt = 1.0 / 60.0;
    SmoothFollower follower;
    double position = 500.0;
    for (int i = 0; i < 120; ++i)
        position = follower.step(position, 500.0 + 300.0 * i * dt, dt);
    const double before = position;
    // The playback jumps back (a repeat): 5000 px away.
    const double newTarget = before - 5000.0;
    double previous = position;
    for (int i = 0; i < 120; ++i)
    {
        position = follower.step(position, newTarget, dt);
        CHECK(position <= previous + 1.0e-9); // monotone towards it
        CHECK(position >= newTarget - 1.0e-9); // never past it
        previous = position;
    }
    CHECK(position == Approx(newTarget).margin(1.0));
    // A fresh start, a stationary target and unusable input.
    follower.reset();
    CHECK(follower.step(10.0, 10.0, dt) == 10.0);
    CHECK(follower.step(10.0, std::nan(""), dt) == 10.0);
    CHECK(follower.step(10.0, 10.0, 0.0) == 10.0);
}

// ---------------------------------------------------------------------------------------------
// Review round: follower robustness, the anchor window, linear linking of spans
// ---------------------------------------------------------------------------------------------

namespace
{

/** A follower that has settled on a target moving at `speed` px/s (60 frames per second); returns the time reached. */
double settleOnRamp(SmoothFollower& follower, double& position, double speed, double seconds, double start = 0.0)
{
    const double dt = 1.0 / 60.0;
    double time = start;
    for (; time < start + seconds; time += dt)
        position = follower.step(position, 1000.0 + speed * time, dt);
    return time;
}

} // namespace

TEST_CASE("Smooth follower: a stopped target is reached without overshoot", "[layout][scroll][row][follower]")
{
    const double dt = 1.0 / 60.0;
    for (const double speed : {120.0, 600.0, 2400.0, -600.0})
    {
        CAPTURE(speed);
        SmoothFollower follower;
        double position = 1000.0;
        const double time = settleOnRamp(follower, position, speed, 2.0);
        const double stop = 1000.0 + speed * time;
        double beyond = 0.0; // how far the position goes past the stop, in the direction of the motion
        for (int i = 0; i < 180; ++i)
        {
            position = follower.step(position, stop, dt);
            beyond = std::max(beyond, (position - stop) * (speed > 0.0 ? 1.0 : -1.0));
        }
        CHECK(beyond <= 1.0);
        CHECK(position == Approx(stop).margin(0.6));
        // And it moves off again after the stop without a lag or a jerk.
        double error = 0.0;
        double t = time;
        for (int i = 0; i < 180; ++i, t += dt)
        {
            position = follower.step(position, stop + speed * (t - time), dt);
            if (i > 90)
                error = std::max(error, std::abs(position - (stop + speed * (t - time))));
        }
        CHECK(error < 2.0);
    }
}

TEST_CASE("Smooth follower: a short seek in one frame is not taken for speed", "[layout][scroll][row][follower]")
{
    const double dt = 1.0 / 60.0;
    for (const double seek : {100.0, 150.0, -120.0, 3000.0})
    {
        CAPTURE(seek);
        SmoothFollower follower;
        double position = 1000.0;
        double time = settleOnRamp(follower, position, 600.0, 2.0);
        double offset = 0.0; // the seek moves the target for good
        double wrong = 0.0;  // how far the position goes past the target, in the direction of the seek
        for (int i = 0; i < 240; ++i, time += dt)
        {
            if (i == 5)
                offset = seek;
            const double target = 1000.0 + 600.0 * time + offset;
            position = follower.step(position, target, dt);
            wrong = std::max(wrong, (position - target) * (seek > 0.0 ? 1.0 : -1.0));
        }
        CHECK(wrong <= 2.0); // approaches from behind; no wobble
        CHECK(std::abs(position - (1000.0 + 600.0 * time + offset - 600.0 * dt)) < 2.0);
    }
}

TEST_CASE("Smooth follower: a stall of the UI is not a speed", "[layout][scroll][row][follower]")
{
    const double dt = 1.0 / 60.0;
    SmoothFollower follower;
    double position = 1000.0;
    double time = settleOnRamp(follower, position, 600.0, 2.0);
    // 1.5 s without a frame: the target went on by 900 px. One frame with the real elapsed time.
    time += 1.5;
    double target = 1000.0 + 600.0 * time;
    position = follower.step(position, target, 1.5);
    double beyond = (position - target);
    for (int i = 0; i < 180; ++i, time += dt)
    {
        target = 1000.0 + 600.0 * (time + dt);
        position = follower.step(position, target, dt);
        beyond = std::max(beyond, position - target);
    }
    CHECK(beyond <= 2.0); // never ahead of the target (the old clamp of dt made 9000 px/s of it, 113 px of overshoot)
    CHECK(std::abs(position - target) < 2.0);
}

TEST_CASE("Scroll anchor: one very long bar does not widen the window of the others", "[layout][scroll][row][anchor]")
{
    // 4/4 bars with one bar of 32 quarter notes: the window is that of the usual bar (the median), 4 quarter notes.
    auto score = makeQuarters(20);
    score.masterBars[7].timeSig = {32, 4};
    auto& beats = score.tracks[0].staves[0].bars[7].voices[0].beats;
    beats.clear();
    for (int i = 0; i < 32; ++i)
        beats.push_back(makeBeat(Rational(i, 4), 4, {makeNote(1 + i % 6, i % 12)}));
    const auto layout = mustLayout(score, rowSettings());
    const RowScrollAnchor anchor(layout);
    REQUIRE(anchor.valid());
    CHECK(anchor.windowPpq() == Approx(4.0));
}

TEST_CASE("Row: linking the items that span bars is linear in the bars", "[layout][row][robustness][bands]")
{
    // Eight tempo marks in every bar: each pushes the next right (marks never overlap), so they drift far ahead of their
    // own bars. The walk over the bars that they reach must not start again at every mark.
    for (const int barCount : {400, 1600})
    {
        CAPTURE(barCount);
        auto score = makeQuarters(barCount);
        for (int b = 0; b < barCount; ++b)
            for (int m = 0; m < 8; ++m)
            {
                TempoChange change;
                change.barIndex = b;
                change.positionRatio = m / 8.0;
                change.bpmQuarter = 60.0 + (b + m) % 100;
                score.tempos.push_back(change);
            }
        const auto layout = mustLayout(score, rowSettings());
        REQUIRE(layout.ok());
        // Every step links one more bar of one row: never more than the bars times the rows (a naive walk from each mark
        // takes about 4 * bars * bars / 2 steps here).
        CHECK(layout.laneWalkSteps <= 12u * static_cast<std::size_t>(barCount));
        CHECK(layout.laneWalkSteps > 0);
    }
}

TEST_CASE("Row: ten thousand bars full of jumps and targets lay out quickly", "[layout][row][robustness][bands]")
{
    // Every bar has all 14 jumps and 5 targets: the texts pile up far to the right of their bars, so linking the row over
    // the bars they reach must stay linear (it was quadratic: about 10^8 steps).
    auto score = makeQuarters(10000);
    const std::vector<DirectionJump> jumps = {
        DirectionJump::DaCapo,         DirectionJump::DaCapoAlCoda,        DirectionJump::DaCapoAlDoubleCoda,
        DirectionJump::DaCapoAlFine,   DirectionJump::DaSegno,             DirectionJump::DaSegnoAlCoda,
        DirectionJump::DaSegnoAlDoubleCoda, DirectionJump::DaSegnoAlFine,  DirectionJump::DaSegnoSegno,
        DirectionJump::DaSegnoSegnoAlCoda, DirectionJump::DaSegnoSegnoAlDoubleCoda, DirectionJump::DaSegnoSegnoAlFine,
        DirectionJump::DaCoda,         DirectionJump::DaDoubleCoda};
    for (auto& masterBar : score.masterBars)
    {
        masterBar.jumps = jumps;
        masterBar.targets = {DirectionTarget::Coda, DirectionTarget::DoubleCoda, DirectionTarget::Segno,
                             DirectionTarget::SegnoSegno, DirectionTarget::Fine};
    }
    const auto start = std::chrono::steady_clock::now();
    const auto layout = mustLayout(score, rowSettings());
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    REQUIRE(layout.ok());
    CHECK(seconds < 20.0);
    CAPTURE(layout.laneWalkSteps);
    CHECK(layout.laneWalkSteps <= 12u * 10000u);
    CHECK(layout.laneWalkSteps > 1000u); // (the direction row is linked over the bars that the texts reach)
}

TEST_CASE("Row: an octave line over ten thousand bars stays bounded", "[layout][row][robustness][ottava]")
{
    // One run of 8va over the whole row (and, in a second score, a run per bar that alternates with 8vb): the dashes are
    // drawn once per segment that they cross, not once per segment for every bar.
    for (const bool alternate : {false, true})
    {
        CAPTURE(alternate);
        auto score = makeQuarters(10000);
        for (std::size_t b = 0; b < score.tracks[0].staves[0].bars.size(); ++b)
            for (auto& beat : score.tracks[0].staves[0].bars[b].voices[0].beats)
                beat.effects.ottava = (alternate && b % 2 == 1) ? Ottava::Bassa8 : Ottava::Alta8;
        const auto start = std::chrono::steady_clock::now();
        auto settings = rowSettings();
        settings.notation = NotationMode::Both;
        const auto layout = mustLayout(score, settings);
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        REQUIRE(layout.ok());
        CHECK(seconds < 20.0);
        std::size_t dashes = 0;
        for (const auto& system : layout.systems)
            for (const auto& primitive : system.primitives)
                if (const auto* path = std::get_if<Path>(&primitive); path != nullptr && path->dashOn > 0.0f)
                    ++dashes;
        CAPTURE(layout.systems.size(), dashes);
        // At most a few dash paths per bar and segment (one per run, clipped to the segments it crosses).
        CHECK(dashes <= 2u * 10000u + layout.systems.size());
    }
}

TEST_CASE("Row: the label of a run at the last onset of a bar is linked over the bar line", "[layout][row][bands]")
{
    // The run is the last sixteenth of bar 3 only: its label "let ring" is wider than the room that is left to the bar
    // line, so it is drawn over it. The let ring row of bar 4 (with more under it there) must be at the same height.
    const auto build = [](bool vibratoInNext)
    {
        auto score = makeQuarters(10);
        auto& beats = score.tracks[0].staves[0].bars[3].voices[0].beats;
        beats.clear();
        beats.push_back(makeBeat(Rational(0, 1), 4, {makeNote(1, 3)}));
        beats.push_back(makeBeat(Rational(1, 4), 4, {makeNote(2, 3)}));
        beats.push_back(makeBeat(Rational(1, 2), 4, {makeNote(3, 3)}));
        beats.push_back(makeBeat(Rational(3, 4), 8, {makeNote(4, 3)}));
        beats.push_back(makeBeat(Rational(7, 8), 16, {makeNote(5, 3)}));
        Beat last = makeBeat(Rational(15, 16), 16, {makeNote(6, 3)});
        last.notes[0].effects.letRing = true;
        beats.push_back(last);
        if (vibratoInNext)
            score.tracks[0].staves[0].bars[4].voices[0].beats[1].notes[0].effects.vibrato = Vibrato::Slight;
        return score;
    };
    const auto dense = mustLayout(build(true), rowSettings());
    const auto flat = mustLayout(build(false), rowSettings());
    checkRow(build(true), dense);
    const float denseDistance = dense.systems[0].staffTop - textY(dense, TextRole::TechniqueLabel, "let ring");
    const float flatDistance = flat.systems[0].staffTop - textY(flat, TextRole::TechniqueLabel, "let ring");
    // Linked: the label is as high as bar 4 needs (a vibrato row, 1.1 u, under it).
    CHECK(denseDistance == Approx(flatDistance + 1.1f * kU).margin(0.05));
}

// ---------------------------------------------------------------------------------------------
// Sub-pixel scrolling
// ---------------------------------------------------------------------------------------------

TEST_CASE("Sub-pixel scroll: a position is split into whole pixels and a fraction", "[layout][scroll][row][subpixel]")
{
    for (const double position : {0.0, 0.25, 1.0, 12.5, 999.999, 123456.75, 5000.0 + 1.0 / 3.0})
    {
        CAPTURE(position);
        const auto split = splitScrollPosition(position);
        CHECK(split.fraction >= 0.0);
        CHECK(split.fraction < 1.0);
        CHECK(static_cast<double>(split.whole) + split.fraction == Approx(position).margin(1.0e-9));
        CHECK(split.whole == static_cast<int>(std::floor(position)));
    }
    // A whole number has no fraction (at rest nothing is shifted); a slow scroll walks the fraction up smoothly instead
    // of the whole pixel going 1, 1, 0, 1.
    CHECK(splitScrollPosition(40.0).fraction == 0.0);
    double position = 100.0;
    int wholeSteps = 0;
    double previous = position;
    for (int frame = 0; frame < 100; ++frame)
    {
        position += 0.37; // 0.37 px per frame
        const auto split = splitScrollPosition(position);
        CHECK(std::abs((split.whole + split.fraction) - previous - 0.37) < 1.0e-9); // every frame moves by the same amount
        if (split.whole != static_cast<int>(std::floor(previous)))
            ++wholeSteps;
        previous = position;
    }
    CHECK(wholeSteps == 37);
    // Negative and unusable input.
    CHECK(splitScrollPosition(-0.25).whole == -1);
    CHECK(splitScrollPosition(-0.25).fraction == Approx(0.75));
    CHECK(splitScrollPosition(std::nan("")).whole == 0);
    CHECK(splitScrollPosition(std::nan("")).fraction == 0.0);
    CHECK(splitScrollPosition(std::numeric_limits<double>::infinity()).whole == 0);
}

TEST_CASE("Sub-pixel scroll: the scroll is at rest when it has stopped moving", "[layout][scroll][row][subpixel]")
{
    CHECK(isScrollAtRest(500.0, 500.0));
    CHECK(isScrollAtRest(500.01, 500.0));
    CHECK_FALSE(isScrollAtRest(500.5, 500.0));
    CHECK_FALSE(isScrollAtRest(500.0, 500.5)); // either direction
    CHECK_FALSE(isScrollAtRest(500.05, 500.0));
    CHECK(isScrollAtRest(std::nan(""), 500.0));

    // The follower that has been given a stationary target reaches rest within a second, and at rest it is within a
    // fraction of a pixel of the target (so the snap to a whole pixel is not a visible jump).
    SmoothFollower follower;
    double position = 1000.0;
    double time = settleOnRamp(follower, position, 600.0, 2.0);
    const double stop = 1000.0 + 600.0 * time;
    double previous = position;
    int restAfterFrames = -1;
    for (int frame = 0; frame < 120; ++frame)
    {
        position = follower.step(position, stop, 1.0 / 60.0);
        if (isScrollAtRest(position, previous))
        {
            restAfterFrames = frame;
            break;
        }
        previous = position;
    }
    CHECK(restAfterFrames >= 0);
    CHECK(restAfterFrames < 90);
    CHECK(std::abs(position - stop) < 0.5);
}

TEST_CASE("Sub-pixel scroll: the position is clamped to the ends of the row without a fraction there", "[layout][scroll][row][subpixel]")
{
    // In the range: as a plain split.
    auto split = splitClampedScrollPosition(1234.25, 5000.0);
    CHECK(split.whole == 1234);
    CHECK(split.fraction == Approx(0.25));
    // At and past the ends: the end itself, nothing shifted (no gap beside the last pixels of the content).
    split = splitClampedScrollPosition(5000.0, 5000.0);
    CHECK(split.whole == 5000);
    CHECK(split.fraction == 0.0);
    split = splitClampedScrollPosition(5000.4, 5000.0);
    CHECK(split.whole == 5000);
    CHECK(split.fraction == 0.0);
    split = splitClampedScrollPosition(-0.3, 5000.0);
    CHECK(split.whole == 0);
    CHECK(split.fraction == 0.0);
    // Just inside the end keeps its fraction.
    split = splitClampedScrollPosition(4999.75, 5000.0);
    CHECK(split.whole == 4999);
    CHECK(split.fraction == Approx(0.75));
    // A row that fits the view cannot scroll; unusable input is the start.
    CHECK(splitClampedScrollPosition(12.5, 0.0).whole == 0);
    CHECK(splitClampedScrollPosition(12.5, 0.0).fraction == 0.0);
    CHECK(splitClampedScrollPosition(12.5, -3.0).fraction == 0.0);
    CHECK(splitClampedScrollPosition(std::nan(""), 100.0).whole == 0);
    CHECK(splitClampedScrollPosition(12.5, std::nan("")).fraction == 0.0);
}

TEST_CASE("Sub-pixel scroll: rest has hysteresis, so a very slow scroll does not flip every frame", "[layout][scroll][row][subpixel]")
{
    // The first frame is motion; below the rest speed for kScrollRestFrames frames in a row it rests.
    ScrollRestDetector detector;
    double position = 100.0;
    CHECK_FALSE(detector.update(position));
    for (int frame = 1; frame < kScrollRestFrames; ++frame)
        CHECK_FALSE(detector.update(position)); // (still quiet for fewer than the needed frames in a row)
    CHECK(detector.update(position)); // the needed number of frames: at rest
    CHECK(detector.update(position));

    // At rest, a frame between the two thresholds does not start the motion; one above the motion threshold does.
    CHECK(detector.update(position += 0.03));
    CHECK(detector.update(position += 0.049));
    CHECK_FALSE(detector.update(position += 0.06));

    // Moving, a speed above the rest threshold never rests, however slow: no flicker at 1.2 to 3 px/s.
    ScrollRestDetector slow;
    position = 500.0;
    int flips = 0;
    bool previous = slow.update(position);
    for (int frame = 0; frame < 600; ++frame)
    {
        position += 0.03; // 1.8 px/s at 60 frames per second
        const bool rest = slow.update(position);
        flips += rest != previous ? 1 : 0;
        previous = rest;
    }
    CHECK(flips == 0);
    CHECK_FALSE(previous);

    // Alternating speeds on both sides of the rest threshold (a jittery frame clock): from motion it does not rest, from
    // rest it does not leave: never more than the one change at the start.
    for (const bool startAtRest : {false, true})
    {
        CAPTURE(startAtRest);
        ScrollRestDetector jitter;
        position = 700.0;
        jitter.update(position);
        if (startAtRest)
            for (int frame = 0; frame < kScrollRestFrames + 1; ++frame)
                jitter.update(position);
        bool last = jitter.update(position);
        flips = 0;
        for (int frame = 0; frame < 400; ++frame)
        {
            position += frame % 2 == 0 ? 0.01 : 0.035;
            const bool rest = jitter.update(position);
            flips += rest != last ? 1 : 0;
            last = rest;
        }
        CHECK(flips == 0);
        CHECK(last == startAtRest);
    }

    // The detector can be reset, and unusable input counts as rest.
    detector.reset();
    CHECK_FALSE(detector.update(10.0));
    CHECK(detector.update(std::nan("")));
}

TEST_CASE("Scroll: bar 1 of a keyed row lands at 0, whole, with the real pinned header (narrower than the row start)",
          "[layout][scroll][row][pinned]")
{
    auto loaded = loadFixture("staff");
    REQUIRE(loaded.ok());
    ScoreModel score = *loaded.score;
    score.masterBars[0].keySig.accidentalCount = 3; // a key signature that the pinned strip does not carry

    for (const auto mode : {NotationMode::Standard, NotationMode::Both})
    {
        CAPTURE(static_cast<int>(mode));
        auto settings = rowSettings();
        settings.notation = mode;
        const auto layout = mustLayout(score, settings);
        // The strip is narrower than the start of the row by the key signature (more than the padding), so without the snap
        // the target for bar 1 would be a few pixels right of 0.
        REQUIRE(layout.headerWidth > layout.pinnedHeaderWidth + kRowScrollLeftPadding);

        const auto first = locateCursor(layout, 0, 0.0);
        const auto second = locateCursor(layout, 1, 0.0);
        REQUIRE(first.has_value());
        REQUIRE(second.has_value());

        for (const double viewWidth : {600.0, 900.0, 1600.0})
        {
            CAPTURE(viewWidth);
            HorizontalScrollGeometry g;
            g.viewLeft = 400.0; // scrolled away; a loop restart, a click on bar 1 or a Back to cursor brings it back
            g.viewWidth = viewWidth;
            g.contentWidth = layout.totalWidth;
            g.barLeft = first->barRect.x;
            g.barRight = first->barRect.right();
            g.cursorX = first->x;
            g.pinnedHeaderWidth = effectivePinnedHeaderWidth(layout.pinnedHeaderWidth, viewWidth);
            g.headerWidth = layout.headerWidth;

            // Auto-follow (Page) and the jump (forced).
            const auto followed = autoScrollTargetX(AutoScrollMode::Page, g);
            REQUIRE(followed.has_value());
            CHECK(*followed == 0.0);
            const auto jumped = forcedPageTargetX(g);
            REQUIRE(jumped.has_value());
            CHECK(*jumped == 0.0);
            const auto smooth = smoothTargetX(g);
            REQUIRE(smooth.has_value());
            CHECK(*smooth == 0.0);

            // Bar 2 is not snapped: it lands right of the strip.
            g.viewLeft = 0.0;
            g.barLeft = second->barRect.x;
            g.barRight = second->barRect.right();
            g.cursorX = second->x;
            const auto next = forcedPageTargetX(g);
            REQUIRE(next.has_value());
            CHECK(*next == Approx(second->barRect.x - g.pinnedHeaderWidth - kRowScrollLeftPadding));
            CHECK(*next > 0.0);
        }
    }
}

TEST_CASE("Scroll: snapRowScrollX snaps only a target that would leave the start of the row next to the strip", "[layout][scroll][row]")
{
    // The row starts at 100 and the strip is 70 wide: 30 of the start would show right of it, plus the padding.
    const double threshold = 30.0 + kRowScrollLeftPadding;
    CHECK(snapRowScrollX(threshold - 0.5, 100.0, 70.0) == 0.0);
    CHECK(snapRowScrollX(-5.0, 100.0, 70.0) == 0.0);
    CHECK(snapRowScrollX(threshold + 0.5, 100.0, 70.0) == Approx(threshold + 0.5));
    // No strip (not pinned) or no known row start: the target stays.
    CHECK(snapRowScrollX(10.0, 100.0, 0.0) == 10.0);
    CHECK(snapRowScrollX(10.0, 0.0, 70.0) == 10.0);
    CHECK(snapRowScrollX(10.0, std::nan(""), 70.0) == 10.0);
    CHECK(snapRowScrollX(10.0, 100.0, std::nan("")) == 10.0);
    // A strip as wide as the row start (a row without a key signature): nothing between them, only the old clamp applies.
    CHECK(snapRowScrollX(-3.0, 100.0, 100.0) == 0.0);
    CHECK(snapRowScrollX(kRowScrollLeftPadding + 1.0, 100.0, 100.0) == Approx(kRowScrollLeftPadding + 1.0));
}

TEST_CASE("Scroll: with a capo the strip can be wider than the row start; bar 1 still lands at 0 and bar 2 right of the strip",
          "[layout][scroll][row][pinned][capo]")
{
    auto loaded = loadFixture("staff");
    REQUIRE(loaded.ok());
    ScoreModel score = *loaded.score;
    score.tracks[0].capo = 36;
    score.masterBars[0].keySig.accidentalCount = 0;

    for (const auto mode : {NotationMode::Tab, NotationMode::Standard, NotationMode::Both})
    {
        CAPTURE(static_cast<int>(mode));
        auto settings = rowSettings();
        settings.notation = mode;
        const auto layout = mustLayout(score, settings);
        const auto first = locateCursor(layout, 0, 0.0);
        const auto second = locateCursor(layout, 1, 0.0);
        REQUIRE(first.has_value());
        REQUIRE(second.has_value());
        // (Whether the strip is wider than the row start depends on the clef region; both orders must work.)
        for (const double viewWidth : {600.0, 1600.0})
        {
            CAPTURE(viewWidth);
            HorizontalScrollGeometry g;
            g.viewLeft = 400.0;
            g.viewWidth = viewWidth;
            g.contentWidth = layout.totalWidth;
            g.pinnedHeaderWidth = effectivePinnedHeaderWidth(layout.pinnedHeaderWidth, viewWidth);
            g.headerWidth = layout.headerWidth;
            g.barLeft = first->barRect.x;
            g.barRight = first->barRect.right();
            g.cursorX = first->x;
            const auto jumped = forcedPageTargetX(g);
            REQUIRE(jumped.has_value());
            CHECK(*jumped == 0.0);

            g.viewLeft = 0.0;
            g.barLeft = second->barRect.x;
            g.barRight = second->barRect.right();
            g.cursorX = second->x;
            const auto next = forcedPageTargetX(g);
            const double expected = second->barRect.x - g.pinnedHeaderWidth - kRowScrollLeftPadding;
            if (expected > 1.0)
            {
                REQUIRE(next.has_value());
                // Bar 2 lands exactly right of the strip (padding), whatever the strip and the row start are.
                CHECK(second->barRect.x - *next - g.pinnedHeaderWidth == Approx(kRowScrollLeftPadding));
                CHECK(*next > 0.0);
            }
        }
    }
}

TEST_CASE("Layout: the repeat count is not written in a bar with an alternate ending", "[layout][ending]")
{
    const auto score = makeBars(4, {},
                                [](int b, MasterBar& master)
                                {
                                    master.repeatEndCount = b == 0 || b == 2 ? 3 : 0;
                                    master.alternateEndingsMask = b == 2 ? 1 : 0;
                                });
    const auto layout = mustLayout(score, pageSettings(900.0));
    // Bar 1 shows "3x"; bar 3 has the ending "1." and shows none.
    CHECK(distinctTexts(layout, TextRole::RepeatCount) == std::vector<std::string>{"3x"});
}

TEST_CASE("Layout: a bracket that goes on in the next system is open at the system end; the last bar of the score closes it", "[layout][ending]")
{
    // Bars 3..10 share one ending and the score goes on after them.
    const auto score = makeBars(14, {}, [](int b, MasterBar& master) { master.alternateEndingsMask = b >= 2 && b <= 9 ? 1 : 0; });
    const auto layout = mustLayout(score, pageSettings(420.0));
    REQUIRE(layout.systems.size() > 2);
    std::size_t brackets = 0;
    for (const auto& bracket : distinctPaths(layout, false))
        if (bracket.path.segments.size() >= 2 && bracket.path.segments.size() <= 4 && bracket.path.segments[0].x1 != bracket.path.segments.back().x1)
        {
            ++brackets;
            const auto& last = bracket.path.segments.back();
            const auto& before = bracket.path.segments[bracket.path.segments.size() - 2];
            CHECK(last.y1 == Approx(before.y1)); // the last piece runs along the top: no hook at the end
        }
    CHECK(brackets >= 3);

    // The last bar of the score closes its bracket, with no repeat sign to stop before.
    const auto closed = makeBars(3, {}, [](int b, MasterBar& master) { master.alternateEndingsMask = b == 2 ? 1 : 0; });
    const auto layout2 = mustLayout(closed, pageSettings(900.0));
    std::size_t hooks = 0;
    for (const auto& bracket : distinctPaths(layout2, false))
        if (bracket.path.segments.size() == 4)
        {
            ++hooks;
            float barEnd = 0.0f;
            for (const auto& bar : layout2.systems[0].bars)
                if (bar.masterBarIndex == 2)
                    barEnd = bar.endX;
            CHECK(barEnd - bracket.path.segments[2].x1 < 5.0f);
        }
    CHECK(hooks == 1);
}

TEST_CASE("repeat_endings.gp: labels, and which bracket ends are open or closed", "[layout][ending]")
{
    auto loaded = loadFixture("repeat_endings");
    REQUIRE(loaded.ok());
    LayoutSettings settings = pageSettings(1000.0);
    settings.notation = NotationMode::Both;
    const auto layout = mustLayout(*loaded.score, settings);
    REQUIRE(layout.ok());
    CHECK(distinctTexts(layout, TextRole::EndingLabel) ==
          std::vector<std::string>{"1.", "2.", "1-3", "4-5", "6.", "7.", "8."});
    // Only the count above bar 8 (the others are 2, or sit under a bracket).
    CHECK(distinctTexts(layout, TextRole::RepeatCount) == std::vector<std::string>{"3x"});
    // Closed (the right end hooks down) after a closing repeat (1., 1-3, 4-5, 6.) and on the last bar of the score (8.); open
    // (it runs along the top) for "2." and "7.". Each bracket is found by its label, which stands just right of its left end.
    std::map<std::string, bool> closedOf;
    for (const auto& system : layout.systems)
        for (const auto& label : system.primitives)
        {
            const auto* text = std::get_if<Text>(&label);
            if (text == nullptr || text->role != TextRole::EndingLabel)
                continue;
            for (const auto& primitive : system.primitives)
            {
                const auto* path = std::get_if<Path>(&primitive);
                if (path == nullptr || path->fill || path->segments.size() < 3)
                    continue;
                const auto& first = path->segments.front();
                if (std::abs(text->x - first.x1) > 12.0f)
                    continue;
                const auto& last = path->segments.back();
                const auto& before = path->segments[path->segments.size() - 2];
                closedOf[text->utf8] = last.y1 != before.y1;
            }
        }
    const std::map<std::string, bool> expected{{"1.", true}, {"2.", false}, {"1-3", true}, {"4-5", true}, {"6.", true}, {"7.", false}, {"8.", true}};
    CHECK(closedOf == expected);
}
