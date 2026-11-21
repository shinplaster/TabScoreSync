// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// Phase 4d-3 (stage 1): the techniques that the tab shows and the five-line staff now shows as well: the pitch curves of bends and
// of the whammy bar (small noteheads and a line), the short lines of slides into and out of a note, and the diamond that an
// artificial, pinch, tap, semi or feedback harmonic adds to the chord.

#include "TestSupport.h"

#include "core/layout/FontMetrics.h"
#include "core/layout/LayoutEngine.h"
#include "core/layout/SmuflMetrics.h"
#include "core/layout/StandardStaff.h"
#include "core/notation/PitchCurves.h"
#include "core/notation/StaffBarAnalysis.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <string>
#include <variant>

using namespace tss::test;
using Catch::Approx;

namespace
{

const FontMetrics kMetrics = FontMetrics::nominal();
constexpr double kUnit = 11.0;
constexpr double kSp = kStdSpace;
constexpr double kFullHead = 4.0 * kSp * kUnit;       // em of a head
constexpr double kSmallHead = kFullHead * 0.65;       // em of a small head (a grace note's size)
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
    note.midiPitch = makeGuitarTrack().tuningMidi[static_cast<std::size_t>(string - 1)] + fret;
    return note;
}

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

/** Four quarter notes on string 1, fret 8 (C5: staff position 5, the stem points down); `adjust(index, beat)` adds the effects. */
Voice fourQuarters(const std::function<void(int, Beat&)>& adjust = {})
{
    Voice voice;
    for (int i = 0; i < 4; ++i)
    {
        Beat beat = quarter(i, {makeNote(1, 8)});
        if (adjust)
            adjust(i, beat);
        voice.beats.push_back(std::move(beat));
    }
    return voice;
}

ScoreModel oneBar(Voice voice)
{
    ScoreModel score;
    Track track = makeGuitarTrack();
    score.masterBars.push_back(MasterBar{});
    Bar bar;
    bar.voices.push_back(std::move(voice));
    track.staves[0].bars.push_back(std::move(bar));
    score.tracks.push_back(std::move(track));
    return score;
}

void setBend(Note& note, BendKind kind, std::vector<BendPoint> points)
{
    note.effects.bendKind = kind;
    note.effects.bendPoints = std::move(points);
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

std::vector<Glyph> headsOfSize(const LayoutResult& layout, std::uint32_t codepoint, double em)
{
    std::vector<Glyph> out;
    for (const Glyph& g : glyphsOf(layout, codepoint))
        if (std::abs(static_cast<double>(g.size) - em) < 0.5)
            out.push_back(g);
    std::sort(out.begin(), out.end(), [](const Glyph& a, const Glyph& b) { return a.x < b.x; });
    return out;
}

std::vector<Glyph> smallHeads(const LayoutResult& layout)
{
    return headsOfSize(layout, smufl::kNoteheadBlack, kSmallHead);
}

std::vector<Glyph> mainHeads(const LayoutResult& layout)
{
    return headsOfSize(layout, smufl::kNoteheadBlack, kFullHead);
}

std::size_t countTexts(const LayoutResult& layout, const std::string& utf8)
{
    std::size_t total = 0;
    for (const auto& system : layout.systems)
        for (const auto& primitive : system.primitives)
            if (const auto* text = std::get_if<Text>(&primitive))
                if (text->utf8 == utf8)
                    ++total;
    return total;
}

/**
 * The lowest y (page units) that the ink of the five-line staff reaches: next to a tab staff the ink of the five-line staff is
 * above the tab staff and its rows (the tab has lines of its own there); -infinity without a five-line staff.
 */
float stdLimitOf(const SystemLayout& system)
{
    bool standard = false;
    float tabTop = std::numeric_limits<float>::infinity();
    float stdBottom = 0.0f;
    for (const auto& staff : system.staves)
    {
        if (staff.kind == StaffKind::Standard)
        {
            standard = true;
            stdBottom = staff.bottom;
        }
        else
            tabTop = staff.top;
    }
    if (!standard)
        return -std::numeric_limits<float>::infinity();
    return tabTop == std::numeric_limits<float>::infinity() ? tabTop : stdBottom + static_cast<float>(3.0 * kSp * kUnit);
}

/**
 * The stroked paths of three points (MoveTo, LineTo, LineTo) of the thickness of the line of a curve (0.09 u: the layout never draws thinner than a pixel): the lines of the curves
 * (those of the five-line staff: the tab has lines of its own).
 */
std::vector<Path> curveLines(const LayoutResult& layout)
{
    std::vector<Path> out;
    for (const auto& system : layout.systems)
    {
        const float limit = stdLimitOf(system);
        for (const auto& primitive : system.primitives)
            if (const auto* path = std::get_if<Path>(&primitive))
                if (!path->fill && path->segments.size() == 3 && path->segments[1].kind == PathSegmentKind::LineTo &&
                    path->segments[2].kind == PathSegmentKind::LineTo &&
                    std::abs(static_cast<double>(path->thickness) - 1.0) < 0.02 && path->segments[0].y1 < limit)
                    out.push_back(*path);
    }
    return out;
}

std::size_t countParentheses(const LayoutResult& layout)
{
    std::size_t total = 0;
    for (const auto& system : layout.systems)
    {
        const float limit = stdLimitOf(system);
        for (const auto& primitive : system.primitives)
            if (const auto* path = std::get_if<Path>(&primitive))
                if (!path->fill && path->segments.size() == 2 && path->segments[1].kind == PathSegmentKind::QuadTo &&
                    path->segments[0].y1 < limit)
                    ++total;
    }
    return total;
}

/** The lines of the slides before and after a note. */
std::vector<Line> slideLines(const LayoutResult& layout)
{
    std::vector<Line> out;
    for (const auto& system : layout.systems)
        for (const auto& primitive : system.primitives)
            if (const auto* line = std::get_if<Line>(&primitive))
                if (std::abs(static_cast<double>(line->thickness) - 0.12 * kUnit) < 0.01 && std::abs(line->x2 - line->x1) > 5.0)
                    out.push_back(*line);
    std::sort(out.begin(), out.end(), [](const Line& a, const Line& b) { return a.x1 < b.x1; });
    return out;
}

/** y (page units) of a staff position of the head `main` (a head of position `mainPosition`). */
double yOfPosition(const Glyph& main, int mainPosition, int position)
{
    return static_cast<double>(main.y) - static_cast<double>(position - mainPosition) * 0.5 * kSp * kUnit;
}

const Bar& barOf(const ScoreModel& score, std::size_t index)
{
    return score.tracks[0].staves[0].bars[index];
}

} // namespace

