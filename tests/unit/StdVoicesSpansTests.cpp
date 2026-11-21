// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// Phase 4d-3 (stage 2): the three things carried over from 4d-2 that were checked against Guitar Pro 8 -- the noteheads of voices 1
// and 3 (the stems of two voices that would all point the same way), a tie over a clef change, and the labels "sl." and "H" over
// one arc (a slide on the note of a hammer-on; a legato slide that a hammer-on continues).

#include "TestSupport.h"

#include "core/layout/FontMetrics.h"
#include "core/layout/LayoutEngine.h"
#include "core/layout/SmuflMetrics.h"
#include "core/layout/StandardStaff.h"
#include "core/notation/ChordLayout.h"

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
constexpr double kUnit = 11.0;
constexpr double kSp = kStdSpace;
constexpr double kFullHead = 4.0 * kSp * kUnit;
const NotationMode kModes[] = {NotationMode::Tab, NotationMode::Standard, NotationMode::Both};

LayoutResult mustLayout(const ScoreModel& score, NotationMode mode, double width = 900.0)
{
    LayoutSettings settings;
    settings.notation = mode;
    settings.mode = LayoutMode::Page;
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

/** A beat of `denominator` (4 = quarter, 2 = half, 8 = eighth) at `index` times its length. */
Beat beatAt(int index, int denominator, std::vector<Note> notes)
{
    Beat beat;
    beat.start = Rational(index, denominator);
    beat.noteValue = Rational(1, denominator);
    beat.duration = Rational(1, denominator);
    beat.notes = std::move(notes);
    beat.isRest = beat.notes.empty();
    return beat;
}

/** A bar of the voices at the slots given (a slot without a voice stays empty). */
Bar barOf(std::vector<std::pair<std::size_t, Voice>> voices, Clef clef = Clef::G2)
{
    Bar bar;
    bar.clef = clef;
    std::size_t slots = 0;
    for (const auto& v : voices)
        slots = std::max(slots, v.first + 1);
    bar.voices.resize(slots);
    for (auto& v : voices)
        bar.voices[v.first] = std::move(v.second);
    return bar;
}

ScoreModel scoreOf(std::vector<Bar> bars)
{
    ScoreModel score;
    Track track = makeGuitarTrack();
    for (auto& bar : bars)
    {
        score.masterBars.push_back(MasterBar{});
        track.staves[0].bars.push_back(std::move(bar));
    }
    score.tracks.push_back(std::move(track));
    return score;
}

std::vector<Glyph> glyphsOf(const LayoutResult& layout, std::uint32_t codepoint)
{
    std::vector<Glyph> out;
    for (const auto& system : layout.systems)
        for (const auto& primitive : system.primitives)
            if (const auto* glyph = std::get_if<Glyph>(&primitive))
                if (glyph->codepoint == codepoint && std::abs(static_cast<double>(glyph->size) - kFullHead) < 0.5)
                    out.push_back(*glyph);
    std::sort(out.begin(), out.end(), [](const Glyph& a, const Glyph& b) { return a.x < b.x; });
    return out;
}

/** The filled arcs (ties, slurs): the braces at the start of a system are shorter than any of them. */
std::vector<Path> arcsOf(const LayoutResult& layout, float minLength = 20.0f)
{
    std::vector<Path> out;
    for (const auto& system : layout.systems)
        for (const auto& primitive : system.primitives)
            if (const auto* path = std::get_if<Path>(&primitive))
                if (path->fill && path->segments.size() >= 2 && std::abs(path->segments[1].x2 - path->segments[0].x1) > minLength)
                    out.push_back(*path);
    return out;
}

std::vector<Text> labelsOf(const LayoutResult& layout)
{
    std::vector<Text> out;
    for (const auto& system : layout.systems)
        for (const auto& primitive : system.primitives)
            if (const auto* text = std::get_if<Text>(&primitive))
                if (isTechniqueLabel(*text))
                    out.push_back(*text);
    return out;
}

std::vector<Text> labelsNamed(const LayoutResult& layout, const std::string& utf8)
{
    std::vector<Text> out;
    for (const Text& t : labelsOf(layout))
        if (t.utf8 == utf8)
            out.push_back(t);
    return out;
}

/** Vertical lines (stems) that are at least `minLength` long. */
std::vector<Line> stemsOf(const LayoutResult& layout, double minLength)
{
    std::vector<Line> out;
    for (const auto& system : layout.systems)
        for (const auto& primitive : system.primitives)
            if (const auto* line = std::get_if<Line>(&primitive))
                if (std::abs(line->x1 - line->x2) < 0.01f && std::abs(line->y1 - line->y2) >= minLength)
                    out.push_back(*line);
    return out;
}

// ---- Voices 1 and 3: the bars 24 and 25 of effects.gp ----

/** Voice 1 (slot 0): F#4 E4 F#4 E4 on string 2; voice 3 (slot 2): E4 F4 E4 F4 on string 1; quarter notes. */
ScoreModel voicesOneAndThree()
{
    Voice upper;
    Voice lower;
    const int upperFrets[] = {7, 5, 7, 5};
    const int lowerFrets[] = {0, 1, 0, 1};
    for (int i = 0; i < 4; ++i)
    {
        upper.beats.push_back(beatAt(i, 4, {makeNote(2, upperFrets[i])}));
        lower.beats.push_back(beatAt(i, 4, {makeNote(1, lowerFrets[i])}));
    }
    return scoreOf({barOf({{0, upper}, {2, lower}})});
}

// ---- Ties over a clef change ----

/** Two bars of four quarter notes (C5): the last note of the first is tied to the first of the second. */
ScoreModel tieOverClef(Clef secondClef)
{
    Voice first;
    Voice second;
    for (int i = 0; i < 4; ++i)
    {
        Note a = makeNote(1, 8);
        Note b = makeNote(1, 8);
        if (i == 3)
            a.tie = TieState::Origin;
        if (i == 0)
            b.tie = TieState::Destination;
        first.beats.push_back(beatAt(i, 4, {a}));
        second.beats.push_back(beatAt(i, 4, {b}));
    }
    return scoreOf({barOf({{0, first}}), barOf({{0, second}}, secondClef)});
}

// ---- Labels over one arc ----

using NoteFn = std::function<void(int index, Note&)>;

/** Quarter notes on string 1 with the frets (8 and up: above the middle line, so the stems and the arcs go the usual way). */
ScoreModel quartersOnString1(const std::vector<int>& frets, const NoteFn& configure)
{
    Voice voice;
    for (std::size_t i = 0; i < frets.size(); ++i)
    {
        Note note = makeNote(1, frets[i]);
        configure(static_cast<int>(i), note);
        voice.beats.push_back(beatAt(static_cast<int>(i), 4, {note}));
    }
    return scoreOf({barOf({{0, voice}})});
}

} // namespace

