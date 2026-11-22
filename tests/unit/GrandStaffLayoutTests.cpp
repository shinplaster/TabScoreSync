// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// Phase 6a stage 2: tracks without strings (standard notation only) and the grand staff (a track with several staves).

#include "TestSupport.h"

#include "core/layout/BarHitTest.h"
#include "core/layout/CursorMapping.h"
#include "core/layout/FontMetrics.h"
#include "core/layout/LayoutDump.h"
#include "core/layout/LayoutEngine.h"
#include "core/layout/PrimitiveBounds.h"
#include "core/layout/SmuflMetrics.h"
#include "core/layout/StandardStaff.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <string>
#include <variant>
#include <vector>

using namespace tss::test;
using Catch::Approx;

namespace
{

const FontMetrics kMetrics = FontMetrics::nominal();
constexpr double kUnit = 11.0; // page units per u at the default staff spacing and zoom 1

LayoutSettings settingsFor(NotationMode mode = NotationMode::Standard, double width = 900.0,
                           LayoutMode layoutMode = LayoutMode::Page)
{
    LayoutSettings settings;
    settings.notation = mode;
    settings.availableWidth = width;
    settings.mode = layoutMode;
    return settings;
}

LayoutResult mustLayout(const ScoreModel& score, const LayoutSettings& settings)
{
    auto result = layoutScore(score, settings, kMetrics);
    REQUIRE(result.has_value());
    return std::move(*result);
}

template<typename T> std::vector<T> collectIn(const SystemLayout& system)
{
    std::vector<T> out;
    for (const auto& primitive : system.primitives)
        if (const auto* p = std::get_if<T>(&primitive))
            out.push_back(*p);
    return out;
}

std::size_t countGlyphs(const std::vector<Primitive>& primitives, std::uint32_t codepoint)
{
    std::size_t count = 0;
    for (const auto& primitive : primitives)
        if (const auto* g = std::get_if<Glyph>(&primitive))
            count += g->codepoint == codepoint ? 1 : 0;
    return count;
}

Note pitched(int midi)
{
    Note n;
    n.string = 0;
    n.fret = 0;
    n.midiPitch = midi;
    return n;
}

Beat beatAt(Rational start, Rational value, std::vector<Note> notes)
{
    Beat beat;
    beat.start = start;
    beat.noteValue = value;
    beat.duration = value;
    beat.isRest = notes.empty();
    beat.notes = std::move(notes);
    return beat;
}

/** Quarter notes of the given pitches, one beat each. */
std::vector<Beat> quarters(std::initializer_list<int> pitches)
{
    std::vector<Beat> beats;
    int i = 0;
    for (const int midi : pitches)
        beats.push_back(beatAt(Rational(i++, 4), Rational(1, 4), {pitched(midi)}));
    return beats;
}

std::vector<Beat> eighths(int first, int count)
{
    std::vector<Beat> beats;
    for (int i = 0; i < count; ++i)
        beats.push_back(beatAt(Rational(i, 8), Rational(1, 8), {pitched(first + i)}));
    return beats;
}

/** A piano: an instrument without strings, `staffCount` staves (G clef for the first, F clef for the others). */
struct PianoBuilder
{
    ScoreModel score;

    explicit PianoBuilder(std::size_t staffCount = 2)
    {
        Track track;
        track.name = "Piano";
        track.instrument = InstrumentKind::Other;
        track.tabCapable = false;
        track.staves.resize(staffCount);
        score.tracks.push_back(std::move(track));
    }