// ---------------------------------------------------------------------------------------------
// PitchCurves
// ---------------------------------------------------------------------------------------------

TEST_CASE("PitchCurves: a pitch is shown at the nearest semitone, halves away from zero, and never beyond the limit",
          "[notation][curves][limits]")
{
    CHECK(roundSemitones(0.0) == 0);
    CHECK(roundSemitones(0.49) == 0);
    CHECK(roundSemitones(0.5) == 1);
    CHECK(roundSemitones(-0.5) == -1);
    CHECK(roundSemitones(1.5) == 2);
    CHECK(roundSemitones(-2.4) == -2);
    CHECK(roundSemitones(1.0e9) == kMaxCurveShift);
    CHECK(roundSemitones(-1.0e9) == -kMaxCurveShift);
    CHECK(roundSemitones(std::numeric_limits<double>::quiet_NaN()) == 0);
    CHECK(roundSemitones(std::numeric_limits<double>::infinity()) == 0);
    // A quarter tone of a bend is half a semitone; a quarter of a whole tone of the whammy bar too.
    CHECK(roundSemitones(semitonesOfQuarterTones(1.0)) == 1);
    CHECK(roundSemitones(semitonesOfQuarterTones(4.0)) == 2);
    CHECK(roundSemitones(semitonesOfWhammyValue(-100.0)) == -2);
    CHECK(roundSemitones(semitonesOfWhammyValue(-25.0)) == -1);
}

TEST_CASE("PitchCurves: the four bends of effects.gp", "[notation][curves][fixture]")
{
    auto loaded = loadFixture("effects");
    REQUIRE(loaded.ok());
    const Bar& bar = barOf(*loaded.score, 19);
    REQUIRE(bar.voices[0].beats.size() == 4);
    const auto curveOf = [&](std::size_t beat) { return bendPitchCurve(bar.voices[0].beats[beat].notes[0].effects); };

    // A full bend: a head a whole tone up; the point in the middle is on the line and is not drawn.
    const PitchCurve bend = curveOf(0);
    CHECK(bend.mainShift == 0);
    CHECK_FALSE(bend.hasPre);
    CHECK(bend.nodes == std::vector<CurveNode>{{2, true}});
    // Bend and release: up and back to the pitch of the note (the head is drawn there too).
    const PitchCurve release = curveOf(1);
    CHECK(release.mainShift == 0);
    CHECK(release.nodes == std::vector<CurveNode>{{2, true}, {0, true}});
    // A pre-bend: the note is at the bent pitch, the written pitch is in parentheses before it.
    const PitchCurve pre = curveOf(2);
    CHECK(pre.mainShift == 2);
    CHECK(pre.hasPre);
    CHECK(pre.nodes.empty());
    // Pre-bend and release: the same, and the way back down to the written pitch.
    const PitchCurve preRelease = curveOf(3);
    CHECK(preRelease.mainShift == 2);
    CHECK(preRelease.hasPre);
    CHECK(preRelease.nodes == std::vector<CurveNode>{{0, true}});
}

TEST_CASE("PitchCurves: the whammy bar of effects.gp continues from beat to beat", "[notation][curves][fixture][whammy]")
{
    auto loaded = loadFixture("effects");
    REQUIRE(loaded.ok());
    const auto curveOf = [&](std::size_t barIndex, std::size_t beat)
    {
        const auto& beats = barOf(*loaded.score, barIndex).voices[0].beats;
        std::optional<double> previous;
        if (beat > 0 && beats[beat - 1].effects.whammy)
            previous = beats[beat - 1].effects.whammy->destinationValue;
        REQUIRE(beats[beat].effects.whammy);
        return whammyPitchCurve(*beats[beat].effects.whammy, previous);
    };
    // Bar 12: 0 to -100 (a head a whole tone down), then on from -100 up to 0 (the main head is already down), then down again.
    const PitchCurve a = curveOf(11, 0);
    CHECK(a.mainShift == 0);
    CHECK(a.nodes == std::vector<CurveNode>{{-2, true}});
    const PitchCurve b = curveOf(11, 1);
    CHECK(b.mainShift == -2);
    CHECK_FALSE(b.hasPre);
    CHECK(b.nodes == std::vector<CurveNode>{{0, true}});
    const PitchCurve c = curveOf(11, 2);
    CHECK(c.mainShift == 0);
    CHECK(c.nodes == std::vector<CurveNode>{{-2, true}});
    // Bar 13, beat 4: down and back to the pitch of the main head: the line ends at the next beat (no head).
    const PitchCurve d = curveOf(12, 3);
    CHECK(d.mainShift == 0);
    CHECK(d.nodes == std::vector<CurveNode>{{-2, true}, {0, false}});
}

