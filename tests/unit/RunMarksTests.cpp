// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// Phase 4d-3 (follow-up after the check in the DAW): the palm mute and let ring runs and the labels "sl." and "let ring".
//   1. A run on one beat is its text alone (no dashed line, no hook); the whole run decides, not its piece in a system.
//   2. Which staff: the five-line staff alone has them above itself; the tab staff alone and Both have them above the tab staff.
//   3. A five-line staff page: the height of a run follows the ink of the bars it covers, not of the whole system.
//   4. "sl." and "let ring" are italic (TextRole::TechniqueItalic); "P.M.", "H" and the others are plain.

#include "TestSupport.h"

#include "core/layout/FontMetrics.h"
#include "core/layout/LayoutEngine.h"
#include "core/layout/NotationText.h"
#include "core/layout/SmuflMetrics.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <variant>

using namespace tss::test;
using Catch::Approx;

namespace
{

const FontMetrics kMetrics = FontMetrics::nominal();
const NotationMode kModes[] = {NotationMode::Tab, NotationMode::Standard, NotationMode::Both};
const LayoutMode kLayoutModes[] = {LayoutMode::Page, LayoutMode::Horizontal};

LayoutResult mustLayout(const ScoreModel& score, NotationMode mode, double width = 900.0, LayoutMode layoutMode = LayoutMode::Page)
{
    LayoutSettings settings;
    settings.notation = mode;
    settings.mode = layoutMode;
    settings.availableWidth = width;
    auto result = layoutScore(score, settings, kMetrics);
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
    note.midiPitch = makeGuitarTrack().tuningMidi[static_cast<std::size_t>(string - 1)] + fret;
    return note;
}

Beat quarterAt(int index, std::vector<Note> notes)
{
    Beat beat;
    beat.start = Rational(index, 4);
    beat.noteValue = Rational(1, 4);
    beat.duration = Rational(1, 4);
    beat.notes = std::move(notes);
    beat.isRest = beat.notes.empty();
    return beat;
}

/** What one bar of four quarter notes is made of: the note of each beat can be changed by `edit(beatIndex, note)`. */
Bar fourQuarters(const std::function<void(int, Note&)>& edit = {}, int fret = 5)
{
    Bar bar;
    Voice voice;
    for (int i = 0; i < 4; ++i)
    {
        Note note = makeNote(3, fret);
        if (edit)
            edit(i, note);
        voice.beats.push_back(quarterAt(i, {note}));
    }
    bar.voices.push_back(std::move(voice));
    return bar;
}

ScoreModel scoreOf(std::vector<Bar> bars, std::vector<MasterBar> masters = {})
{
    ScoreModel score;
    Track track = makeGuitarTrack();
    for (std::size_t i = 0; i < bars.size(); ++i)
    {
        score.masterBars.push_back(i < masters.size() ? masters[i] : MasterBar{});
        track.staves[0].bars.push_back(std::move(bars[i]));
    }
    score.tracks.push_back(std::move(track));
    return score;
}

std::vector<Text> textsNamed(const LayoutResult& layout, const std::string& utf8)
{
    std::vector<Text> out;
    for (const auto& system : layout.systems)
        for (const auto& primitive : system.primitives)
            if (const auto* text = std::get_if<Text>(&primitive))
                if (text->utf8 == utf8)
                    out.push_back(*text);
    return out;
}

std::vector<Path> dashedPaths(const LayoutResult& layout)
{
    std::vector<Path> out;
    for (const auto& system : layout.systems)
        for (const auto& primitive : system.primitives)
            if (const auto* path = std::get_if<Path>(&primitive))
                if (!path->fill && path->dashOn > 0.0f && path->dashOff > 0.0f)
                    out.push_back(*path);
    return out;
}

std::size_t lineCount(const LayoutResult& layout)
{
    std::size_t total = 0;
    for (const auto& system : layout.systems)
        for (const auto& primitive : system.primitives)
            total += std::holds_alternative<Line>(primitive) ? 1 : 0;
    return total;
}

float dashY(const Path& path)
{
    return path.segments.front().y1;
}

void markPalm(Bar& bar, std::initializer_list<int> beats)
{
    for (const int i : beats)
        for (auto& note : bar.voices[0].beats[static_cast<std::size_t>(i)].notes)
            note.effects.palmMute = true;
}

void markLet(Bar& bar, std::initializer_list<int> beats)
{
    for (const int i : beats)
        for (auto& note : bar.voices[0].beats[static_cast<std::size_t>(i)].notes)
            note.effects.letRing = true;
}

} // namespace

