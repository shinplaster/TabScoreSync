// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// Phase 4b: the five-line staff of the layout (NotationMode::Standard).

#include "TestSupport.h"

#include "core/layout/BarHitTest.h"
#include "core/layout/CursorMapping.h"
#include "core/layout/FontMetrics.h"
#include "core/layout/LayoutDump.h"
#include "core/layout/LayoutEngine.h"
#include "core/layout/SmuflMetrics.h"
#include "core/layout/StandardStaff.h"
#include "core/layout/StandardStaffInternal.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cmath>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <variant>

using namespace tss::test;
using Catch::Approx;

namespace
{

const FontMetrics kMetrics = FontMetrics::nominal();
constexpr double kUnit = 11.0; // the default staff spacing at zoom 1: page units per u
constexpr double kSpPx = kStdSpace * kUnit;

LayoutSettings standardSettings(double width = 900.0, double zoom = 1.0)
{
    LayoutSettings settings;
    settings.notation = NotationMode::Standard;
    settings.availableWidth = width;
    settings.zoom = zoom;
    return settings;
}

LayoutResult mustLayout(const ScoreModel& score, const LayoutSettings& settings)
{
    auto result = layoutScore(score, settings, kMetrics);
    REQUIRE(result.has_value());
    return std::move(*result);
}

constexpr int C = 0, D = 1, E = 2, F = 3, G = 4, A = 5, B = 6;

Note pitched(int step, int alter, int octave, TieState tie = TieState::None)
{
    Note n;
    n.string = 1;
    n.fret = 0;
    n.midiPitch = 60;
    n.writtenPitch = SpelledPitch{step, alter, octave};
    n.tie = tie;
    return n;
}

Beat beatOf(Rational start, Rational value, std::vector<Note> notes, int dots = 0)
{
    Beat beat;
    beat.start = start;
    beat.noteValue = value;
    beat.duration = value;
    if (dots > 0)
        beat.duration = value * Rational((std::int64_t{1} << (dots + 1)) - 1, std::int64_t{1} << dots);
    beat.dots = dots;
    beat.isRest = notes.empty();
    beat.notes = std::move(notes);
    return beat;
}

Rational quarters(int n)
{
    return Rational(n, 4);
}

Track guitarTrack()
{
    Track track;
    track.name = "Guitar";
    track.instrument = InstrumentKind::Guitar;
    track.tuningMidi = {64, 59, 55, 50, 45, 40};
    track.transposeOctave = -1;
    track.staves.emplace_back();
    return track;
}

struct ScoreBuilder
{
    ScoreModel score;

    ScoreBuilder()
    {
        score.tracks.push_back(guitarTrack());
    }

    /** Adds a bar with the voices; the master bar takes the given key. */
    ScoreBuilder& bar(std::vector<std::vector<Beat>> voices, KeySignature key = {}, Clef clef = Clef::G2, int num = 4, int den = 4)
    {
        MasterBar master;
        master.keySig = key;
        master.timeSig.numerator = num;
        master.timeSig.denominator = den;
        score.masterBars.push_back(master);
        Bar b;
        b.clef = clef;
        for (auto& v : voices)
        {
            Voice voice;
            voice.beats = std::move(v);
            b.voices.push_back(std::move(voice));
        }
        score.tracks[0].staves[0].bars.push_back(std::move(b));
        return *this;
    }
};

std::vector<Beat> quarterRun(std::vector<Note> notes)
{
    std::vector<Beat> beats;
    int i = 0;
    for (auto& n : notes)
        beats.push_back(beatOf(quarters(i++), Rational(1, 4), {std::move(n)}));
    return beats;
}

template<typename T> std::vector<T> collect(const LayoutResult& layout)
{
    std::vector<T> out;
    for (const auto& system : layout.systems)
        for (const auto& primitive : system.primitives)
            if (const auto* p = std::get_if<T>(&primitive))
                out.push_back(*p);
    return out;
}

std::vector<Glyph> glyphsOf(const LayoutResult& layout, std::uint32_t codepoint)
{
    std::vector<Glyph> out;
    for (const auto& g : collect<Glyph>(layout))
        if (g.codepoint == codepoint)
            out.push_back(g);
    return out;
}

/** Page y of a staff position on the first system. */
float yOf(const LayoutResult& layout, int position)
{
    return layout.systems.front().staffTop + static_cast<float>((8 - position) * 0.5 * kSpPx);
}

std::vector<Line> horizontalLines(const LayoutResult& layout)
{
    std::vector<Line> out;
    for (const auto& line : collect<Line>(layout))
        if (line.y1 == line.y2)
            out.push_back(line);
    return out;
}

std::size_t countFillPaths(const LayoutResult& layout)
{
    std::size_t n = 0;
    for (const auto& path : collect<Path>(layout))
        if (path.fill)
            ++n;
    return n;
}

/** Measures one bar of a one-bar score the way the engine does (onsets = distinct starts). */
StdBar measureBar(const ScoreModel& score, std::size_t bar = 0)
{
    const Track& track = score.tracks[0];
    std::vector<Rational> starts{Rational(0)};
    for (const auto& voice : track.staves[0].bars[bar].voices)
        for (const auto& beat : voice.beats)
            if (beat.grace == GraceType::None && std::find(starts.begin(), starts.end(), beat.start) == starts.end())
                starts.push_back(beat.start);
    std::sort(starts.begin(), starts.end());
    std::vector<double> ppq;
    for (const auto& s : starts)
        ppq.push_back(s.toDouble() * 4.0);
    StdMeasureInput in;
    in.track = &track;
    in.bar = &track.staves[0].bars[bar];
    in.nextBar = bar + 1 < track.staves[0].bars.size() ? &track.staves[0].bars[bar + 1] : nullptr;
    in.master = &score.masterBars[bar];
    in.previousMaster = bar > 0 ? &score.masterBars[bar - 1] : nullptr;
    in.previousBar = bar > 0 ? &track.staves[0].bars[bar - 1] : nullptr;
    in.barDuration = score.masterBars[bar].duration();
    in.onsetStarts = starts;
    in.onsetPpq = ppq;
    return measureStdBar(in);
}

/** The vertical extent (page y, low..high) of what a primitive draws, as far as the drawing code can know it. */
std::pair<float, float> verticalInk(const Primitive& primitive)
{
    if (const auto* line = std::get_if<Line>(&primitive))
    {
        const float half = line->thickness * 0.5f;
        return {std::min(line->y1, line->y2) - half, std::max(line->y1, line->y2) + half};
    }
    if (const auto* glyph = std::get_if<Glyph>(&primitive))
    {
        // Noteheads, accidentals, rests and dots have the extent of their SMuFL box (y up from the origin, in staff spaces of
        // size / 4); flags, digits and clefs are measured at their origin only (they hang from a stem end or sit on a line
        // inside the band).
        const std::uint32_t cp = glyph->codepoint;
        const float sp = glyph->size / 4.0f;
        float above = 0.0f; // staff spaces above the origin
        float below = 0.0f;
        if (cp >= 0xE0A0 && cp <= 0xE0FF)
        {
            above = 0.6f;
            below = 0.6f;
        }
        else if (cp >= 0xE260 && cp <= 0xE26F)
            for (std::size_t i = 0; i < smufl::kAccidentalCodepoints.size(); ++i)
                if (smufl::kAccidentalCodepoints[i] == cp)
                {
                    above = smufl::kAccidentalBoxes[i].neY;
                    below = -smufl::kAccidentalBoxes[i].swY;
                }
        if (cp >= 0xE4E0 && cp <= 0xE4FF)
            for (std::size_t i = 0; i < smufl::kRestCodepoints.size(); ++i)
                if (smufl::kRestCodepoints[i] == cp)
                {
                    above = smufl::kRestBoxes[i].neY;
                    below = -smufl::kRestBoxes[i].swY;
                }
        if (cp == smufl::kAugmentationDot)
        {
            above = 0.2f;
            below = 0.2f;
        }
        return {glyph->y - above * sp, glyph->y + below * sp};
    }
    if (const auto* path = std::get_if<Path>(&primitive))
    {
        float low = 1.0e9f;
        float high = -1.0e9f;
        float py = 0.0f;
        const float half = path->fill ? 0.0f : path->thickness * 0.5f;
        for (const auto& seg : path->segments)
        {
            const auto touch = [&](float y)
            {
                low = std::min(low, y - half);
                high = std::max(high, y + half);
            };
            switch (seg.kind)
            {
            case PathSegmentKind::MoveTo:
            case PathSegmentKind::LineTo:
                touch(seg.y1);
                py = seg.y1;
                break;
            case PathSegmentKind::QuadTo:
                touch(0.25f * py + 0.5f * seg.y1 + 0.25f * seg.y2); // the extreme of the curve is at its middle
                touch(seg.y2);
                py = seg.y2;
                break;
            default:
                break;
            }
        }
        if (low > high)
            return {1.0e9f, -1.0e9f};
        return {low, high};
    }
    return {1.0e9f, -1.0e9f}; // text, knockouts, ellipses: not checked here
}

std::string readTextFile(const juce::File& file)
{
    std::ifstream in(file.getFullPathName().toStdString(), std::ios::binary);
    std::ostringstream out;
    out << in.rdbuf();
    return out.str();
}

std::string withoutCarriageReturns(std::string text)
{
    text.erase(std::remove(text.begin(), text.end(), '\r'), text.end());
    return text;
}

} // namespace

// ---------------------------------------------------------------------------------------------
// Mode and header
// ---------------------------------------------------------------------------------------------

TEST_CASE("Standard: the tab layout is the default and describes its staff", "[std-layout]")
{
    ScoreBuilder b;
    b.bar({quarterRun({pitched(G, 0, 4), pitched(A, 0, 4), pitched(B, 0, 4), pitched(C, 0, 5)})});
    LayoutSettings tab;
    const auto tabLayout = mustLayout(b.score, tab);
    REQUIRE(tabLayout.systems.size() == 1);
    REQUIRE(tabLayout.systems[0].staves.size() == 1);
    CHECK(tabLayout.systems[0].staves[0].kind == StaffKind::Tab);
    CHECK(tabLayout.systems[0].staves[0].top == tabLayout.systems[0].staffTop);
    CHECK(tabLayout.systems[0].staves[0].bottom == tabLayout.systems[0].staffBottom);
    CHECK(dumpLayout(tabLayout).find("notation=standard") == std::string::npos);

    const auto layout = mustLayout(b.score, standardSettings());
    REQUIRE(layout.systems.size() == 1);
    REQUIRE(layout.systems[0].staves.size() == 1);
    CHECK(layout.systems[0].staves[0].kind == StaffKind::Standard);
    CHECK(layout.systems[0].staffBottom - layout.systems[0].staffTop == Approx(4.0 * kSpPx));
    CHECK(dumpLayout(layout).find("notation=standard") != std::string::npos);
}