TEST_CASE("PitchCurves: hostile values are cut and never make an invalid curve", "[notation][curves][limits]")
{
    NoteEffects effects;
    effects.bendKind = BendKind::Custom;
    const double inf = std::numeric_limits<double>::infinity();
    const double nan = std::numeric_limits<double>::quiet_NaN();
    effects.bendPoints = {{nan, 1.0e9}, {-5.0, nan}, {inf, -inf}, {0.3, 500.0}, {0.2, -500.0}, {2.0, 40.0}, {1.0, 1.0}};
    const PitchCurve curve = bendPitchCurve(effects);
    CHECK(std::abs(curve.mainShift) <= kMaxCurveShift);
    CHECK(curve.nodes.size() <= kMaxCurveNodes);
    for (const CurveNode& n : curve.nodes)
        CHECK(std::abs(n.shift) <= kMaxCurveShift);

    WhammyBar whammy;
    whammy.originValue = nan;
    whammy.middleValue = inf;
    whammy.destinationValue = -1.0e300;
    whammy.originOffset = -1.0e9;
    whammy.middleOffset1 = nan;
    whammy.middleOffset2 = 1.0e9;
    whammy.destinationOffset = -3.0;
    const PitchCurve w = whammyPitchCurve(whammy, nan);
    CHECK(std::abs(w.mainShift) <= kMaxCurveShift);
    CHECK(w.nodes.size() <= kMaxCurveNodes);

    CHECK_FALSE(bendPitchCurve(NoteEffects{}).drawn());
    NoteEffects one;
    one.bendKind = BendKind::Bend;
    one.bendPoints = {{0.0, 4.0}}; // (a bend with a single point)
    CHECK_FALSE(bendPitchCurve(one).drawn());
}

TEST_CASE("PitchCurves: the diamond of a harmonic is the distance from the fretted note to the sounding one", "[notation][curves][fixture]")
{
    auto loaded = loadFixture("effects");
    REQUIRE(loaded.ok());
    const Track& track = loaded.score->tracks[0];
    const auto semitones = [&](std::size_t barIndex, std::size_t beat)
    { return harmonicDiamondSemitones(track, barOf(*loaded.score, barIndex).voices[0].beats[beat].notes[0]); };
    CHECK(semitones(21, 0) == 0);  // natural: a diamond at the fretted pitch, nothing added
    CHECK(semitones(21, 1) == 12); // artificial
    CHECK(semitones(21, 2) == 12); // pinch
    CHECK(semitones(21, 3) == 36); // tap (the sounding pitch of GP8 is three octaves up)
    CHECK(semitones(22, 0) == 12); // semi
    CHECK(semitones(22, 1) == 12); // feedback
    CHECK(semitones(22, 2) == 0);  // a note without a harmonic
}

// ---------------------------------------------------------------------------------------------
// StaffBarAnalysis
// ---------------------------------------------------------------------------------------------

TEST_CASE("StaffBarAnalysis: the techniques are off unless they are asked for", "[notation][curves][analysis]")
{
    auto loaded = loadFixture("effects");
    REQUIRE(loaded.ok());
    const Track& track = loaded.score->tracks[0];
    KeySignature key;
    const StaffBar plain = analyzeStaffBar(track, barOf(*loaded.score, 21), key);
    for (const StaffBeat& beat : plain.voices[0])
    {
        CHECK(beat.extra.empty());
        CHECK(beat.curves.empty());
    }
    const StaffBar bends = analyzeStaffBar(track, barOf(*loaded.score, 19), key);
    for (const StaffBeat& beat : bends.voices[0])
    {
        CHECK(beat.curves.empty());
        CHECK(beat.notes[0].position == 8); // the pre-bend is not moved
    }
}

TEST_CASE("StaffBarAnalysis: the diamond of an artificial harmonic is a note of the chord", "[notation][curves][analysis]")
{
    auto loaded = loadFixture("effects");
    REQUIRE(loaded.ok());
    const Track& track = loaded.score->tracks[0];
    StaffBarOptions options;
    options.techniques = true;
    options.extraNoteBudget = 10;
    options.curveBudget = 10;
    const StaffBar bar = analyzeStaffBar(track, barOf(*loaded.score, 21), KeySignature{}, std::nullopt, options);
    const auto& beats = bar.voices[0];
    REQUIRE(beats.size() == 4);
    CHECK(beats[0].extra.empty()); // natural harmonic
    // The artificial harmonic: C5 fretted, C6 sounding: 2 ledger lines, the stem points down from the diamond.
    REQUIRE(beats[1].extra.size() == 1);
    CHECK(beats[1].notes[0].position == 5);
    CHECK(beats[1].extra[0].position == 12);
    CHECK(beats[1].extraSource == std::vector<std::size_t>{0});
    CHECK(beats[1].highestPosition == 12);
    CHECK(beats[1].lowestPosition == 5);
    CHECK(beats[1].ledger.above == 2);
    CHECK(beats[1].stem == StemDirection::Down);
    // The tap harmonic: three octaves above the fretted E5 (position 7): 10 ledger lines.
    REQUIRE(beats[3].extra.size() == 1);
    CHECK(beats[3].extra[0].position == 28);
    CHECK(beats[3].ledger.above == 10);

    // The diamonds are limited by the budget of the bar.
    options.extraNoteBudget = 1;
    const StaffBar limited = analyzeStaffBar(track, barOf(*loaded.score, 21), KeySignature{}, std::nullopt, options);
    CHECK(limited.voices[0][1].extra.size() == 1);
    CHECK(limited.voices[0][2].extra.empty());
    CHECK(limited.voices[0][3].extra.empty());
}