// ---------------------------------------------------------------------------------------------
// 1. A run on one beat is its text alone
// ---------------------------------------------------------------------------------------------

TEST_CASE("Run marks: a palm mute or let ring on one beat is its text alone, on two beats it has the line and the hook", "[layout][runs][4d3]")
{
    for (const auto mode : kModes)
        for (const auto layoutMode : kLayoutModes)
        {
            CAPTURE(static_cast<int>(mode), static_cast<int>(layoutMode));
            Bar one = fourQuarters();
            markPalm(one, {1});
            markLet(one, {3});
            Bar two = fourQuarters();
            markPalm(two, {1, 2});
            markLet(two, {2, 3});

            const auto single = mustLayout(scoreOf({one}), mode, 900.0, layoutMode);
            const auto doubled = mustLayout(scoreOf({two}), mode, 900.0, layoutMode);
            CHECK(textsNamed(single, "P.M.").size() == 1);
            CHECK(textsNamed(single, "let ring").size() == 1);
            CHECK(dashedPaths(single).empty());
            CHECK(textsNamed(doubled, "P.M.").size() == 1);
            CHECK(textsNamed(doubled, "let ring").size() == 1);
            CHECK(dashedPaths(doubled).size() == 2);
            // (the hook at the end of each line is a line: nothing else differs between the two scores)
            CHECK(lineCount(doubled) == lineCount(single) + 2);
        }
}

TEST_CASE("Run marks: one chord is one beat too", "[layout][runs][4d3]")
{
    Bar bar = fourQuarters();
    bar.voices[0].beats[2].notes.push_back(makeNote(4, 7));
    bar.voices[0].beats[2].notes.push_back(makeNote(5, 7));
    markPalm(bar, {2});
    for (const auto mode : kModes)
    {
        const auto layout = mustLayout(scoreOf({bar}), mode);
        CHECK(textsNamed(layout, "P.M.").size() == 1);
        CHECK(dashedPaths(layout).empty());
    }
}

TEST_CASE("Run marks: a run over a bar line is judged as a whole, also when its piece in a system is one beat", "[layout][runs][4d3]")
{
    // The last beat of bar 1 and the first beat of bar 2: two beats, so each piece keeps its line (the first piece has no room
    // for dashes after its label, so only the hook count and the dashes of the second piece are checked).
    Bar first = fourQuarters();
    markPalm(first, {3});
    Bar second = fourQuarters();
    markPalm(second, {0});
    for (const auto mode : kModes)
    {
        CAPTURE(static_cast<int>(mode));
        // One system, and a narrow page that puts the bars in two systems (the second system has one beat of the run).
        for (const double width : {2000.0, 300.0})
        {
            CAPTURE(width);
            const auto layout = mustLayout(scoreOf({first, second}), mode, width);
            CHECK(textsNamed(layout, "P.M.").size() == 1);
            CHECK(!dashedPaths(layout).empty());
        }
        const auto narrow = mustLayout(scoreOf({first, second}), mode, 300.0);
        CHECK(narrow.systems.size() == 2);
        // The same two beats, but alone in a bar each (not flagged next to each other): two runs, two texts, no line.
        Bar third = fourQuarters();
        markPalm(third, {1});
        const auto apart = mustLayout(scoreOf({first, third}), mode, 2000.0);
        CHECK(textsNamed(apart, "P.M.").size() == 2);
        CHECK(dashedPaths(apart).empty());
    }
}