    PianoBuilder& bar(std::vector<std::vector<Beat>> perStaff, int keyCount = 0, std::vector<Clef> clefs = {})
    {
        MasterBar master;
        master.keySig.accidentalCount = keyCount;
        score.masterBars.push_back(master);
        auto& staves = score.tracks[0].staves;
        for (std::size_t s = 0; s < staves.size(); ++s)
        {
            Bar b;
            b.clef = s < clefs.size() ? clefs[s] : (s == 0 ? Clef::G2 : Clef::F4);
            if (s < perStaff.size() && !perStaff[s].empty())
            {
                Voice voice;
                voice.beats = perStaff[s];
                b.voices.push_back(std::move(voice));
            }
            staves[s].bars.push_back(std::move(b));
        }
        return *this;
    }
};

/** A plain grand staff of `bars` bars: quarters in the right hand, half notes in the left. */
PianoBuilder plainPiano(int bars, int keyCount = 0)
{
    PianoBuilder b;
    for (int i = 0; i < bars; ++i)
        b.bar({quarters({72, 74, 76, 77}),
               {beatAt(Rational(0, 1), Rational(1, 2), {pitched(48)}), beatAt(Rational(1, 2), Rational(1, 2), {pitched(55)})}},
              keyCount);
    return b;
}

/** The vertical gap between the two staves of the first system (page units). */
float gapOfFirstSystem(const LayoutResult& layout)
{
    REQUIRE_FALSE(layout.systems.empty());
    const auto& staves = layout.systems.front().staves;
    REQUIRE(staves.size() >= 2);
    return staves[1].top - staves[0].bottom;
}

} // namespace

TEST_CASE("Stringless track: one five-line staff, no TAB clef and no string names, whatever the mode", "[grand]")
{
    auto b = PianoBuilder(1);
    b.bar({quarters({60, 62, 64, 65})});
    b.score.tracks[0].tuningMidi = {64, 59, 55, 50, 45, 40}; // (a placeholder tuning that a piano must not turn into a tab)

    std::string reference;
    for (const NotationMode mode : {NotationMode::Tab, NotationMode::Standard, NotationMode::Both})
    {
        CAPTURE(static_cast<int>(mode));
        const auto layout = mustLayout(b.score, settingsFor(mode));
        REQUIRE(layout.ok());
        CHECK(layout.stringCount == 0);
        REQUIRE_FALSE(layout.systems.empty());
        REQUIRE(layout.systems.front().staves.size() == 1);
        CHECK(layout.systems.front().staves.front().kind == StaffKind::Standard);
        const auto& sys = layout.systems.front();
        CHECK(countGlyphs(sys.primitives, smufl::kTab6StringClef) == 0);
        CHECK(countGlyphs(sys.primitives, smufl::kTab4StringClef) == 0);
        CHECK(countGlyphs(sys.primitives, smufl::kGClef) == 1);
        for (const auto& text : collectIn<Text>(sys))
            CHECK(text.role != TextRole::TuningName);
        const auto dump = dumpLayout(layout);
        if (reference.empty())
            reference = dump;
        CHECK(dump == reference); // the notation setting changes nothing
    }
}

TEST_CASE("Grand staff: two five-line staves, a gap, a brace, both clefs on every system", "[grand]")
{
    auto b = plainPiano(12, 2);
    const auto layout = mustLayout(b.score, settingsFor());
    REQUIRE(layout.ok());
    REQUIRE(layout.systems.size() > 1);
    CHECK(dumpLayout(layout).substr(0, dumpLayout(layout).find('\n')).find(" staves=standard,standard") != std::string::npos);
    for (const auto& sys : layout.systems)
    {
        REQUIRE(sys.staves.size() == 2);
        CHECK(sys.staves[0].kind == StaffKind::Standard);
        CHECK(sys.staves[1].kind == StaffKind::Standard);
        CHECK(sys.staves[0].staffIndex == 0);
        CHECK(sys.staves[1].staffIndex == 1);
        CHECK(sys.staves[0].bottom - sys.staves[0].top == Approx(4.0 * kStdSpace * kUnit));
        CHECK(sys.staves[1].bottom - sys.staves[1].top == Approx(4.0 * kStdSpace * kUnit));
        CHECK(sys.staves[1].top - sys.staves[0].bottom >= 4.3f * static_cast<float>(kUnit) - 0.01f);
        CHECK(sys.staffTop == sys.staves.front().top);
        CHECK(sys.staffBottom == sys.staves.back().bottom);
        CHECK(countGlyphs(sys.primitives, smufl::kGClef) == 1);
        CHECK(countGlyphs(sys.primitives, smufl::kFClef) == 1);
        CHECK(countGlyphs(sys.primitives, smufl::kTab6StringClef) == 0);

        // The brace: a filled path left of the staff lines.
        std::size_t braces = 0;
        float lineLeft = 1.0e9f;
        for (const auto& line : collectIn<Line>(sys))
            if (line.y1 == line.y2)
                lineLeft = std::min(lineLeft, std::min(line.x1, line.x2));
        for (const auto& path : collectIn<Path>(sys))
            if (path.fill && primitiveInkBounds(Primitive{path}).right() <= lineLeft + 0.01f &&
                primitiveInkBounds(Primitive{path}).h > 2.0f * static_cast<float>(kUnit))
                ++braces;
        CHECK(braces == 1);
        // One line joins the staves at their left edge.
        bool joined = false;
        for (const auto& line : collectIn<Line>(sys))
            joined = joined || (line.x1 == line.x2 && line.y1 == Approx(sys.staves[0].top) && line.y2 == Approx(sys.staves[1].bottom));
        CHECK(joined);
    }
}