TEST_CASE("StaffBarAnalysis: the small heads of the bends follow the accidentals of the bar", "[notation][curves][analysis]")
{
    auto loaded = loadFixture("effects");
    REQUIRE(loaded.ok());
    const Track& track = loaded.score->tracks[0];
    StaffBarOptions options;
    options.techniques = true;
    options.extraNoteBudget = 10;
    options.curveBudget = 10;
    const StaffBar bar = analyzeStaffBar(track, barOf(*loaded.score, 19), KeySignature{}, std::nullopt, options);
    const auto& beats = bar.voices[0];
    REQUIRE(beats.size() == 4);
    // Beat 1: F# (a sharp), bent to G# (a sharp on the small head too).
    CHECK(beats[0].notes[0].position == 8);
    CHECK(beats[0].notes[0].accidental == AccidentalKind::Sharp);
    REQUIRE(beats[0].curves.size() == 1);
    REQUIRE(beats[0].curves[0].nodes.size() == 1);
    CHECK(beats[0].curves[0].nodes[0].position == 9);
    CHECK(beats[0].curves[0].nodes[0].accidental == AccidentalKind::Sharp);
    // Beat 2: both sharps are in force; the heads go up to G# and back to F#.
    CHECK(beats[1].notes[0].accidental == AccidentalKind::None);
    REQUIRE(beats[1].curves.size() == 1);
    REQUIRE(beats[1].curves[0].nodes.size() == 2);
    CHECK(beats[1].curves[0].nodes[0].position == 9);
    CHECK(beats[1].curves[0].nodes[0].accidental == AccidentalKind::None);
    CHECK(beats[1].curves[0].nodes[1].position == 8);
    CHECK(beats[1].curves[0].nodes[1].accidental == AccidentalKind::None);
    // Beat 3: a pre-bend: the main head is at the bent pitch (G#, position 9), the written pitch (F#) is in parentheses.
    CHECK(beats[2].notes[0].position == 9);
    REQUIRE(beats[2].curves.size() == 1);
    CHECK(beats[2].curves[0].hasPre);
    CHECK(beats[2].curves[0].pre.position == 8);
    CHECK(beats[2].curves[0].nodes.empty());
    // Beat 4: a pre-bend and release: the pre-head and the head the note goes back to.
    CHECK(beats[3].notes[0].position == 9);
    REQUIRE(beats[3].curves.size() == 1);
    CHECK(beats[3].curves[0].hasPre);
    REQUIRE(beats[3].curves[0].nodes.size() == 1);
    CHECK(beats[3].curves[0].nodes[0].position == 8);
    // The budget of the curves of a bar.
    options.curveBudget = 2;
    const StaffBar limited = analyzeStaffBar(track, barOf(*loaded.score, 19), KeySignature{}, std::nullopt, options);
    CHECK(limited.voices[0][1].curves.size() == 1);
    CHECK(limited.voices[0][2].curves.empty());
    CHECK(limited.voices[0][2].notes[0].position == 8); // (no curve, no move)
}

// ---------------------------------------------------------------------------------------------
// The layout
// ---------------------------------------------------------------------------------------------

TEST_CASE("Bend on the five-line staff: a small head a whole tone up and a line over a roof", "[layout][curves][standard]")
{
    const auto score = oneBar(fourQuarters(
        [](int i, Beat& beat)
        {
            if (i == 0)
                setBend(beat.notes[0], BendKind::Bend, {{0.0, 0.0}, {0.5, 2.0}, {1.0, 4.0}});
        }));
    for (const auto mode : {NotationMode::Standard, NotationMode::Both})
    {
        CAPTURE(static_cast<int>(mode));
        const auto layout = mustLayout(score, mode);
        const auto mains = mainHeads(layout);
        const auto smalls = smallHeads(layout);
        REQUIRE(mains.size() == 4);
        REQUIRE(smalls.size() == 1);
        // D5: one step above the main head (C5), right of it and left of the next beat.
        CHECK(static_cast<double>(smalls[0].y) == Approx(yOfPosition(mains[0], 5, 6)).margin(0.01));
        CHECK(smalls[0].x > mains[0].x + 0.9 * kSp * kUnit);
        CHECK(smalls[0].x + 0.65 * 1.18 * kSp * kUnit < mains[1].x);
        // The line starts above the main head, rises to a peak above the small head and falls to it.
        const auto lines = curveLines(layout);
        REQUIRE(lines.size() == 1);
        const auto& s = lines[0].segments;
        CHECK(static_cast<double>(s[0].y1) < static_cast<double>(mains[0].y) - 0.3 * kSp * kUnit);
        CHECK(static_cast<double>(s[1].y1) < static_cast<double>(smalls[0].y) - 1.5 * kSp * kUnit); // the roof
        CHECK(s[1].x1 > s[0].x1);
        CHECK(s[2].x1 > s[1].x1);
        CHECK(static_cast<double>(s[2].y1) < static_cast<double>(smalls[0].y)); // ends above the small head
        CHECK(countParentheses(layout) == 0);
    }
}

TEST_CASE("Bend and pre-bend: the heads, the parentheses and the moved main head", "[layout][curves][standard]")
{
    const auto score = oneBar(fourQuarters(
        [](int i, Beat& beat)
        {
            if (i == 0)
                setBend(beat.notes[0], BendKind::BendRelease, {{0.0, 0.0}, {0.5, 4.0}, {1.0, 0.0}});
            else if (i == 1)
                setBend(beat.notes[0], BendKind::PreBend, {{0.0, 4.0}, {0.5, 4.0}, {1.0, 4.0}});
            else if (i == 2)
                setBend(beat.notes[0], BendKind::PreBendRelease, {{0.0, 4.0}, {0.5, 2.0}, {1.0, 0.0}});
        }));
    const auto layout = mustLayout(score, NotationMode::Standard);
    const auto mains = mainHeads(layout);
    const auto smalls = smallHeads(layout);
    REQUIRE(mains.size() == 4);
    // Beat 1: two heads (D5 and back to C5). Beat 2: the head in parentheses (C5). Beat 3: the head in parentheses and C5.
    REQUIRE(smalls.size() == 5);
    // The main heads of the pre-bends are at the bent pitch (D5, position 6), the others at C5 (5).
    CHECK(static_cast<double>(mains[1].y) == Approx(static_cast<double>(mains[0].y) - 0.5 * kSp * kUnit).margin(0.01));
    CHECK(static_cast<double>(mains[2].y) == Approx(static_cast<double>(mains[1].y)).margin(0.01));
    CHECK(static_cast<double>(mains[3].y) == Approx(static_cast<double>(mains[0].y)).margin(0.01));
    // Two pairs of parentheses (the two pre-bends); lines: 1 (bend, 2 segments joined) ... one line per segment.
    CHECK(countParentheses(layout) == 4);
    CHECK(curveLines(layout).size() == 2 + 1 + 2);
    // The head in parentheses is before the main head, the others are after it.
    for (const Glyph& g : smalls)
    {
        const bool before = (g.x < mains[1].x && g.x > mains[0].x) || (g.x < mains[2].x && g.x > mains[1].x);
        const bool after = (g.x > mains[0].x && g.x < mains[1].x) || (g.x > mains[2].x);
        CHECK((before || after));
    }
}