TEST_CASE("Run marks: a vibrato on one beat keeps its wiggle", "[layout][runs][4d3]")
{
    Bar bar = fourQuarters([](int i, Note& note) { note.effects.vibrato = i == 1 ? Vibrato::Slight : Vibrato::None; });
    for (const auto mode : kModes)
    {
        const auto layout = mustLayout(scoreOf({bar}), mode);
        std::size_t wiggles = 0;
        for (const auto& primitive : layout.systems[0].primitives)
            if (const auto* glyph = std::get_if<Glyph>(&primitive))
                wiggles += glyph->codepoint == smufl::kGuitarVibratoStroke ? 1 : 0;
        CHECK(wiggles == 1);
    }
}

// ---------------------------------------------------------------------------------------------
// 2. Which staff
// ---------------------------------------------------------------------------------------------

TEST_CASE("Run marks: above the five-line staff alone, above the tab staff in the tab and in Both", "[layout][runs][4d3]")
{
    Bar bar = fourQuarters();
    markPalm(bar, {0, 1});
    markLet(bar, {1, 2});
    for (const auto layoutMode : kLayoutModes)
        for (const auto mode : kModes)
        {
            CAPTURE(static_cast<int>(mode), static_cast<int>(layoutMode));
            const auto layout = mustLayout(scoreOf({bar, bar}), mode, 900.0, layoutMode);
            const auto& sys = layout.systems.front();
            const auto palm = textsNamed(layout, "P.M.");
            const auto let = textsNamed(layout, "let ring");
            REQUIRE(!palm.empty());
            REQUIRE(!let.empty());
            // Let ring above palm mute (the order of the rows is the same on every staff).
            CHECK(let.front().y < palm.front().y);
            if (mode == NotationMode::Both)
            {
                REQUIRE(sys.staves.size() == 2);
                for (const auto& t : {palm.front(), let.front()})
                {
                    CHECK(t.y > sys.staves[0].bottom); // below the five-line staff
                    CHECK(t.y < sys.staves[1].top);    // above the tab staff
                }
            }
            else
                CHECK(let.front().y < sys.staves[0].top);
            CHECK(palm.front().y < sys.staves.back().top);
        }
}

// ---------------------------------------------------------------------------------------------
// 3. Height on a page of the five-line staff
// ---------------------------------------------------------------------------------------------

namespace
{

/** Two bars of a system; the palm mute is on beat 1 of bar 1 (one beat) unless `runOverBars`; bar 2 has a note at `highFret`. */
ScoreModel tallScore(int highFret, bool runOverBars, bool palmMute = true)
{
    Bar first = fourQuarters();
    Bar second = fourQuarters([highFret](int i, Note& note)
                              {
                                  if (i == 2)
                                      note = makeNote(1, highFret);
                              });
    if (palmMute)
    {
        if (runOverBars)
        {
            markPalm(first, {2, 3});
            markPalm(second, {0, 1});
        }
        else
            markPalm(first, {1});
    }
    return scoreOf({first, second});
}

float distanceAbove(const LayoutResult& layout, const std::string& text)
{
    const auto found = textsNamed(layout, text);
    REQUIRE(!found.empty());
    return layout.systems.front().staves[0].top - found.front().y;
}

} // namespace

TEST_CASE("Run marks: on a page of the five-line staff a run stands over the ink of its own bar, not of the highest bar of the system",
          "[layout][runs][4d3]")
{
    const auto low = mustLayout(tallScore(10, false), NotationMode::Standard);
    const auto high = mustLayout(tallScore(40, false), NotationMode::Standard);
    REQUIRE(low.systems.size() == 1);
    REQUIRE(high.systems.size() == 1);
    // The system is taller for the high note, but the text is the same distance above the staff.
    CHECK(high.systems[0].bounds.h > low.systems[0].bounds.h + 20.0f);
    CHECK(distanceAbove(high, "P.M.") == Approx(distanceAbove(low, "P.M.")));
    CHECK(distanceAbove(high, "P.M.") > 0.0f);
}

