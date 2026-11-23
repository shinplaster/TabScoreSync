// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// Phase 4d-1 and 4d-2: where the layout draws articulations, ghost notes, dynamics, tremolo picking, brush strokes, arpeggios,
// pick strokes, tapping, slap, pop and fermatas, and the whammy bar, trills, ornaments, wah, rasgueado, golpe, dead slaps, pick
// scrapes, hairpins and fades, in the tab, the five-line staff and both.

#include "TestSupport.h"

#include "core/layout/DynamicMarks.h"
#include "core/layout/EffectMarks.h"
#include "core/layout/FontMetrics.h"
#include "core/layout/LayoutEngine.h"
#include "core/layout/MarkShapes.h"
#include "core/layout/SmuflMetrics.h"
#include "core/layout/StandardStaff.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <functional>
#include <optional>
#include <string>
#include <variant>

using namespace tss::test;
using Catch::Approx;

namespace
{

const FontMetrics kMetrics = FontMetrics::nominal();
constexpr double kUnit = 11.0;

constexpr std::uint32_t kAccentAbove = smufl::kArticAccentAbove;
constexpr std::uint32_t kAccentBelow = smufl::kArticAccentBelow;
constexpr std::uint32_t kStaccatoAbove = smufl::kArticStaccatoAbove;
constexpr std::uint32_t kStaccatoBelow = smufl::kArticStaccatoBelow;
constexpr std::uint32_t kTenutoAbove = smufl::kArticTenutoAbove;
constexpr std::uint32_t kMarcatoAbove = smufl::kArticMarcatoAbove;

const NotationMode kModes[] = {NotationMode::Tab, NotationMode::Standard, NotationMode::Both};

LayoutSettings settingsFor(NotationMode mode, LayoutMode layoutMode = LayoutMode::Page, double width = 900.0)
{
    LayoutSettings settings;
    settings.notation = mode;
    settings.mode = layoutMode;
    settings.availableWidth = width;
    return settings;
}

LayoutResult mustLayout(const ScoreModel& score, NotationMode mode, LayoutMode layoutMode = LayoutMode::Page, double width = 900.0)
{
    auto result = layoutScore(score, settingsFor(mode, layoutMode, width), kMetrics);
    REQUIRE(result.has_value());
    REQUIRE(result->status == LayoutStatus::Ok);
    return std::move(*result);
}

Track makeGuitarTrack()
{
    Track track;
    track.name = "Guitar";
    track.instrument = InstrumentKind::Guitar;
    track.tuningMidi = {64, 59, 55, 50, 45, 40};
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

/** A quarter note beat at quarter number `index` of a 4/4 bar. A note on string 1 at fret 8 (C5) has a stem that points down. */
Beat quarter(int index, std::vector<Note> notes)
{
    Beat beat;
    beat.start = Rational(index, 4);
    beat.noteValue = Rational(1, 4);
    beat.duration = Rational(1, 4);
    beat.notes = std::move(notes);
    beat.isRest = beat.notes.empty();
    return beat;
}

/** A voice of four quarter notes (string 1, fret 8: C5, stem down) where `adjust(beat index, beat)` may add effects. */
Voice fourQuarters(const std::function<void(int, Beat&)>& adjust = {}, int string = 1, int fret = 8)
{
    Voice voice;
    for (int i = 0; i < 4; ++i)
    {
        Beat beat = quarter(i, {makeNote(string, fret)});
        if (adjust)
            adjust(i, beat);
        voice.beats.push_back(std::move(beat));
    }
    return voice;
}

ScoreModel scoreOf(std::vector<std::vector<Voice>> bars, std::vector<MasterBar> masters = {})
{
    ScoreModel score;
    Track track = makeGuitarTrack();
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

ScoreModel oneBar(Voice voice, MasterBar master = {})
{
    std::vector<std::vector<Voice>> bars;
    bars.push_back({std::move(voice)});
    return scoreOf(std::move(bars), {master});
}

std::vector<Glyph> glyphsOf(const LayoutResult& layout, std::uint32_t codepoint)
{
    std::vector<Glyph> out;
    for (const auto& system : layout.systems)
        for (const auto& primitive : system.primitives)
            if (const auto* glyph = std::get_if<Glyph>(&primitive))
                if (glyph->codepoint == codepoint)
                    out.push_back(*glyph);
    return out;
}

std::size_t countGlyph(const LayoutResult& layout, std::uint32_t codepoint)
{
    return glyphsOf(layout, codepoint).size();
}

std::vector<Text> textsOf(const LayoutResult& layout, const std::string& utf8)
{
    std::vector<Text> out;
    for (const auto& system : layout.systems)
        for (const auto& primitive : system.primitives)
            if (const auto* text = std::get_if<Text>(&primitive))
                if (text->utf8 == utf8)
                    out.push_back(*text);
    return out;
}

/** The slashes of a tremolo picking: filled paths of a closed parallelogram (MoveTo, three LineTo, Close). */
std::size_t countSlashes(const LayoutResult& layout)
{
    std::size_t total = 0;
    for (const auto& system : layout.systems)
        for (const auto& primitive : system.primitives)
            if (const auto* path = std::get_if<Path>(&primitive))
                if (path->fill && path->segments.size() == 5)
                    ++total;
    return total;
}

/** The heads of the arrows of brush strokes and arpeggios: filled triangles (MoveTo, two LineTo, Close). */
std::size_t countArrowHeads(const LayoutResult& layout)
{
    std::size_t total = 0;
    for (const auto& system : layout.systems)
        for (const auto& primitive : system.primitives)
            if (const auto* path = std::get_if<Path>(&primitive))
                if (path->fill && path->segments.size() == 4 && path->segments[1].kind == PathSegmentKind::LineTo)
                    ++total;
    return total;
}

std::size_t countStrokedPaths(const LayoutResult& layout)
{
    std::size_t total = 0;
    for (const auto& system : layout.systems)
        for (const auto& primitive : system.primitives)
            if (const auto* path = std::get_if<Path>(&primitive))
                if (!path->fill)
                    ++total;
    return total;
}

std::size_t countEllipses(const LayoutResult& layout)
{
    std::size_t total = 0;
    for (const auto& system : layout.systems)
        for (const auto& primitive : system.primitives)
            if (std::holds_alternative<Ellipse>(primitive))
                ++total;
    return total;
}

StaffExtent staffOf(const LayoutResult& layout, StaffKind kind)
{
    for (const auto& staff : layout.systems.front().staves)
        if (staff.kind == kind)
            return staff;
    FAIL_CHECK("no such staff");
    return {};
}

} // namespace

// ---------------------------------------------------------------------------------------------
// Dynamics
// ---------------------------------------------------------------------------------------------

TEST_CASE("Dynamics: a mark where the value changes in its voice, and on the first beat of each voice", "[layout][effects][dynamics]")
{
    // Bar 1: voice 1 f f mf mf; voice 2 mp (all four). Bar 2: voice 1 mf f f f; voice 2 mp mp p p (the second beat a rest).
    const auto make = [](std::vector<Dynamic> values, bool rest = false)
    {
        Voice voice;
        for (int i = 0; i < 4; ++i)
        {
            Beat beat = quarter(i, rest && i == 1 ? std::vector<Note>{} : std::vector<Note>{makeNote(1, 5)});
            beat.dynamic = values[static_cast<std::size_t>(i)];
            voice.beats.push_back(std::move(beat));
        }
        return voice;
    };
    const auto score = scoreOf({{make({Dynamic::F, Dynamic::F, Dynamic::MF, Dynamic::MF}), make({Dynamic::MP, Dynamic::MP, Dynamic::MP, Dynamic::MP})},
                                {make({Dynamic::MF, Dynamic::F, Dynamic::F, Dynamic::F}),
                                 make({Dynamic::MP, Dynamic::MP, Dynamic::P, Dynamic::P}, true)}});
    const auto shown = findShownDynamics(score.tracks[0]);
    REQUIRE(shown.size() == 2);
    CHECK(shown[0].isShown(0, 0));
    CHECK_FALSE(shown[0].isShown(0, 1));
    CHECK(shown[0].isShown(0, 2));
    CHECK_FALSE(shown[0].isShown(0, 3));
    CHECK(shown[0].isShown(1, 0)); // the first beat of voice 2
    CHECK_FALSE(shown[0].isShown(1, 1));
    CHECK_FALSE(shown[1].isShown(0, 0)); // mf continues from bar 1
    CHECK(shown[1].isShown(0, 1));       // f
    CHECK_FALSE(shown[1].isShown(0, 2));
    CHECK_FALSE(shown[1].isShown(1, 0)); // mp continues
    CHECK_FALSE(shown[1].isShown(1, 1)); // a rest: no mark, and it does not take part
    CHECK(shown[1].isShown(1, 2));       // p
    CHECK_FALSE(shown[1].isShown(1, 3));
    // Out of range questions are harmless.
    CHECK_FALSE(shown[0].isShown(9, 9));
}

TEST_CASE("Dynamics: the first beat of a voice that starts later always gets one", "[layout][effects][dynamics]")
{
    Voice later; // voice 2 appears in bar 2 with the same dynamic as voice 1
    for (int i = 0; i < 4; ++i)
        later.beats.push_back(quarter(i, {makeNote(2, 3)}));
    const auto score = scoreOf({{fourQuarters()}, {fourQuarters(), later}});
    const auto shown = findShownDynamics(score.tracks[0]);
    REQUIRE(shown.size() == 2);
    CHECK(shown[0].isShown(0, 0));
    CHECK_FALSE(shown[1].isShown(0, 0));
    CHECK(shown[1].isShown(1, 0)); // (the model default is f for both)
}

TEST_CASE("Dynamics: drawn only where they change, under the staff of every notation", "[layout][effects][dynamics]")
{
    const auto score = oneBar(fourQuarters([](int i, Beat& beat) { beat.dynamic = i < 2 ? Dynamic::F : Dynamic::PP; }));
    for (const auto mode : kModes)
    {
        const auto layout = mustLayout(score, mode);
        CAPTURE(static_cast<int>(mode));
        const auto forte = glyphsOf(layout, smufl::kDynamicCodepoints[5]);
        const auto pianissimo = glyphsOf(layout, smufl::kDynamicCodepoints[1]);
        REQUIRE(forte.size() == 1); // beat 2 repeats it
        REQUIRE(pianissimo.size() == 1);
        const auto& sys = layout.systems.front();
        const float lowestStaffBottom = sys.staves.back().bottom;
        const float highestStaffBottom = sys.staves.front().bottom;
        if (mode == NotationMode::Both)
        {
            // Between the staves: under the five-line staff, above the tab staff.
            CHECK(forte[0].y > highestStaffBottom);
            CHECK(forte[0].y < sys.staves.back().top);
        }
        else
            CHECK(forte[0].y > lowestStaffBottom);
        // Inside the system, and at the beat.
        CHECK(forte[0].y < sys.bounds.bottom());
        CHECK(pianissimo[0].y == Approx(forte[0].y));
        const auto& beats = sys.bars.front().beats;
        const float centre = forte[0].x + smufl::kDynamicBoxes[5].centreX() * forte[0].size / 4.0f;
        CHECK(centre == Approx(beats[0].x).margin(0.01));
        const float centre2 = pianissimo[0].x + smufl::kDynamicBoxes[1].centreX() * pianissimo[0].size / 4.0f;
        CHECK(centre2 == Approx(beats[2].x).margin(0.01));
    }
}

TEST_CASE("Dynamics: they hang under the stems of the tab", "[layout][effects][dynamics]")
{
    const auto score = oneBar(fourQuarters([](int, Beat& beat) { beat.dynamic = Dynamic::F; }));
    const auto tab = mustLayout(score, NotationMode::Tab);
    float lowestStem = 0.0f;
    for (const auto& primitive : tab.systems.front().primitives)
        if (const auto* line = std::get_if<Line>(&primitive))
            if (line->x1 == line->x2 && line->y1 > tab.systems.front().staffBottom)
                lowestStem = std::max(lowestStem, line->y2);
    REQUIRE(lowestStem > 0.0f);
    const auto forte = glyphsOf(tab, smufl::kDynamicCodepoints[5]);
    REQUIRE(forte.size() == 1);
    // The top of the letter f is below the end of the stems.
    CHECK(forte[0].y - smufl::kDynamicTop * forte[0].size / 4.0f >= lowestStem - 0.01f);

    // A system without a dynamic (a rest) is shorter by the row.
    Voice rest;
    rest.beats.push_back(quarter(0, {}));
    const auto bare = mustLayout(oneBar(rest), NotationMode::Tab);
    CHECK(tab.systems.front().bounds.h > bare.systems.front().bounds.h);
}

TEST_CASE("Dynamics: two in a row get room", "[layout][effects][dynamics]")
{
    const Dynamic values[] = {Dynamic::PPP, Dynamic::PP, Dynamic::P, Dynamic::MP};
    const auto crowded = oneBar(fourQuarters([&](int i, Beat& beat) { beat.dynamic = values[i]; }));
    for (const auto mode : kModes)
    {
        const auto layout = mustLayout(crowded, mode, LayoutMode::Horizontal);
        CAPTURE(static_cast<int>(mode));
        const auto& beats = layout.systems.front().bars.front().beats;
        // ppp then pp: their glyphs must not overlap.
        const float needed = 0.5f * (smufl::kDynamicBoxes[0].width() + smufl::kDynamicBoxes[1].width()) * 0.8f;
        CHECK(beats[1].x - beats[0].x >= needed * static_cast<float>(kUnit) - 0.01f);
        // All four are drawn.
        std::size_t drawn = 0;
        for (const auto code : smufl::kDynamicCodepoints)
            drawn += countGlyph(layout, code);
        CHECK(drawn == 4);
    }
}

// ---------------------------------------------------------------------------------------------
// Articulations and ghost notes
// ---------------------------------------------------------------------------------------------

TEST_CASE("Articulations: beside the head opposite the stem on the five-line staff, in the row above the tab alone", "[layout][effects][articulation]")
{
    const auto score = oneBar(fourQuarters(
        [](int i, Beat& beat)
        {
            auto& e = beat.notes.front().effects;
            e.accent = i == 0;
            e.heavyAccent = i == 1;
            e.staccato = i == 2;
            e.tenuto = i == 3;
        }));
    // Tab alone: small symbols in the row above the tab staff.
    {
        const auto layout = mustLayout(score, NotationMode::Tab);
        const float tabTop = staffOf(layout, StaffKind::Tab).top;
        for (const auto code : {kAccentAbove, kMarcatoAbove, kStaccatoAbove, kTenutoAbove})
        {
            const auto glyphs = glyphsOf(layout, code);
            REQUIRE(glyphs.size() == 1);
            CHECK(glyphs[0].y < tabTop);
            CHECK(glyphs[0].y > layout.systems.front().bounds.y);
        }
        // In the order of the beats.
        CHECK(glyphsOf(layout, kAccentAbove)[0].x < glyphsOf(layout, kMarcatoAbove)[0].x);
    }
    // The five-line staff: the stem points down, the symbols are above the head (and none on the tab staff in Both).
    for (const auto mode : {NotationMode::Standard, NotationMode::Both})
    {
        const auto layout = mustLayout(score, mode);
        const auto std5 = staffOf(layout, StaffKind::Standard);
        CAPTURE(static_cast<int>(mode));
        for (const auto code : {kAccentAbove, kMarcatoAbove, kStaccatoAbove, kTenutoAbove})
        {
            const auto glyphs = glyphsOf(layout, code);
            REQUIRE(glyphs.size() == 1);
            CHECK(glyphs[0].y < std5.bottom); // never below the five-line staff
        }
        // An accent or a marcato lies outside the staff, above its top line.
        CHECK(glyphsOf(layout, kAccentAbove)[0].y < std5.top);
        CHECK(glyphsOf(layout, kMarcatoAbove)[0].y < std5.top);
    }
}

TEST_CASE("Articulations: below a head whose stem points up, one symbol per chord, staccato nearest the head", "[layout][effects][articulation]")
{
    // String 5 fret 3 is C3: low on the staff, the stem points up. Two notes of a chord: one symbol only.
    Voice voice;
    {
        Beat chord = quarter(0, {makeNote(5, 3), makeNote(4, 2)});
        chord.notes[0].effects.staccato = true;
        chord.notes[1].effects.staccato = true;
        chord.notes[0].effects.accent = true;
        voice.beats.push_back(chord);
    }
    for (int i = 1; i < 4; ++i)
        voice.beats.push_back(quarter(i, {makeNote(5, 3)}));
    const auto layout = mustLayout(oneBar(voice), NotationMode::Standard);
    const auto below = glyphsOf(layout, kStaccatoBelow);
    REQUIRE(below.size() == 1);
    REQUIRE(glyphsOf(layout, kAccentBelow).size() == 1);
    CHECK(countGlyph(layout, kStaccatoAbove) == 0);
    // The staccato dot is nearer to the head than the accent: the accent is further down the page.
    CHECK(glyphsOf(layout, kAccentBelow)[0].y > below[0].y);
    // Below the staff.
    CHECK(below[0].y > staffOf(layout, StaffKind::Standard).bottom - 1.0f);
}

TEST_CASE("Ghost notes: parentheses on the five-line staff, \"(5)\" in the tab", "[layout][effects][ghost]")
{
    const auto plain = oneBar(fourQuarters());
    const auto ghost = oneBar(fourQuarters([](int i, Beat& beat) { beat.notes.front().effects.ghost = i == 3; }));
    for (const auto mode : kModes)
    {
        CAPTURE(static_cast<int>(mode));
        const auto a = mustLayout(plain, mode);
        const auto b = mustLayout(ghost, mode);
        const std::size_t tabTexts = textsOf(b, "(8)").size();
        const std::size_t parens = countStrokedPaths(b) - countStrokedPaths(a);
        if (mode == NotationMode::Standard)
        {
            CHECK(tabTexts == 0);
            CHECK(parens == 2);
        }
        else if (mode == NotationMode::Tab)
        {
            CHECK(tabTexts == 1);
            CHECK(parens == 0);
        }
        else
        {
            CHECK(tabTexts == 1);
            CHECK(parens == 2);
        }
        CHECK(textsOf(a, "(8)").empty());
    }
    // A ghost note that is also a tie destination has one pair of parentheses, and a ghost note is never circled.
    Voice voice;
    Beat half;
    half.start = Rational(0);
    half.noteValue = Rational(1, 2);
    half.duration = Rational(1, 2);
    half.notes = {makeNote(1, 5)};
    half.notes[0].effects.ghost = true;
    half.notes[0].tie = TieState::Destination;
    voice.beats.push_back(half);
    const auto tied = mustLayout(oneBar(voice), NotationMode::Tab);
    CHECK(textsOf(tied, "(5)").size() == 1);
    CHECK(textsOf(tied, "((5))").empty());
    CHECK(countEllipses(tied) == 0);
}

TEST_CASE("Ghost notes: the parentheses of a chord enclose the whole chord", "[layout][effects][ghost]")
{
    Voice voice;
    voice.beats.push_back(quarter(0, {makeNote(1, 5), makeNote(3, 5)}));
    for (auto& note : voice.beats[0].notes)
        note.effects.ghost = true;
    const auto layout = mustLayout(oneBar(voice), NotationMode::Standard);
    std::vector<Path> arcs;
    for (const auto& primitive : layout.systems.front().primitives)
        if (const auto* path = std::get_if<Path>(&primitive))
            if (!path->fill)
                arcs.push_back(*path);
    REQUIRE(arcs.size() == 2);
    // The arc runs from the top of the chord to its bottom: more than a staff space (a single head is one).
    const float top = std::min(arcs[0].segments[0].y1, arcs[0].segments[1].y2);
    const float bottom = std::max(arcs[0].segments[0].y1, arcs[0].segments[1].y2);
    CHECK(bottom - top > static_cast<float>(2.0 * 0.8 * kUnit));
    // One on each side of the heads.
    CHECK(arcs[0].segments[0].x1 < arcs[1].segments[0].x1);
}

// ---------------------------------------------------------------------------------------------
// Tremolo picking, brush strokes and arpeggios
// ---------------------------------------------------------------------------------------------

TEST_CASE("Tremolo picking: slashes across the stem, in the tab under the fret number (Both) or across its stem (tab alone)",
          "[layout][effects][tremolo]")
{
    for (int slashes = 1; slashes <= 3; ++slashes)
    {
        Voice voice;
        voice.beats.push_back(quarter(0, {makeNote(1, 5)}));
        voice.beats.back().effects.tremoloSlashes = slashes;
        const auto layout = [&](NotationMode mode) { return mustLayout(oneBar(voice), mode); };
        CAPTURE(slashes);
        CHECK(countSlashes(layout(NotationMode::Standard)) == static_cast<std::size_t>(slashes));
        CHECK(countSlashes(layout(NotationMode::Tab)) == static_cast<std::size_t>(slashes));
        CHECK(countSlashes(layout(NotationMode::Both)) == static_cast<std::size_t>(2 * slashes));
    }
    // Both: the slashes of the tab are under its fret number.
    Voice voice;
    voice.beats.push_back(quarter(0, {makeNote(2, 5)}));
    voice.beats.back().effects.tremoloSlashes = 2;
    const auto both = mustLayout(oneBar(voice), NotationMode::Both);
    const auto tab = staffOf(both, StaffKind::Tab);
    std::size_t belowNumber = 0;
    const float numberY = tab.top + static_cast<float>(1.0 * kUnit); // string 2
    for (const auto& primitive : both.systems.front().primitives)
        if (const auto* path = std::get_if<Path>(&primitive))
            if (path->fill && path->segments.size() == 5 && path->segments[0].y1 > numberY && path->segments[0].y1 < tab.bottom + static_cast<float>(kUnit))
                ++belowNumber;
    CHECK(belowNumber == 2);
}

TEST_CASE("Brush strokes and arpeggios: an arrow left of the chord", "[layout][effects][stroke]")
{
    // Three-note chord on strings 1 to 3.
    const auto chord = [](const std::function<void(BeatEffects&)>& set)
    {
        Voice voice;
        voice.beats.push_back(quarter(0, {makeNote(1, 5), makeNote(2, 5), makeNote(3, 5)}));
        set(voice.beats.back().effects);
        return oneBar(voice);
    };
    const auto brush = chord([](BeatEffects& e) { e.brush = StrokeDirection::Up; });
    const auto arpeggio = chord([](BeatEffects& e) { e.arpeggio = StrokeDirection::Down; });
    // The tab staff and the five-line staff alone each show one arrow; next to the tab staff the five-line staff shows no brush
    // stroke but does show an arpeggio.
    CHECK(countArrowHeads(mustLayout(brush, NotationMode::Tab)) == 1);
    CHECK(countArrowHeads(mustLayout(brush, NotationMode::Standard)) == 1);
    CHECK(countArrowHeads(mustLayout(brush, NotationMode::Both)) == 1);
    CHECK(countArrowHeads(mustLayout(arpeggio, NotationMode::Tab)) == 1);
    CHECK(countArrowHeads(mustLayout(arpeggio, NotationMode::Standard)) == 1);
    CHECK(countArrowHeads(mustLayout(arpeggio, NotationMode::Both)) == 2);
    // An arpeggio is wavy (a stroked path), a brush stroke a plain line.
    CHECK(countStrokedPaths(mustLayout(arpeggio, NotationMode::Tab)) >= 1);

    // The arrow is left of the fret numbers; GPIF "Up" points down.
    const auto layout = mustLayout(brush, NotationMode::Tab);
    const auto tab = staffOf(layout, StaffKind::Tab);
    const float beatX = layout.systems.front().bars.front().beats.front().x;
    std::optional<Path> head;
    for (const auto& primitive : layout.systems.front().primitives)
        if (const auto* path = std::get_if<Path>(&primitive))
            if (path->fill && path->segments.size() == 4)
                head = *path;
    REQUIRE(head.has_value());
    const auto tip = head->segments[0];
    CHECK(tip.x1 < beatX - static_cast<float>(0.5 * kUnit));
    CHECK(tip.y1 > tab.top + static_cast<float>(2.0 * kUnit)); // the tip is at the bottom: it points down
    CHECK(head->segments[1].y1 < tip.y1);

    const auto upArrow = mustLayout(chord([](BeatEffects& e) { e.brush = StrokeDirection::Down; }), NotationMode::Tab);
    for (const auto& primitive : upArrow.systems.front().primitives)
        if (const auto* path = std::get_if<Path>(&primitive))
            if (path->fill && path->segments.size() == 4)
                head = *path;
    CHECK(head->segments[1].y1 > head->segments[0].y1); // the tip is at the top: it points up
}

TEST_CASE("Brush strokes and arpeggios make room left of the chord", "[layout][effects][stroke]")
{
    // Sixteenth notes: their natural distance is less than what a number and an arrow need.
    Voice plain;
    Voice stroked;
    for (int i = 0; i < 4; ++i)
    {
        Beat beat = quarter(0, {makeNote(1, 5), makeNote(2, 5)});
        beat.start = Rational(i, 16);
        beat.noteValue = Rational(1, 16);
        beat.duration = Rational(1, 16);
        plain.beats.push_back(beat);
        stroked.beats.push_back(beat);
    }
    stroked.beats[1].effects.arpeggio = StrokeDirection::Up;
    for (const auto mode : kModes)
    {
        const auto a = mustLayout(oneBar(plain), mode, LayoutMode::Horizontal);
        const auto b = mustLayout(oneBar(stroked), mode, LayoutMode::Horizontal);
        const auto& ax = a.systems.front().bars.front().beats;
        const auto& bx = b.systems.front().bars.front().beats;
        CAPTURE(static_cast<int>(mode));
        CHECK(bx[1].x - bx[0].x > ax[1].x - ax[0].x);
        // The distance after the beat with the arrow is unchanged.
        CHECK(bx[3].x - bx[2].x == Approx(ax[3].x - ax[2].x).margin(0.01));
    }
}

// ---------------------------------------------------------------------------------------------
// Marks above the staves
// ---------------------------------------------------------------------------------------------

TEST_CASE("Pick strokes: above the tab staff, above the five-line staff when it is alone, not on it in Both", "[layout][effects][marks]")
{
    const auto score = oneBar(fourQuarters(
        [](int i, Beat& beat)
        {
            if (i == 0)
                beat.effects.pickStroke = StrokeDirection::Up;
            if (i == 1)
                beat.effects.pickStroke = StrokeDirection::Down;
        }));
    for (const auto mode : kModes)
    {
        const auto layout = mustLayout(score, mode);
        CAPTURE(static_cast<int>(mode));
        const auto up = glyphsOf(layout, smufl::kStringsUpBow);
        const auto down = glyphsOf(layout, smufl::kStringsDownBow);
        REQUIRE(up.size() == 1); // (once, not on both staves)
        REQUIRE(down.size() == 1);
        const auto& sys = layout.systems.front();
        if (mode == NotationMode::Both)
        {
            // Tab-preferred: between the staves, right above the tab staff.
            CHECK(up[0].y > sys.staves.front().bottom);
            CHECK(up[0].y < sys.staves.back().top);
        }
        else
        {
            CHECK(up[0].y < sys.staves.front().top);
            CHECK(up[0].y > sys.bounds.y);
        }
        CHECK(up[0].x < down[0].x);
        // Where the beat is.
        const float centre = up[0].x + smufl::kStringsUpBowBox.centreX() * up[0].size / 4.0f;
        CHECK(centre == Approx(sys.bars.front().beats[0].x).margin(0.5));
    }
}

TEST_CASE("Tapping, slap and pop: letters above the staves", "[layout][effects][marks]")
{
    const auto score = oneBar(fourQuarters(
        [](int i, Beat& beat)
        {
            if (i == 0)
                beat.notes.front().effects.tapped = true;
            if (i == 1)
                beat.notes.front().effects.leftHandTapped = true;
            if (i == 2)
                beat.effects.slapped = true;
            if (i == 3)
                beat.effects.popped = true;
        }));
    for (const auto mode : kModes)
    {
        const auto layout = mustLayout(score, mode);
        CAPTURE(static_cast<int>(mode));
        const auto& sys = layout.systems.front();
        const std::size_t staves = mode == NotationMode::Both ? 2 : 1;
        // Tap and left-hand tap are on both staves, slap and pop only on the preferred one.
        CHECK(textsOf(layout, "T").size() == 2 * staves);
        CHECK(countEllipses(layout) == staves);
        CHECK(textsOf(layout, "S").size() == 1);
        CHECK(textsOf(layout, "P").size() == 1);
        for (const auto& text : textsOf(layout, "T"))
            CHECK(text.y > sys.bounds.y);
        if (mode == NotationMode::Both)
        {
            const auto letters = textsOf(layout, "S");
            CHECK(letters[0].y > sys.staves.front().bottom); // tab-preferred: between the staves
            CHECK(letters[0].y < sys.staves.back().top);
            // The "T" marks are above the five-line staff and above the tab staff.
            const auto taps = textsOf(layout, "T");
            const float high = std::min(taps[0].y, taps[1].y);
            const float low = std::max(taps[0].y, taps[1].y);
            CHECK(high < sys.staves.front().top);
            CHECK(low > sys.staves.front().bottom);
            CHECK(low < sys.staves.back().top);
        }
        else
            CHECK(textsOf(layout, "S")[0].y < sys.staves.front().top);
    }
}

TEST_CASE("Fermatas: in the marks row of the topmost staff at the beat they are on", "[layout][effects][fermata]")
{
    MasterBar master;
    master.fermatas.push_back({FermataType::Short, Rational(0)});
    master.fermatas.push_back({FermataType::Medium, Rational(1)});
    master.fermatas.push_back({FermataType::Long, Rational(2)});
    Voice voice = fourQuarters();
    voice.beats[1] = quarter(1, {}); // a rest with a fermata
    const auto score = oneBar(voice, master);
    struct Expected
    {
        std::uint32_t code;
        smufl::GlyphBox box;
        std::size_t beat;
    };
    const Expected expected[] = {{smufl::kFermataShortAbove, smufl::kFermataShortAboveBox, 0},
                                 {smufl::kFermataAbove, smufl::kFermataAboveBox, 1},
                                 {smufl::kFermataLongAbove, smufl::kFermataLongAboveBox, 2}};
    for (const auto mode : kModes)
    {
        const auto layout = mustLayout(score, mode);
        CAPTURE(static_cast<int>(mode));
        const auto& sys = layout.systems.front();
        const auto& beats = sys.bars.front().beats;
        for (const auto& e : expected)
        {
            const auto glyphs = glyphsOf(layout, e.code);
            REQUIRE(glyphs.size() == 1);
            const float centre = glyphs[0].x + e.box.centreX() * glyphs[0].size / 4.0f;
            CHECK(centre == Approx(beats[e.beat].x).margin(0.01));
            CHECK(glyphs[0].y < sys.staves.front().top); // above the topmost staff
            CHECK(glyphs[0].y > sys.bounds.y);
        }
    }
}

TEST_CASE("Fermatas: between two beats they are placed in proportion, outside the bar they are dropped", "[layout][effects][fermata]")
{
    MasterBar master;
    master.fermatas.push_back({FermataType::Medium, Rational(3, 2)}); // half way between beat 2 and beat 3
    master.fermatas.push_back({FermataType::Long, Rational(4)});      // the end of the bar: not inside it
    master.fermatas.push_back({FermataType::Long, Rational(9)});
    const auto layout = mustLayout(oneBar(fourQuarters(), master), NotationMode::Tab);
    const auto& beats = layout.systems.front().bars.front().beats;
    const auto glyphs = glyphsOf(layout, smufl::kFermataAbove);
    REQUIRE(glyphs.size() == 1);
    const float centre = glyphs[0].x + smufl::kFermataAboveBox.centreX() * glyphs[0].size / 4.0f;
    CHECK(centre == Approx(0.5f * (beats[1].x + beats[2].x)).margin(0.01));
    CHECK(countGlyph(layout, smufl::kFermataLongAbove) == 0);
}

TEST_CASE("Fermatas: a bar without them has no row, the row is part of the height of the system", "[layout][effects][fermata]")
{
    MasterBar master;
    master.fermatas.push_back({FermataType::Medium, Rational(0)});
    for (const auto mode : kModes)
    {
        const auto with = mustLayout(oneBar(fourQuarters(), master), mode);
        const auto without = mustLayout(oneBar(fourQuarters()), mode);
        CAPTURE(static_cast<int>(mode));
        CHECK(with.systems.front().bounds.h > without.systems.front().bounds.h + 5.0f);
        CHECK(countGlyph(without, smufl::kFermataAbove) == 0);
    }
}

TEST_CASE("Fermatas: they stand level with the marks of the neighbouring bars (Standard)", "[layout][effects][fermata]")
{
    MasterBar fermata;
    fermata.fermatas.push_back({FermataType::Medium, Rational(1)});
    const auto stroked = fourQuarters([](int i, Beat& beat)
                                      {
                                          if (i == 0)
                                              beat.effects.pickStroke = StrokeDirection::Down;
                                      });
    const auto score = scoreOf({{stroked}, {fourQuarters()}}, {MasterBar{}, fermata});
    const auto layout = mustLayout(score, NotationMode::Standard);
    const auto bow = glyphsOf(layout, smufl::kStringsDownBow);
    const auto glyphs = glyphsOf(layout, smufl::kFermataAbove);
    REQUIRE(bow.size() == 1);
    REQUIRE(glyphs.size() == 1);
    CHECK(glyphs[0].y == Approx(bow[0].y).margin(0.01)); // the same row
    CHECK(glyphs[0].y < layout.systems.front().staves.front().top);
}

TEST_CASE("Fermatas: in the marks row of the tab staff when it is alone", "[layout][effects][fermata]")
{
    MasterBar fermata;
    fermata.fermatas.push_back({FermataType::Medium, Rational(1)});
    const auto stroked = fourQuarters([](int i, Beat& beat)
                                      {
                                          if (i == 0)
                                              beat.effects.pickStroke = StrokeDirection::Down;
                                      });
    const auto score = scoreOf({{stroked}, {fourQuarters()}}, {MasterBar{}, fermata});
    const auto layout = mustLayout(score, NotationMode::Tab);
    const auto bow = glyphsOf(layout, smufl::kStringsDownBow);
    const auto glyphs = glyphsOf(layout, smufl::kFermataAbove);
    REQUIRE(bow.size() == 1);
    REQUIRE(glyphs.size() == 1);
    CHECK(glyphs[0].y == Approx(bow[0].y).margin(0.01));
    CHECK(glyphs[0].y < layout.systems.front().staves.front().top);
}

TEST_CASE("Fermatas: in Both they are above the five-line staff, level with the taps", "[layout][effects][fermata]")
{
    MasterBar fermata;
    fermata.fermatas.push_back({FermataType::Medium, Rational(1)});
    const auto tapped = fourQuarters([](int i, Beat& beat)
                                     {
                                         if (i == 0)
                                             beat.notes.front().effects.tapped = true;
                                     });
    const auto score = scoreOf({{tapped}, {fourQuarters()}}, {MasterBar{}, fermata});
    const auto layout = mustLayout(score, NotationMode::Both);
    const auto& sys = layout.systems.front();
    const auto glyphs = glyphsOf(layout, smufl::kFermataAbove);
    REQUIRE(glyphs.size() == 1);
    CHECK(glyphs[0].y < sys.staves.front().top); // above the five-line staff (the first staff), not between the staves
    const auto taps = textsOf(layout, "T");
    REQUIRE(taps.size() == 2);
    const float highTap = std::min(taps[0].y, taps[1].y);
    CHECK(glyphs[0].y == Approx(highTap).margin(0.01));
}

TEST_CASE("Fermatas: on the beat of a mark they stand above it", "[layout][effects][fermata]")
{
    MasterBar fermata;
    fermata.fermatas.push_back({FermataType::Medium, Rational(0)});
    const auto plainScore = oneBar(fourQuarters(), fermata);
    const auto accentScore = oneBar(fourQuarters(
                                        [](int i, Beat& beat)
                                        {
                                            if (i == 0)
                                                beat.notes.front().effects.accent = true;
                                        }),
                                    fermata);
    const auto plain = mustLayout(plainScore, NotationMode::Tab);
    const auto accented = mustLayout(accentScore, NotationMode::Tab);
    const auto fermataPlain = glyphsOf(plain, smufl::kFermataAbove);
    const auto fermataAccent = glyphsOf(accented, smufl::kFermataAbove);
    const auto accent = glyphsOf(accented, smufl::kArticAccentAbove);
    REQUIRE(fermataPlain.size() == 1);
    REQUIRE(fermataAccent.size() == 1);
    REQUIRE(accent.size() == 1);
    // The ink of the fermata (its bottom) is not lower than the top of the accent.
    const auto& box = smufl::kArticAccentAboveBox;
    const float accentTop = accent[0].y - box.neY * accent[0].size / 4.0f;
    const float fermataBottom = fermataAccent[0].y - smufl::kFermataAboveBox.swY * fermataAccent[0].size / 4.0f;
    CHECK(fermataBottom <= accentTop + 0.01f);
    // Without the mark the fermata stands lower, and the row is taller with the collision.
    CHECK(fermataPlain[0].y > fermataAccent[0].y - 0.01f);
    CHECK(accented.systems.front().bounds.h > plain.systems.front().bounds.h);
}

TEST_CASE("Fermatas: on the beat of an up bow in the five-line staff they stand clear above it", "[layout][effects][fermata]")
{
    MasterBar fermata;
    fermata.fermatas.push_back({FermataType::Medium, Rational(0)});
    const auto score = oneBar(fourQuarters(
                                  [](int i, Beat& beat)
                                  {
                                      if (i == 0)
                                          beat.effects.pickStroke = StrokeDirection::Up;
                                  }),
                              fermata);
    const auto layout = mustLayout(score, NotationMode::Standard);
    const auto fermatas = glyphsOf(layout, smufl::kFermataAbove);
    const auto bows = glyphsOf(layout, smufl::kStringsUpBow);
    REQUIRE(fermatas.size() == 1);
    REQUIRE(bows.size() == 1);
    // The up bow is the tallest mark: the bottom of the fermata's ink is above its top.
    const float bowTop = bows[0].y - smufl::kStringsUpBowBox.neY * bows[0].size / 4.0f;
    const float fermataBottom = fermatas[0].y - smufl::kFermataAboveBox.swY * fermatas[0].size / 4.0f;
    CHECK(fermataBottom < bowTop);
}

TEST_CASE("Marks in a horizontal row stay in the bar they belong to", "[layout][effects][marks]")
{
    MasterBar fermata;
    fermata.fermatas.push_back({FermataType::Long, Rational(0)});
    const auto score = scoreOf({{fourQuarters()}, {fourQuarters()}, {fourQuarters()}}, {MasterBar{}, fermata, MasterBar{}});
    for (const auto mode : kModes)
    {
        const auto layout = mustLayout(score, mode, LayoutMode::Horizontal);
        CAPTURE(static_cast<int>(mode));
        const auto glyphs = glyphsOf(layout, smufl::kFermataLongAbove);
        REQUIRE(glyphs.size() >= 1);
        const auto& bars = layout.systems.front().bars;
        CHECK(glyphs[0].x > bars[1].rect.x);
        CHECK(glyphs[0].x < bars[1].rect.right());
    }
}

// ---------------------------------------------------------------------------------------------
// Limits
// ---------------------------------------------------------------------------------------------

TEST_CASE("Marks: a bar that carries every mark on every onset stays within the primitive limits", "[layout][effects][limits]")
{
    Voice voice;
    for (int i = 0; i < 1200; ++i)
    {
        Beat beat;
        beat.start = Rational(i, 1200);
        beat.noteValue = Rational(1, 1024);
        beat.duration = Rational(1, 1200);
        beat.notes = {makeNote(1, 5), makeNote(2, 5), makeNote(3, 7), makeNote(6, 0)};
        for (auto& note : beat.notes)
        {
            note.effects.accent = note.effects.staccato = note.effects.tenuto = note.effects.heavyAccent = true;
            note.effects.ghost = note.effects.tapped = note.effects.leftHandTapped = true;
        }
        beat.effects.tremoloSlashes = 3;
        beat.effects.brush = beat.effects.arpeggio = StrokeDirection::Up;
        beat.effects.pickStroke = StrokeDirection::Down;
        beat.effects.slapped = beat.effects.popped = true;
        beat.dynamic = i % 2 == 0 ? Dynamic::PPP : Dynamic::FFF;
        voice.beats.push_back(std::move(beat));
    }
    MasterBar master;
    for (int i = 0; i < 16; ++i)
        master.fermatas.push_back({FermataType::Long, Rational(i % 4)});
    const auto score = oneBar(voice, master);
    for (const auto mode : kModes)
        for (const auto layoutMode : {LayoutMode::Page, LayoutMode::Horizontal})
        {
            auto result = layoutScore(score, settingsFor(mode, layoutMode), kMetrics);
            REQUIRE(result.has_value());
            CAPTURE(static_cast<int>(mode));
            CHECK(result->status == LayoutStatus::Ok);
            std::size_t total = 0;
            for (const auto& sys : result->systems)
            {
                CHECK(sys.primitives.size() <= sys.primitiveEstimate);
                CHECK(sys.primitives.size() <= kMaxLayoutSystemPrimitives);
                total += sys.primitives.size();
            }
            CHECK(total <= kMaxLayoutPrimitives);
        }
}

TEST_CASE("Marks: the worst case of a bar still fits into a system", "[layout][effects][limits]")
{
    static_assert(kMaxStdBeatMarkPrimitives == 2 * kMaxGhostRuns + 4 + 3 + 2 + kMaxDrumTechniqueMarks);
    static_assert(kMaxStdBarPrimitives + kMaxSystemFixedPrimitives <= kMaxLayoutSystemPrimitives);
    static_assert(kMaxBothBarPrimitives + kMaxSystemFixedPrimitives <= kMaxLayoutSystemPrimitives);
    SUCCEED();
}

TEST_CASE("effects.gp: every notation lays out, in the page and in the row, within the limits", "[layout][effects][fixture]")
{
    auto loaded = loadFixture("effects");
    REQUIRE(loaded.ok());
    for (const auto mode : kModes)
        for (const auto layoutMode : {LayoutMode::Page, LayoutMode::Horizontal})
        {
            auto result = layoutScore(*loaded.score, settingsFor(mode, layoutMode, 1500.0), kMetrics);
            REQUIRE(result.has_value());
            CAPTURE(static_cast<int>(mode));
            CHECK(result->status == LayoutStatus::Ok);
            CHECK_FALSE(result->truncated);
            CHECK_FALSE(result->decorationsDropped);
            for (const auto& sys : result->systems)
                CHECK(sys.primitives.size() <= sys.primitiveEstimate);
            CHECK(countGlyph(*result, smufl::kDynamicCodepoints[5]) >= 1);
            CHECK(countGlyph(*result, smufl::kFermataLongAbove) == 1);
            CHECK(countGlyph(*result, smufl::kStringsUpBow) >= 1);
        }
}

// ---------------------------------------------------------------------------------------------
// The shapes
// ---------------------------------------------------------------------------------------------

TEST_CASE("MarkShapes: a stroke mark is a shaft and a head, the wave is bounded", "[layout][effects][shapes]")
{
    StrokeStyle style;
    for (const auto kind : {StrokeKind::Brush, StrokeKind::Arpeggio})
    {
        std::vector<Primitive> out;
        appendStrokeMark(out, 10.0, kind, 5.0, 1.0, 6.0, true, style);
        REQUIRE(out.size() == 2);
        const auto& head = std::get<Path>(out[1]);
        CHECK(head.fill);
        CHECK(head.segments[0].y1 == Approx(60.0f)); // the tip at the bottom, in page units
        CHECK(head.segments[0].x1 == Approx(50.0f));
        std::vector<Primitive> up;
        appendStrokeMark(up, 10.0, kind, 5.0, 1.0, 6.0, false, style);
        CHECK(std::get<Path>(up[1]).segments[0].y1 == Approx(10.0f)); // pointing up: the tip at the top
    }
    // A very long arpeggio has at most kMaxArpeggioWaves bulges; a span shorter than the head is lengthened.
    std::vector<Primitive> longer;
    appendStrokeMark(longer, 1.0, StrokeKind::Arpeggio, 0.0, 0.0, 100000.0, true, style);
    CHECK(std::get<Path>(longer[0]).segments.size() == static_cast<std::size_t>(kMaxArpeggioWaves) + 1);
    std::vector<Primitive> tiny;
    appendStrokeMark(tiny, 1.0, StrokeKind::Brush, 0.0, 2.0, 2.0, true, style);
    const auto& shaft = std::get<Line>(tiny[0]);
    CHECK(shaft.y2 >= shaft.y1);
    CHECK(std::get<Path>(tiny[1]).segments[0].y1 > 2.0f + static_cast<float>(style.headLength));
}

TEST_CASE("MarkShapes: slashes and parentheses", "[layout][effects][shapes]")
{
    for (int count = 1; count <= 3; ++count)
    {
        std::vector<Primitive> out;
        appendTremoloSlashes(out, 2.0, count, 10.0, 20.0, 1.0, 0.4, 0.3, 0.5);
        REQUIRE(out.size() == static_cast<std::size_t>(count));
        // Centred on the point.
        float top = 1.0e9f;
        float bottom = -1.0e9f;
        for (const auto& primitive : out)
            for (const auto& s : std::get<Path>(primitive).segments)
                if (s.kind != PathSegmentKind::Close)
                {
                    top = std::min(top, s.y1);
                    bottom = std::max(bottom, s.y1);
                }
        CHECK(0.5f * (top + bottom) == Approx(40.0f).margin(0.01));
    }
    std::vector<Primitive> out;
    appendParentheses(out, 1.0, 10.0, 20.0, 5.0, 9.0, 0.5, 0.1);
    REQUIRE(out.size() == 2);
    const auto& left = std::get<Path>(out[0]);
    const auto& right = std::get<Path>(out[1]);
    CHECK_FALSE(left.fill);
    CHECK(left.segments[1].x1 < 10.0f); // the control point is outside the line
    CHECK(right.segments[1].x1 > 20.0f);
}

// ---------------------------------------------------------------------------------------------
// Review round 1
// ---------------------------------------------------------------------------------------------

TEST_CASE("Ghost notes: a head that is not a ghost note is never enclosed", "[layout][effects][ghost]")
{
    const auto arcsOf = [](const ScoreModel& score)
    {
        std::vector<Path> arcs;
        const auto layout = mustLayout(score, NotationMode::Standard);
        for (const auto& primitive : layout.systems.front().primitives)
            if (const auto* path = std::get_if<Path>(&primitive))
                if (!path->fill)
                    arcs.push_back(*path);
        return arcs;
    };
    const auto chordOf = [](std::vector<bool> ghosts)
    {
        // Notes on strings 1, 2, 3 (from the top: C5, G4, D4 + ... distinct pitches), as many as there are flags.
        Voice voice;
        std::vector<Note> notes;
        for (std::size_t i = 0; i < ghosts.size(); ++i)
        {
            notes.push_back(makeNote(static_cast<int>(i) + 1, 8));
            notes.back().effects.ghost = ghosts[i];
        }
        voice.beats.push_back(quarter(0, notes));
        return oneBar(voice);
    };
    // Ghost, plain, ghost: two pairs, one around each ghost head, not overlapping.
    {
        const auto arcs = arcsOf(chordOf({true, false, true}));
        REQUIRE(arcs.size() == 4);
        const auto span = [](const Path& p) { return std::make_pair(std::min(p.segments[0].y1, p.segments[1].y2), std::max(p.segments[0].y1, p.segments[1].y2)); };
        const auto a = span(arcs[0]);
        const auto b = span(arcs[2]);
        CHECK((a.second <= b.first || b.second <= a.first));
    }
    // Two neighbouring ghost heads above a plain one: one pair around the two.
    CHECK(arcsOf(chordOf({true, true, false})).size() == 2);
    // A chord of ghost notes only: the single pair around the chord. A plain chord: none.
    CHECK(arcsOf(chordOf({true, true, true})).size() == 2);
    CHECK(arcsOf(chordOf({false, false, false})).empty());
}

TEST_CASE("Tremolo: in the tab alone only the first voice's slashes go across its stem", "[layout][effects][tremolo]")
{
    Voice upper;
    Voice lower;
    upper.beats.push_back(quarter(0, {makeNote(1, 5)}));
    lower.beats.push_back(quarter(0, {makeNote(5, 3)}));
    lower.beats.back().effects.tremoloSlashes = 2;
    const auto onlyLower = scoreOf({{upper, lower}});
    const auto layout = mustLayout(onlyLower, NotationMode::Tab);
    // Voice 1 has no tremolo: its stem has no slashes; the two of voice 2 are under its fret number (below the number of string 5).
    std::size_t slashes = 0;
    const auto tab = staffOf(layout, StaffKind::Tab);
    for (const auto& primitive : layout.systems.front().primitives)
        if (const auto* path = std::get_if<Path>(&primitive))
            if (path->fill && path->segments.size() == 5)
            {
                ++slashes;
                CHECK(path->segments[0].y1 < tab.bottom + static_cast<float>(kUnit)); // not on the stems under the staff
            }
    CHECK(slashes == 2);
    // When the first voice has the tremolo it is across the stem, below the staff.
    upper.beats.back().effects.tremoloSlashes = 3;
    lower.beats.back().effects.tremoloSlashes = 0;
    const auto first = mustLayout(scoreOf({{upper, lower}}), NotationMode::Tab);
    std::size_t onStem = 0;
    for (const auto& primitive : first.systems.front().primitives)
        if (const auto* path = std::get_if<Path>(&primitive))
            if (path->fill && path->segments.size() == 5)
            {
                ++onStem;
                CHECK(path->segments[0].y1 > staffOf(first, StaffKind::Tab).bottom);
            }
    CHECK(onStem == 3);
}

TEST_CASE("Dynamics: a voice that is absent from a bar keeps its last value", "[layout][effects][dynamics]")
{
    // Voice 2 plays in bars 1 and 3 (mp both times), and not in bar 2. Its last value persists: no mark in bar 3.
    Voice second;
    for (int i = 0; i < 4; ++i)
    {
        second.beats.push_back(quarter(i, {makeNote(2, 3)}));
        second.beats.back().dynamic = Dynamic::MP;
    }
    Voice first = fourQuarters();
    const auto score = scoreOf({{first, second}, {first}, {first, second}});
    const auto shown = findShownDynamics(score.tracks[0]);
    REQUIRE(shown.size() == 3);
    CHECK(shown[0].isShown(1, 0));
    CHECK_FALSE(shown[2].isShown(1, 0));
    // The same voice with another value in bar 3 does show it.
    Voice louder = second;
    for (auto& beat : louder.beats)
        beat.dynamic = Dynamic::FF;
    const auto changed = findShownDynamics(scoreOf({{first, second}, {first}, {first, louder}}).tracks[0]);
    CHECK(changed[2].isShown(1, 0));
    CHECK_FALSE(changed[2].isShown(1, 1));
}

TEST_CASE("Fermatas: an offset at or beyond the end of a 3/4 bar is dropped", "[layout][effects][fermata]")
{
    MasterBar master;
    master.timeSig.numerator = 3;
    master.timeSig.denominator = 4;
    master.fermatas.push_back({FermataType::Long, Rational(3)});     // the end of the bar
    master.fermatas.push_back({FermataType::Long, Rational(4)});     // a 4/4 position
    master.fermatas.push_back({FermataType::Long, Rational(100000)});
    master.fermatas.push_back({FermataType::Short, Rational(2)});    // the last beat: kept
    Voice voice;
    for (int i = 0; i < 3; ++i)
        voice.beats.push_back(quarter(i, {makeNote(1, 8)}));
    for (const auto mode : kModes)
    {
        const auto layout = mustLayout(oneBar(voice, master), mode);
        CAPTURE(static_cast<int>(mode));
        CHECK(countGlyph(layout, smufl::kFermataLongAbove) == 0);
        CHECK(countGlyph(layout, smufl::kFermataShortAbove) == 1);
    }
}

// ---------------------------------------------------------------------------------------------
// Phase 4d-2
// ---------------------------------------------------------------------------------------------

namespace
{

/** A beat without notes that is a dead slap. */
void makeDeadSlap(Beat& beat)
{
    beat.notes.clear();
    beat.isRest = true;
    beat.effects.deadSlapped = true;
}

/** The lines that are neither horizontal nor vertical (the strokes of an X, the sides of a hairpin). */
std::vector<Line> diagonalLines(const LayoutResult& layout)
{
    std::vector<Line> out;
    for (const auto& system : layout.systems)
        for (const auto& primitive : system.primitives)
            if (const auto* line = std::get_if<Line>(&primitive))
                if (line->x1 != line->x2 && line->y1 != line->y2)
                    out.push_back(*line);
    return out;
}

/** The stroked paths of straight segments that are not dashed: the line of a whammy bar and the zigzag of a pick scrape. */
std::vector<Path> polylines(const LayoutResult& layout)
{
    std::vector<Path> out;
    for (const auto& system : layout.systems)
        for (const auto& primitive : system.primitives)
            if (const auto* path = std::get_if<Path>(&primitive))
            {
                if (path->fill || path->dashOn > 0.0f || path->segments.size() < 2)
                    continue;
                // (the lines of the pitch curves of the five-line staff, Phase 4d-3, are 0.09 u: one pixel, counted by StdTechniquesTests)
                if (std::abs(static_cast<double>(path->thickness) - 1.0) < 0.02)
                    continue;
                const bool straight = std::all_of(path->segments.begin(), path->segments.end(),
                                                  [](const PathSegment& s)
                                                  { return s.kind == PathSegmentKind::MoveTo || s.kind == PathSegmentKind::LineTo; });
                if (straight)
                    out.push_back(*path);
            }
    return out;
}

std::size_t countDashedPaths(const LayoutResult& layout)
{
    std::size_t total = 0;
    for (const auto& system : layout.systems)
        for (const auto& primitive : system.primitives)
            if (const auto* path = std::get_if<Path>(&primitive))
                if (path->dashOn > 0.0f)
                    ++total;
    return total;
}

/** The "rasg." marks (the italic texts that are not the labels "sl." and "let ring", which are italic since Phase 4d-3). */
std::vector<Text> italicTexts(const LayoutResult& layout)
{
    std::vector<Text> out;
    for (const auto& system : layout.systems)
        for (const auto& primitive : system.primitives)
            if (const auto* text = std::get_if<Text>(&primitive))
                if (text->role == TextRole::TechniqueItalic && text->utf8 == "rasg.")
                    out.push_back(*text);
    return out;
}

} // namespace

TEST_CASE("Dead slap: an X over the whole staff in place of a rest, on every staff that is shown", "[layout][effects][deadslap]")
{
    const auto slap = oneBar(fourQuarters([](int i, Beat& beat) { if (i == 1) makeDeadSlap(beat); }));
    const auto plain = oneBar(fourQuarters([](int i, Beat& beat) { if (i == 1) { beat.notes.clear(); beat.isRest = true; } }));
    for (const auto mode : kModes)
    {
        const auto layout = mustLayout(slap, mode);
        const auto reference = mustLayout(plain, mode);
        CAPTURE(static_cast<int>(mode));
        // A plain rest is drawn (once: the tab staff of Both has no rests), the dead slap draws none.
        CHECK(countGlyph(reference, smufl::kRestQuarter) == 1);
        CHECK(countGlyph(layout, smufl::kRestQuarter) == 0);
        const auto lines = diagonalLines(layout);
        const auto& staves = layout.systems.front().staves;
        REQUIRE(lines.size() == 2 * staves.size());
        // Two strokes per staff from its top line to its bottom line, centred on the beat.
        for (const auto& staff : staves)
        {
            std::size_t strokes = 0;
            for (const auto& line : lines)
                if (std::min(line.y1, line.y2) == Approx(staff.top).margin(0.01) &&
                    std::max(line.y1, line.y2) == Approx(staff.bottom).margin(0.01))
                {
                    ++strokes;
                    CHECK(0.5f * (line.x1 + line.x2) == Approx(layout.systems.front().bars.front().beats[1].x).margin(0.01));
                    CHECK(std::abs(line.x2 - line.x1) == Approx(2.0 * kDeadSlapHalfWidth * kUnit).margin(0.01));
                }
            CHECK(strokes == 2);
        }
    }
}

TEST_CASE("Dead slap: it takes the room of its X, and has no dots", "[layout][effects][deadslap]")
{
    const auto make = [](bool slap)
    {
        return oneBar(fourQuarters(
            [slap](int i, Beat& beat)
            {
                if (i != 1)
                    return;
                beat.notes.clear();
                beat.isRest = true;
                beat.dots = 1;
                beat.effects.deadSlapped = slap;
            }));
    };
    for (const auto mode : kModes)
    {
        const auto layout = mustLayout(make(true), mode, LayoutMode::Horizontal);
        CAPTURE(static_cast<int>(mode));
        const auto& beats = layout.systems.front().bars.front().beats;
        // The X reaches 1.1 u left and right of its beat: it clears the neighbouring beats.
        CHECK(beats[1].x - beats[0].x >= static_cast<float>(kDeadSlapHalfWidth * kUnit));
        CHECK(beats[2].x - beats[1].x >= static_cast<float>(kDeadSlapHalfWidth * kUnit));
        CHECK(countGlyph(layout, smufl::kAugmentationDot) == 0);
        if (mode != NotationMode::Both) // (the tab staff of Both has no rests, the five-line staff hides this dot only for a slap)
            CHECK(countGlyph(mustLayout(make(false), mode, LayoutMode::Horizontal), smufl::kAugmentationDot) >= 1);
    }
}

TEST_CASE("Hairpins: the beats of a voice with the same hairpin are one wedge to the beat after them", "[layout][effects][hairpin]")
{
    // Beats 1 and 2 crescendo, beat 3 decrescendo, beat 4 none.
    const auto score = oneBar(fourQuarters(
        [](int i, Beat& beat)
        {
            if (i < 2)
                beat.effects.hairpin = HairpinKind::Crescendo;
            else if (i == 2)
                beat.effects.hairpin = HairpinKind::Decrescendo;
        }));
    for (const auto mode : kModes)
    {
        const auto layout = mustLayout(score, mode);
        CAPTURE(static_cast<int>(mode));
        const auto& sys = layout.systems.front();
        const auto lines = diagonalLines(layout);
        REQUIRE(lines.size() == 4); // two wedges
        const float inset = static_cast<float>(0.1 * kUnit);
        const auto& beats = sys.bars.front().beats;
        // The crescendo goes from the first beat to the third, the decrescendo from the third to the fourth.
        std::size_t crescendo = 0;
        std::size_t decrescendo = 0;
        for (const auto& line : lines)
        {
            if (line.x1 == Approx(beats[0].x + inset).margin(0.01) && line.x2 == Approx(beats[2].x - inset).margin(0.01))
                ++crescendo;
            if (line.x1 == Approx(beats[2].x + inset).margin(0.01) && line.x2 == Approx(beats[3].x - inset).margin(0.01))
                ++decrescendo;
        }
        CHECK(crescendo == 2);
        CHECK(decrescendo == 2);
        // Under the lowest staff, or between the staves in Both (under the five-line staff).
        for (const auto& line : lines)
        {
            const float y = std::min(line.y1, line.y2);
            if (mode == NotationMode::Both)
            {
                CHECK(y > sys.staves.front().bottom);
                CHECK(y < sys.staves.back().top);
            }
            else
                CHECK(y > sys.staves.back().bottom);
        }
    }
}

TEST_CASE("Hairpins: a gap ends a run, the last run reaches the end of the bar, the same hairpin of two voices is drawn once",
          "[layout][effects][hairpin]")
{
    const auto adjust = [](int i, Beat& beat)
    {
        if (i == 0 || i == 3)
            beat.effects.hairpin = HairpinKind::Decrescendo;
    };
    const auto gap = oneBar(fourQuarters(adjust));
    for (const auto mode : kModes)
    {
        const auto layout = mustLayout(gap, mode);
        CAPTURE(static_cast<int>(mode));
        const auto lines = diagonalLines(layout);
        REQUIRE(lines.size() == 4);
        const auto& sys = layout.systems.front();
        float lastEnd = 0.0f;
        for (const auto& line : lines)
            lastEnd = std::max({lastEnd, line.x1, line.x2});
        // The wedge of the last beat ends before the right bar line.
        CHECK(lastEnd > sys.bars.front().beats[3].x);
        CHECK(lastEnd < sys.bars.front().endX);
    }
    // The same hairpin in two voices.
    Voice second = fourQuarters(adjust, 2, 8);
    const auto twoVoices = scoreOf({{fourQuarters(adjust), second}});
    for (const auto mode : kModes)
        CHECK(diagonalLines(mustLayout(twoVoices, mode)).size() == 4);
}

TEST_CASE("Trill: \"tr\" and a wavy line over the run of beats on every staff, the fret of the second note after the number",
          "[layout][effects][trill]")
{
    // Beats 1 and 2 trill to a note two semitones higher (fret 8 on string 1 = MIDI 72: trill to 74 = fret 10).
    const auto score = oneBar(fourQuarters(
        [](int i, Beat& beat)
        {
            beat.notes.front().midiPitch = 72;
            if (i < 2)
                beat.notes.front().effects.trillMidi = 74;
        }));
    for (const auto mode : kModes)
    {
        const auto layout = mustLayout(score, mode);
        CAPTURE(static_cast<int>(mode));
        const std::size_t staves = mode == NotationMode::Both ? 2 : 1;
        const auto trills = glyphsOf(layout, smufl::kOrnamentTrill);
        const auto waves = glyphsOf(layout, smufl::kWiggleTrill);
        REQUIRE(trills.size() == staves);
        REQUIRE(waves.size() == staves);
        const auto& sys = layout.systems.front();
        const auto& beats = sys.bars.front().beats;
        for (const auto& wave : waves)
        {
            CHECK(wave.repeat > 1);
            // From right of the "tr" at the first beat to a little before the third beat, the first beat without a trill.
            const float end = wave.x + wave.step * static_cast<float>(wave.repeat);
            CHECK(wave.x > beats[0].x);
            CHECK(end > beats[2].x - static_cast<float>(1.5 * kUnit));
            CHECK(end < beats[2].x + wave.step);
        }
        // The "tr" is centred on the first beat.
        for (const auto& tr : trills)
            CHECK(tr.x + smufl::kOrnamentTrillBox.centreX() * tr.size / 4.0f == Approx(beats[0].x).margin(0.5));
        // "(10)" is written in the tab, not on the five-line staff.
        CHECK(textsOf(layout, "(10)").size() == (mode == NotationMode::Standard ? 0u : 2u));
        if (mode == NotationMode::Both)
        {
            // Above the five-line staff, and between the staves above the tab staff.
            std::vector<float> ys{trills[0].y, trills[1].y};
            std::sort(ys.begin(), ys.end());
            CHECK(ys[0] < sys.staves.front().top);
            CHECK(ys[1] > sys.staves.front().bottom);
            CHECK(ys[1] < sys.staves.back().top);
        }
        else
            CHECK(trills[0].y < sys.staves.front().top);
    }
}

TEST_CASE("Trill: a trill that reaches the end of the bar stops before the bar line, the label needs a fret that exists",
          "[layout][effects][trill]")
{
    const auto score = oneBar(fourQuarters(
        [](int i, Beat& beat)
        {
            beat.notes.front().midiPitch = 72;
            if (i >= 2)
                beat.notes.front().effects.trillMidi = i == 2 ? 74 : 60; // (the second is below fret 0: no label)
        }));
    const auto layout = mustLayout(score, NotationMode::Tab);
    const auto waves = glyphsOf(layout, smufl::kWiggleTrill);
    REQUIRE(waves.size() == 1);
    CHECK(waves[0].x + waves[0].step * static_cast<float>(waves[0].repeat) < layout.systems.front().bars.front().endX);
    CHECK(textsOf(layout, "(10)").size() == 1);
    CHECK(textsOf(layout, "(-4)").empty());
}

TEST_CASE("Whammy bar: a line over the tab staff, \"w/bar\" over the five-line staff, one run for consecutive beats",
          "[layout][effects][whammy]")
{
    // Beats 1 and 2 dive and return (a run), beat 3 has none, beat 4 dives again (a run of its own).
    const auto score = oneBar(fourQuarters(
        [](int i, Beat& beat)
        {
            WhammyBar bar;
            if (i == 0)
            {
                bar.destinationValue = -100.0;
                beat.effects.whammy = bar;
            }
            else if (i == 1)
            {
                bar.originValue = -100.0;
                bar.middleValue = -100.0;
                beat.effects.whammy = bar;
            }
            else if (i == 3)
            {
                bar.middleValue = -100.0;
                bar.destinationValue = -100.0;
                beat.effects.whammy = bar;
            }
        }));
    for (const auto mode : kModes)
    {
        const auto layout = mustLayout(score, mode);
        CAPTURE(static_cast<int>(mode));
        const auto& sys = layout.systems.front();
        const bool tabShown = mode != NotationMode::Standard;
        const bool stdShown = mode != NotationMode::Tab;
        const auto lines = polylines(layout);
        CHECK(lines.size() == (tabShown ? 2u : 0u));
        CHECK(textsOf(layout, "w/bar").size() == (stdShown ? 2u : 0u));
        CHECK(countDashedPaths(layout) == (stdShown ? 1u : 0u)); // (the run of one beat is too short for dashes after its label)
        CHECK(textsOf(layout, "-1").size() == (tabShown ? 2u : 0u)); // a corner of -100 per run
        if (!tabShown)
            continue;
        const float tabTop = sys.staves.back().top;
        for (const auto& line : lines)
            for (const auto& segment : line.segments)
            {
                CHECK(segment.y1 < tabTop);
                if (mode == NotationMode::Both)
                    CHECK(segment.y1 > sys.staves.front().bottom);
            }
        // The first run goes from the first beat to the third, down at the second beat.
        const auto& beats = sys.bars.front().beats;
        const auto& first = lines[0];
        REQUIRE(first.segments.size() == 3);
        CHECK(first.segments[0].x1 == Approx(beats[0].x).margin(0.01));
        CHECK(first.segments[1].x1 == Approx(beats[1].x).margin(0.01));
        CHECK(first.segments[1].y1 > first.segments[0].y1);                        // lower: down is -100
        CHECK(first.segments[2].x1 < beats[2].x);                                  // (stops short of the next beat)
        CHECK(first.segments[2].x1 > beats[1].x);
        CHECK(first.segments[2].y1 == Approx(first.segments[0].y1).margin(0.01)); // ... and back up
    }
}

TEST_CASE("Whammy bar: a corner in the middle of a beat", "[layout][effects][whammy]")
{
    // One beat: 0 -> -100 at 50% -> 0 at 100%: a V with its corner in the middle of the beat.
    const auto score = oneBar(fourQuarters(
        [](int i, Beat& beat)
        {
            if (i != 1)
                return;
            WhammyBar bar;
            bar.middleValue = -100.0;
            bar.destinationValue = 0.0;
            beat.effects.whammy = bar;
        }));
    const auto layout = mustLayout(score, NotationMode::Tab);
    const auto lines = polylines(layout);
    REQUIRE(lines.size() == 1);
    const auto& beats = layout.systems.front().bars.front().beats;
    REQUIRE(lines[0].segments.size() == 3);
    CHECK(lines[0].segments[1].x1 == Approx(0.5f * (beats[1].x + beats[2].x)).margin(0.01));
}

TEST_CASE("Whammy bar: the row grows with the depth of the dive", "[layout][effects][whammy]")
{
    const auto make = [](double value)
    {
        return oneBar(fourQuarters(
            [value](int i, Beat& beat)
            {
                if (i != 0)
                    return;
                WhammyBar bar;
                bar.middleValue = value;
                bar.destinationValue = value;
                beat.effects.whammy = bar;
            }));
    };
    const auto shallow = mustLayout(make(-100.0), NotationMode::Tab);
    const auto deep = mustLayout(make(-200.0), NotationMode::Tab);
    const auto none = mustLayout(oneBar(fourQuarters()), NotationMode::Tab);
    CHECK(shallow.systems.front().bounds.h > none.systems.front().bounds.h);
    CHECK(deep.systems.front().bounds.h > shallow.systems.front().bounds.h);
    // Deeper than the limit is drawn at the limit but labelled as it is written.
    const auto beyond = mustLayout(make(-400.0), NotationMode::Tab);
    CHECK(beyond.systems.front().bounds.h == Approx(deep.systems.front().bounds.h).margin(0.01));
    CHECK(textsOf(beyond, "-4").size() == 1);
}

TEST_CASE("Ornaments, wah, rasgueado and golpe: above the five-line staff when it is shown, else above the tab staff",
          "[layout][effects][marks]")
{
    const auto score = oneBar(fourQuarters(
        [](int i, Beat& beat)
        {
            if (i == 0)
                beat.notes.front().effects.ornament = Ornament::Turn;
            if (i == 1)
                beat.effects.wah = WahKind::Closed;
            if (i == 2)
            {
                beat.effects.rasgueado = true;
                beat.effects.golpe = GolpeKind::Finger;
            }
            if (i == 3)
                beat.effects.wah = WahKind::Open;
        }));
    for (const auto mode : kModes)
    {
        const auto layout = mustLayout(score, mode);
        CAPTURE(static_cast<int>(mode));
        const auto& sys = layout.systems.front();
        const auto turn = glyphsOf(layout, smufl::kOrnamentTurn);
        const auto closed = glyphsOf(layout, smufl::kBrassMuteClosed);
        const auto open = glyphsOf(layout, smufl::kBrassMuteOpen);
        const auto rasg = italicTexts(layout);
        const auto stars = textsOf(layout, "*");
        REQUIRE(turn.size() == 1); // (once: on the five-line staff in Both)
        REQUIRE(closed.size() == 1);
        REQUIRE(open.size() == 1);
        REQUIRE(rasg.size() == 1);
        CHECK(rasg[0].utf8 == "rasg.");
        REQUIRE(stars.size() == 1);
        // Above the topmost staff, in Both above the five-line staff (not between the staves).
        for (const float y : {turn[0].y, closed[0].y, open[0].y, rasg[0].y, stars[0].y})
            CHECK(y < sys.staves.front().top);
        // At the beats.
        const auto& beats = sys.bars.front().beats;
        CHECK(turn[0].x + smufl::kOrnamentTurnBox.centreX() * turn[0].size / 4.0f == Approx(beats[0].x).margin(0.5));
        CHECK(closed[0].x + smufl::kBrassMuteClosedBox.centreX() * closed[0].size / 4.0f == Approx(beats[1].x).margin(0.5));
        CHECK(rasg[0].x < beats[2].x); // (side by side around the beat: "rasg." and the star)
        CHECK(stars[0].x > beats[2].x);
        CHECK(open[0].x + smufl::kBrassMuteOpenBox.centreX() * open[0].size / 4.0f == Approx(beats[3].x).margin(0.5));
    }
}

TEST_CASE("Ornaments: the four glyphs", "[layout][effects][marks]")
{
    const Ornament kinds[] = {Ornament::Turn, Ornament::InvertedTurn, Ornament::UpperMordent, Ornament::LowerMordent};
    const std::uint32_t glyphs[] = {smufl::kOrnamentTurn, smufl::kOrnamentTurnInverted, smufl::kOrnamentShortTrill,
                                    smufl::kOrnamentMordent};
    const auto score = oneBar(fourQuarters([&](int i, Beat& beat) { beat.notes.front().effects.ornament = kinds[i]; }));
    for (const auto mode : kModes)
    {
        const auto layout = mustLayout(score, mode);
        CAPTURE(static_cast<int>(mode));
        for (int i = 0; i < 4; ++i)
            CHECK(countGlyph(layout, glyphs[i]) == 1);
    }
}

TEST_CASE("Golpe: a finger above the staff, a thumb under it", "[layout][effects][golpe]")
{
    const auto score = oneBar(fourQuarters(
        [](int i, Beat& beat)
        {
            if (i == 0)
                beat.effects.golpe = GolpeKind::Finger;
            if (i == 1)
                beat.effects.golpe = GolpeKind::Thumb;
        }));
    for (const auto mode : kModes)
    {
        const auto layout = mustLayout(score, mode);
        CAPTURE(static_cast<int>(mode));
        const auto& sys = layout.systems.front();
        const auto stars = textsOf(layout, "*");
        REQUIRE(stars.size() == 2);
        const auto& beats = sys.bars.front().beats;
        const auto& finger = stars[0].x < stars[1].x ? stars[0] : stars[1];
        const auto& thumb = stars[0].x < stars[1].x ? stars[1] : stars[0];
        CHECK(finger.x == Approx(beats[0].x).margin(0.5));
        CHECK(thumb.x == Approx(beats[1].x).margin(0.5));
        CHECK(finger.y < sys.staves.front().top);
        if (mode == NotationMode::Both)
        {
            // The thumb is in the row under the five-line staff, between the staves.
            CHECK(thumb.y > sys.staves.front().bottom);
            CHECK(thumb.y < sys.staves.back().top);
        }
        else
            CHECK(thumb.y > sys.staves.back().bottom);
    }
}

TEST_CASE("Fades: written on the tab staff when there is one, else above the five-line staff", "[layout][effects][marks]")
{
    const auto score = oneBar(fourQuarters(
        [](int i, Beat& beat)
        {
            if (i == 0)
                beat.effects.fade = FadeKind::FadeIn;
            if (i == 1)
                beat.effects.fade = FadeKind::FadeOut;
            if (i == 2)
                beat.effects.fade = FadeKind::VolumeSwell;
        }));
    for (const auto mode : kModes)
    {
        const auto layout = mustLayout(score, mode);
        CAPTURE(static_cast<int>(mode));
        const auto& sys = layout.systems.front();
        const auto in = glyphsOf(layout, smufl::kGuitarFadeIn);
        const auto out = glyphsOf(layout, smufl::kGuitarFadeOut);
        const auto swell = glyphsOf(layout, smufl::kGuitarVolumeSwell);
        REQUIRE(in.size() == 1);
        REQUIRE(out.size() == 1);
        REQUIRE(swell.size() == 1);
        for (const float y : {in[0].y, out[0].y, swell[0].y})
        {
            if (mode == NotationMode::Both)
            {
                CHECK(y > sys.staves.front().bottom); // between the staves, above the tab staff
                CHECK(y < sys.staves.back().top);
            }
            else
                CHECK(y < sys.staves.front().top);
        }
        CHECK(in[0].x < out[0].x);
        CHECK(out[0].x < swell[0].x);
    }
}

TEST_CASE("Pick scrape: a zigzag to the next beat on every staff, \"P.S.\" over the run on the tab staff", "[layout][effects][scrape]")
{
    // Beat 1: downwards, beat 2: upwards (one run), beat 3: none, beat 4: downwards (the last beat of the bar).
    const auto score = oneBar(fourQuarters(
        [](int i, Beat& beat)
        {
            if (i == 0 || i == 3)
                beat.notes.front().effects.slides = SlideFlag::kPickScrapeDown;
            if (i == 1)
                beat.notes.front().effects.slides = SlideFlag::kPickScrapeUp;
        }));
    for (const auto mode : kModes)
    {
        const auto layout = mustLayout(score, mode);
        CAPTURE(static_cast<int>(mode));
        const auto& sys = layout.systems.front();
        const std::size_t staves = mode == NotationMode::Both ? 2 : 1;
        const auto zigzags = polylines(layout);
        REQUIRE(zigzags.size() == 3 * staves);
        const auto& beats = sys.bars.front().beats;
        for (const auto& zigzag : zigzags)
        {
            CHECK(zigzag.segments.size() >= 3);
            const auto& begin = zigzag.segments.front();
            const auto& end = zigzag.segments.back();
            // Between a beat and the next (the last one: the bar line).
            bool placed = false;
            for (std::size_t b = 0; b < 4; ++b)
            {
                const float next = b + 1 < 4 ? beats[b + 1].x : sys.bars.front().endX;
                if (begin.x1 > beats[b].x && end.x1 < next && end.x1 > begin.x1)
                    placed = true;
            }
            CHECK(placed);
        }
        // The slope: downwards (a larger y at the end) for the first, upwards for the second.
        std::vector<Path> sorted = zigzags;
        std::sort(sorted.begin(), sorted.end(), [](const Path& a, const Path& b) { return a.segments.front().x1 < b.segments.front().x1; });
        CHECK(sorted[0].segments.back().y1 > sorted[0].segments.front().y1);
        CHECK(sorted[staves].segments.back().y1 < sorted[staves].segments.front().y1);
        // "P.S." once for the run of the first two beats and once for the last beat: on the tab staff (above it, between the
        // staves in Both), else above the five-line staff.
        const auto labels = textsOf(layout, "P.S.");
        REQUIRE(labels.size() == 2);
        for (const auto& label : labels)
        {
            if (mode == NotationMode::Both)
            {
                CHECK(label.y > sys.staves.front().bottom);
                CHECK(label.y < sys.staves.back().top);
            }
            else
                CHECK(label.y < sys.staves.front().top);
        }
        CHECK(countDashedPaths(layout) == 1); // (the last beat alone is too short for dashes after its label)
    }
}

TEST_CASE("The rows of 4d-2 are only there for the bars that use them", "[layout][effects][marks]")
{
    const auto plain = mustLayout(oneBar(fourQuarters()), NotationMode::Both);
    const auto withMarks =
        mustLayout(oneBar(fourQuarters([](int i, Beat& beat) { if (i == 0) beat.effects.wah = WahKind::Open; })), NotationMode::Both);
    CHECK(withMarks.systems.front().bounds.h > plain.systems.front().bounds.h);
    const auto bare = mustLayout(oneBar(fourQuarters()), NotationMode::Both);
    CHECK(bare.systems.front().bounds.h == Approx(plain.systems.front().bounds.h).margin(0.001));
}

TEST_CASE("EffectMarks: runs of equal non-zero kinds", "[layout][effects][runs]")
{
    const std::vector<std::uint8_t> kinds{0, 1, 1, 0, 2, 2, 1, 0, 0, 3};
    const auto runs = findKindRuns(kinds);
    REQUIRE(runs.size() == 4);
    CHECK(runs[0] == OnsetRun{1, 2, 1});
    CHECK(runs[1] == OnsetRun{4, 5, 2});
    CHECK(runs[2] == OnsetRun{6, 6, 1});
    CHECK(runs[3] == OnsetRun{9, 9, 3});
    CHECK(findKindRuns({}).empty());
    const std::vector<std::uint8_t> none(5, 0);
    CHECK(findKindRuns(none).empty());
}

TEST_CASE("EffectMarks: the line of the whammy bar as Guitar Pro 8 draws it", "[layout][effects][whammy]")
{
    const auto bar = [](double origin, double middle, double destination, double o = 0.0, double m1 = 50.0, double m2 = 50.0,
                        double d = 100.0)
    {
        WhammyBar b;
        b.originValue = origin;
        b.middleValue = middle;
        b.destinationValue = destination;
        b.originOffset = o;
        b.middleOffset1 = m1;
        b.middleOffset2 = m2;
        b.destinationOffset = d;
        return b;
    };
    const auto points = [](const WhammyCurve& curve)
    {
        std::vector<std::pair<double, double>> out;
        for (const auto& p : curve.points)
            out.emplace_back(p.pos, p.value);
        return out;
    };
    using Points = std::vector<std::pair<double, double>>;

    CHECK(buildWhammyCurve({}).points.empty());
    {
        // Bar 12 of effects.gp: down, up, down and hold. The middle of the first beat is on the straight line; the held part of
        // the third beat is not drawn.
        const std::vector<WhammyBar> beats{bar(0, -50, -100), bar(-100, -100, 0), bar(0, -100, -100)};
        const auto curve = buildWhammyCurve(beats);
        CHECK(points(curve) == Points{{0, 0}, {1, -100}, {2, 0}, {3, -100}});
        CHECK(curve.minDrawn == Approx(-100.0));
        CHECK(curve.maxDrawn == Approx(0.0));
    }
    {
        // Bar 13: down, up, a V inside the third beat, and a V whose corner lies between its two middle offsets.
        const std::vector<WhammyBar> beats{bar(0, -100, -100), bar(-100, -100, 0), bar(-100, -100, 0),
                                           bar(0, -100, 0, 0.0, 25.0, 42.0, 68.0)};
        const auto curve = buildWhammyCurve(beats);
        REQUIRE(curve.points.size() == 7);
        CHECK(curve.points[0].pos == Approx(0.0));
        CHECK(curve.points[1].pos == Approx(1.0));
        CHECK(curve.points[2].pos == Approx(2.0));
        CHECK(curve.points[3].pos == Approx(2.5));
        CHECK(curve.points[3].value == Approx(-100.0));
        CHECK(curve.points[4].pos == Approx(3.0));
        CHECK(curve.points[5].pos == Approx((25.0 / 68.0 + 42.0 / 68.0) / 2.0 + 3.0));
        CHECK(curve.points[6].pos == Approx(4.0));
    }
    {
        // A held bar over two beats keeps its flat part (a destination at each end).
        const std::vector<WhammyBar> beats{bar(0, -100, -100), bar(-100, -100, -100)};
        const auto curve = buildWhammyCurve(beats);
        CHECK(points(curve) == Points{{0, 0}, {1, -100}, {2, -100}});
    }
    {
        // Nothing moves: a flat line over the run.
        const std::vector<WhammyBar> beats{bar(-50, -50, -50)};
        const auto curve = buildWhammyCurve(beats);
        CHECK(points(curve) == Points{{0, -50}, {1, -50}});
    }
    {
        // What is drawn is limited, what is labelled is not.
        const std::vector<WhammyBar> beats{bar(0, 300, -900)};
        const auto curve = buildWhammyCurve(beats);
        REQUIRE(curve.points.size() == 3);
        CHECK(curve.points[1].value == Approx(300.0));
        CHECK(curve.points[1].drawn == Approx(kWhammyDrawMax));
        CHECK(curve.points[2].drawn == Approx(kWhammyDrawMin));
        CHECK(curve.minDrawn == Approx(kWhammyDrawMin));
        CHECK(curve.maxDrawn == Approx(kWhammyDrawMax));
    }
    {
        // Odd numbers never break it (not finite, reversed middle offsets, no destination offset).
        const std::vector<WhammyBar> beats{bar(std::nan(""), 10.0, 20.0, 0.0, 80.0, 20.0, 0.0)};
        const auto curve = buildWhammyCurve(beats);
        CHECK(curve.points.size() >= 2);
        for (std::size_t i = 1; i < curve.points.size(); ++i)
            CHECK(curve.points[i].pos >= curve.points[i - 1].pos);
    }
}

TEST_CASE("EffectMarks: the amount of the whammy bar in whole tones", "[layout][effects][whammy]")
{
    CHECK(whammyLabel(-100.0) == "-1");
    CHECK(whammyLabel(-50.0) == "-1/2");
    CHECK(whammyLabel(-150.0) == "-1 1/2");
    CHECK(whammyLabel(-25.0) == "-1/4");
    CHECK(whammyLabel(75.0) == "3/4");
    CHECK(whammyLabel(200.0) == "2");
    CHECK(whammyLabel(0.0).empty());
    CHECK(whammyLabel(8.0).empty());
    CHECK(whammyLabel(std::nan("")).empty());
    CHECK(whammyLabel(-1.0e12) == "-100"); // (bounded)
}

TEST_CASE("MarkShapes: a zigzag starts and ends on its line and is bounded", "[layout][effects][shapes]")
{
    std::vector<Primitive> out;
    appendZigzag(out, 10.0, 1.0, 2.0, 5.0, 4.0, 0.2, 0.4, 0.1);
    REQUIRE(out.size() == 1);
    const auto& path = std::get<Path>(out[0]);
    REQUIRE(path.segments.size() >= 3);
    CHECK(path.segments.front().kind == PathSegmentKind::MoveTo);
    CHECK(path.segments.front().x1 == Approx(10.0f));
    CHECK(path.segments.front().y1 == Approx(20.0f));
    CHECK(path.segments.back().x1 == Approx(50.0f));
    CHECK(path.segments.back().y1 == Approx(40.0f));
    // The points between alternate about the line.
    CHECK(path.segments[1].y1 < path.segments[2].y1 - 1.0f);
    // A very long line has a bounded number of segments; a very short one has one.
    out.clear();
    appendZigzag(out, 10.0, 0.0, 0.0, 1.0e6, 0.0, 0.2, 0.4, 0.1);
    CHECK(std::get<Path>(out[0]).segments.size() <= static_cast<std::size_t>(2 * kMaxZigzagTeeth + 1));
    out.clear();
    appendZigzag(out, 10.0, 0.0, 0.0, 0.1, 0.0, 0.2, 0.4, 0.1);
    CHECK(std::get<Path>(out[0]).segments.size() == 2);
}

TEST_CASE("Marks of 4d-2: a bar that carries all of them on every onset stays within the primitive limits",
          "[layout][effects][limits]")
{
    Voice voice;
    for (int i = 0; i < 1200; ++i)
    {
        Beat beat;
        beat.start = Rational(i, 1200);
        beat.noteValue = Rational(1, 1024);
        beat.duration = Rational(1, 1200);
        beat.notes = {makeNote(1, 5), makeNote(2, 5), makeNote(3, 7), makeNote(6, 0)};
        for (auto& note : beat.notes)
        {
            note.midiPitch = 60;
            note.effects.trillMidi = 62;
            note.effects.ornament = Ornament::Turn;
            note.effects.slides = i % 2 == 0 ? SlideFlag::kPickScrapeDown : SlideFlag::kPickScrapeUp;
        }
        WhammyBar whammy;
        whammy.middleValue = -100.0;
        whammy.middleOffset1 = 20.0;
        whammy.middleOffset2 = 60.0;
        whammy.destinationValue = i % 2 == 0 ? 0.0 : -50.0;
        beat.effects.whammy = whammy;
        beat.effects.wah = WahKind::Open;
        beat.effects.rasgueado = true;
        beat.effects.golpe = i % 2 == 0 ? GolpeKind::Finger : GolpeKind::Thumb;
        beat.effects.fade = FadeKind::VolumeSwell;
        beat.effects.hairpin = i % 3 == 0 ? HairpinKind::Crescendo : (i % 3 == 1 ? HairpinKind::Decrescendo : HairpinKind::None);
        if (i % 7 == 3) // (some dead slaps among them)
            makeDeadSlap(beat);
        voice.beats.push_back(std::move(beat));
    }
    const auto score = oneBar(voice);
    for (const auto mode : kModes)
        for (const auto layoutMode : {LayoutMode::Page, LayoutMode::Horizontal})
        {
            auto result = layoutScore(score, settingsFor(mode, layoutMode), kMetrics);
            REQUIRE(result.has_value());
            CAPTURE(static_cast<int>(mode));
            CHECK(result->status == LayoutStatus::Ok);
            std::size_t total = 0;
            for (const auto& sys : result->systems)
            {
                CHECK(sys.primitives.size() <= sys.primitiveEstimate);
                CHECK(sys.primitives.size() <= kMaxLayoutSystemPrimitives);
                total += sys.primitives.size();
            }
            CHECK(total <= kMaxLayoutPrimitives);
        }
}

TEST_CASE("effects.gp: the whammy bar, trills and the other effects of bars 12 to 19 in every notation", "[layout][effects][fixture]")
{
    auto loaded = loadFixture("effects");
    REQUIRE(loaded.ok());
    // The same score without the whammy bars and the pick scrapes.
    ScoreModel stripped = *loaded.score;
    for (auto& bar : stripped.tracks[0].staves[0].bars)
        for (auto& voice : bar.voices)
            for (auto& beat : voice.beats)
            {
                beat.effects.whammy.reset();
                for (auto& note : beat.notes)
                    note.effects.slides &= ~SlideFlag::kPickScrape;
            }
    for (const auto mode : kModes)
        for (const auto layoutMode : {LayoutMode::Page, LayoutMode::Horizontal})
        {
            auto result = layoutScore(*loaded.score, settingsFor(mode, layoutMode, 1500.0), kMetrics);
            REQUIRE(result.has_value());
            CAPTURE(static_cast<int>(mode));
            CAPTURE(static_cast<int>(layoutMode));
            CHECK(result->status == LayoutStatus::Ok);
            CHECK_FALSE(result->decorationsDropped);
            const bool tabShown = mode != NotationMode::Standard;
            const bool stdShown = mode != NotationMode::Tab;
            const std::size_t staves = mode == NotationMode::Both ? 2 : 1;
            // Bar 14: three beats of trill: one "tr" and wave per staff; the fret of the second note on the tab staff.
            CHECK(countGlyph(*result, smufl::kOrnamentTrill) == staves);
            CHECK(countGlyph(*result, smufl::kWiggleTrill) == staves);
            CHECK(textsOf(*result, "(7)").size() == (tabShown ? 4u : 0u)); // (two trills, and the tied "(7)" of bars 31 and 32)
            CHECK(textsOf(*result, "(6)").size() == (tabShown ? 1u : 0u));
            // Bar 15: four ornaments (once each: on the five-line staff when it is shown).
            CHECK(countGlyph(*result, smufl::kOrnamentTurn) == 1);
            CHECK(countGlyph(*result, smufl::kOrnamentTurnInverted) == 1);
            CHECK(countGlyph(*result, smufl::kOrnamentShortTrill) == 1);
            CHECK(countGlyph(*result, smufl::kOrnamentMordent) == 1);
            // Bar 16: wah, rasgueado, golpe; bar 17: the other golpe.
            CHECK(countGlyph(*result, smufl::kBrassMuteOpen) == 1);
            CHECK(countGlyph(*result, smufl::kBrassMuteClosed) == 1);
            CHECK(italicTexts(*result).size() == 1);
            CHECK(textsOf(*result, "*").size() == 2);
            // Bar 18: two hairpins (four lines), bar 17: the X of the dead slap on each staff (two lines).
            CHECK(diagonalLines(*result).size() >= 4 + 2 * staves);
            // Bar 19: three fades.
            CHECK(countGlyph(*result, smufl::kGuitarFadeIn) == 1);
            CHECK(countGlyph(*result, smufl::kGuitarFadeOut) == 1);
            CHECK(countGlyph(*result, smufl::kGuitarVolumeSwell) == 1);
            // Bars 12 and 13: the line of the whammy bar on the tab staff, "w/bar" on the five-line staff; bar 17: "P.S.".
            CHECK(textsOf(*result, "w/bar").size() == (stdShown ? 2u : 0u));
            CHECK(textsOf(*result, "P.S.").size() == 1);
            // The whammy lines (two) and the pick scrapes of bar 17 (two on each staff): what the same score has without them.
            auto result2 = layoutScore(stripped, settingsFor(mode, layoutMode, 1500.0), kMetrics);
            REQUIRE(result2.has_value());
            CHECK(polylines(*result).size() == polylines(*result2).size() + (tabShown ? 2u : 0u) + 2 * staves);
            CHECK(textsOf(*result2, "P.S.").empty());
            CHECK(textsOf(*result2, "w/bar").empty());
        }
}

TEST_CASE("Whammy bar: the labels stay inside the row, also for a shallow dive", "[layout][effects][whammy]")
{
    for (const double value : {-25.0, -50.0, -100.0, 50.0})
    {
        const auto score = oneBar(fourQuarters(
            [value](int i, Beat& beat)
            {
                if (i != 0)
                    return;
                WhammyBar bar;
                bar.middleValue = value;
                bar.destinationValue = value;
                beat.effects.whammy = bar;
            }));
        const auto layout = mustLayout(score, NotationMode::Tab);
        CAPTURE(value);
        const auto& sys = layout.systems.front();
        std::size_t labels = 0;
        for (const char* text : {"-1/4", "-1/2", "-1", "1/2"})
            for (const auto& label : textsOf(layout, text))
            {
                ++labels;
                // (the whammy row is the topmost row of the system: its top is the top of the system)
                CHECK(label.y - kMetrics.digitHeight * label.size >= sys.bounds.y - 0.01f);
            }
        CHECK(labels == 1);
        for (const auto& line : polylines(layout))
            for (const auto& segment : line.segments)
                CHECK(segment.y1 >= sys.bounds.y - 0.01f);
    }
}

TEST_CASE("Trill: the wavy line never passes the end it is given", "[layout][effects][trill]")
{
    const auto score = oneBar(fourQuarters(
        [](int i, Beat& beat)
        {
            if (i >= 2) // up to the bar line
                beat.notes.front().effects.trillMidi = 74;
            if (i >= 2)
                beat.notes.front().midiPitch = 72;
        }));
    const auto layout = mustLayout(score, NotationMode::Tab);
    const auto waves = glyphsOf(layout, smufl::kWiggleTrill);
    REQUIRE(waves.size() == 1);
    const float right = waves[0].x + waves[0].step * static_cast<float>(waves[0].repeat - 1) +
                        smufl::kWiggleTrillBox.neX * waves[0].size / 4.0f;
    CHECK(right <= layout.systems.front().bars.front().endX - static_cast<float>(0.4 * kUnit) + 0.01f);
}

TEST_CASE("Pick scrape: on the five-line staff it starts at the head of a displaced voice", "[layout][effects][scrape]")
{
    // Two voices at the same onsets with neighbouring pitches: the second voice is moved sideways.
    Voice upper = fourQuarters(); // C5, stem down
    Voice lower;
    for (int i = 0; i < 4; ++i)
    {
        Beat beat = quarter(i, {makeNote(1, 10)}); // D5
        if (i == 0)
            beat.notes.front().effects.slides = SlideFlag::kPickScrapeDown;
        lower.beats.push_back(std::move(beat));
    }
    const auto layout = mustLayout(scoreOf({{upper, lower}}), NotationMode::Standard);
    const auto heads = glyphsOf(layout, smufl::kNoteheadBlack);
    const auto zigzags = polylines(layout);
    REQUIRE(zigzags.size() == 1);
    // The heads of the first onset are at different x (a displaced voice).
    std::vector<Glyph> first;
    const float beat0 = layout.systems.front().bars.front().beats[0].x;
    for (const auto& head : heads)
        if (std::abs(head.x - beat0) < 1.5f * static_cast<float>(kUnit))
            first.push_back(head);
    REQUIRE(first.size() == 2);
    CHECK(std::abs(first[0].x - first[1].x) > 0.5f);
    // The line starts a small gap right of the right edge of one of them (the head of the voice that has the scrape).
    const float start = zigzags[0].segments.front().x1 - 0.12f * static_cast<float>(kUnit);
    bool atAHead = false;
    for (const auto& head : first)
        if (std::abs(head.x + 1.18f * head.size / 4.0f - start) < 0.1f)
            atAHead = true;
    CHECK(atAHead);
    // ... and not at a position that a double shift would give.
    float rightmost = 0.0f;
    for (const auto& head : first)
        rightmost = std::max(rightmost, head.x + 1.18f * head.size / 4.0f);
    CHECK(start <= rightmost + 0.1f);
}

TEST_CASE("EffectMarks: hostile offsets never make the line go backwards", "[layout][effects][whammy]")
{
    WhammyBar b;
    b.originValue = -50.0;
    b.originOffset = 80.0;
    b.middleValue = 10.0;
    b.middleOffset1 = 10.0;
    b.middleOffset2 = 5.0;
    b.destinationValue = 20.0;
    b.destinationOffset = 100.0;
    const std::vector<WhammyBar> beats{b, b};
    const auto curve = buildWhammyCurve(beats);
    REQUIRE(curve.points.size() >= 2);
    for (std::size_t i = 1; i < curve.points.size(); ++i)
        CHECK(curve.points[i].pos >= curve.points[i - 1].pos);
}

TEST_CASE("MarkShapes: a zigzag with a number that is not finite draws nothing", "[layout][effects][shapes]")
{
    std::vector<Primitive> out;
    appendZigzag(out, 10.0, 0.0, 0.0, std::nan(""), 0.0, 0.2, 0.4, 0.1);
    appendZigzag(out, 10.0, 0.0, 0.0, 5.0, 0.0, 0.2, std::nan(""), 0.1);
    appendZigzag(out, 10.0, 0.0, 0.0, 5.0, 0.0, 0.2, 0.4, INFINITY);
    appendZigzag(out, 10.0, 0.0, -INFINITY, 5.0, 0.0, 0.2, 0.4, 0.1);
    CHECK(out.empty());
}