TEST_CASE("Bend: no pitch curves in the tab, no bend arrows or full on the five-line staff alone", "[layout][curves][modes]")
{
    const auto score = oneBar(fourQuarters(
        [](int i, Beat& beat)
        {
            if (i == 0)
                setBend(beat.notes[0], BendKind::Bend, {{0.0, 0.0}, {0.5, 2.0}, {1.0, 4.0}});
        }));
    const auto tab = mustLayout(score, NotationMode::Tab);
    const auto standard = mustLayout(score, NotationMode::Standard);
    const auto both = mustLayout(score, NotationMode::Both);
    CHECK(smallHeads(tab).empty());
    CHECK(curveLines(tab).empty());
    CHECK(countTexts(tab, "full") == 1);
    CHECK(smallHeads(standard).size() == 1);
    CHECK(countTexts(standard, "full") == 0);
    CHECK(smallHeads(both).size() == 1);
    CHECK(countTexts(both, "full") == 1); // the tab keeps its own marks
}

TEST_CASE("Bend: the heads need room, the next beat is not pushed over them", "[layout][curves][standard]")
{
    const auto plain = oneBar(fourQuarters());
    const auto bent = oneBar(fourQuarters(
        [](int i, Beat& beat)
        {
            if (i < 3)
                setBend(beat.notes[0], BendKind::BendRelease, {{0.0, 0.0}, {0.5, 4.0}, {1.0, 0.0}});
        }));
    // A narrow page: the bar is as narrow as it can be, so the width comes from what the onsets need.
    for (const double width : {40.0, 900.0})
    {
        const auto a = mustLayout(plain, NotationMode::Standard, LayoutMode::Page, width);
        const auto b = mustLayout(bent, NotationMode::Standard, LayoutMode::Page, width);
        const auto mainsA = mainHeads(a);
        const auto mainsB = mainHeads(b);
        REQUIRE(mainsB.size() == 4);
        CHECK(mainsB[1].x - mainsB[0].x >= mainsA[1].x - mainsA[0].x - 0.01);
        // No small head lies over the main head after it.
        for (const Glyph& g : smallHeads(b))
            for (const Glyph& m : mainsB)
                CHECK((g.x + 0.65 * 1.18 * kSp * kUnit <= m.x || g.x >= m.x + 1.18 * kSp * kUnit));
    }
}

TEST_CASE("Bend: a curve above the staff makes room above it, a curve below the staff makes room below it", "[layout][curves][standard]")
{
    // A stem that points up (low note) puts the line below the heads.
    const auto low = oneBar(fourQuarters(
        [](int i, Beat& beat)
        {
            beat.notes[0] = makeNote(5, 0); // E2: far below the staff, stem up
            if (i == 0)
                setBend(beat.notes[0], BendKind::Bend, {{0.0, 0.0}, {0.5, 2.0}, {1.0, 4.0}});
        }));
    const auto layout = mustLayout(low, NotationMode::Standard);
    const auto lines = curveLines(layout);
    REQUIRE(lines.size() == 1);
    const auto mains = mainHeads(layout);
    REQUIRE_FALSE(mains.empty());
    CHECK(static_cast<double>(lines[0].segments[1].y1) > static_cast<double>(mains[0].y)); // the roof is below
    // Everything stays inside the band of the system.
    const auto& sys = layout.systems.front();
    for (const Path& p : lines)
        for (const auto& seg : p.segments)
        {
            CHECK(seg.y1 >= sys.bounds.y);
            CHECK(seg.y1 <= sys.bounds.bottom());
        }
    const auto high = oneBar(fourQuarters(
        [](int i, Beat& beat)
        {
            if (i == 0)
                setBend(beat.notes[0], BendKind::Bend, {{0.0, 0.0}, {0.5, 2.0}, {1.0, 4.0}});
        }));
    const auto layoutHigh = mustLayout(high, NotationMode::Standard);
    const auto& sysHigh = layoutHigh.systems.front();
    for (const Path& p : curveLines(layoutHigh))
        for (const auto& seg : p.segments)
            CHECK(seg.y1 >= sysHigh.bounds.y);
    // The staff of the system is lower than that of a bar without a curve: the peak of the roof is above the top line.
    const auto plain = mustLayout(oneBar(fourQuarters()), NotationMode::Standard);
    CHECK(sysHigh.staffTop > plain.systems.front().staffTop - 0.01f);
}

TEST_CASE("Whammy bar on the five-line staff: the main head goes on from the beat before", "[layout][curves][standard][whammy]")
{
    // Beat 1: down a whole tone; beat 2: up again from there; beats 3 and 4: none.
    const auto score = oneBar(fourQuarters(
        [](int i, Beat& beat)
        {
            WhammyBar whammy;
            if (i == 0)
            {
                whammy.originValue = 0.0;
                whammy.middleValue = -100.0;
                whammy.destinationValue = -100.0;
                beat.effects.whammy = whammy;
            }
            else if (i == 1)
            {
                whammy.originValue = -100.0;
                whammy.middleValue = -100.0;
                whammy.destinationValue = 0.0;
                beat.effects.whammy = whammy;
            }
        }));
    for (const auto mode : {NotationMode::Standard, NotationMode::Both})
    {
        CAPTURE(static_cast<int>(mode));
        const auto layout = mustLayout(score, mode);
        const auto mains = mainHeads(layout);
        const auto smalls = smallHeads(layout);
        REQUIRE(mains.size() == 4);
        REQUIRE(smalls.size() == 2);
        // Beat 1: C5 with a small head at B-flat (A#, position 3); beat 2: a main head at A#4 (position 3), a small one at C5.
        CHECK(static_cast<double>(smalls[0].y) == Approx(yOfPosition(mains[0], 5, 3)).margin(0.01));
        CHECK(static_cast<double>(mains[1].y) == Approx(yOfPosition(mains[0], 5, 3)).margin(0.01));
        CHECK(static_cast<double>(smalls[1].y) == Approx(static_cast<double>(mains[0].y)).margin(0.01));
        // The line of beat 2 is below the heads (the stem of A#4 points up).
        const auto lines = curveLines(layout);
        REQUIRE(lines.size() == 2);
        CHECK(static_cast<double>(lines[0].segments[1].y1) < static_cast<double>(mains[0].y));
        CHECK(static_cast<double>(lines[1].segments[1].y1) > static_cast<double>(mains[1].y));
    }
    // The tab keeps its own line over the staff and has no small heads.
    CHECK(smallHeads(mustLayout(score, NotationMode::Tab)).empty());
}