TEST_CASE("Run marks: a run over several bars is straight, over the highest ink of the bars it covers", "[layout][runs][4d3]")
{
    const auto low = mustLayout(tallScore(10, true), NotationMode::Standard);
    const auto high = mustLayout(tallScore(40, true), NotationMode::Standard);
    for (const auto* layout : {&low, &high})
    {
        const auto dashes = dashedPaths(*layout);
        REQUIRE(dashes.size() == 2); // a piece in each bar
        CHECK(dashY(dashes[0]) == Approx(dashY(dashes[1])));
    }
    // Over the high bar: higher than over a low one.
    CHECK(distanceAbove(high, "P.M.") > distanceAbove(low, "P.M.") + 20.0f);
}

TEST_CASE("Run marks: the system keeps room for the runs, and no row is made higher than needed", "[layout][runs][4d3]")
{
    for (const int highFret : {10, 40})
    {
        CAPTURE(highFret);
        for (const bool over : {false, true})
        {
            const auto layout = mustLayout(tallScore(highFret, over), NotationMode::Standard);
            const auto without = mustLayout(tallScore(highFret, over, false), NotationMode::Standard);
            const auto& sys = layout.systems.front();
            // Everything drawn is inside the system.
            for (const auto& primitive : sys.primitives)
                if (const auto* text = std::get_if<Text>(&primitive))
                    CHECK(text->y - text->size >= sys.bounds.y - 0.01f);
            for (const auto& path : dashedPaths(layout))
                CHECK(dashY(path) >= sys.bounds.y);
            if (highFret == 40 && !over)
                // The run is lower than the top of the tall bar: the system is as high as without the run.
                CHECK(sys.bounds.h == Approx(without.systems.front().bounds.h));
            else
                CHECK(sys.bounds.h > without.systems.front().bounds.h); // (a run above its own ink makes room for itself)
        }
    }
}

TEST_CASE("Run marks: a run stands above the marks row that its bar uses", "[layout][runs][4d3]")
{
    Bar bar = fourQuarters();
    markPalm(bar, {1});
    MasterBar master;
    master.fermatas.push_back({FermataType::Medium, Rational(0, 1)});
    // The tall bar next to it makes the marks row of the system high; the fermata is on beat 1 of the same bar as the run.
    Bar tall = fourQuarters([](int i, Note& note)
                            {
                                if (i == 1)
                                    note = makeNote(1, 40);
                            });
    const auto layout = mustLayout(scoreOf({bar, tall}, {master, MasterBar{}}), NotationMode::Standard);
    const auto palm = textsNamed(layout, "P.M.");
    REQUIRE(palm.size() == 1);
    float fermataY = -1.0e9f;
    for (const auto& primitive : layout.systems.front().primitives)
        if (const auto* glyph = std::get_if<Glyph>(&primitive))
            if (glyph->codepoint == smufl::kFermataAbove)
                fermataY = glyph->y;
    REQUIRE(fermataY > -1.0e8f);
    CHECK(palm[0].y < fermataY - 5.0f); // (text baseline above the baseline of the glyph, with room for the glyph)
}

TEST_CASE("Run marks: the tab staff and Both keep one height for a row in the whole system", "[layout][runs][4d3]")
{
    for (const auto mode : {NotationMode::Tab, NotationMode::Both})
    {
        CAPTURE(static_cast<int>(mode));
        const auto low = mustLayout(tallScore(10, false), mode);
        const auto high = mustLayout(tallScore(40, false), mode);
        const auto& a = low.systems.front();
        const auto& b = high.systems.front();
        const float lowDistance = (mode == NotationMode::Both ? a.staves[1].top : a.staves[0].top) - textsNamed(low, "P.M.").front().y;
        const float highDistance = (mode == NotationMode::Both ? b.staves[1].top : b.staves[0].top) - textsNamed(high, "P.M.").front().y;
        CHECK(highDistance == Approx(lowDistance)); // (a high note is no ink of the tab staff)
    }
}

// ---------------------------------------------------------------------------------------------
// 4. Italic labels
// ---------------------------------------------------------------------------------------------