// ---------------------------------------------------------------------------------------------
// Stem directions of the voices of a bar
// ---------------------------------------------------------------------------------------------

TEST_CASE("voiceStemDirections: voices that would all point the same way alternate, the others keep their direction",
          "[staff][voice][stem]")
{
    const auto bar = [](std::vector<std::size_t> active, std::size_t slots)
    {
        Bar b;
        b.voices.resize(slots);
        for (const std::size_t v : active)
            b.voices[v].beats.push_back(Beat{});
        return b;
    };
    const auto Up = StemDirection::Up;
    const auto Down = StemDirection::Down;
    using Dirs = std::vector<StemDirection>;

    // Voices 1 and 3: the second one is down (Guitar Pro 8, bars 24 and 25 of effects.gp).
    CHECK(voiceStemDirections(bar({0, 2}, 3)) == Dirs{Up, Down, Down});
    // Voices 2 and 4: the first of them is up.
    CHECK(voiceStemDirections(bar({1, 3}, 4)) == Dirs{Up, Up, Up, Down});
    // The usual cases are as before: by the number of the voice.
    CHECK(voiceStemDirections(bar({0, 1}, 2)) == Dirs{Up, Down});
    CHECK(voiceStemDirections(bar({0, 1, 2}, 3)) == Dirs{Up, Down, Up});
    CHECK(voiceStemDirections(bar({0, 3}, 4)) == Dirs{Up, Down, Up, Down});
    CHECK(voiceStemDirections(bar({0, 2, 3}, 4)) == Dirs{Up, Down, Up, Down});
    // One voice, no voice, a bar with many empty slots: the number of the voice (the engine decides per chord then).
    CHECK(voiceStemDirections(bar({2}, 3)) == Dirs{Up, Down, Up});
    CHECK(voiceStemDirections(bar({}, 2)) == Dirs{Up, Down});
    CHECK(voiceStemDirections(Bar{}).empty());
    // Many voices: total, one direction for each slot.
    CHECK(voiceStemDirections(bar({0, 2, 4, 6, 8}, 16)).size() == 16);
}