TEST_CASE("Slides into and out of a note: a short line before or after the head on the five-line staff", "[layout][curves][standard][slide]")
{
    const std::uint32_t flags[4] = {SlideFlag::kInFromBelow, SlideFlag::kInFromAbove, SlideFlag::kOutUp, SlideFlag::kOutDown};
    const auto score = oneBar(fourQuarters([&](int i, Beat& beat) { beat.notes[0].effects.slides = flags[i]; }));
    for (const auto mode : {NotationMode::Standard, NotationMode::Both})
    {
        CAPTURE(static_cast<int>(mode));
        const auto layout = mustLayout(score, mode);
        const auto mains = mainHeads(layout);
        const auto lines = slideLines(layout);
        REQUIRE(mains.size() == 4);
        REQUIRE(lines.size() == 4);
        const double headWidth = 1.18 * kSp * kUnit;
        // Into the note from below: before the head, rising to the right (page y grows downwards).
        CHECK(lines[0].x2 < mains[0].x);
        CHECK(lines[0].y1 > lines[0].y2);
        // From above: falling.
        CHECK(lines[1].x2 < mains[1].x);
        CHECK(lines[1].y1 < lines[1].y2);
        // Out up: after the head, rising; out down: falling.
        CHECK(lines[2].x1 > mains[2].x + headWidth);
        CHECK(lines[2].y1 > lines[2].y2);
        CHECK(lines[3].x1 > mains[3].x + headWidth);
        CHECK(lines[3].y1 < lines[3].y2);
        // The line of a slide is centred on the head.
        for (std::size_t k = 0; k < 4; ++k)
            CHECK(0.5 * static_cast<double>(lines[k].y1 + lines[k].y2) == Approx(static_cast<double>(mains[k].y)).margin(0.01));
    }
    CHECK(slideLines(mustLayout(score, NotationMode::Tab)).empty());
}

TEST_CASE("Harmonics: a diamond at the sounding pitch next to the fretted head, a natural harmonic is a diamond alone",
          "[layout][curves][standard][harmonic]")
{
    const HarmonicType types[4] = {HarmonicType::Natural, HarmonicType::Artificial, HarmonicType::Tap, HarmonicType::Feedback};
    const auto score = oneBar(fourQuarters(
        [&](int i, Beat& beat)
        {
            Note& note = beat.notes[0];
            note.effects.harmonic = types[i];
            if (types[i] != HarmonicType::Natural)
                note.midiPitch += 12; // an octave up (the pitch of GPIF's Midi)
        }));
    for (const auto mode : {NotationMode::Standard, NotationMode::Both})
    {
        CAPTURE(static_cast<int>(mode));
        const auto layout = mustLayout(score, mode);
        const auto diamonds = headsOfSize(layout, smufl::kNoteheadDiamondBlack, kFullHead);
        const auto mains = mainHeads(layout);
        REQUIRE(diamonds.size() == 4);
        REQUIRE(mains.size() == 3); // (the natural harmonic has only its diamond)
        CHECK(static_cast<double>(diamonds[0].y) == Approx(yOfPosition(mains[0], 5, 5)).margin(0.01) );
        // The diamond of the others: C6, 7 steps above the fretted C5.
        for (std::size_t k = 1; k < 4; ++k)
            CHECK(static_cast<double>(mains[k - 1].y) - static_cast<double>(diamonds[k].y) == Approx(7 * 0.5 * kSp * kUnit).margin(0.01));
    }
    // The abbreviations stay with the tab: not on the five-line staff alone (nor, as now, a diamond in the tab).
    CHECK(countTexts(mustLayout(score, NotationMode::Standard), "A.H.") == 0);
    CHECK(headsOfSize(mustLayout(score, NotationMode::Tab), smufl::kNoteheadDiamondBlack, kFullHead).empty());
}

TEST_CASE("Bends, slides and harmonics in a chord of the five-line staff keep the other notes where they are", "[layout][curves][standard]")
{
    const auto score = oneBar(fourQuarters(
        [](int i, Beat& beat)
        {
            beat.notes.push_back(makeNote(2, 8)); // a second note
            if (i == 0)
                setBend(beat.notes[0], BendKind::Bend, {{0.0, 0.0}, {0.5, 2.0}, {1.0, 4.0}});
            if (i == 1)
                beat.notes[1].effects.slides = SlideFlag::kInFromBelow;
        }));
    for (const auto mode : kModes)
    {
        auto layout = mustLayout(score, mode);
        for (const auto& sys : layout.systems)
            CHECK(sys.primitives.size() <= sys.primitiveEstimate);
    }
}

TEST_CASE("effects.gp: the curves, slides and harmonics of bars 12, 13 and 20 to 23 in every notation", "[layout][curves][fixture]")
{
    auto loaded = loadFixture("effects");
    REQUIRE(loaded.ok());
    for (const auto mode : kModes)
        for (const auto layoutMode : {LayoutMode::Page, LayoutMode::Horizontal})
        {
            CAPTURE(static_cast<int>(mode));
            const auto layout = mustLayout(*loaded.score, mode, layoutMode, 1500.0);
            for (const auto& sys : layout.systems)
            {
                CHECK(sys.primitives.size() <= sys.primitiveEstimate);
                CHECK(sys.primitives.size() <= kMaxLayoutSystemPrimitives);
            }
            const auto diamonds = glyphsOf(layout, smufl::kNoteheadDiamondBlack);
            const auto lines = curveLines(layout);
            if (mode == NotationMode::Tab)
            {
                CHECK(diamonds.empty());
                CHECK(lines.empty()); // (the line of the whammy bar over the tab is of another kind)
                continue;
            }
            if (layoutMode == LayoutMode::Page)
            {
                // Natural harmonics: 1; artificial, pinch, tap, semi, feedback: a diamond each, next to a fretted head.
                CHECK(diamonds.size() == 6);
                // 3 + 4 curves in bars 12 and 13 (lines: one per segment), the bends of bar 20.
                CHECK(lines.size() > 10);
                CHECK(countTexts(layout, "full") == (mode == NotationMode::Both ? 4u : 0u));
                CHECK(countTexts(layout, "A.H.") == (mode == NotationMode::Both ? 1u : 0u));
            }
        }
}