TEST_CASE("Run marks: techniqueRoleFor", "[layout][runs][4d3]")
{
    CHECK(techniqueRoleFor("sl.") == TextRole::TechniqueItalic);
    CHECK(techniqueRoleFor("let ring") == TextRole::TechniqueItalic);
    for (const char* plain : {"P.M.", "H", "P", "A.H.", "P.H.", "T.H.", "S.H.", "Fb.", "full", "w/bar", "P.S.", ""})
        CHECK(techniqueRoleFor(plain) == TextRole::TechniqueLabel);
}

namespace
{

std::vector<Text> textsWith(const LayoutResult& layout, const std::string& utf8, TextRole role)
{
    std::vector<Text> out;
    for (const auto& text : textsNamed(layout, utf8))
        if (text.role == role)
            out.push_back(text);
    return out;
}

} // namespace

TEST_CASE("Run marks: sl. is italic, shift and legato, on every staff", "[layout][runs][4d3]")
{
    for (const auto slide : {SlideFlag::kShift, SlideFlag::kLegato})
        for (const auto mode : kModes)
        {
            CAPTURE(slide, static_cast<int>(mode));
            Bar bar = fourQuarters([slide](int i, Note& note)
                                   {
                                       note.fret = i == 0 ? 5 : 7;
                                       note.midiPitch = makeNote(3, note.fret).midiPitch;
                                       if (i == 0)
                                           note.effects.slides = slide;
                                   });
            const auto layout = mustLayout(scoreOf({bar}), mode);
            const auto italic = textsWith(layout, "sl.", TextRole::TechniqueItalic);
            const auto plain = textsWith(layout, "sl.", TextRole::TechniqueLabel);
            CHECK(!italic.empty());
            CHECK(plain.empty());
            // Both: the slide is written on both staves.
            if (mode == NotationMode::Both)
                CHECK(italic.size() == 2);
        }
}

TEST_CASE("Run marks: sl. stacked over the H of a hammer-on is italic, the H is plain", "[layout][runs][4d3]")
{
    for (const auto mode : kModes)
    {
        CAPTURE(static_cast<int>(mode));
        Bar bar = fourQuarters([](int i, Note& note)
                               {
                                   note.fret = i == 0 ? 5 : 7;
                                   note.midiPitch = makeNote(3, note.fret).midiPitch;
                                   if (i == 0)
                                   {
                                       note.effects.hammerOnOrigin = true;
                                       note.effects.slides = SlideFlag::kShift;
                                   }
                               });
        const auto layout = mustLayout(scoreOf({bar}), mode);
        CHECK(!textsWith(layout, "sl.", TextRole::TechniqueItalic).empty());
        CHECK(textsWith(layout, "sl.", TextRole::TechniqueLabel).empty());
        CHECK(!textsWith(layout, "H", TextRole::TechniqueLabel).empty());
        CHECK(textsWith(layout, "H", TextRole::TechniqueItalic).empty());
    }
}

TEST_CASE("Run marks: let ring is italic, P.M. and the harmonic labels are plain", "[layout][runs][4d3]")
{
    Bar bar = fourQuarters([](int i, Note& note) { note.effects.harmonic = i == 3 ? HarmonicType::Pinch : HarmonicType::None; });
    markPalm(bar, {0, 1});
    markLet(bar, {1, 2});
    for (const auto mode : kModes)
    {
        CAPTURE(static_cast<int>(mode));
        const auto layout = mustLayout(scoreOf({bar}), mode);
        CHECK(textsWith(layout, "let ring", TextRole::TechniqueItalic).size() == 1);
        CHECK(textsWith(layout, "let ring", TextRole::TechniqueLabel).empty());
        CHECK(textsWith(layout, "P.M.", TextRole::TechniqueLabel).size() == 1);
        CHECK(textsWith(layout, "P.M.", TextRole::TechniqueItalic).empty());
        if (mode != NotationMode::Standard)
            CHECK(textsWith(layout, "P.H.", TextRole::TechniqueLabel).size() == 1);
    }
}