// ---------------------------------------------------------------------------------------------
// Voices 1 and 3: the noteheads next to each other
// ---------------------------------------------------------------------------------------------

TEST_CASE("Voices 1 and 3 of a bar: the heads a second apart are side by side, the stem of voice 3 points down",
          "[layout][staff][voice]")
{
    const auto score = voicesOneAndThree();
    const auto layout = mustLayout(score, NotationMode::Standard);
    const auto heads = glyphsOf(layout, smufl::kNoteheadBlack);
    REQUIRE(heads.size() == 8);
    const double width = 1.18 * kSp * kUnit;
    for (std::size_t beat = 0; beat < 4; ++beat)
    {
        // (the two heads of a beat: sorted by x, the left one first)
        const Glyph& left = heads[2 * beat];
        const Glyph& right = heads[2 * beat + 1];
        CAPTURE(beat);
        CHECK(static_cast<double>(right.x - left.x) == Approx(width).margin(0.15 * width));
        // Voice 1 (stems up) stays left; the head of voice 3 is on the right. Beat 0: F#4 above E4; beat 1: E4 below F4.
        if (beat % 2 == 0)
            CHECK(left.y < right.y);
        else
            CHECK(left.y > right.y);
    }
    // Two stems per beat: one up from the head of voice 1, one down from the head of voice 3.
    const auto stems = stemsOf(layout, 2.0 * kSp * kUnit);
    int up = 0;
    int down = 0;
    for (const Line& s : stems)
    {
        const double top = std::min(s.y1, s.y2);
        const double bottom = std::max(s.y1, s.y2);
        for (const Glyph& h : heads)
        {
            if (std::abs(static_cast<double>(s.x1 - h.x)) > 1.3 * width)
                continue;
            if (top < h.y - 2.0 * kSp * kUnit)
                ++up;
            if (bottom > h.y + 2.0 * kSp * kUnit)
                ++down;
        }
    }
    CHECK(up >= 4);
    CHECK(down >= 4);
}

