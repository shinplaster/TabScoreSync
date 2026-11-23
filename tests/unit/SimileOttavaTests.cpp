// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// Phase 7a: the simile marks of a bar (GPIF Bar/SimileMark) and the octave lines of the standard notation (GPIF
// Beat/Ottavia), from the Guitar Pro 8 fixtures simile.gp and ottava.gp.

#include "TestSupport.h"

#include "core/layout/FontMetrics.h"
#include "core/layout/LayoutEngine.h"
#include "core/layout/SmuflMetrics.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <string>
#include <variant>
#include <vector>

using namespace tss::test;
using Catch::Approx;

namespace
{

LayoutResult layoutOf(const std::string& fixture, NotationMode notation, bool allTracks = false)
{
    auto loaded = loadFixture(fixture);
    REQUIRE(loaded.ok());
    LayoutSettings settings;
    settings.availableWidth = 1500.0;
    settings.notation = notation;
    if (allTracks)
        for (int t = 0; t < static_cast<int>(loaded.score->tracks.size()); ++t)
            settings.tracks.push(TrackView{t, notation});
    auto layout = layoutScore(*loaded.score, settings, FontMetrics::nominal());
    REQUIRE(layout.has_value());
    return std::move(*layout);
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

const BarLayout& barOf(const LayoutResult& layout, int masterBarIndex)
{
    for (const auto& system : layout.systems)
        for (const auto& bar : system.bars)
            if (bar.masterBarIndex == masterBarIndex)
                return bar;
    FAIL("bar not found");
    return layout.systems.front().bars.front();
}

/** The y of the note heads of a bar (black heads of the five-line staff), left to right. */
std::vector<float> headsOf(const LayoutResult& layout, int masterBarIndex)
{
    const auto& bar = barOf(layout, masterBarIndex);
    std::vector<std::pair<float, float>> heads;
    for (const auto& glyph : glyphsOf(layout, smufl::kNoteheadBlack))
        if (glyph.x >= bar.rect.x && glyph.x < bar.rect.x + bar.rect.w)
            heads.push_back({glyph.x, glyph.y});
    std::sort(heads.begin(), heads.end());
    std::vector<float> ys;
    for (const auto& head : heads)
        ys.push_back(head.second);
    return ys;
}

} // namespace

TEST_CASE("simile.gp: the simile marks and the empty bars they stand in", "[gpif][fixture][simile]")
{
    // Guitar and bass, 8 bars. Guitar: bars 2 and 3 are one-bar repeats, bars 6 and 7 a two-bar repeat; the bass plays
    // every bar.
    const auto loaded = loadFixture("simile");
    REQUIRE(loaded.ok());
    CHECK(loaded.warnings.empty());
    const auto& score = *loaded.score;
    REQUIRE(score.tracks.size() == 2);
    REQUIRE(score.masterBars.size() == 8);
    const auto& guitar = score.tracks[0].staves.at(0).bars;
    const std::vector<SimileMark> expected = {SimileMark::None,           SimileMark::Simple, SimileMark::Simple,
                                              SimileMark::None,           SimileMark::None,   SimileMark::FirstOfDouble,
                                              SimileMark::SecondOfDouble, SimileMark::None};
    for (std::size_t b = 0; b < 8; ++b)
    {
        CAPTURE(b);
        CHECK(guitar[b].simile == expected[b]);
        // Guitar Pro 8 writes no voice in a bar with a simile mark (the content is not copied).
        const bool hasBeats = !guitar[b].voices.empty() && !guitar[b].voices.front().beats.empty();
        CHECK(hasBeats == (expected[b] == SimileMark::None));
        CHECK(score.tracks[1].staves.at(0).bars[b].simile == SimileMark::None);
    }
}

TEST_CASE("ottava.gp: the octave lines of the beats", "[gpif][fixture][ottava]")
{
    // One guitar track, 8 bars of the same four quarter notes (string 1, frets 12 14 15 17).
    const auto loaded = loadFixture("ottava");
    REQUIRE(loaded.ok());
    CHECK(loaded.warnings.empty());
    const auto& bars = loaded.score->tracks.at(0).staves.at(0).bars;
    REQUIRE(bars.size() == 8);
    using O = Ottava;
    const std::vector<std::vector<O>> expected = {
        {O::None, O::None, O::None, O::None},         {O::Alta8, O::Alta8, O::Alta8, O::Alta8},
        {O::Bassa8, O::Bassa8, O::Bassa8, O::Bassa8}, {O::Alta15, O::Alta15, O::None, O::None},
        {O::None, O::None, O::Bassa15, O::Bassa15},   {O::None, O::None, O::Alta8, O::Alta8},
        {O::Alta8, O::Alta8, O::None, O::None},       {O::None, O::None, O::None, O::None}};
    for (std::size_t b = 0; b < 8; ++b)
    {
        CAPTURE(b);
        const auto& beats = bars[b].voices.at(0).beats;
        REQUIRE(beats.size() == 4);
        for (std::size_t k = 0; k < 4; ++k)
        {
            CHECK(beats[k].effects.ottava == expected[b][k]);
            // The written pitch and the sound do not include the octave line.
            REQUIRE(beats[k].notes.size() == 1);
            CHECK(beats[k].notes[0].midiPitch == bars[0].voices.at(0).beats[k].notes[0].midiPitch);
        }
    }
}

TEST_CASE("simile.gp: the simile signs are drawn as Guitar Pro 8 draws them", "[layout][simile]")
{
    const auto layout = layoutOf("simile", NotationMode::Both, true);
    // The guitar shows both staves: the one-bar sign of bars 2 and 3 on each, the two-bar sign once per staff.
    const auto one = glyphsOf(layout, smufl::kRepeat1Bar);
    const auto two = glyphsOf(layout, smufl::kRepeat2Bars);
    REQUIRE(one.size() == 4);
    REQUIRE(two.size() == 2);
    // The one-bar sign is in the middle of its bar; the two-bar sign on the bar line between bars 6 and 7.
    const float scale = one[0].size / 4.0f;
    const auto& bar2 = barOf(layout, 1).rect;
    CHECK(one[0].x + scale * smufl::kRepeat1BarBox.centreX() == Approx(bar2.x + 0.5f * bar2.w).margin(0.5));
    const auto& bar6 = barOf(layout, 5).rect;
    CHECK(two[0].x + scale * smufl::kRepeat2BarsBox.centreX() == Approx(bar6.x + bar6.w).margin(0.5));
}

TEST_CASE("ottava.gp: the notes under an octave line move by an octave and the lines are drawn", "[layout][ottava]")
{
    const auto layout = layoutOf("ottava", NotationMode::Both);
    const auto plain = headsOf(layout, 0);
    REQUIRE(plain.size() == 4);
    const auto& five = layout.systems.front().staves.front(); // the five-line staff (above the tab staff)
    const float octave = 3.5f * (five.bottom - five.top) / 4.0f; // seven steps of half a staff space
    const auto expectShift = [&](int bar, std::vector<int> octaves)
    {
        CAPTURE(bar);
        const auto heads = headsOf(layout, bar);
        REQUIRE(heads.size() == 4);
        for (std::size_t i = 0; i < 4; ++i)
            CHECK(heads[i] - plain[i] == Approx(-octaves[i] * octave).margin(0.6));
    };
    expectShift(1, {-1, -1, -1, -1}); // 8va: drawn an octave lower (y grows downward)
    expectShift(2, {1, 1, 1, 1});     // 8vb: an octave higher
    expectShift(3, {-2, -2, 0, 0});   // 15ma on beats 1-2
    expectShift(4, {0, 0, 2, 2});     // 15mb on beats 3-4
    expectShift(5, {0, 0, -1, -1});   // 8va from bar 6 beat 3 ...
    expectShift(6, {-1, -1, 0, 0});   // ... to bar 7 beat 2

    // One label per run: two 8va runs (bar 2, bars 6-7 as one), one of each other kind.
    CHECK(glyphsOf(layout, smufl::kOttavaAlta).size() == 2);
    CHECK(glyphsOf(layout, smufl::kOttavaBassaVb).size() == 1);
    CHECK(glyphsOf(layout, smufl::kQuindicesimaAlta).size() == 1);
    CHECK(glyphsOf(layout, smufl::kQuindicesimaBassaMb).size() == 1);
    // 8va above the five-line staff, 8vb below it.
    const auto& system = layout.systems.front();
    REQUIRE_FALSE(system.staves.empty());
    const float stdTop = system.staves.front().top;
    const float stdBottom = system.staves.front().bottom;
    for (const auto& glyph : glyphsOf(layout, smufl::kOttavaAlta))
        CHECK(glyph.y < stdTop);
    for (const auto& glyph : glyphsOf(layout, smufl::kOttavaBassaVb))
        CHECK(glyph.y > stdBottom);
    // The tab staff is not shifted, and the tab alone has no octave lines.
    CHECK(glyphsOf(layoutOf("ottava", NotationMode::Tab), smufl::kOttavaAlta).empty());
}