TEST_CASE("Standard: the header is a clef and the written key, with no tab symbols", "[std-layout]")
{
    ScoreBuilder b;
    b.bar({quarterRun({pitched(G, 0, 4), pitched(A, 0, 4), pitched(B, 0, 4), pitched(C, 0, 5)})}, KeySignature{3, false});
    const auto layout = mustLayout(b.score, standardSettings());

    // Five staff lines of the system, one clef, three sharps in the key signature (F C G), no tab clef.
    const auto& sys = layout.systems[0];
    int staffLines = 0;
    for (const auto& line : horizontalLines(layout))
        for (int k = 0; k < 5; ++k)
            if (std::abs(line.y1 - (sys.staffTop + static_cast<float>(k * kSpPx))) < 0.01f && line.x2 - line.x1 > 100.0f)
                ++staffLines;
    CHECK(staffLines == 5);
    CHECK(glyphsOf(layout, smufl::kGClef).size() == 1);
    CHECK(glyphsOf(layout, smufl::kTab6StringClef).empty());
    CHECK(glyphsOf(layout, smufl::kAccidentalSharp).size() == 3);
    for (const auto& text : collect<Text>(layout))
    {
        CHECK(text.role != TextRole::TuningName);
        CHECK(text.role != TextRole::FretNumber);
    }
    CHECK(collect<Ellipse>(layout).empty());

    // The clef is on the G line (position 2), the sharps of the key at F5 C5 G5.
    const auto clef = glyphsOf(layout, smufl::kGClef).front();
    CHECK(clef.y == Approx(yOf(layout, 2)));
    const auto sharps = glyphsOf(layout, smufl::kAccidentalSharp);
    CHECK(sharps[0].y == Approx(yOf(layout, 8)));
    CHECK(sharps[1].y == Approx(yOf(layout, 5)));
    CHECK(sharps[2].y == Approx(yOf(layout, 9)));
    // Everything starts right of the clef and the key signature: the first bar begins after them.
    CHECK(layout.headerWidth > sharps[2].x);
    CHECK(sys.bars[0].rect.x == Approx(layout.headerWidth));
}

TEST_CASE("Standard: a bass track draws the F clef; a neutral clef is drawn as a treble clef", "[std-layout]")
{
    ScoreBuilder b;
    b.bar({quarterRun({pitched(G, 0, 2), pitched(A, 0, 2), pitched(B, 0, 2), pitched(C, 0, 3)})}, {}, Clef::F4);
    auto layout = mustLayout(b.score, standardSettings());
    CHECK(glyphsOf(layout, smufl::kFClef).size() == 1);
    CHECK(glyphsOf(layout, smufl::kFClef).front().y == Approx(yOf(layout, 6)));
    CHECK(glyphsOf(layout, smufl::kNoteheadBlack).front().y == Approx(yOf(layout, 0))); // G2 is the bottom line

    ScoreBuilder n;
    n.bar({quarterRun({pitched(G, 0, 4)})}, {}, Clef::Neutral);
    layout = mustLayout(n.score, standardSettings());
    CHECK(glyphsOf(layout, smufl::kGClef).size() == 1);
}

TEST_CASE("Standard: the time signature is drawn as on the tab, digits two staff spaces high", "[std-layout]")
{
    ScoreBuilder b;
    b.bar({quarterRun({pitched(G, 0, 4)})}, {}, Clef::G2, 3, 4);
    const auto layout = mustLayout(b.score, standardSettings());
    const auto three = glyphsOf(layout, smufl::kTimeSig0 + 3);
    const auto four = glyphsOf(layout, smufl::kTimeSig0 + 4);
    REQUIRE(three.size() == 1);
    REQUIRE(four.size() == 1);
    CHECK(three[0].size == Approx(4.0 * kSpPx)); // an em of four staff spaces: digits two spaces high
    CHECK(three[0].y == Approx(yOf(layout, 6)));
    CHECK(four[0].y == Approx(yOf(layout, 2)));
}

// ---------------------------------------------------------------------------------------------
// Notes
// ---------------------------------------------------------------------------------------------

TEST_CASE("Standard: noteheads sit on their lines and spaces, with ledger lines outside the staff", "[std-layout]")
{
    ScoreBuilder b;
    // C4 (one ledger line below), G4, A5 (one above) and C7 (four above).
    b.bar({quarterRun({pitched(C, 0, 4), pitched(G, 0, 4), pitched(A, 0, 5), pitched(C, 0, 7)})});
    const auto layout = mustLayout(b.score, standardSettings());
    const auto heads = glyphsOf(layout, smufl::kNoteheadBlack);
    REQUIRE(heads.size() == 4);
    CHECK(heads[0].y == Approx(yOf(layout, -2)));
    CHECK(heads[1].y == Approx(yOf(layout, 2)));
    CHECK(heads[2].y == Approx(yOf(layout, 10)));
    CHECK(heads[3].y == Approx(yOf(layout, 19))); // C7: in the space above the fifth ledger line

    // Ledger lines: 1 below C4, 1 above A5, 5 above C7 (positions 10, 12, 14, 16, 18).
    std::vector<float> ledger;
    const auto& sys = layout.systems[0];
    for (const auto& line : horizontalLines(layout))
        if (line.x2 - line.x1 < 30.0f && (line.y1 < sys.staffTop - 1.0f || line.y1 > sys.staffBottom + 1.0f))
            ledger.push_back(line.y1);
    CHECK(ledger.size() == 1 + 1 + 5);
    for (const float y : ledger)
    {
        // Every ledger line is on an even position.
        const double steps = 8.0 - (y - sys.staffTop) / (0.5 * kSpPx);
        const double rest = std::fmod(std::abs(steps), 2.0);
        CHECK(std::min(rest, 2.0 - rest) < 0.01);
    }
    // The system is high enough for C7: its note is inside the band.
    CHECK(heads[3].y > sys.bounds.y);
    CHECK(sys.bounds.y + sys.bounds.h > sys.staffBottom);
}

TEST_CASE("Standard: extreme pitches do not make the system unbounded", "[std-layout]")
{
    ScoreBuilder b;
    Note low;
    low.string = 1;
    low.midiPitch = 0;
    low.writtenPitch = SpelledPitch{C, 0, -2};
    Note high;
    high.string = 1;
    high.midiPitch = 127;
    high.writtenPitch = SpelledPitch{B, 2, 12};
    b.bar({quarterRun({low, high, low, high})});
    const auto layout = mustLayout(b.score, standardSettings());
    // At most 12 ledger lines on each side, whatever the pitch.
    const auto& sys = layout.systems[0];
    CHECK(sys.bounds.h < 60.0 * kSpPx);
    int ledger = 0;
    for (const auto& line : horizontalLines(layout))
        if (line.x2 - line.x1 < 30.0f && (line.y1 < sys.staffTop - 1.0f || line.y1 > sys.staffBottom + 1.0f))
            ++ledger;
    CHECK(ledger <= 4 * 12);
}

TEST_CASE("Standard: accidentals are shown once per bar, per octave, and cancelled by naturals", "[std-layout]")
{
    ScoreBuilder b;
    b.bar({quarterRun({pitched(F, 1, 4), pitched(F, 1, 4), pitched(F, 0, 4), pitched(F, 1, 5)})});
    const auto layout = mustLayout(b.score, standardSettings());
    CHECK(glyphsOf(layout, smufl::kAccidentalSharp).size() == 2);  // F#4, F#5
    CHECK(glyphsOf(layout, smufl::kAccidentalNatural).size() == 1); // F4 after the sharp
    // An accidental is left of its notehead.
    const auto heads = glyphsOf(layout, smufl::kNoteheadBlack);
    const auto sharps = glyphsOf(layout, smufl::kAccidentalSharp);
    CHECK(sharps[0].x + 0.996f * static_cast<float>(kSpPx) < heads[0].x + 0.5f);
    CHECK(sharps[0].y == Approx(heads[0].y));
}

TEST_CASE("Standard: a chord puts the noteheads of a second on both sides of the stem and spreads its accidentals", "[std-layout]")
{
    ScoreBuilder b;
    std::vector<Beat> beats;
    beats.push_back(beatOf(Rational(0), Rational(1, 4), {pitched(E, 0, 4), pitched(F, 1, 4), pitched(A, 1, 4)}));
    b.bar({beats});
    const auto layout = mustLayout(b.score, standardSettings());
    const auto heads = glyphsOf(layout, smufl::kNoteheadBlack);
    REQUIRE(heads.size() == 3);
    // E4 and F#4 are a second: the upper head (F#4) is on the other side of the up stem.
    CHECK(heads[1].x > heads[0].x + 0.9f * static_cast<float>(kSpPx));
    CHECK(heads[2].x == Approx(heads[0].x));
    // Two accidentals a third apart sit in two columns; the third head has none... all three heads: F# and A# have signs.
    const auto sharps = glyphsOf(layout, smufl::kAccidentalSharp);
    REQUIRE(sharps.size() == 2);
    CHECK(sharps[0].x != Approx(sharps[1].x)); // F# (position 1) and A# (3) collide: two columns
}

TEST_CASE("Standard: a dot goes in the space, above a note that is on a line", "[std-layout]")
{
    ScoreBuilder b;
    std::vector<Beat> beats;
    beats.push_back(beatOf(Rational(0), Rational(1, 4), {pitched(G, 0, 4)}, 1)); // on the G line (position 2)
    beats.push_back(beatOf(quarters(2), Rational(1, 4), {pitched(A, 0, 4)}, 2)); // in a space (position 3), two dots
    b.bar({beats});
    const auto layout = mustLayout(b.score, standardSettings());
    const auto dots = glyphsOf(layout, smufl::kAugmentationDot);
    REQUIRE(dots.size() == 3);
    CHECK(dots[0].y == Approx(yOf(layout, 3)));
    CHECK(dots[1].y == Approx(yOf(layout, 3)));
    CHECK(dots[2].y == Approx(yOf(layout, 3)));
    CHECK(dots[2].x > dots[1].x);
}