TEST_CASE("Voices 1 and 3 of a bar: a unison with another kind of head is side by side, with the same kind it is one head",
          "[layout][staff][voice]")
{
    // Voice 1: two half notes (E4); voice 3: four quarter notes (E4): the heads of the first and the third beat differ in kind.
    Voice upper;
    Voice lower;
    upper.beats.push_back(beatAt(0, 2, {makeNote(1, 0)}));
    upper.beats.push_back(beatAt(1, 2, {makeNote(1, 0)}));
    for (int i = 0; i < 4; ++i)
        lower.beats.push_back(beatAt(i, 4, {makeNote(1, 0)}));
    const auto layout = mustLayout(scoreOf({barOf({{0, upper}, {2, lower}})}), NotationMode::Standard);
    const auto halves = glyphsOf(layout, smufl::kNoteheadHalf);
    const auto blacks = glyphsOf(layout, smufl::kNoteheadBlack);
    REQUIRE(halves.size() == 2);
    REQUIRE(blacks.size() == 4);
    // The black head of voice 3 is a head to the right of the open head of voice 1 (beats 1 and 3: the first, the third quarter).
    CHECK(static_cast<double>(blacks[0].x - halves[0].x) == Approx(1.18 * kSp * kUnit).margin(2.0));
    CHECK(static_cast<double>(blacks[2].x - halves[1].x) == Approx(1.18 * kSp * kUnit).margin(2.0));

    // The same kind of head, the same pitch: one head for both voices.
    Voice upperQuarters;
    for (int i = 0; i < 4; ++i)
        upperQuarters.beats.push_back(beatAt(i, 4, {makeNote(1, 0)}));
    const auto shared = mustLayout(scoreOf({barOf({{0, upperQuarters}, {2, lower}})}), NotationMode::Standard);
    CHECK(glyphsOf(shared, smufl::kNoteheadBlack).size() == 4);
}

TEST_CASE("Voices 1 and 2 of a bar are as they were: stems by voice, the heads of a second side by side", "[layout][staff][voice]")
{
    Voice upper;
    Voice lower;
    for (int i = 0; i < 4; ++i)
    {
        upper.beats.push_back(beatAt(i, 4, {makeNote(2, 7)}));
        lower.beats.push_back(beatAt(i, 4, {makeNote(1, 0)}));
    }
    const auto layout = mustLayout(scoreOf({barOf({{0, upper}, {1, lower}})}), NotationMode::Standard);
    const auto heads = glyphsOf(layout, smufl::kNoteheadBlack);
    REQUIRE(heads.size() == 8);
    for (std::size_t beat = 0; beat < 4; ++beat)
        CHECK(static_cast<double>(heads[2 * beat + 1].x - heads[2 * beat].x) == Approx(1.18 * kSp * kUnit).margin(2.0));
}

// ---------------------------------------------------------------------------------------------
// A tie over a clef change
// ---------------------------------------------------------------------------------------------

TEST_CASE("A tie over a clef change runs to the head as it is written in the new clef", "[layout][staff][tie][clef]")
{
    // Without a change of clef the tie is flat.
    {
        const auto layout = mustLayout(tieOverClef(Clef::G2), NotationMode::Standard);
        const auto arcs = arcsOf(layout);
        REQUIRE(arcs.size() == 1);
        CHECK(arcs[0].segments[0].y1 == Approx(arcs[0].segments[1].y2).margin(0.01));
    }
    // With the bass clef the same pitch is written far above the staff: the tie rises from the first head to it.
    for (const auto mode : {NotationMode::Standard, NotationMode::Both})
    {
        const auto layout = mustLayout(tieOverClef(Clef::F4), mode);
        const auto arcs = arcsOf(layout);
        // (in Both the tab staff draws a tie of its own: the one with the greatest rise is the tie of the five-line staff)
        REQUIRE_FALSE(arcs.empty());
        const auto rise = [](const Path& p) { return static_cast<double>(p.segments[0].y1 - p.segments[1].y2); };
        const auto tie = *std::max_element(arcs.begin(), arcs.end(), [&](const Path& a, const Path& b) { return rise(a) < rise(b); });
        // C5 is at the position 5 of the treble staff and at 17 of the bass staff: 12 steps = 6 spaces higher.
        CHECK(rise(tie) == Approx(12.0 * 0.5 * kSp * kUnit).margin(1.0));
        CHECK(tie.segments[1].x2 > tie.segments[0].x1);
        // The rising line never goes below its start: the tie does not hang into the staff.
        for (const auto& segment : tie.segments)
            if (segment.kind == PathSegmentKind::QuadTo)
            {
                CHECK(segment.y1 <= tie.segments[0].y1 + 0.5f);
            }
    }
}