// ---------------------------------------------------------------------------------------------
// 5. Palm mute on the row of the harmonic labels (the tab staff alone and Both)
// ---------------------------------------------------------------------------------------------

namespace
{

/** A bar with an artificial harmonic on `harmonicBeat` (-1: none); the palm mute is on `palm` (beats). */
Bar harmonicBar(int harmonicBeat, std::initializer_list<int> palm, std::initializer_list<int> let = {})
{
    Bar bar = fourQuarters([harmonicBeat](int i, Note& note)
                           { note.effects.harmonic = i == harmonicBeat ? HarmonicType::Artificial : HarmonicType::None; });
    markPalm(bar, palm);
    markLet(bar, let);
    return bar;
}

const NotationMode kTabModes[] = {NotationMode::Tab, NotationMode::Both};

} // namespace

TEST_CASE("Run marks: a palm mute that touches no harmonic label stands on the row of the labels, let ring above them", "[layout][runs][4d3]")
{
    for (const auto mode : kTabModes)
        for (const auto layoutMode : kLayoutModes)
        {
            CAPTURE(static_cast<int>(mode), static_cast<int>(layoutMode));
            // The harmonic is on beat 1, the palm mute on beat 4 (one beat) and let ring on beats 3 to 4.
            const auto layout = mustLayout(scoreOf({harmonicBar(0, {3}, {2, 3})}), mode, 900.0, layoutMode);
            const auto palm = textsNamed(layout, "P.M.");
            const auto harmonic = textsNamed(layout, "A.H.");
            const auto let = textsNamed(layout, "let ring");
            REQUIRE(palm.size() == 1);
            REQUIRE(harmonic.size() == 1);
            REQUIRE(let.size() == 1);
            CHECK(palm[0].y == Approx(harmonic[0].y)); // one row, one baseline
            CHECK(let[0].y < palm[0].y);               // let ring has its own row above
            CHECK(palm[0].x > harmonic[0].x);
            // A multi-beat palm mute that stays clear of the label shares the row too, with its line.
            const auto beside = mustLayout(scoreOf({harmonicBar(0, {2, 3})}), mode, 900.0, layoutMode);
            CHECK(textsNamed(beside, "P.M.")[0].y == Approx(textsNamed(beside, "A.H.")[0].y));
            CHECK(dashedPaths(beside).size() == 1);
        }
}

TEST_CASE("Run marks: a palm mute that touches a harmonic label keeps its own row above the harmonic row", "[layout][runs][4d3]")
{
    for (const auto mode : kTabModes)
    {
        CAPTURE(static_cast<int>(mode));
        // The same beat; and a line over the label of the next beat (beats 1 to 3, the harmonic on beat 2).
        for (const Bar& bar : {harmonicBar(1, {1}), harmonicBar(1, {0, 1, 2}), harmonicBar(2, {0, 1, 2, 3})})
        {
            const auto layout = mustLayout(scoreOf({bar}), mode);
            const auto palm = textsNamed(layout, "P.M.");
            const auto harmonic = textsNamed(layout, "A.H.");
            REQUIRE(palm.size() == 1);
            REQUIRE(harmonic.size() == 1);
            CHECK(palm[0].y < harmonic[0].y - 8.0f); // a row higher (the rows are 1.2 and 1.3 u = about 13 px)
            const auto& sys = layout.systems.front();
            CHECK(palm[0].y - palm[0].size >= sys.bounds.y - 0.01f);
        }
    }
}