TEST_CASE("Grand staff: the key signature is on both staves of every system", "[grand]")
{
    // (Two sharps: each staff draws two accidental glyphs next to its clef; compare with a score in C major.)
    const auto withKey = mustLayout(plainPiano(8, 2).score, settingsFor());
    const auto without = mustLayout(plainPiano(8, 0).score, settingsFor());
    REQUIRE(withKey.ok());
    REQUIRE(without.ok());
    const auto count = [](const LayoutResult& layout)
    {
        std::size_t n = 0;
        for (const auto& primitive : layout.systems.front().primitives)
            if (const auto* g = std::get_if<Glyph>(&primitive))
                n += (g->codepoint == 0xE262) ? 1 : 0; // the sharp
        return n;
    };
    CHECK(count(withKey) - count(without) >= 4); // two sharps on each of the two staves (the notes add none)
}

TEST_CASE("Grand staff: ink between the staves widens the gap", "[grand]")
{
    const auto plain = mustLayout(plainPiano(1).score, settingsFor());
    // Notes far below the upper staff and far above the lower one: ledger lines that reach into the gap.
    PianoBuilder b;
    b.bar({quarters({36, 36, 36, 36}), quarters({84, 84, 84, 84})});
    const auto crowded = mustLayout(b.score, settingsFor());
    REQUIRE(plain.ok());
    REQUIRE(crowded.ok());
    CHECK(gapOfFirstSystem(crowded) > gapOfFirstSystem(plain) + 2.0f * static_cast<float>(kUnit));
    // and the ink does not overlap: the lowest ledger line of the upper staff is above the top ledger of the lower one
    for (const auto& sys : crowded.systems)
        CHECK(sys.staves[1].top > sys.staves[0].bottom);
}

TEST_CASE("Grand staff: the staves share one column per onset (the union of their onsets)", "[grand]")
{
    // The upper staff has quarters, the lower one eighths: eight columns, and an onset that only one staff has is a column too.
    PianoBuilder b;
    b.bar({quarters({72, 74, 76, 77}), eighths(48, 8)});
    const auto layout = mustLayout(b.score, settingsFor(NotationMode::Standard, 900.0, LayoutMode::Horizontal));
    REQUIRE(layout.ok());
    REQUIRE(layout.systems.size() >= 1);
    const auto& sys = layout.systems.front();
    REQUIRE(sys.bars.size() == 1);
    REQUIRE(sys.bars[0].beats.size() == 8);
    for (std::size_t i = 1; i < sys.bars[0].beats.size(); ++i)
        CHECK(sys.bars[0].beats[i].x > sys.bars[0].beats[i - 1].x);

    // Every notehead of the lower staff is centred on one of the columns.
    const float lowerTop = sys.staves[1].top - 3.0f * static_cast<float>(kUnit);
    std::size_t lowerHeads = 0;
    std::size_t upperHeads = 0;
    for (const auto& glyph : collectIn<Glyph>(sys))
    {
        if (glyph.codepoint != smufl::kNoteheadBlack)
            continue;
        if (glyph.y < lowerTop)
        {
            ++upperHeads;
            continue;
        }
        ++lowerHeads;
        const float centre = glyph.x + 0.5f * 1.18f * static_cast<float>(kStdSpace * kUnit);
        bool onColumn = false;
        for (const auto& beat : sys.bars[0].beats)
            onColumn = onColumn || std::abs(beat.x - centre) < 1.0f;
        CHECK(onColumn);
    }
    CHECK(upperHeads == 4);
    CHECK(lowerHeads == 8);

    // An onset that only the lower staff has still makes a column.
    PianoBuilder lowerOnly;
    lowerOnly.bar({{beatAt(Rational(0, 1), Rational(1, 1), {pitched(72)})}, eighths(48, 8)});
    const auto layout2 = mustLayout(lowerOnly.score, settingsFor());
    REQUIRE(layout2.ok());
    CHECK(layout2.systems.front().bars[0].beats.size() == 8);
}