TEST_CASE("Standard: the notehead shape follows the note value, dead notes and harmonics", "[std-layout]")
{
    ScoreBuilder b;
    std::vector<Beat> beats;
    beats.push_back(beatOf(Rational(0), Rational(1, 1), {pitched(G, 0, 4)}));
    b.bar({beats});
    b.bar({{beatOf(Rational(0), Rational(1, 2), {pitched(G, 0, 4)}), beatOf(Rational(1, 2), Rational(1, 2), {pitched(G, 0, 4)})}});
    Note dead = pitched(G, 0, 4);
    dead.effects.deadNote = true;
    Note harmonic = pitched(A, 0, 4);
    harmonic.effects.harmonic = HarmonicType::Natural;
    b.bar({{beatOf(Rational(0), Rational(1, 4), {dead}), beatOf(quarters(1), Rational(1, 4), {harmonic})}});
    const auto layout = mustLayout(b.score, standardSettings(2000.0));
    CHECK(glyphsOf(layout, smufl::kNoteheadWhole).size() == 1);
    CHECK(glyphsOf(layout, smufl::kNoteheadHalf).size() == 2);
    CHECK(glyphsOf(layout, smufl::kNoteheadXBlack).size() == 1);
    CHECK(glyphsOf(layout, smufl::kNoteheadDiamondBlack).size() == 1);
}

// ---------------------------------------------------------------------------------------------
// Stems, flags, beams, tuplets
// ---------------------------------------------------------------------------------------------

TEST_CASE("Standard: a beamed group takes one stem direction from all its notes", "[std-layout][beam]")
{
    ScoreBuilder b;
    std::vector<Beat> beats;
    // Beat 1: low, low (stems up); beat 2: a high note and a low one (the high note decides: down); beat 3: high, high.
    beats.push_back(beatOf(Rational(0), Rational(1, 8), {pitched(E, 0, 4)}));
    beats.push_back(beatOf(Rational(1, 8), Rational(1, 8), {pitched(G, 0, 4)}));
    beats.push_back(beatOf(Rational(1, 4), Rational(1, 8), {pitched(C, 0, 6)}));
    beats.push_back(beatOf(Rational(3, 8), Rational(1, 8), {pitched(G, 0, 4)}));
    beats.push_back(beatOf(Rational(1, 2), Rational(1, 8), {pitched(E, 0, 6)}));
    beats.push_back(beatOf(Rational(5, 8), Rational(1, 8), {pitched(D, 0, 6)}));
    beats.push_back(beatOf(Rational(3, 4), Rational(1, 4), {pitched(G, 0, 4)}));
    b.bar({beats});
    const StdBar bar = measureBar(b.score);
    REQUIRE(bar.beams.size() == 3);
    CHECK(bar.beams[0].dir == StemDirection::Up);
    CHECK(bar.beams[1].dir == StemDirection::Down);
    CHECK(bar.beams[2].dir == StemDirection::Down);
    // The stems of a group all have its direction.
    for (const auto& group : bar.beams)
        for (const auto m : group.members)
            CHECK(bar.beats[m].stem == group.dir);
    // The lone quarter note G4 is below the middle line: stem up.
    CHECK(bar.beats.back().stem == StemDirection::Up);
    CHECK_FALSE(bar.beats.back().beamed);

    const auto layout = mustLayout(b.score, standardSettings());
    CHECK(countFillPaths(layout) >= 3); // one beam each (the beams are filled paths)
}

TEST_CASE("Standard: the beam is a line with a limited slope and stems of the standard length", "[std-layout][beam]")
{
    // Two notes far apart: the slope is capped; both stems are at least 3.5 staff spaces (7 steps) long.
    const std::vector<double> t{0.0, 1.0};
    const std::vector<int> lows{0, 12};
    const std::vector<int> highs{0, 12};
    const auto up = stdimpl::beamStemEnds(StemDirection::Up, 1, t, lows, highs);
    REQUIRE(up.size() == 2);
    CHECK(up[1] - up[0] <= stdimpl::kBeamRisePerGap + 1.0e-9);
    CHECK(up[0] >= 0 + 7.0 - 1.0e-9);
    CHECK(up[1] >= 12 + 7.0 - 1.0e-9);
    const auto down = stdimpl::beamStemEnds(StemDirection::Down, 1, t, lows, highs);
    CHECK(down[0] <= 0 - 7.0 + 1.0e-9);
    CHECK(down[1] <= 12 - 7.0 + 1.0e-9);
    CHECK(std::abs(down[1] - down[0]) <= stdimpl::kBeamRisePerGap + 1.0e-9);
    // Many beams make the stems longer.
    const auto many = stdimpl::beamStemEnds(StemDirection::Up, 4, t, lows, highs);
    CHECK(many[0] > up[0]);
    // Level notes give a flat beam, and a stem of far ledger notes still reaches the middle line.
    const std::vector<int> farLows{-10, -10};
    const auto flat = stdimpl::beamStemEnds(StemDirection::Up, 1, t, farLows, farLows);
    CHECK(flat[0] == Approx(flat[1]));
    CHECK(flat[0] >= 4.0);
    // Degenerate input.
    CHECK(stdimpl::beamStemEnds(StemDirection::Up, 1, {}, {}, {}).empty());
}

TEST_CASE("Standard: single notes get flags on the side of the stem, or no flag at all", "[std-layout][beam]")
{
    ScoreBuilder b;
    std::vector<Beat> beats;
    beats.push_back(beatOf(Rational(0), Rational(1, 8), {pitched(E, 0, 4)}));           // up, one flag
    beats.push_back(beatOf(Rational(1, 4), Rational(1, 16), {pitched(C, 0, 6)}));       // down, two flags
    beats.push_back(beatOf(Rational(1, 2), Rational(1, 4), {pitched(E, 0, 4)}));         // a quarter: none
    beats.push_back(beatOf(Rational(3, 4), Rational(1, 32), {pitched(E, 0, 4)}));        // up, three flags
    b.bar({beats});
    const auto layout = mustLayout(b.score, standardSettings());
    CHECK(glyphsOf(layout, smufl::kFlag8thUp).size() == 1);
    CHECK(glyphsOf(layout, smufl::kFlag16thDown).size() == 1);
    CHECK(glyphsOf(layout, smufl::kFlag32ndUp).size() == 1);
    CHECK(glyphsOf(layout, smufl::kFlag8thDown).empty());
}

TEST_CASE("Standard: a tuplet gets its number on the side of the stems", "[std-layout][beam]")
{
    ScoreBuilder b;
    std::vector<Beat> beats;
    for (int i = 0; i < 3; ++i)
    {
        Beat beat = beatOf(Rational(i, 12), Rational(1, 8), {pitched(E, 0, 4)});
        beat.duration = Rational(1, 12);
        beat.tupletNumerator = 3;
        beat.tupletDenominator = 2;
        beats.push_back(beat);
    }
    beats.push_back(beatOf(Rational(1, 4), Rational(3, 4), {pitched(E, 0, 4)}));
    b.bar({beats});
    const StdBar bar = measureBar(b.score);
    REQUIRE(bar.tuplets.size() == 1);
    CHECK(bar.tuplets[0].numerator == 3);
    CHECK(bar.tuplets[0].members.size() == 3);
    CHECK(bar.tuplets[0].coveredByBeam); // one beam over the three eighths
    const auto layout = mustLayout(b.score, standardSettings());
    const auto digits = glyphsOf(layout, smufl::kTuplet0 + 3);
    REQUIRE(digits.size() == 1);
    // The stems are up (low notes): the number is above the beam, i.e. above the noteheads.
    CHECK(digits[0].y < glyphsOf(layout, smufl::kNoteheadBlack).front().y);
    // GP8 draws the bracket (two hooks and two line pieces) even when one beam covers the group.
    int pieces = 0;
    for (const auto& line : collect<Line>(layout))
        if (line.y1 < glyphsOf(layout, smufl::kNoteheadBlack).front().y - 20.0f && line.y2 < glyphsOf(layout, smufl::kNoteheadBlack).front().y - 20.0f &&
            line.x2 - line.x1 > 5.0f)
            ++pieces;
    CHECK(pieces >= 2);
}

// ---------------------------------------------------------------------------------------------
// Voices and rests
// ---------------------------------------------------------------------------------------------

TEST_CASE("Standard: in a bar with several voices the voice decides the stem direction", "[std-layout][voice]")
{
    ScoreBuilder b;
    b.bar({quarterRun({pitched(C, 0, 5), pitched(D, 0, 5), pitched(E, 0, 5), pitched(F, 0, 5)}),
           quarterRun({pitched(C, 0, 5), pitched(D, 0, 5), pitched(E, 0, 5), pitched(F, 0, 5)})});
    const StdBar bar = measureBar(b.score);
    CHECK(bar.multiVoice);
    for (const StdBeat& beat : bar.beats)
        CHECK(beat.stem == (beat.voice == 0 ? StemDirection::Up : StemDirection::Down));
    // The same notes in a single voice have their stems down (they are above the middle line).
    ScoreBuilder single;
    single.bar({quarterRun({pitched(C, 0, 5), pitched(D, 0, 5)})});
    CHECK(measureBar(single.score).beats[0].stem == StemDirection::Down);
}

TEST_CASE("Standard: voices that collide share a notehead on a unison and are offset otherwise", "[std-layout][voice]")
{
    ScoreBuilder b;
    // Unison on G4 (shared), then a second apart (offset), then far apart.
    b.bar({{beatOf(Rational(0), Rational(1, 4), {pitched(G, 0, 4)}), beatOf(quarters(1), Rational(1, 4), {pitched(A, 0, 4)}),
            beatOf(quarters(2), Rational(1, 4), {pitched(C, 0, 6)})},
           {beatOf(Rational(0), Rational(1, 4), {pitched(G, 0, 4)}), beatOf(quarters(1), Rational(1, 4), {pitched(G, 0, 4)}),
            beatOf(quarters(2), Rational(1, 4), {pitched(C, 0, 4)})}});
    const StdBar bar = measureBar(b.score);
    REQUIRE(bar.beats.size() == 6);
    const StdBeat& upper0 = bar.beats[0];
    const StdBeat& lower0 = bar.beats[3];
    CHECK_FALSE(upper0.notes[0].shared);
    CHECK(lower0.notes[0].shared);
    CHECK(lower0.dx == 0.0);
    const StdBeat& lower1 = bar.beats[4];
    CHECK_FALSE(lower1.notes[0].shared);
    CHECK(lower1.dx > 0.0);
    CHECK(bar.beats[5].dx == 0.0);

    const auto layout = mustLayout(b.score, standardSettings());
    // Five noteheads are drawn: the shared one only once.
    CHECK(glyphsOf(layout, smufl::kNoteheadBlack).size() == 5);
}