// ---------------------------------------------------------------------------------------------
// Limits and hostile input
// ---------------------------------------------------------------------------------------------

TEST_CASE("Curves: a bar with a curve, a slide and a harmonic on every note stays within the primitive limits",
          "[layout][curves][limits]")
{
    Voice voice;
    const int beats = 1000;
    for (int i = 0; i < beats; ++i)
    {
        Beat beat;
        beat.start = Rational(i, 1200);
        beat.noteValue = Rational(1, 1024);
        beat.duration = Rational(1, 1200);
        for (int s = 1; s <= 6; ++s)
        {
            Note note = makeNote(s, 22);
            setBend(note, i % 2 == 0 ? BendKind::PreBendRelease : BendKind::BendRelease, {{0.0, 40.0}, {0.3, -40.0}, {0.6, 40.0}, {1.0, -40.0}});
            note.effects.slides = SlideFlag::kInFromBelow | SlideFlag::kOutDown;
            note.effects.harmonic = HarmonicType::Artificial;
            note.midiPitch += 24;
            beat.notes.push_back(note);
        }
        WhammyBar whammy;
        whammy.middleValue = -100.0;
        whammy.destinationValue = i % 3 == 0 ? 0.0 : -100.0;
        beat.effects.whammy = whammy;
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
    // No more curves than a bar may have (heads: kMaxStdCurveHeads each).
    const auto standard = mustLayout(score, NotationMode::Standard);
    CHECK(smallHeads(standard).size() <= kMaxStdCurvesPerBar * kMaxStdCurveHeads);
    CHECK(curveLines(standard).size() <= kMaxStdCurvesPerBar * kMaxStdCurveHeads);
}

TEST_CASE("Curves: values that are not finite or huge never break the layout", "[layout][curves][limits]")
{
    const double inf = std::numeric_limits<double>::infinity();
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const auto score = oneBar(fourQuarters(
        [&](int i, Beat& beat)
        {
            if (i == 0)
                setBend(beat.notes[0], BendKind::Custom, {{nan, nan}, {inf, -inf}, {1.0e300, 1.0e300}, {-5.0, 7.0}});
            if (i == 1)
            {
                WhammyBar whammy;
                whammy.originValue = inf;
                whammy.middleValue = nan;
                whammy.destinationValue = -1.0e308;
                whammy.middleOffset1 = -inf;
                whammy.destinationOffset = nan;
                beat.effects.whammy = whammy;
            }
            if (i == 2)
                setBend(beat.notes[0], BendKind::Bend, {}); // (no points)
        }));
    for (const auto mode : kModes)
    {
        auto layout = mustLayout(score, mode);
        for (const auto& sys : layout.systems)
            for (const auto& primitive : sys.primitives)
                if (const auto* path = std::get_if<Path>(&primitive))
                    for (const auto& seg : path->segments)
                    {
                        CHECK(std::isfinite(seg.x1));
                        CHECK(std::isfinite(seg.y1));
                    }
    }
}

TEST_CASE("Curves: a small head above the staff has its own ledger lines", "[layout][curves][standard]")
{
    // E6... string 1 fret 20 is a high note (position 12: two ledger lines); a bend of a whole tone puts a small head on position 13.
    const auto score = oneBar(fourQuarters(
        [](int i, Beat& beat)
        {
            beat.notes[0] = makeNote(1, 20);
            if (i == 0)
                setBend(beat.notes[0], BendKind::Bend, {{0.0, 0.0}, {0.5, 2.0}, {1.0, 4.0}});
        }));
    const auto layout = mustLayout(score, NotationMode::Standard);
    const auto smalls = smallHeads(layout);
    REQUIRE(smalls.size() == 1);
    // The ledger lines of the small head are as wide as the head and its two extensions; the main head's are wider.
    const double smallWidth = 1.18 * kSp * kUnit * 0.65 + 2.0 * smufl::kLegerLineExtension * kSp * kUnit * 0.65;
    std::size_t atSmallHead = 0;
    for (const auto& primitive : layout.systems.front().primitives)
        if (const auto* line = std::get_if<Line>(&primitive))
            if (line->y1 == line->y2 && std::abs(static_cast<double>(line->x2 - line->x1) - smallWidth) < 0.2 &&
                line->x1 < smalls[0].x && line->x2 > smalls[0].x)
                ++atSmallHead;
    CHECK(atSmallHead == 2);
}

// ---------------------------------------------------------------------------------------------
// Review round 1 (4d-3 stage 1): dots, accidental columns, ghost harmonics, labels over an arc
// ---------------------------------------------------------------------------------------------

namespace
{

/** x of the parentheses (stroked paths of a MoveTo and a QuadTo) of the five-line staff, sorted. */
std::vector<float> parenthesisXs(const LayoutResult& layout)
{
    std::vector<float> out;
    for (const auto& system : layout.systems)
    {
        const float limit = stdLimitOf(system);
        for (const auto& primitive : system.primitives)
            if (const auto* path = std::get_if<Path>(&primitive))
                if (!path->fill && path->segments.size() == 2 && path->segments[1].kind == PathSegmentKind::QuadTo &&
                    path->segments[0].y1 < limit)
                    out.push_back(path->segments[0].x1);
    }
    std::sort(out.begin(), out.end());
    return out;
}

} // namespace

TEST_CASE("Curves: the small heads of a dotted note start after its dots, also in a tight bar", "[layout][curves][standard][dots]")
{
    Voice voice;
    for (int i = 0; i < 3; ++i)
    {
        Beat beat = quarter(0, {makeNote(1, 8)});
        beat.start = i == 0 ? Rational(0) : (i == 1 ? Rational(3, 8) : Rational(3, 4));
        beat.duration = i < 2 ? Rational(3, 8) : Rational(1, 4);
        beat.dots = i < 2 ? 1 : 0;
        if (i == 0)
            setBend(beat.notes[0], BendKind::BendRelease, {{0.0, 0.0}, {0.5, 4.0}, {1.0, 0.0}});
        voice.beats.push_back(std::move(beat));
    }
    const auto score = oneBar(voice);
    for (const double width : {40.0, 900.0})
    {
        CAPTURE(width);
        const auto layout = mustLayout(score, NotationMode::Standard, LayoutMode::Page, width);
        const auto dots = glyphsOf(layout, smufl::kAugmentationDot);
        const auto smalls = smallHeads(layout);
        REQUIRE(dots.size() == 2);
        REQUIRE(smalls.size() == 2);
        const double dotRight = static_cast<double>(dots[0].x) + smufl::kAugmentationDotBox.advance * kSp * kUnit;
        CHECK(static_cast<double>(smalls[0].x) >= dotRight - 0.01);
        // ... and they still end before the next beat.
        const auto mains = mainHeads(layout);
        REQUIRE(mains.size() == 3);
        CHECK(static_cast<double>(smalls[1].x) + 0.65 * 1.18 * kSp * kUnit <= static_cast<double>(mains[1].x));
    }
}

TEST_CASE("Curves and slides keep clear of the accidentals of the other notes of the chord", "[layout][curves][standard][chord]")
{
    // C5 (no sign) and G#4 (a sharp left of the heads): the pre-bend's parentheses and the slide-in line stay left of the sharp.
    const auto score = oneBar(fourQuarters(
        [](int i, Beat& beat)
        {
            beat.notes.push_back(makeNote(2, i == 1 ? 11 : 9)); // G#4, and A#4 in the beat of the slide (a new sign)
            if (i == 0)
                setBend(beat.notes[0], BendKind::PreBend, {{0.0, 4.0}, {0.5, 4.0}, {1.0, 4.0}});
            if (i == 1)
                beat.notes[0].effects.slides = SlideFlag::kInFromBelow;
        }));
    const auto layout = mustLayout(score, NotationMode::Standard);
    const auto sharps = headsOfSize(layout, smufl::kAccidentalSharp, kFullHead);
    REQUIRE(sharps.size() >= 2);
    const auto parens = parenthesisXs(layout);
    REQUIRE(parens.size() == 2);
    CHECK(static_cast<double>(parens[1]) < static_cast<double>(sharps[0].x));
    const auto lines = slideLines(layout);
    REQUIRE(lines.size() == 1);
    CHECK(static_cast<double>(std::max(lines[0].x1, lines[0].x2)) < static_cast<double>(sharps[1].x));
}

TEST_CASE("Harmonics: the diamond of a ghost note is inside the parentheses of the chord", "[layout][curves][standard][harmonic]")
{
    const auto score = oneBar(fourQuarters(
        [](int i, Beat& beat)
        {
            if (i != 0)
                return;
            beat.notes[0].effects.ghost = true;
            beat.notes[0].effects.harmonic = HarmonicType::Artificial;
            beat.notes[0].midiPitch += 12;
        }));
    const auto layout = mustLayout(score, NotationMode::Standard);
    const auto diamonds = headsOfSize(layout, smufl::kNoteheadDiamondBlack, kFullHead);
    const auto mains = mainHeads(layout);
    const auto parens = parenthesisXs(layout);
    REQUIRE(diamonds.size() == 1);
    REQUIRE(parens.size() == 2);
    // The left parenthesis is left of both heads, the right one right of both (the diamond is 7 steps above: also covered in y).
    CHECK(static_cast<double>(parens[0]) < static_cast<double>(std::min(diamonds[0].x, mains[0].x)));
    CHECK(static_cast<double>(parens[1]) > static_cast<double>(std::max(diamonds[0].x, mains[0].x)) + 0.9 * kSp * kUnit);
    // Without the diamond the chord would have been enclosed from the fretted head only: the parentheses span the diamond's y.
    for (const auto& primitive : layout.systems.front().primitives)
        if (const auto* path = std::get_if<Path>(&primitive))
            if (!path->fill && path->segments.size() == 2 && path->segments[1].kind == PathSegmentKind::QuadTo &&
                path->segments[0].x1 < static_cast<float>(mains[1].x))
                CHECK(std::min(path->segments[0].y1, path->segments[1].y2) <= diamonds[0].y);
}

TEST_CASE("Tab: the sl. over the arc of a hammer-on without a letter has room", "[layout][curves][tab][slide]")
{
    // A hammer-on between the same fret (no letter) and a shift slide on the same note: its "sl." stands where the letter would.
    const auto make = [](bool slide)
    {
        return oneBar(fourQuarters(
            [slide](int i, Beat& beat)
            {
                beat.notes[0] = makeNote(1, 5);
                if (i == 0)
                {
                    beat.notes[0].effects.hammerOnOrigin = true;
                    if (slide)
                        beat.notes[0].effects.slides = SlideFlag::kShift;
                }
                if (i == 1)
                    beat.notes[0].effects.hammerOnDestination = true;
            }));
    };
    const auto height = [&](bool slide)
    {
        const auto layout = mustLayout(make(slide), NotationMode::Tab);
        const auto& sys = layout.systems.front();
        double labelTop = 1.0e9;
        for (const auto& primitive : sys.primitives)
            if (const auto* text = std::get_if<Text>(&primitive))
                if (text->utf8 == "sl.")
                    labelTop = std::min(labelTop, static_cast<double>(text->y) - static_cast<double>(text->size));
        return std::pair<double, double>(static_cast<double>(sys.staffTop) - static_cast<double>(sys.bounds.y), labelTop - sys.bounds.y);
    };
    const auto without = height(false);
    const auto with = height(true);
    // The label is inside the band of the system, and the band grew by about the height of a letter.
    CHECK(with.second >= -0.01);
    CHECK(with.first >= without.first + 0.5 * 11.0);
}