TEST_CASE("Grand staff: the dynamics of each staff hang under that staff", "[grand]")
{
    PianoBuilder b;
    auto upper = quarters({72, 74, 76, 77});
    upper[0].dynamic = Dynamic::P;
    for (std::size_t i = 1; i < upper.size(); ++i)
        upper[i].dynamic = Dynamic::P;
    auto lower = quarters({48, 50, 52, 53});
    for (auto& beat : lower)
        beat.dynamic = Dynamic::FFF;
    b.bar({upper, lower});
    const auto layout = mustLayout(b.score, settingsFor());
    REQUIRE(layout.ok());
    const auto& sys = layout.systems.front();
    std::size_t between = 0;
    std::size_t below = 0;
    std::size_t elsewhere = 0;
    for (const auto& glyph : collectIn<Glyph>(sys))
    {
        const bool dynamicGlyph = glyph.codepoint >= 0xE520 && glyph.codepoint <= 0xE54F;
        if (!dynamicGlyph)
            continue;
        if (glyph.y > sys.staves[0].bottom && glyph.y < sys.staves[1].top)
            ++between;
        else if (glyph.y > sys.staves[1].bottom)
            ++below;
        else
            ++elsewhere;
    }
    CHECK(between >= 1); // the top staff's, in the gap
    CHECK(below >= 1);   // the lower staff's, under the lower staff
    CHECK(elsewhere == 0);
    // The row fits into the gap: nothing collides, so the gap is the plain one.
    CHECK(gapOfFirstSystem(layout) == Approx(4.3 * kUnit).margin(0.01));
    // and the system reaches below the lower staff's dynamics
    CHECK(sys.bounds.bottom() > sys.staves[1].bottom + 2.0f * static_cast<float>(kUnit));
}

TEST_CASE("Grand staff: the gap is the same in every system, with or without dynamics", "[grand]")
{
    PianoBuilder b;
    for (int i = 0; i < 12; ++i)
    {
        auto upper = quarters({72, 74, 76, 77});
        auto lower = quarters({48, 50, 52, 53});
        const Dynamic dynamic = (i >= 4 && i < 8) ? Dynamic::MF : Dynamic::P; // (the first system shows one at its start only)
        for (auto& beat : upper)
            beat.dynamic = dynamic;
        for (auto& beat : lower)
            beat.dynamic = dynamic;
        if (i >= 4 && i < 8)
            upper[0].effects.hairpin = HairpinKind::Crescendo;
        b.bar({upper, lower});
    }
    for (const LayoutMode layoutMode : {LayoutMode::Page, LayoutMode::Horizontal})
    {
        const auto layout = mustLayout(b.score, settingsFor(NotationMode::Standard, 900.0, layoutMode));
        REQUIRE(layout.ok());
        for (const auto& sys : layout.systems)
        {
            REQUIRE(sys.staves.size() == 2);
            CHECK(sys.staves[1].top - sys.staves[0].bottom == Approx(4.3 * kUnit).margin(0.01));
        }
    }
}