TEST_CASE("Standard: rests sit on the staff, move aside for several voices, and a whole-bar rest is centred", "[std-layout][voice]")
{
    ScoreBuilder b;
    b.bar({{beatOf(Rational(0), Rational(1, 1), {})}});
    auto layout = mustLayout(b.score, standardSettings());
    const auto whole = glyphsOf(layout, smufl::kRestWhole);
    REQUIRE(whole.size() == 1);
    CHECK(whole[0].y == Approx(yOf(layout, 6))); // hangs from the fourth line
    const auto& bar = layout.systems[0].bars[0];
    const float centre = whole[0].x + 0.5f * smufl::kRestBoxes[0].width() * static_cast<float>(kSpPx);
    CHECK(centre > bar.rect.x + 0.3f * bar.rect.w);
    CHECK(centre < bar.rect.x + 0.7f * bar.rect.w);

    ScoreBuilder two;
    two.bar({{beatOf(Rational(0), Rational(1, 4), {pitched(C, 0, 5)}), beatOf(quarters(1), Rational(1, 4), {})},
             {beatOf(Rational(0), Rational(1, 4), {pitched(C, 0, 4)}), beatOf(quarters(1), Rational(1, 4), {})}});
    layout = mustLayout(two.score, standardSettings());
    const auto rests = glyphsOf(layout, smufl::kRestQuarter);
    // The rest of the upper voice is above the middle line; those of the voices 2-4 are not drawn (as in GP8).
    REQUIRE(rests.size() == 1);
    CHECK(rests[0].y == Approx(yOf(layout, 8)));
    const StdBar measured = measureBar(two.score);
    CHECK(measured.onsets.size() == 2); // the beat of the hidden rest keeps its onset
    CHECK(stdimpl::restHidden(measured, measured.beats[3]));
    CHECK_FALSE(stdimpl::restHidden(measured, measured.beats[1]));
}

TEST_CASE("Standard: a dotted rest has its dot", "[std-layout][voice]")
{
    ScoreBuilder b;
    b.bar({{beatOf(Rational(0), Rational(1, 4), {}, 1), beatOf(Rational(3, 8), Rational(1, 8), {pitched(C, 0, 5)})}});
    const auto layout = mustLayout(b.score, standardSettings());
    CHECK(glyphsOf(layout, smufl::kAugmentationDot).size() == 1);
}

// ---------------------------------------------------------------------------------------------
// Grace notes
// ---------------------------------------------------------------------------------------------

TEST_CASE("Standard: grace notes are small, slashed, and left of the main note", "[std-layout]")
{
    ScoreBuilder b;
    Beat grace = beatOf(quarters(1), Rational(1, 8), {pitched(A, 0, 4)});
    grace.grace = GraceType::BeforeBeat;
    b.bar({{beatOf(Rational(0), Rational(1, 4), {pitched(G, 0, 4)}), grace, beatOf(quarters(1), Rational(1, 4), {pitched(B, 0, 4)}),
            beatOf(quarters(2), Rational(1, 2), {pitched(G, 0, 4)})}});
    const auto layout = mustLayout(b.score, standardSettings());
    const auto heads = glyphsOf(layout, smufl::kNoteheadBlack);
    REQUIRE(heads.size() == 3);
    // The grace note (A4) comes before B4 in x and is smaller.
    const Glyph* graceHead = nullptr;
    const Glyph* mainHead = nullptr;
    for (const auto& h : heads)
    {
        if (h.size < 4.0f * static_cast<float>(kSpPx) - 0.01f)
            graceHead = &h;
        else if (std::abs(h.y - yOf(layout, 4)) < 0.1f)
            mainHead = &h;
    }
    REQUIRE(graceHead != nullptr);
    REQUIRE(mainHead != nullptr);
    CHECK(graceHead->size == Approx(4.0f * kSpPx * 0.65));
    CHECK(graceHead->x < mainHead->x);
    CHECK(glyphsOf(layout, smufl::kFlag8thUp).size() == 1);
    const StdBar bar = measureBar(b.score);
    CHECK(bar.onsets[1].graceWidth > 0.0);
    CHECK(bar.onsets[0].graceWidth == 0.0);
}

// ---------------------------------------------------------------------------------------------
// Ties, slurs, slides
// ---------------------------------------------------------------------------------------------

TEST_CASE("Standard: a tie curves away from the stem, ties of a chord split, ties of voices go by voice", "[std-layout][tie]")
{
    ScoreBuilder b;
    // A single tie on a low note (stem up): the arc is below. On a high note (stem down): above.
    b.bar({{beatOf(Rational(0), Rational(1, 1), {pitched(E, 0, 4, TieState::Origin)})}});
    b.bar({{beatOf(Rational(0), Rational(1, 1), {pitched(E, 0, 4, TieState::Destination)})}});
    b.bar({{beatOf(Rational(0), Rational(1, 1), {pitched(C, 0, 6, TieState::Origin)})}});
    b.bar({{beatOf(Rational(0), Rational(1, 1), {pitched(C, 0, 6, TieState::Destination)})}});
    StdBar bar = measureBar(b.score, 0);
    REQUIRE(bar.spans.size() == 1);
    CHECK(bar.spans[0].kind == StdSpanKind::Tie);
    CHECK(bar.spans[0].destNextBar);
    // (a whole note has no stem: the direction of the stem the beat would have counts)
    CHECK(bar.spans[0].down == (bar.beats[0].stem == StemDirection::Up));
    CHECK(bar.beats[0].stem == StemDirection::Up);
    bar = measureBar(b.score, 2);
    REQUIRE(bar.spans.size() == 1);
    CHECK_FALSE(bar.spans[0].down);
    CHECK(countFillPaths(mustLayout(b.score, standardSettings(2000.0))) == 2);

    // A chord of three ties: the upper tie goes up, the lower down, the middle against the stem.
    ScoreBuilder c;
    c.bar({{beatOf(Rational(0), Rational(1, 1), {pitched(C, 0, 4, TieState::Origin), pitched(E, 0, 4, TieState::Origin), pitched(G, 0, 4, TieState::Origin)})}});
    c.bar({{beatOf(Rational(0), Rational(1, 1), {pitched(C, 0, 4, TieState::Destination), pitched(E, 0, 4, TieState::Destination), pitched(G, 0, 4, TieState::Destination)})}});
    bar = measureBar(c.score, 0);
    REQUIRE(bar.spans.size() == 3);
    int up = 0;
    int down = 0;
    for (const auto& s : bar.spans)
        (s.down ? down : up)++;
    CHECK(up + down == 3);
    CHECK(up >= 1);
    CHECK(down >= 1);
    // (a whole note has no stem: the lowest note's tie is down, the highest up)
    for (const auto& s : bar.spans)
    {
        const int position = bar.beats[s.beat].notes[s.note].position;
        if (position == bar.beats[s.beat].highest)
            CHECK_FALSE(s.down);
        if (position == bar.beats[s.beat].lowest)
            CHECK(s.down);
    }

    // Two voices: the tie of the upper voice is up, that of the lower voice down, whatever the pitch.
    ScoreBuilder v;
    v.bar({{beatOf(Rational(0), Rational(1, 1), {pitched(C, 0, 4, TieState::Origin)})},
           {beatOf(Rational(0), Rational(1, 1), {pitched(C, 0, 6, TieState::Origin)})}});
    v.bar({{beatOf(Rational(0), Rational(1, 1), {pitched(C, 0, 4, TieState::Destination)})},
           {beatOf(Rational(0), Rational(1, 1), {pitched(C, 0, 6, TieState::Destination)})}});
    bar = measureBar(v.score, 0);
    REQUIRE(bar.spans.size() == 2);
    for (const auto& s : bar.spans)
        CHECK(s.down == (s.voice == 1));
}