TEST_CASE("Run marks: the palm mute row is shared or not for the whole system", "[layout][runs][4d3]")
{
    // Two bars in a narrow page: the first has the palm mute and the harmonic on one beat, the second a palm mute clear of its label.
    const auto layout = mustLayout(scoreOf({harmonicBar(1, {1}), harmonicBar(0, {3})}), NotationMode::Tab, 300.0);
    REQUIRE(layout.systems.size() == 2);
    const auto palm = textsNamed(layout, "P.M.");
    const auto harmonic = textsNamed(layout, "A.H.");
    REQUIRE(palm.size() == 2);
    REQUIRE(harmonic.size() == 2);
    CHECK(palm[0].y < harmonic[0].y - 8.0f);          // system 1: a conflict, its own row
    CHECK(palm[1].y == Approx(harmonic[1].y));        // system 2: shared
    // One system with both bars: the conflict decides for the system.
    const auto together = mustLayout(scoreOf({harmonicBar(1, {1}), harmonicBar(0, {3})}), NotationMode::Tab, 2000.0);
    REQUIRE(together.systems.size() == 1);
    for (const auto& text : textsNamed(together, "P.M."))
        CHECK(text.y < textsNamed(together, "A.H.")[0].y - 8.0f);
}

TEST_CASE("Run marks: sharing the harmonic row makes the system lower, and nothing is outside of it", "[layout][runs][4d3]")
{
    for (const auto mode : kTabModes)
    {
        CAPTURE(static_cast<int>(mode));
        const auto shared = mustLayout(scoreOf({harmonicBar(0, {3})}), mode);
        const auto apart = mustLayout(scoreOf({harmonicBar(3, {3})}), mode);
        // Apart: the palm mute row and the harmonic row (1.3 + 1.2 u); shared: one row of 1.3 u.
        const float saved = apart.systems.front().bounds.h - shared.systems.front().bounds.h;
        CHECK(saved > 5.0f);
        CHECK(saved < 20.0f);
        for (const auto* layout : {&shared, &apart})
        {
            const auto& sys = layout->systems.front();
            for (const auto& primitive : sys.primitives)
                if (const auto* text = std::get_if<Text>(&primitive))
                    if (text->utf8 == "P.M." || text->utf8 == "A.H." || text->utf8 == "let ring")
                    {
                        CHECK(text->y - text->size >= sys.bounds.y - 0.01f);
                        CHECK(text->y <= sys.bounds.y + sys.bounds.h);
                    }
        }
    }
}

TEST_CASE("Run marks: a system without harmonic labels is laid out as before", "[layout][runs][4d3]")
{
    // The palm mute row and the (empty) harmonic row are one row of the same height: the position of the text is that of the row.
    for (const auto mode : kTabModes)
    {
        Bar bar = fourQuarters();
        markPalm(bar, {1, 2});
        const auto layout = mustLayout(scoreOf({bar}), mode);
        const auto& sys = layout.systems.front();
        const auto palm = textsNamed(layout, "P.M.");
        REQUIRE(palm.size() == 1);
        const float top = mode == NotationMode::Both ? sys.staves[1].top : sys.staves[0].top;
        // The baseline is 0.25 u above the bottom of the row: the row is right above the overlay row of the tab staff (1.5 u in the tab
        // alone; none between the staves in Both). These are the positions before the palm mute row was merged into the harmonic row.
        const double overlay = mode == NotationMode::Both ? 0.0 : 1.5;
        CHECK(top - palm[0].y == Approx((overlay + 0.25) * 11.0).margin(0.5));
    }
}

// ---------------------------------------------------------------------------------------------
// 6. The marks row of the five-line staff alone, bar by bar
// ---------------------------------------------------------------------------------------------

namespace
{

/** Bar 1 has a tap on beat 1 (and a fermata at its start when `fermata`); bar 2 has a note at `highFret`. */
ScoreModel marksScore(int highFret, bool fermata, bool palmMute = false)
{
    Bar first = fourQuarters([](int i, Note& note) { note.effects.tapped = i == 0; });
    if (palmMute)
        markPalm(first, {2});
    Bar second = fourQuarters([highFret](int i, Note& note)
                              {
                                  if (i == 2)
                                      note = makeNote(1, highFret);
                              });
    std::vector<MasterBar> masters(2);
    if (fermata)
        masters[0].fermatas.push_back({FermataType::Medium, Rational(0, 1)});
    return scoreOf({first, second}, masters);
}

float fermataDistance(const LayoutResult& layout)
{
    for (const auto& primitive : layout.systems.front().primitives)
        if (const auto* glyph = std::get_if<Glyph>(&primitive))
            if (glyph->codepoint == smufl::kFermataAbove)
                return layout.systems.front().staves[0].top - glyph->y;
    return std::nanf("");
}

} // namespace