TEST_CASE("Grand staff: the gap grows where the ink would really collide", "[grand]")
{
    PianoBuilder plain;
    plain.bar({quarters({72, 74, 76, 77}), quarters({48, 50, 52, 53})});
    // The upper staff has a dynamic and the lower staff reaches high above its top line.
    PianoBuilder crowded;
    {
        auto upper = quarters({72, 74, 76, 77});
        upper[0].dynamic = Dynamic::P;
        crowded.bar({upper, quarters({79, 81, 83, 84})}, 0, {Clef::G2, Clef::F4});
    }
    const auto a = mustLayout(plain.score, settingsFor());
    const auto c = mustLayout(crowded.score, settingsFor());
    REQUIRE(a.ok());
    REQUIRE(c.ok());
    CHECK(gapOfFirstSystem(a) == Approx(4.3 * kUnit).margin(0.01));
    CHECK(gapOfFirstSystem(c) > gapOfFirstSystem(a) + 1.0f * static_cast<float>(kUnit));
    // The dynamic is still clear of the lower staff's notes: its row ends above where the lower ink begins.
    const auto& sys = c.systems.front();
    for (const auto& glyph : collectIn<Glyph>(sys))
        if (glyph.codepoint >= 0xE520 && glyph.codepoint <= 0xE54F && glyph.y < sys.staves[1].bottom) // (the upper staff's)
            CHECK(glyph.y < sys.staves[1].top - 1.0f * static_cast<float>(kUnit));
}

TEST_CASE("Grand staff: a hairpin of the lower staff is drawn under the lower staff", "[grand]")
{
    PianoBuilder b;
    auto lower = quarters({48, 50, 52, 53});
    lower[0].effects.hairpin = HairpinKind::Crescendo;
    lower[1].effects.hairpin = HairpinKind::Crescendo;
    lower[2].effects.hairpin = HairpinKind::Crescendo;
    b.bar({quarters({72, 74, 76, 77}), lower});
    const auto layout = mustLayout(b.score, settingsFor());
    REQUIRE(layout.ok());
    const auto& sys = layout.systems.front();
    std::size_t under = 0;
    std::size_t gap = 0;
    for (const auto& line : collectIn<Line>(sys))
    {
        if (line.x1 == line.x2 || line.y1 == line.y2)
            continue; // (a hairpin is two slanted lines)
        if (line.y1 > sys.staves[1].bottom && line.y2 > sys.staves[1].bottom)
            ++under;
        else if (line.y1 > sys.staves[0].bottom && line.y2 < sys.staves[1].top)
            ++gap;
    }
    CHECK(under == 2);
    CHECK(gap == 0); // the upper staff has none
    CHECK(sys.bounds.bottom() > sys.staves[1].bottom + 2.0f * static_cast<float>(kUnit));
    CHECK(gapOfFirstSystem(layout) == Approx(4.3 * kUnit).margin(0.01));
}

TEST_CASE("Grand staff: a clef change on one staff makes room on both and is drawn on that staff only", "[grand]")
{
    const auto notes = [] { return quarters({60, 62, 64, 65}); };
    PianoBuilder plain;
    plain.bar({notes(), notes()});
    plain.bar({notes(), notes()});
    PianoBuilder changed;
    changed.bar({notes(), notes()});
    changed.bar({notes(), notes()}, 0, {Clef::G2, Clef::G2}); // the lower staff goes from the F clef to the G clef
    const auto settings = settingsFor(NotationMode::Standard, 900.0, LayoutMode::Horizontal);
    const auto a = mustLayout(plain.score, settings);
    const auto c = mustLayout(changed.score, settings);
    REQUIRE(a.ok());
    REQUIRE(c.ok());
    const auto& barsA = a.systems.front().bars;
    const auto& barsC = c.systems.front().bars;
    REQUIRE(barsA.size() == 2);
    REQUIRE(barsC.size() == 2);
    CHECK(barsC[1].rect.w > barsA[1].rect.w + 1.0f); // the change takes room, for both staves
    // The G clef appears at the start of the upper staff and as the change on the lower one: twice; the F clef once.
    std::size_t g = 0;
    std::size_t f = 0;
    for (const auto& sys : c.systems)
    {
        g += countGlyphs(sys.primitives, smufl::kGClef);
        f += countGlyphs(sys.primitives, smufl::kFClef);
    }
    CHECK(g == 2);
    CHECK(f == 1);
}