TEST_CASE("Standard: a tie across a system break is drawn on both systems", "[std-layout][tie]")
{
    // 14 bars of two half notes; bar 5 ends with a tied note, bar 6 (3/4) starts with its destination.
    ScoreBuilder b;
    for (int i = 0; i < 14; ++i)
    {
        const bool three = i >= 6;
        b.bar({{beatOf(Rational(0), Rational(1, 2), {pitched(E, 0, 4, i == 6 ? TieState::Destination : TieState::None)}),
                beatOf(Rational(1, 2), three ? Rational(1, 4) : Rational(1, 2),
                       {pitched(E, 0, 4, i == 5 ? TieState::Origin : TieState::None)})}},
              {}, Clef::G2, three ? 3 : 4, 4);
    }
    // Find a page width that puts the break between bars 5 and 6 (the arrangement is deterministic).
    std::optional<LayoutResult> found;
    for (double width = 260.0; width <= 900.0 && !found; width += 10.0)
    {
        auto layout = mustLayout(b.score, standardSettings(width));
        std::size_t systemOf5 = 0;
        std::size_t systemOf6 = 0;
        for (std::size_t s = 0; s < layout.systems.size(); ++s)
            for (const auto& bar : layout.systems[s].bars)
            {
                if (bar.masterBarIndex == 5)
                    systemOf5 = s;
                if (bar.masterBarIndex == 6)
                    systemOf6 = s;
            }
        if (systemOf6 == systemOf5 + 1 && layout.systems[systemOf6].bars.front().masterBarIndex == 6)
            found = std::move(layout);
    }
    REQUIRE(found.has_value());
    const LayoutResult& layout = *found;
    std::size_t outgoing = 0;
    std::size_t incoming = 0;
    const SystemLayout* last = nullptr;
    const SystemLayout* next = nullptr;
    for (std::size_t s = 0; s + 1 < layout.systems.size(); ++s)
        if (layout.systems[s].bars.back().masterBarIndex == 5)
        {
            last = &layout.systems[s];
            next = &layout.systems[s + 1];
        }
    REQUIRE(last != nullptr);
    // The piece before the break ends at the right end of its system; the piece after it starts after the header and the time
    // signature and ends at the destination head.
    const float systemEnd = last->bars.back().endX;
    for (const auto& primitive : last->primitives)
        if (const auto* path = std::get_if<Path>(&primitive))
            if (path->fill && !path->segments.empty() && path->segments.front().x1 > last->bars.back().rect.x)
            {
                ++outgoing;
                float right = 0.0f;
                for (const auto& seg : path->segments)
                    right = std::max(right, seg.kind == PathSegmentKind::QuadTo ? seg.x2 : seg.x1);
                CHECK(right <= systemEnd);
                CHECK(right > systemEnd - 8.0f);
            }
    float timeSigX = 0.0f;
    for (const auto& primitive : next->primitives)
        if (const auto* g = std::get_if<Glyph>(&primitive))
            if (g->codepoint == smufl::kTimeSig0 + 3)
                timeSigX = g->x;
    REQUIRE(timeSigX > 0.0f);
    const float headX = [&]
    {
        float x = 1.0e9f;
        for (const auto& primitive : next->primitives)
            if (const auto* g = std::get_if<Glyph>(&primitive))
                if (g->codepoint == smufl::kNoteheadHalf)
                    x = std::min(x, g->x);
        return x;
    }();
    for (const auto& primitive : next->primitives)
        if (const auto* path = std::get_if<Path>(&primitive))
            if (path->fill && !path->segments.empty())
            {
                ++incoming;
                const float start = path->segments.front().x1;
                CHECK(start > timeSigX + 0.5f * static_cast<float>(kSpPx)); // not under the time signature
                CHECK(start < headX);
                CHECK(headX - start >= 0.6f * static_cast<float>(kUnit)); // a visible piece
            }
    CHECK(outgoing == 1);
    CHECK(incoming == 1);
}

TEST_CASE("Standard: hammer-ons, pull-offs and slides are slurs and lines between the noteheads", "[std-layout][tie]")
{
    ScoreBuilder b;
    Note hammer = pitched(E, 0, 4);
    hammer.string = 3;
    hammer.fret = 2;
    hammer.effects.hammerOnOrigin = true;
    Note target = pitched(F, 1, 4);
    target.string = 3;
    target.fret = 4;
    Note slideFrom = pitched(G, 0, 4);
    slideFrom.string = 2;
    slideFrom.fret = 1;
    slideFrom.effects.slides = SlideFlag::kShift;
    Note slideTo = pitched(A, 0, 4);
    slideTo.string = 2;
    slideTo.fret = 3;
    b.bar({{beatOf(Rational(0), Rational(1, 4), {hammer}), beatOf(quarters(1), Rational(1, 4), {target}),
            beatOf(quarters(2), Rational(1, 4), {slideFrom}), beatOf(quarters(3), Rational(1, 4), {slideTo})}});
    const StdBar bar = measureBar(b.score);
    REQUIRE(bar.spans.size() == 2);
    CHECK(bar.spans[0].kind == StdSpanKind::HammerPull);
    CHECK(bar.spans[1].kind == StdSpanKind::Slide);
    const auto layout = mustLayout(b.score, standardSettings());
    CHECK(countFillPaths(layout) == 1); // the slur; the slide is a line
    bool letterH = false;
    for (const auto& text : collect<Text>(layout))
        if (text.role == TextRole::TechniqueLabel && text.utf8 == "H")
            letterH = true;
    CHECK(letterH == kStdSlurLetters);
}

// ---------------------------------------------------------------------------------------------
// Changes inside a system
// ---------------------------------------------------------------------------------------------

TEST_CASE("Standard: a key change shows the new signature, with naturals only when the new key has none", "[std-layout][key]")
{
    ScoreBuilder b;
    b.bar({quarterRun({pitched(G, 0, 4)})}, KeySignature{3, false});
    b.bar({quarterRun({pitched(G, 0, 4)})}, KeySignature{1, false});
    const auto layout = mustLayout(b.score, standardSettings());
    REQUIRE(layout.systems.size() == 1);
    const auto& bar1 = layout.systems[0].bars[1];
    int naturals = 0;
    int sharps = 0;
    for (const auto& g : glyphsOf(layout, smufl::kAccidentalNatural))
        if (g.x >= bar1.rect.x && g.x < bar1.rect.right())
            ++naturals;
    for (const auto& g : glyphsOf(layout, smufl::kAccidentalSharp))
        if (g.x >= bar1.rect.x && g.x < bar1.rect.right())
            ++sharps;
    CHECK(naturals == 0); // 3 -> 1 sharp: no naturals (GP8)
    CHECK(sharps == 1);
    // The sign comes before the first notehead of the bar.
    const auto heads = glyphsOf(layout, smufl::kNoteheadBlack);
    CHECK(heads.back().x > glyphsOf(layout, smufl::kAccidentalSharp).back().x);
    // The first bar has the key in the header, three sharps.
    int headerSharps = 0;
    for (const auto& g : glyphsOf(layout, smufl::kAccidentalSharp))
        if (g.x < layout.systems[0].bars[0].rect.x)
            ++headerSharps;
    CHECK(headerSharps == 3);
}

TEST_CASE("Standard: a key change to C cancels everything; the same key shows nothing", "[std-layout][key]")
{
    ScoreBuilder b;
    b.bar({quarterRun({pitched(G, 0, 4)})}, KeySignature{-2, false});
    b.bar({quarterRun({pitched(G, 0, 4)})}, KeySignature{0, false});
    b.bar({quarterRun({pitched(G, 0, 4)})}, KeySignature{0, false});
    const auto layout = mustLayout(b.score, standardSettings());
    const auto& bar1 = layout.systems[0].bars[1];
    const auto& bar2 = layout.systems[0].bars[2];
    int naturals1 = 0;
    int naturals2 = 0;
    for (const auto& g : glyphsOf(layout, smufl::kAccidentalNatural))
    {
        if (g.x >= bar1.rect.x && g.x < bar1.rect.right())
            ++naturals1;
        if (g.x >= bar2.rect.x && g.x < bar2.rect.right())
            ++naturals2;
    }
    CHECK(naturals1 == 2);
    CHECK(naturals2 == 0);
    // The system break shows the key of its first bar only (no naturals).
    CHECK(mustLayout(b.score, standardSettings()).systems.size() == 1);
}

TEST_CASE("Standard: the key signature widens the first bar, and a key change takes room inside a bar", "[std-layout][key]")
{
    CHECK(stdHeaderWidth(Clef::G2, 0) < stdHeaderWidth(Clef::G2, 3));
    CHECK(stdHeaderWidth(Clef::G2, 3) < stdHeaderWidth(Clef::G2, 7));
    CHECK(stdHeaderWidth(Clef::G2, 7) == Approx(stdHeaderWidth(Clef::G2, -7)).margin(1.0));
    CHECK(stdKeyChangeWidth(3, 1) > 0.0);
    CHECK(stdKeyChangeWidth(0, 3) > 0.0);
    CHECK(stdKeyChangeWidth(3, 0) > 0.0);
    CHECK(stdKeyChangeWidth(0, 0) == 0.0);
    CHECK(stdClefChangeWidth(Clef::F4) > 0.0);

    ScoreBuilder b;
    b.bar({quarterRun({pitched(G, 0, 4)})}, KeySignature{0, false});
    b.bar({quarterRun({pitched(G, 0, 4)})}, KeySignature{0, false});
    ScoreBuilder c;
    c.bar({quarterRun({pitched(G, 0, 4)})}, KeySignature{0, false});
    c.bar({quarterRun({pitched(G, 0, 4)})}, KeySignature{5, false});
    const auto plain = mustLayout(b.score, standardSettings(300.0));
    const auto changed = mustLayout(c.score, standardSettings(300.0));
    // (justification gives both the same width: look at the natural width through a row)
    LayoutSettings row = standardSettings();
    row.mode = LayoutMode::Horizontal;
    const auto rowPlain = mustLayout(b.score, row);
    const auto rowChanged = mustLayout(c.score, row);
    CHECK(rowChanged.totalWidth > rowPlain.totalWidth + 3.0);
    (void) plain;
    (void) changed;
}

TEST_CASE("Standard: a clef change draws a small clef before the bar", "[std-layout][key]")
{
    ScoreBuilder b;
    b.bar({quarterRun({pitched(G, 0, 4)})}, {}, Clef::G2);
    b.bar({quarterRun({pitched(G, 0, 3)})}, {}, Clef::F4);
    const auto layout = mustLayout(b.score, standardSettings());
    const auto clefs = glyphsOf(layout, smufl::kFClef);
    REQUIRE(clefs.size() == 1);
    CHECK(clefs[0].size == Approx(4.0 * kSpPx * 0.8));
    CHECK(clefs[0].x > layout.systems[0].bars[1].rect.x);
    CHECK(clefs[0].y == Approx(yOf(layout, 6)));
    // The note after it is placed for the bass clef: G3 is on the 4th... position 4 + 2 - ... check by pitch: G3 is 4 steps above G2...
    const auto heads = glyphsOf(layout, smufl::kNoteheadBlack);
    CHECK(heads.back().y == Approx(yOf(layout, 7))); // G3 on the bass staff: bottom line G2 + 7 steps
}

// ---------------------------------------------------------------------------------------------
// Extents, cursor, hit test
// ---------------------------------------------------------------------------------------------