TEST_CASE("A tie over a clef change at the end of a system: the piece before the break is flat, the one after it ends at the new head",
          "[layout][staff][tie][clef]")
{
    // A width that puts every bar into a system of its own.
    const auto score = tieOverClef(Clef::F4);
    LayoutResult layout;
    bool broken = false;
    for (const double width : {260.0, 220.0, 180.0, 150.0, 120.0})
    {
        layout = mustLayout(score, NotationMode::Standard, width);
        if (layout.systems.size() >= 2)
        {
            broken = true;
            break;
        }
    }
    REQUIRE(broken);
    // (the braces at the start of a system are the other short paths: they are not at the height of the staff's tie, see the pieces)
    const auto arcs = arcsOf(layout, 1.0f);
    REQUIRE(arcs.size() == 2);
    for (const Path& p : arcs)
        CHECK(p.segments[0].y1 == Approx(p.segments[1].y2).margin(0.01)); // (each piece is flat: the heads are not in view together)
    // The piece after the break is at the height of the first head of its system (written in the new clef), above it.
    const Glyph* firstHead = nullptr;
    for (const auto& primitive : layout.systems[1].primitives)
        if (const auto* glyph = std::get_if<Glyph>(&primitive))
            if (glyph->codepoint == smufl::kNoteheadBlack && std::abs(static_cast<double>(glyph->size) - kFullHead) < 0.5 &&
                (firstHead == nullptr || glyph->x < firstHead->x))
                firstHead = glyph;
    REQUIRE(firstHead != nullptr);
    CHECK(arcs[1].segments[0].y1 == Approx(firstHead->y - 0.35 * kSp * kUnit).margin(0.6));
}

// ---------------------------------------------------------------------------------------------
// sl. and H over one arc
// ---------------------------------------------------------------------------------------------

TEST_CASE("A slide and a hammer-on on one note: both labels over the one arc, sl. above the H", "[layout][tab][staff][label]")
{
    const auto score = quartersOnString1({8, 10, 10, 10},
                                         [](int i, Note& n)
                                         {
                                             if (i == 0)
                                             {
                                                 n.effects.slides = SlideFlag::kLegato;
                                                 n.effects.hammerOnOrigin = true;
                                             }
                                         });
    for (const auto mode : kModes)
    {
        CAPTURE(static_cast<int>(mode));
        const auto layout = mustLayout(score, mode);
        const auto slides = labelsNamed(layout, "sl.");
        const auto hammers = labelsNamed(layout, "H");
        const std::size_t staves = mode == NotationMode::Both ? 2 : 1;
        REQUIRE(slides.size() == staves);
        REQUIRE(hammers.size() == staves);
        CHECK(arcsOf(layout).size() == staves);
        for (std::size_t s = 0; s < staves; ++s)
        {
            // (a staff each: sorted by their place on the page)
            std::vector<Text> sl = slides;
            std::vector<Text> h = hammers;
            const auto byY = [](const Text& a, const Text& b) { return a.y < b.y; };
            std::sort(sl.begin(), sl.end(), byY);
            std::sort(h.begin(), h.end(), byY);
            CHECK(sl[s].x == Approx(h[s].x).margin(0.01));
            CHECK(sl[s].y < h[s].y);
            CHECK(h[s].y - sl[s].y > 0.8 * kUnit * 0.9); // (one line of labels higher)
        }
        // Both labels are inside the band of the system (the row above the staff has the room for the second one).
        for (const auto& system : layout.systems)
            for (const Text& t : labelsOf(layout))
                CHECK(t.y - 0.7 * t.size >= system.bounds.y - 0.01f);
        for (const auto& system : layout.systems)
            CHECK(system.primitives.size() <= system.primitiveEstimate);
    }
}