TEST_CASE("Grand staff: each staff has its own bar lines", "[grand]")
{
    const auto layout = mustLayout(plainPiano(4).score, settingsFor());
    REQUIRE(layout.ok());
    const auto& sys = layout.systems.front();
    std::size_t through = 0;
    std::size_t upper = 0;
    std::size_t lower = 0;
    for (const auto& line : collectIn<Line>(sys))
    {
        if (line.x1 != line.x2 || line.x1 <= sys.bars.front().rect.x + 5.0f)
            continue;
        if (line.y1 == Approx(sys.staves[0].top) && line.y2 == Approx(sys.staves[1].bottom))
            ++through;
        if (line.y1 == Approx(sys.staves[0].top) && line.y2 == Approx(sys.staves[0].bottom))
            ++upper;
        if (line.y1 == Approx(sys.staves[1].top) && line.y2 == Approx(sys.staves[1].bottom))
            ++lower;
    }
    CHECK(through == 0); // (kGrandStaffConnectBarLines is off: Guitar Pro 8 draws a line per staff)
    CHECK(upper >= sys.bars.size()); // one line at the end of each bar (the final one is two lines)
    CHECK(lower >= sys.bars.size());
}

TEST_CASE("Grand staff: the bar number and the repeat count are written once, above the top staff", "[grand]")
{
    PianoBuilder b;
    for (int i = 0; i < 2; ++i)
        b.bar({quarters({72, 74, 76, 77}), quarters({48, 50, 52, 53})});
    b.score.masterBars[1].repeatEndCount = 3;
    const auto layout = mustLayout(b.score, settingsFor());
    REQUIRE(layout.ok());
    const auto& sys = layout.systems.front();
    std::size_t numbers = 0;
    std::size_t counts = 0;
    for (const auto& text : collectIn<Text>(sys))
    {
        if (text.role == TextRole::BarNumber)
        {
            ++numbers;
            CHECK(text.y < sys.staves[0].top);
        }
        if (text.role == TextRole::RepeatCount)
        {
            ++counts;
            CHECK(text.y < sys.staves[0].top);
        }
    }
    CHECK(numbers == 2);
    CHECK(counts == 1);
    // The repeat dots are on both staves: four on the closing line of each.
    CHECK(countGlyphs(sys.primitives, smufl::kRepeatDot) == 4);
}

TEST_CASE("Grand staff: Row layout, its pinned header and the cursor and hit test", "[grand]")
{
    auto b = plainPiano(10, 1);
    auto settings = settingsFor(NotationMode::Standard, 900.0, LayoutMode::Horizontal);
    const auto layout = mustLayout(b.score, settings);
    REQUIRE(layout.ok());
    REQUIRE(layout.pinnedHeader.has_value());
    const auto& header = *layout.pinnedHeader;
    CHECK(header.staves == layout.systems.front().staves);
    CHECK(countGlyphs(header.primitives, smufl::kGClef) == 1);
    CHECK(countGlyphs(header.primitives, smufl::kFClef) == 1);
    std::size_t fills = 0;
    for (const auto& path : collectIn<Path>(header))
        fills += path.fill ? 1 : 0;
    CHECK(fills == 1); // the brace
    CHECK(layout.pinnedHeaderWidth > 0.0f);
    CHECK(layout.pinnedHeaderWidth <= layout.headerWidth + 0.01f);

    const auto& sys = layout.systems.front();
    const auto cursor = locateCursor(layout, sys.bars[1].masterBarIndex, 1.0);
    REQUIRE(cursor.has_value());
    CHECK(cursor->lineTop == sys.staves[0].top);
    CHECK(cursor->lineBottom == sys.staves[1].bottom);
    const float x = sys.bars[1].rect.x + 2.0f;
    for (const float y : {sys.staves[0].top + 2.0f, sys.staves[0].bottom + 3.0f, 0.5f * (sys.staves[0].bottom + sys.staves[1].top),
                          sys.staves[1].top + 2.0f, sys.staves[1].bottom - 2.0f})
    {
        const auto hit = hitTestBar(layout, x, y);
        REQUIRE(hit.has_value());
        CHECK(*hit == sys.bars[1].masterBarIndex);
    }
}