TEST_CASE("Standard: the system reaches above and below the highest and lowest ink", "[std-layout][extent]")
{
    ScoreBuilder plain;
    plain.bar({quarterRun({pitched(G, 0, 4), pitched(A, 0, 4), pitched(B, 0, 4), pitched(G, 0, 4)})});
    ScoreBuilder tall;
    tall.bar({quarterRun({pitched(C, 0, 7), pitched(A, 0, 4), pitched(B, 0, 4), pitched(G, 0, 4)})});
    ScoreBuilder deep;
    deep.bar({quarterRun({pitched(C, 0, 2), pitched(A, 0, 4), pitched(B, 0, 4), pitched(G, 0, 4)})});
    const auto base = mustLayout(plain.score, standardSettings());
    const auto high = mustLayout(tall.score, standardSettings());
    const auto low = mustLayout(deep.score, standardSettings());
    // The staff is lower in a system whose bar reaches high, the system is taller below for a low note.
    CHECK(high.systems[0].staffTop - high.systems[0].bounds.y > base.systems[0].staffTop - base.systems[0].bounds.y + 3.0 * kSpPx);
    CHECK(low.systems[0].bounds.bottom() - low.systems[0].staffBottom > base.systems[0].bounds.bottom() - base.systems[0].staffBottom + 2.0 * kSpPx);
    // The head of C7 is inside the band of the system.
    for (const auto& g : glyphsOf(high, smufl::kNoteheadBlack))
        CHECK(g.y >= high.systems[0].bounds.y);
    for (const auto& g : glyphsOf(low, smufl::kNoteheadBlack))
        CHECK(g.y <= low.systems[0].bounds.bottom());
}

TEST_CASE("Standard: the rows above the staff sit above the highest ink", "[std-layout][extent]")
{
    ScoreBuilder b;
    b.bar({quarterRun({pitched(C, 0, 7), pitched(A, 0, 4), pitched(B, 0, 4), pitched(G, 0, 4)})});
    b.score.masterBars[0].section = Section{"A", "Intro"};
    b.score.tracks[0].staves[0].bars[0].voices[0].beats[1].effects.text = "text";
    const auto layout = mustLayout(b.score, standardSettings());
    float highest = 1.0e9f;
    for (const auto& g : glyphsOf(layout, smufl::kNoteheadBlack))
        highest = std::min(highest, g.y);
    for (const auto& text : collect<Text>(layout))
        if (text.role == TextRole::SectionLetter || text.role == TextRole::FreeText)
            CHECK(text.y < highest);
}

TEST_CASE("Standard: the cursor, the highlight and the hit test use the standard staff", "[std-layout][extent]")
{
    ScoreBuilder b;
    for (int i = 0; i < 4; ++i)
        b.bar({quarterRun({pitched(G, 0, 4), pitched(A, 0, 4), pitched(B, 0, 4), pitched(G, 0, 4)})});
    const auto layout = mustLayout(b.score, standardSettings());
    const auto place = locateCursor(layout, 1, 2.0);
    REQUIRE(place.has_value());
    CHECK(place->lineTop == layout.systems[0].staffTop);
    CHECK(place->lineBottom == layout.systems[0].staffBottom);
    CHECK(place->lineBottom - place->lineTop == Approx(4.0 * kSpPx));
    const auto& bar = layout.systems[0].bars[2];
    const auto hit = hitTestBar(layout, bar.rect.x + 2.0f, bar.rect.y + bar.rect.h * 0.5f);
    REQUIRE(hit.has_value());
    CHECK(*hit == 2);
    // The cursor x is that of the onset.
    CHECK(place->x == Approx(layout.systems[0].bars[1].beats[2].x));
}

TEST_CASE("Standard: every drawn point lies inside the band of its system", "[std-layout][extent]")
{
    for (const std::string name : {"staff", "notation", "techniques", "rhythm", "multitrack", "simple_44"})
    {
        auto loaded = loadFixture(name);
        REQUIRE(loaded.ok());
        for (std::size_t t = 0; t < loaded.score->tracks.size(); ++t)
        {
            if (loaded.score->tracks[t].instrument == InstrumentKind::Drums || loaded.score->tracks[t].tuningMidi.empty())
                continue;
            for (const bool row : {false, true})
            {
                LayoutSettings settings = standardSettings(900.0);
                settings.trackIndex = static_cast<int>(t);
                if (row)
                    settings.mode = LayoutMode::Horizontal;
                const auto layout = mustLayout(*loaded.score, settings);
                REQUIRE(layout.ok());
                INFO(name << " track " << t << (row ? " row" : " page"));
                for (const auto& sys : layout.systems)
                {
                    CHECK(sys.primitives.size() <= sys.primitiveEstimate);
                    const float top = sys.bounds.y - 0.5f;
                    const float bottom = sys.bounds.bottom() + 0.5f;
                    for (const auto& primitive : sys.primitives)
                    {
                        const auto [low, high] = verticalInk(primitive);
                        CHECK(low >= top);
                        CHECK(high <= bottom);
                    }
                }
            }
        }
    }
}

// ---------------------------------------------------------------------------------------------
// Row (horizontal) layout
// ---------------------------------------------------------------------------------------------

TEST_CASE("Standard: a horizontal row has the same staff in every segment and the header of its first bar", "[std-layout][row]")
{
    auto loaded = loadFixture("staff");
    REQUIRE(loaded.ok());
    LayoutSettings settings = standardSettings();
    settings.mode = LayoutMode::Horizontal;
    const auto layout = mustLayout(*loaded.score, settings);
    REQUIRE(layout.ok());
    REQUIRE(layout.systems.size() >= 2);
    CHECK(layout.headerWidth > 0.0f);
    for (const auto& sys : layout.systems)
    {
        REQUIRE(sys.staves.size() == 1);
        CHECK(sys.staves[0].kind == StaffKind::Standard);
        CHECK(sys.staffTop == layout.systems[0].staffTop);
        CHECK(sys.staffBottom == layout.systems[0].staffBottom);
        CHECK(sys.staves[0].top == sys.staffTop);
        CHECK(sys.bounds.y == layout.systems[0].bounds.y);
        CHECK(sys.bounds.h == layout.systems[0].bounds.h);
    }
    // All the bars are there, in order, with increasing onsets.
    int expected = 0;
    for (const auto& sys : layout.systems)
        for (const auto& bar : sys.bars)
        {
            CHECK(bar.masterBarIndex == expected++);
            for (std::size_t i = 1; i < bar.beats.size(); ++i)
                CHECK(bar.beats[i].x > bar.beats[i - 1].x);
        }
    CHECK(static_cast<std::size_t>(expected) == loaded.score->masterBars.size());
    // The first bar starts after the header; a clef and a key signature are to its left.
    CHECK(layout.systems[0].bars[0].rect.x == Approx(layout.headerWidth));
    // The bars at key changes are wider than they would be without (the signs take room).
    LayoutSettings tabSettings;
    tabSettings.mode = LayoutMode::Horizontal;
    CHECK(mustLayout(*loaded.score, tabSettings).systems[0].staves[0].kind == StaffKind::Tab);
}

TEST_CASE("Standard: the row and the page draw the same bars at the same notation", "[std-layout][row]")
{
    auto loaded = loadFixture("staff");
    REQUIRE(loaded.ok());
    const auto page = mustLayout(*loaded.score, standardSettings(5000.0));
    LayoutSettings row = standardSettings();
    row.mode = LayoutMode::Horizontal;
    const auto rowLayout = mustLayout(*loaded.score, row);
    // The same noteheads (their number does not depend on the arrangement).
    std::size_t pageHeads = 0;
    std::size_t rowHeads = 0;
    for (const auto cp : {smufl::kNoteheadBlack, smufl::kNoteheadHalf, smufl::kNoteheadWhole, smufl::kNoteheadXBlack, smufl::kNoteheadDiamondBlack})
    {
        pageHeads += glyphsOf(page, cp).size();
        rowHeads += glyphsOf(rowLayout, cp).size();
    }
    CHECK(pageHeads > 100);
    CHECK(rowHeads >= pageHeads); // (primitives that reach over a segment edge are in both segments)
}

// ---------------------------------------------------------------------------------------------
// Limits
// ---------------------------------------------------------------------------------------------

TEST_CASE("Standard: a hostile bar (many voices, beats, notes, extreme pitches) stays bounded", "[std-layout][limits]")
{
    ScoreBuilder b;
    std::vector<std::vector<Beat>> voices;
    for (int v = 0; v < 6; ++v)
    {
        std::vector<Beat> beats;
        for (int i = 0; i < 300; ++i)
        {
            std::vector<Note> notes;
            for (int k = 0; k < 64; ++k)
            {
                Note n;
                n.string = 1;
                n.midiPitch = (k * 7 + i) % 128;
                n.writtenPitch = SpelledPitch{(k + i) % 7, (k % 5) - 2, (k % 2 == 0) ? -2 : 12};
                if ((k + i) % 3 == 0)
                    n.tie = TieState::Both;
                notes.push_back(n);
            }
            Beat beat = beatOf(Rational(i, 512), Rational(1, 128), std::move(notes), 3);
            beat.duration = Rational(1, 512);
            beats.push_back(std::move(beat));
        }
        voices.push_back(std::move(beats));
    }
    b.bar(voices);
    b.bar(voices);
    const auto begin = std::chrono::steady_clock::now();
    const auto layout = mustLayout(b.score, standardSettings(900.0));
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
    CHECK(seconds < 30.0);
    CHECK(layout.ok());
    CHECK(layout.truncated); // beats beyond the limit of a bar were dropped
    std::size_t total = 0;
    for (const auto& sys : layout.systems)
    {
        CHECK(sys.primitives.size() <= sys.primitiveEstimate);
        CHECK(sys.primitives.size() <= kMaxLayoutSystemPrimitives);
        CHECK(sys.bounds.h < 100.0 * kSpPx);
        total += sys.primitives.size();
    }
    CHECK(total <= kMaxLayoutPrimitives);
    // A row of it as well.
    LayoutSettings row = standardSettings();
    row.mode = LayoutMode::Horizontal;
    const auto rowLayout = mustLayout(b.score, row);
    for (const auto& sys : rowLayout.systems)
        CHECK(sys.primitives.size() <= kMaxLayoutSystemPrimitives);
}

TEST_CASE("Standard: one huge chord with every accidental stays bounded", "[std-layout][limits]")
{
    ScoreBuilder b;
    std::vector<Note> notes;
    for (int k = 0; k < 64; ++k)
        notes.push_back(pitched(k % 7, (k % 5) - 2, 3 + (k % 3)));
    b.bar({{beatOf(Rational(0), Rational(1, 4), notes)}});
    const auto layout = mustLayout(b.score, standardSettings(900.0));
    REQUIRE(layout.ok());
    CHECK(layout.systems[0].primitives.size() <= layout.systems[0].primitiveEstimate);
    CHECK(layout.systems[0].bounds.h < 100.0 * kSpPx);
}