TEST_CASE("A shift slide and a hammer-on on one note: the same, the slide line is kept", "[layout][tab][staff][label]")
{
    const auto score = quartersOnString1({8, 10, 10, 10},
                                         [](int i, Note& n)
                                         {
                                             if (i == 0)
                                             {
                                                 n.effects.slides = SlideFlag::kShift;
                                                 n.effects.hammerOnOrigin = true;
                                             }
                                         });
    for (const auto mode : {NotationMode::Tab, NotationMode::Standard})
    {
        CAPTURE(static_cast<int>(mode));
        const auto layout = mustLayout(score, mode);
        REQUIRE(labelsNamed(layout, "sl.").size() == 1);
        REQUIRE(labelsNamed(layout, "H").size() == 1);
        CHECK(labelsNamed(layout, "sl.")[0].y < labelsNamed(layout, "H")[0].y);
        CHECK(arcsOf(layout).size() == 1);
    }
}

TEST_CASE("A slide and a hammer-on on one note that has no letter (the same fret): the label of the slide is on the arc",
          "[layout][tab][staff][label]")
{
    const auto score = quartersOnString1({8, 8, 8, 8},
                                         [](int i, Note& n)
                                         {
                                             if (i == 0)
                                             {
                                                 n.effects.slides = SlideFlag::kShift;
                                                 n.effects.hammerOnOrigin = true;
                                             }
                                         });
    for (const auto mode : {NotationMode::Tab, NotationMode::Standard})
    {
        const auto layout = mustLayout(score, mode);
        CHECK(labelsNamed(layout, "sl.").size() == 1);
        CHECK(labelsNamed(layout, "H").empty());
        CHECK(labelsNamed(layout, "P").empty());
    }
}

TEST_CASE("A legato slide that a hammer-on continues: one arc over both, sl. and the letter at one height", "[layout][tab][staff][label][merge]")
{
    // 5 legato slide to 7, hammer-on to 9 (bar 29 of effects.gp).
    const auto score = quartersOnString1({8, 10, 12, 10},
                                         [](int i, Note& n)
                                         {
                                             if (i == 0)
                                                 n.effects.slides = SlideFlag::kLegato;
                                             if (i == 1)
                                                 n.effects.hammerOnOrigin = true;
                                         });
    for (const auto mode : kModes)
    {
        CAPTURE(static_cast<int>(mode));
        const auto layout = mustLayout(score, mode);
        const std::size_t staves = mode == NotationMode::Both ? 2 : 1;
        CHECK(arcsOf(layout).size() == staves); // (not one arc for the slide and one for the hammer-on)
        const auto slides = labelsNamed(layout, "sl.");
        const auto hammers = labelsNamed(layout, "H");
        REQUIRE(slides.size() == staves);
        REQUIRE(hammers.size() == staves);
        for (std::size_t s = 0; s < staves; ++s)
        {
            std::vector<Text> sl = slides;
            std::vector<Text> h = hammers;
            const auto byY = [](const Text& a, const Text& b) { return a.y < b.y; };
            std::sort(sl.begin(), sl.end(), byY);
            std::sort(h.begin(), h.end(), byY);
            CHECK(sl[s].y == Approx(h[s].y).margin(0.01)); // one height
            CHECK(sl[s].x < h[s].x);                       // sl. over the first part, the letter over the second
        }
        for (const auto& system : layout.systems)
        {
            CHECK(system.primitives.size() <= system.primitiveEstimate);
            for (const Text& t : labelsOf(layout))
                CHECK(t.y - 0.7 * t.size >= system.bounds.y - 0.01f);
        }
    }
}