TEST_CASE("Grand staff: a track with strings and two staves is standard notation only, in every mode", "[grand]")
{
    PianoBuilder b;
    b.score.tracks[0].tabCapable = true;
    b.score.tracks[0].instrument = InstrumentKind::Guitar;
    b.score.tracks[0].tuningMidi = {64, 59, 55, 50, 45, 40};
    b.bar({quarters({72, 74, 76, 77}), quarters({48, 50, 52, 53})});
    std::string reference;
    for (const NotationMode mode : {NotationMode::Tab, NotationMode::Standard, NotationMode::Both})
    {
        const auto layout = mustLayout(b.score, settingsFor(mode));
        REQUIRE(layout.ok());
        CHECK(layout.stringCount == 0);
        REQUIRE(layout.systems.front().staves.size() == 2);
        CHECK(layout.systems.front().staves[1].kind == StaffKind::Standard);
        CHECK(countGlyphs(layout.systems.front().primitives, smufl::kTab6StringClef) == 0);
        const auto dump = dumpLayout(layout);
        if (reference.empty())
            reference = dump;
        CHECK(dump == reference);
    }
}

TEST_CASE("Grand staff: the worst case of a bar fits into a system", "[grand][limits]")
{
    STATIC_REQUIRE(kMaxGrandBarPrimitives + systemPrimitiveOverhead(kMaxLayoutStaves) <= kMaxLayoutSystemPrimitives);
    STATIC_REQUIRE(systemPrimitiveOverhead(1) == kMaxSystemFixedPrimitives);
    STATIC_REQUIRE(systemPrimitiveOverhead(2) == kMaxSystemFixedPrimitives);
    STATIC_REQUIRE(systemPrimitiveOverhead(8) == 14 * 8 + 4);
}

TEST_CASE("Grand staff: eight staves of 512 beats stay within the primitive limits", "[grand][limits]")
{
    PianoBuilder b(8);
    std::vector<std::vector<Beat>> perStaff;
    for (int s = 0; s < 8; ++s)
    {
        std::vector<Beat> beats;
        for (int i = 0; i < 512; ++i)
        {
            std::vector<Note> notes;
            for (int k = 0; k < 8; ++k)
                notes.push_back(pitched(20 + ((i * 7 + k * 13 + s * 5) % 100)));
            Beat beat = beatAt(Rational(i, 512), Rational(1, 128), std::move(notes));
            beat.dots = 3;
            beat.duration = Rational(1, 512);
            beat.dynamic = static_cast<Dynamic>((i + s) % 8); // (a dynamic and a hairpin on nearly every beat of every staff)
            beat.effects.hairpin = (i / 3) % 2 == 0 ? HairpinKind::Crescendo : HairpinKind::Decrescendo;
            beats.push_back(std::move(beat));
        }
        perStaff.push_back(std::move(beats));
    }
    b.bar(perStaff);
    b.bar(perStaff);
    const auto check = [&](const LayoutResult& layout)
    {
        CHECK(layout.ok());
        CHECK(layout.truncated);
        std::size_t total = 0;
        for (const auto& sys : layout.systems)
        {
            CHECK(sys.staves.size() == 8);
            CHECK(sys.primitives.size() <= sys.primitiveEstimate);
            CHECK(sys.primitives.size() <= kMaxLayoutSystemPrimitives);
            total += sys.primitives.size();
        }
        CHECK(total <= kMaxLayoutPrimitives);
    };
    const auto begin = std::chrono::steady_clock::now();
    check(mustLayout(b.score, settingsFor()));
    check(mustLayout(b.score, settingsFor(NotationMode::Standard, 900.0, LayoutMode::Horizontal)));
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
    CHECK(seconds < 60.0);
}

TEST_CASE("Grand staff: the layout can be cancelled and a track with more staves than the limit is cut off", "[grand][limits]")
{
    PianoBuilder b(12);
    for (int i = 0; i < 200; ++i)
        b.bar(std::vector<std::vector<Beat>>(12, quarters({60, 62, 64, 65})));
    const auto full = mustLayout(b.score, settingsFor());
    REQUIRE(full.ok());
    CHECK(full.systems.front().staves.size() == static_cast<std::size_t>(kMaxLayoutStaves));

    CancellationToken token;
    token.cancel();
    const auto cancelled = layoutScore(b.score, settingsFor(), kMetrics, &token);
    CHECK_FALSE(cancelled.has_value());
}