TEST_CASE("Standard: the layout can be cancelled", "[std-layout][limits]")
{
    ScoreBuilder b;
    for (int i = 0; i < 200; ++i)
        b.bar({quarterRun({pitched(G, 0, 4), pitched(A, 0, 4)})});
    CancellationToken token;
    token.cancel();
    CHECK_FALSE(layoutScore(b.score, standardSettings(), kMetrics, &token).has_value());
}

TEST_CASE("Standard: a score of many bars is laid out quickly and completely", "[std-layout][limits]")
{
    ScoreBuilder b;
    for (int i = 0; i < 3000; ++i)
        b.bar({quarterRun({pitched(G, 0, 4), pitched(A, 0, 4), pitched(B, 0, 4), pitched(C, 0, 5)})});
    const auto begin = std::chrono::steady_clock::now();
    const auto layout = mustLayout(b.score, standardSettings(900.0));
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
    CHECK(seconds < 30.0);
    CHECK_FALSE(layout.truncated);
    std::size_t bars = 0;
    for (const auto& sys : layout.systems)
        bars += sys.bars.size();
    CHECK(bars == 3000);
}

// ---------------------------------------------------------------------------------------------
// Golden snapshot
// ---------------------------------------------------------------------------------------------

TEST_CASE("Standard: staff.gp matches the golden snapshot", "[std-layout][golden]")
{
    auto loaded = loadFixture("staff");
    REQUIRE(loaded.ok());
    const auto layout = mustLayout(*loaded.score, standardSettings(700.0));
    const std::string actual = dumpLayout(layout);

    const auto golden = juce::File(juce::String::fromUTF8(TSS_FIXTURES_DIR)).getChildFile("staff.standard.layout.txt");

    // Set TSS_UPDATE_GOLDEN=1 to rewrite the file after a deliberate layout change; review the diff.
    if (juce::SystemStats::getEnvironmentVariable("TSS_UPDATE_GOLDEN", {}) == "1")
    {
        std::ofstream out(golden.getFullPathName().toStdString(), std::ios::binary | std::ios::trunc);
        out << actual;
    }

    REQUIRE(golden.existsAsFile());
    CHECK(withoutCarriageReturns(readTextFile(golden)) == actual);
}

TEST_CASE("Standard: the number of a bar stands at a fixed height; ink that would reach into it moves right", "[std-layout][extent]")
{
    // The second bar of each score is the one measured (the time signature of the first keeps its number clear anyway).
    const auto firstBar = [](ScoreBuilder& b) { b.bar({quarterRun({pitched(G, 0, 4), pitched(A, 0, 4), pitched(B, 0, 4), pitched(G, 0, 4)})}); };
    ScoreBuilder plain;
    firstBar(plain);
    plain.bar({quarterRun({pitched(B, 0, 4), pitched(C, 0, 5), pitched(D, 0, 5), pitched(C, 0, 5)})}); // stems down, inside
    ScoreBuilder tall;
    firstBar(tall);
    tall.bar({quarterRun({pitched(C, 0, 7), pitched(A, 0, 4), pitched(B, 0, 4), pitched(G, 0, 4)})});
    ScoreBuilder sharp;
    firstBar(sharp);
    sharp.bar({quarterRun({pitched(F, 1, 5), pitched(A, 0, 4), pitched(B, 0, 4), pitched(G, 0, 4)})});
    const auto number = [](const LayoutResult& layout)
    {
        int seen = 0;
        for (const auto& text : collect<Text>(layout))
            if (text.role == TextRole::BarNumber && ++seen == 2)
                return text;
        return Text{};
    };
    for (const ScoreBuilder* b : {&plain, &tall, &sharp})
    {
        const auto layout = mustLayout(b->score, standardSettings());
        const Text n = number(layout);
        // The same height whatever the notes are (the top line minus 0.7 u), and the band is tall enough for the digits.
        CHECK(n.y == Approx(layout.systems[0].staffTop - 0.7 * kUnit));
        CHECK(n.y - 0.8f * static_cast<float>(kUnit) >= layout.systems[0].bounds.y - 0.01f);
        // The ink of the bar starts right of the number when it would reach into it.
        const float numberRight = n.x + static_cast<float>(0.6 * 0.95 * kUnit);
        const float barX = layout.systems[0].bars[1].rect.x;
        float firstInk = 1.0e9f;
        for (const auto& g : glyphsOf(layout, smufl::kNoteheadBlack))
            if (g.x > barX)
                firstInk = std::min(firstInk, g.x);
        for (const auto& g : glyphsOf(layout, smufl::kAccidentalSharp))
            if (g.x > barX)
                firstInk = std::min(firstInk, g.x);
        if (b != &plain)
            CHECK(firstInk > numberRight);
    }
    // Only the bars that collide change horizontally: the first bar is the same in all three, and a bar that collides is wider.
    const auto a = mustLayout(plain.score, standardSettings());
    const auto t = mustLayout(tall.score, standardSettings());
    const auto s = mustLayout(sharp.score, standardSettings());
    CHECK(t.systems[0].bars[1].rect.x == Approx(a.systems[0].bars[1].rect.x));
    CHECK(s.systems[0].bars[1].rect.x == Approx(a.systems[0].bars[1].rect.x));
    CHECK(t.systems[0].bars[1].rect.w > a.systems[0].bars[1].rect.w);
    CHECK(s.systems[0].bars[1].rect.w > a.systems[0].bars[1].rect.w);
}

TEST_CASE("Standard: a beam of far ledger notes slants with the interval", "[std-layout][beam]")
{
    // Stems down from high notes: the ends are limited by the middle line, but the slope still follows the notes.
    const std::vector<double> t{0.0, 1.0};
    const auto lowsAB = std::vector<int>{16, 17};
    const auto descending = std::vector<int>{20, 17};
    const auto second = stdimpl::beamStemEnds(StemDirection::Down, 1, t, lowsAB, lowsAB);
    CHECK(second[1] - second[0] > 0.5); // a second: a visible slope, following the rising notes
    const auto fall = stdimpl::beamStemEnds(StemDirection::Down, 1, t, descending, descending);
    CHECK(fall[0] - fall[1] > second[1] - second[0] - 1.0e-9); // a steeper one for a bigger interval, descending
    CHECK(fall[0] > fall[1]);
    for (const auto& ends : {second, fall})
        for (const double e : ends)
            CHECK(e <= 4.0 + 1.0e-9); // the stems still reach the middle line
    // Equal ends are flat; a concave group (an inner note more extreme than both ends) is flat.
    const auto same = std::vector<int>{16, 16};
    CHECK(stdimpl::beamStemEnds(StemDirection::Down, 1, t, same, same)[0] == Approx(stdimpl::beamStemEnds(StemDirection::Down, 1, t, same, same)[1]));
    const std::vector<double> t3{0.0, 1.0, 2.0};
    const std::vector<int> concave{10, 4, 12};
    const auto ends = stdimpl::beamStemEnds(StemDirection::Down, 1, t3, concave, concave);
    CHECK(ends[0] == Approx(ends[2]));
    CHECK(ends[1] == Approx(ends[2]));
}

TEST_CASE("Standard: slides carry the label sl. over the heads, shift and legato", "[std-layout][tie]")
{
    ScoreBuilder b;
    Note shiftFrom = pitched(G, 0, 4);
    shiftFrom.string = 2;
    shiftFrom.fret = 1;
    shiftFrom.effects.slides = SlideFlag::kShift;
    Note shiftTo = pitched(A, 0, 4);
    shiftTo.string = 2;
    shiftTo.fret = 3;
    Note legatoFrom = pitched(B, 0, 4);
    legatoFrom.string = 1;
    legatoFrom.fret = 1;
    legatoFrom.effects.slides = SlideFlag::kLegato;
    Note legatoTo = pitched(C, 0, 5);
    legatoTo.string = 1;
    legatoTo.fret = 3;
    b.bar({{beatOf(Rational(0), Rational(1, 4), {shiftFrom}), beatOf(quarters(1), Rational(1, 4), {shiftTo}),
            beatOf(quarters(2), Rational(1, 4), {legatoFrom}), beatOf(quarters(3), Rational(1, 4), {legatoTo})}});
    const StdBar bar = measureBar(b.score);
    REQUIRE(bar.spans.size() == 2);
    CHECK(bar.spans[0].kind == StdSpanKind::Slide);
    CHECK(bar.spans[1].kind == StdSpanKind::LegatoSlide);
    const auto layout = mustLayout(b.score, standardSettings());
    int labels = 0;
    for (const auto& text : collect<Text>(layout))
        if (isTechniqueLabel(text) && text.utf8 == "sl.")
            ++labels;
    CHECK(labels == 2);
    CHECK(countFillPaths(layout) == 1); // the slur of the legato slide only
    CHECK(stdSpanCost(StdSpanKind::Slide, false) == 3);
    CHECK(stdSpanCost(StdSpanKind::LegatoSlide, false) == 4);
}

// ---------------------------------------------------------------------------------------------
// Review round 1
// ---------------------------------------------------------------------------------------------

TEST_CASE("Standard: a chord of many identical signs is cheap (columns are capped)", "[std-layout][limits]")
{
    // 16 voices with one beat of 64 notes that alternate C#4 and C4: 1024 signs at one onset, only two different ones.
    ScoreBuilder b;
    std::vector<std::vector<Beat>> voices;
    for (int v = 0; v < 16; ++v)
    {
        std::vector<Note> notes;
        for (int k = 0; k < 64; ++k)
            notes.push_back(pitched(C, k % 2, 4));
        voices.push_back({beatOf(Rational(0), Rational(1, 4), std::move(notes))});
    }
    for (int i = 0; i < 40; ++i)
        b.bar(voices);
    const auto begin = std::chrono::steady_clock::now();
    const auto layout = mustLayout(b.score, standardSettings(900.0));
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
    CHECK(seconds < 20.0);
    REQUIRE(layout.ok());
    for (const auto& sys : layout.systems)
        CHECK(sys.primitives.size() <= sys.primitiveEstimate);

    // Many different signs: never more than kMaxAccidentalColumns columns.
    std::vector<AccidentalItem> items;
    for (int position = -25; position <= 33; ++position)
        for (const auto kind : {AccidentalKind::Sharp, AccidentalKind::Flat, AccidentalKind::Natural})
            items.push_back({position, kind});
    const auto placed = placeAccidentals(items);
    REQUIRE(placed.size() == items.size());
    for (const auto& p : placed)
        CHECK(p.column < static_cast<int>(kMaxAccidentalColumns));
    // Identical signs share one place.
    const std::vector<AccidentalItem> same(500, AccidentalItem{4, AccidentalKind::Sharp});
    for (const auto& p : placeAccidentals(same))
    {
        CHECK(p.column == 0);
        CHECK(p.rightEdgeOffset == Approx(kAccidentalNoteGap));
    }
}