TEST_CASE("A shift slide before a hammer-on: the arc is over the hammer-on only, sl. is over the slide line", "[layout][tab][staff][label][merge]")
{
    const auto score = quartersOnString1({8, 10, 12, 10},
                                         [](int i, Note& n)
                                         {
                                             if (i == 0)
                                                 n.effects.slides = SlideFlag::kShift;
                                             if (i == 1)
                                                 n.effects.hammerOnOrigin = true;
                                         });
    for (const auto mode : {NotationMode::Tab, NotationMode::Standard})
    {
        const auto layout = mustLayout(score, mode);
        CHECK(arcsOf(layout).size() == 1);
        const auto slides = labelsNamed(layout, "sl.");
        const auto hammers = labelsNamed(layout, "H");
        REQUIRE(slides.size() == 1);
        REQUIRE(hammers.size() == 1);
        CHECK(slides[0].x < hammers[0].x);
    }
}

TEST_CASE("Chains of hammer-ons and pull-offs, and slides across a bar line, keep an arc for each connection", "[layout][tab][staff][label][merge]")
{
    // 5 H 7 P 5: two arcs and two letters, no merging.
    const auto chain = quartersOnString1({8, 10, 8, 8},
                                         [](int i, Note& n)
                                         {
                                             if (i <= 1)
                                                 n.effects.hammerOnOrigin = true;
                                         });
    for (const auto mode : {NotationMode::Tab, NotationMode::Standard})
    {
        const auto layout = mustLayout(chain, mode);
        CHECK(arcsOf(layout).size() == 2);
        CHECK(labelsNamed(layout, "H").size() == 1);
        CHECK(labelsNamed(layout, "P").size() == 1);
    }

    // A legato slide at the end of a bar into a hammer-on at the start of the next: two arcs.
    Voice first;
    Voice second;
    for (int i = 0; i < 4; ++i)
    {
        Note a = makeNote(1, i == 3 ? 8 : 10);
        Note b = makeNote(1, i == 0 ? 10 : 12);
        if (i == 3)
            a.effects.slides = SlideFlag::kLegato;
        if (i == 0)
            b.effects.hammerOnOrigin = true;
        first.beats.push_back(beatAt(i, 4, {a}));
        second.beats.push_back(beatAt(i, 4, {b}));
    }
    const auto score = scoreOf({barOf({{0, first}}), barOf({{0, second}})});
    for (const auto mode : {NotationMode::Tab, NotationMode::Standard})
    {
        const auto layout = mustLayout(score, mode);
        CHECK(arcsOf(layout).size() == 2);
        CHECK(labelsNamed(layout, "sl.").size() == 1);
        CHECK(labelsNamed(layout, "H").size() == 1);
    }
}

TEST_CASE("A tie arc above a number still has no sl. over a shift slide on the same string", "[layout][tab][label]")
{
    // (the old rule of the tab stays where the arc is a tie: a note with a tie origin and a shift slide)
    const auto score = quartersOnString1({8, 10, 10, 10},
                                         [](int i, Note& n)
                                         {
                                             if (i == 0)
                                             {
                                                 n.effects.slides = SlideFlag::kShift;
                                                 n.tie = TieState::Origin;
                                             }
                                             if (i == 1)
                                                 n.tie = TieState::Destination;
                                         });
    const auto layout = mustLayout(score, NotationMode::Tab);
    CHECK(labelsNamed(layout, "sl.").empty());
}

TEST_CASE("effects.gp: bars 24 to 32 in every notation stay within the estimates and the limits", "[layout][fixture][label]")
{
    auto loaded = loadFixture("effects");
    REQUIRE(loaded.ok());
    for (const auto mode : kModes)
        for (const double width : {600.0, 1500.0})
        {
            const auto layout = mustLayout(*loaded.score, mode, width);
            for (const auto& system : layout.systems)
            {
                CHECK(system.primitives.size() <= system.primitiveEstimate);
                CHECK(system.primitives.size() <= kMaxLayoutSystemPrimitives);
                for (const Text& t : labelsOf(layout))
                    CHECK(std::isfinite(static_cast<double>(t.y)));
            }
        }
}