TEST_CASE("Run marks: on a page of the five-line staff the marks row of a bar stands over the ink of that bar", "[layout][runs][4d3]")
{
    const auto low = mustLayout(marksScore(10, true), NotationMode::Standard);
    const auto high = mustLayout(marksScore(40, true), NotationMode::Standard);
    REQUIRE(low.systems.size() == 1);
    REQUIRE(high.systems.size() == 1);
    CHECK(high.systems[0].bounds.h > low.systems[0].bounds.h + 20.0f); // (the tall bar makes the system taller)
    CHECK(distanceAbove(high, "T") == Approx(distanceAbove(low, "T")));
    CHECK(fermataDistance(high) == Approx(fermataDistance(low)));
    CHECK(distanceAbove(high, "T") > 0.0f);
}

TEST_CASE("Run marks: the marks row of the tall bar itself is above its ink", "[layout][runs][4d3]")
{
    // The tap is in the tall bar: its row is higher than that of a low bar.
    auto build = [](int highFret)
    {
        Bar first = fourQuarters();
        Bar second = fourQuarters([highFret](int i, Note& note)
                                  {
                                      if (i == 2)
                                          note = makeNote(1, highFret);
                                      note.effects.tapped = i == 3;
                                  });
        return scoreOf({first, second});
    };
    const auto low = mustLayout(build(10), NotationMode::Standard);
    const auto high = mustLayout(build(40), NotationMode::Standard);
    CHECK(distanceAbove(high, "T") > distanceAbove(low, "T") + 20.0f);
}

TEST_CASE("Run marks: palm mute and let ring stand above the marks row of the bars they cover", "[layout][runs][4d3]")
{
    for (const int highFret : {10, 40})
    {
        CAPTURE(highFret);
        const auto layout = mustLayout(marksScore(highFret, false, true), NotationMode::Standard);
        const auto palm = textsNamed(layout, "P.M.");
        REQUIRE(palm.size() == 1);
        // (the tap and the palm mute are in the same bar)
        CHECK(palm[0].y < textsNamed(layout, "T")[0].y - 5.0f);
    }
}

TEST_CASE("Run marks: the system is only as high as its lanes need, and holds everything", "[layout][runs][4d3]")
{
    for (const int highFret : {10, 40})
    {
        CAPTURE(highFret);
        for (const bool fermata : {false, true})
        {
            const auto layout = mustLayout(marksScore(highFret, fermata, true), NotationMode::Standard);
            const auto& sys = layout.systems.front();
            for (const auto& primitive : sys.primitives)
            {
                if (const auto* text = std::get_if<Text>(&primitive))
                    CHECK(text->y - text->size >= sys.bounds.y - 0.01f);
                if (const auto* glyph = std::get_if<Glyph>(&primitive))
                    CHECK(glyph->y >= sys.bounds.y);
            }
        }
    }
    // The marks of the low bar are lower than the tall bar needs: the system is as high as without them.
    const auto marked = mustLayout(marksScore(40, true), NotationMode::Standard);
    Bar first = fourQuarters();
    Bar second = fourQuarters([](int i, Note& note)
                              {
                                  if (i == 2)
                                      note = makeNote(1, 40);
                              });
    const auto bare = mustLayout(scoreOf({first, second}), NotationMode::Standard);
    CHECK(marked.systems[0].bounds.h == Approx(bare.systems[0].bounds.h));
}

TEST_CASE("Run marks: the tab staff and Both keep the marks rows as they were (one height for the system)", "[layout][runs][4d3]")
{
    const auto low = mustLayout(marksScore(10, true), NotationMode::Both);
    const auto high = mustLayout(marksScore(40, true), NotationMode::Both);
    // The five-line staff's marks row of Both is the row above the system: it is higher over the tall bar's ink for the whole system.
    CHECK(fermataDistance(high) > fermataDistance(low) + 20.0f);
}