TEST_CASE("Standard: a rest that fills the bar is a whole-bar rest without dots, any other whole rest is not centred", "[std-layout][voice]")
{
    // 3/4 filled by a dotted half rest: a centred whole rest, no dot.
    ScoreBuilder b;
    b.bar({{beatOf(Rational(0), Rational(1, 2), {}, 1)}}, {}, Clef::G2, 3, 4);
    const StdBar filled = measureBar(b.score);
    REQUIRE(filled.beats.size() == 1);
    CHECK(filled.beats[0].wholeBarRest);
    CHECK(filled.beats[0].dots == 0);
    CHECK(filled.beats[0].restKind == 0);
    CHECK(glyphsOf(mustLayout(b.score, standardSettings()), smufl::kAugmentationDot).empty());

    // 6/4: a whole rest and a half rest: neither fills the bar.
    ScoreBuilder c;
    c.bar({{beatOf(Rational(0), Rational(1, 1), {}), beatOf(Rational(1, 1), Rational(1, 2), {})}}, {}, Clef::G2, 6, 4);
    const StdBar six = measureBar(c.score);
    REQUIRE(six.beats.size() == 2);
    CHECK_FALSE(six.beats[0].wholeBarRest);
    CHECK_FALSE(six.beats[1].wholeBarRest);
    const auto layout = mustLayout(c.score, standardSettings());
    const auto whole = glyphsOf(layout, smufl::kRestWhole);
    REQUIRE(whole.size() == 1);
    CHECK(whole[0].x < layout.systems[0].bars[0].rect.x + 0.3f * layout.systems[0].bars[0].rect.w); // at its onset, not centred
}

TEST_CASE("Standard: a unison is shared only by the same pitch and the same kind of head", "[std-layout][voice]")
{
    ScoreBuilder b;
    Note dead = pitched(G, 0, 4);
    dead.effects.deadNote = true;
    b.bar({{beatOf(Rational(0), Rational(1, 4), {pitched(C, 1, 5)}), beatOf(quarters(1), Rational(1, 4), {pitched(G, 0, 4)}),
            beatOf(quarters(2), Rational(1, 4), {pitched(C, 0, 5)})},
           {beatOf(Rational(0), Rational(1, 4), {pitched(C, 0, 5)}), beatOf(quarters(1), Rational(1, 4), {dead}),
            beatOf(quarters(2), Rational(1, 4), {pitched(C, 0, 5)})}});
    const StdBar bar = measureBar(b.score);
    REQUIRE(bar.beats.size() == 6);
    // C#5 over C5: the same position but not the same note.
    CHECK_FALSE(bar.beats[3].notes[0].shared);
    CHECK(bar.beats[3].dx > 0.0);
    // A dead note under a normal one.
    CHECK_FALSE(bar.beats[4].notes[0].shared);
    CHECK(bar.beats[4].dx > 0.0);
    // The same pitch and head: shared.
    CHECK(bar.beats[5].notes[0].shared);
    CHECK(bar.beats[5].dx == 0.0);
    // The natural of the lower voice is not lost: both signs are drawn.
    const auto layout = mustLayout(b.score, standardSettings());
    CHECK(glyphsOf(layout, smufl::kAccidentalSharp).size() == 1);
}

TEST_CASE("Standard: the sign of a note with ledger lines keeps clear of them", "[std-layout]")
{
    ScoreBuilder b;
    b.bar({{beatOf(Rational(0), Rational(1, 4), {pitched(C, 1, 4)})}});
    const auto layout = mustLayout(b.score, standardSettings());
    const auto sharps = glyphsOf(layout, smufl::kAccidentalSharp);
    REQUIRE(sharps.size() == 1);
    float ledgerLeft = 1.0e9f;
    for (const auto& line : horizontalLines(layout))
        if (line.x2 - line.x1 < 30.0f && line.y1 > layout.systems[0].staffBottom + 1.0f)
            ledgerLeft = std::min(ledgerLeft, line.x1);
    REQUIRE(ledgerLeft < 1.0e8f);
    const float signRight = sharps[0].x + 0.996f * static_cast<float>(kSpPx);
    CHECK(ledgerLeft - signRight >= 0.19f * static_cast<float>(kSpPx));
}

TEST_CASE("Standard: the label of a legato slide with a slur below counts as ink above the staff", "[std-layout][tie]")
{
    const auto bar = [](bool slide)
    {
        ScoreBuilder b;
        Note from = pitched(A, 0, 4); // (whole notes have no stem) stem up: the slur is below; the label above reaches over the top line
        from.string = 3;
        from.fret = 2;
        if (slide)
            from.effects.slides = SlideFlag::kLegato;
        Note to = pitched(B, 0, 4);
        to.string = 3;
        to.fret = 4;
        b.bar({{beatOf(Rational(0), Rational(1, 1), {from}), beatOf(Rational(1, 1), Rational(1, 1), {to})}}, {}, Clef::G2, 8, 4);
        return measureBar(b.score);
    };
    const StdBar plain = bar(false);
    const StdBar slid = bar(true);
    REQUIRE(slid.spans.size() == 1);
    CHECK(slid.spans[0].kind == StdSpanKind::LegatoSlide);
    CHECK(slid.spans[0].down); // low notes: stems up, the slur is below
    CHECK(slid.inkAbove > plain.inkAbove);
}

TEST_CASE("Standard: notes that are all cut by the limit are dropped, not drawn as rests", "[std-layout][limits]")
{
    ScoreBuilder b;
    std::vector<Beat> beats;
    for (int i = 0; i < 20; ++i)
    {
        std::vector<Note> notes;
        for (int k = 0; k < 64; ++k)
            notes.push_back(pitched(k % 7, 0, 3 + (k % 3)));
        Beat beat = beatOf(Rational(i, 32), Rational(1, 32), std::move(notes));
        beats.push_back(std::move(beat));
    }
    b.bar({beats});
    const StdBar bar = measureBar(b.score);
    CHECK(bar.truncated);
    CHECK(bar.beats.size() == kMaxStdNotesPerBar / 64); // 16 beats of 64 notes fit
    for (const auto& beat : bar.beats)
    {
        CHECK_FALSE(beat.rest);
        CHECK(beat.notes.size() == 64);
    }
}

TEST_CASE("Standard: repeat dots are in the 2nd and 3rd spaces of the five-line staff, and the count reads \"3x\"", "[std-layout][repeat]")
{
    ScoreBuilder b;
    b.bar({quarterRun({pitched(G, 0, 4), pitched(A, 0, 4), pitched(B, 0, 4), pitched(G, 0, 4)})});
    b.bar({quarterRun({pitched(B, 0, 4), pitched(C, 0, 5), pitched(D, 0, 5), pitched(C, 0, 5)})});
    b.score.masterBars[1].repeatStart = true;
    b.score.masterBars[1].repeatEndCount = 3;
    for (const NotationMode mode : {NotationMode::Standard, NotationMode::Both})
    {
        auto settings = standardSettings();
        settings.notation = mode;
        const auto layout = mustLayout(b.score, settings);
        const auto& sys = layout.systems[0];
        const auto dots = glyphsOf(layout, smufl::kRepeatDot);
        CHECK(dots.size() == (mode == NotationMode::Both ? 8u : 4u));
        for (const auto& staff : sys.staves)
        {
            const float centre = 0.5f * (staff.top + staff.bottom);
            // A five-line staff is 4 staff spaces high; the tab staff keeps its dots 1 u from the middle.
            const bool fiveLine = std::abs((staff.bottom - staff.top) - 4.0f * static_cast<float>(kSpPx)) < 0.01f;
            const float offset = fiveLine ? 0.5f * static_cast<float>(kSpPx) : static_cast<float>(kUnit);
            std::size_t above = 0;
            std::size_t below = 0;
            for (const auto& dot : dots)
            {
                above += std::abs(dot.y - (centre - offset)) < 0.01f ? 1 : 0;
                below += std::abs(dot.y - (centre + offset)) < 0.01f ? 1 : 0;
            }
            CHECK(above == 2);
            CHECK(below == 2);
        }
        std::size_t counts = 0;
        for (const auto& text : collect<Text>(layout))
            if (text.role == TextRole::RepeatCount)
            {
                CHECK(text.utf8 == "3x");
                ++counts;
            }
        CHECK(counts == 1);
    }
}

TEST_CASE("Standard: a key change at the start of a bar does not add padding beyond what the number needs", "[std-layout][extent]")
{
    // The distance from the right edge of the number to the first notehead of the bar (a high first note collides with it).
    const auto gap = [](bool keyChange)
    {
        ScoreBuilder b;
        b.bar({quarterRun({pitched(G, 0, 4), pitched(A, 0, 4), pitched(B, 0, 4), pitched(G, 0, 4)})});
        KeySignature key;
        key.accidentalCount = 3;
        // (Notes of A major, so that the key adds no accidental sign in front of the first note.)
        const int sharp = keyChange ? 1 : 0;
        b.bar({quarterRun({pitched(C, sharp, 7), pitched(A, 0, 4), pitched(B, 0, 4), pitched(G, sharp, 4)})}, keyChange ? key : KeySignature{});
        const auto layout = mustLayout(b.score, standardSettings());
        const auto& sys = layout.systems[0];
        float numberX = 0.0f;
        int seen = 0;
        for (const auto& text : collect<Text>(layout))
            if (text.role == TextRole::BarNumber && ++seen == 2)
                numberX = text.x;
        float firstHead = 1.0e9f;
        for (const auto& g : glyphsOf(layout, smufl::kNoteheadBlack))
            if (g.x > sys.bars[1].rect.x)
                firstHead = std::min(firstHead, g.x);
        return firstHead - (numberX + static_cast<float>(0.6 * 0.95 * kUnit));
    };
    CHECK(gap(false) > 0.0f);
    // The key change moves the number and the notes right together: the same clearance, not changeWidth more.
    CHECK(gap(true) == Approx(gap(false)).margin(0.6));
}
