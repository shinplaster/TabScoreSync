// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/notation/Accidentals.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <vector>

using namespace tss::core;
using Catch::Approx;

namespace
{

constexpr int C = 0, D = 1, E = 2, F = 3, G = 4, A = 5, B = 6;

SpelledPitch P(int step, int alter, int octave)
{
    return SpelledPitch{step, alter, octave};
}

} // namespace

TEST_CASE("an alteration is shown as a sign", "[staff][accidental]")
{
    CHECK(accidentalKindForAlter(-2) == AccidentalKind::DoubleFlat);
    CHECK(accidentalKindForAlter(-1) == AccidentalKind::Flat);
    CHECK(accidentalKindForAlter(0) == AccidentalKind::Natural);
    CHECK(accidentalKindForAlter(1) == AccidentalKind::Sharp);
    CHECK(accidentalKindForAlter(2) == AccidentalKind::DoubleSharp);
    CHECK(accidentalKindForAlter(99) == AccidentalKind::DoubleSharp);
    CHECK(accidentalGlyphIndex(AccidentalKind::Natural) == 0);
    CHECK(accidentalGlyphIndex(AccidentalKind::DoubleFlat) == 4);
}

TEST_CASE("a key signature alters its letters in every octave", "[staff][accidental]")
{
    CHECK(keyAlterOfStep(0, F) == 0);
    CHECK(keyAlterOfStep(1, F) == 1);
    CHECK(keyAlterOfStep(1, C) == 0);
    CHECK(keyAlterOfStep(3, G) == 1);
    CHECK(keyAlterOfStep(3, D) == 0);
    CHECK(keyAlterOfStep(-1, B) == -1);
    CHECK(keyAlterOfStep(-1, E) == 0);
    CHECK(keyAlterOfStep(-7, F) == -1);
    CHECK(keyAlterOfStep(7, B) == 1);
    CHECK(keyAlterOfStep(99, B) == 1); // clamped
    CHECK(keyAlterOfStep(-99, F) == -1);
}

TEST_CASE("the first altered note of a bar shows its sign, the repeat does not", "[staff][accidental]")
{
    BarAccidentals bar(0);
    CHECK(bar.decide(P(C, 0, 4), false) == AccidentalKind::None);
    CHECK(bar.decide(P(F, 1, 4), false) == AccidentalKind::Sharp);
    CHECK(bar.decide(P(F, 1, 4), false) == AccidentalKind::None);
    CHECK(bar.decide(P(B, -1, 3), false) == AccidentalKind::Flat);
    CHECK(bar.decide(P(B, -1, 3), false) == AccidentalKind::None);
    CHECK(bar.decide(P(C, 2, 5), false) == AccidentalKind::DoubleSharp);
    CHECK(bar.decide(P(D, -2, 5), false) == AccidentalKind::DoubleFlat);
}

TEST_CASE("a natural cancels an accidental earlier in the bar", "[staff][accidental]")
{
    BarAccidentals bar(0);
    CHECK(bar.decide(P(F, 1, 4), false) == AccidentalKind::Sharp);
    CHECK(bar.decide(P(F, 0, 4), false) == AccidentalKind::Natural);
    CHECK(bar.decide(P(F, 0, 4), false) == AccidentalKind::None);
    CHECK(bar.decide(P(F, 1, 4), false) == AccidentalKind::Sharp); // and the sharp has to be shown again
}

TEST_CASE("an accidental does not carry over to another octave", "[staff][accidental]")
{
    BarAccidentals bar(0);
    CHECK(bar.decide(P(F, 1, 4), false) == AccidentalKind::Sharp);
    CHECK(bar.decide(P(F, 1, 5), false) == AccidentalKind::Sharp); // the octave above needs its own sign
    CHECK(bar.decide(P(F, 0, 3), false) == AccidentalKind::None);  // and the octave below is still natural
    CHECK(bar.decide(P(F, 1, 4), false) == AccidentalKind::None);
    CHECK(bar.currentAlter(F, 4) == 1);
    CHECK(bar.currentAlter(F, 5) == 1);
    CHECK(bar.currentAlter(F, 3) == 0);
    CHECK(bar.currentAlter(G, 4) == 0);
}

TEST_CASE("notes of the key signature show nothing, notes against it show a sign", "[staff][accidental]")
{
    BarAccidentals sharps(2); // F# C#
    CHECK(sharps.decide(P(F, 1, 4), false) == AccidentalKind::None);
    CHECK(sharps.decide(P(C, 1, 5), false) == AccidentalKind::None);
    CHECK(sharps.decide(P(F, 0, 4), false) == AccidentalKind::Natural);
    CHECK(sharps.decide(P(F, 1, 4), false) == AccidentalKind::Sharp); // back to the key's sharp
    CHECK(sharps.decide(P(F, 1, 5), false) == AccidentalKind::None);  // the other octave is untouched
    CHECK(sharps.decide(P(G, 1, 4), false) == AccidentalKind::Sharp);
    CHECK(sharps.decide(P(G, 0, 4), false) == AccidentalKind::Natural);
    CHECK(sharps.decide(P(D, 0, 4), false) == AccidentalKind::None);

    BarAccidentals flats(-2); // Bb Eb
    CHECK(flats.decide(P(B, -1, 3), false) == AccidentalKind::None);
    CHECK(flats.decide(P(B, 0, 3), false) == AccidentalKind::Natural);
    CHECK(flats.decide(P(B, -1, 3), false) == AccidentalKind::Flat);
    CHECK(flats.decide(P(A, -1, 3), false) == AccidentalKind::Flat);
}

TEST_CASE("a double sharp followed by a sharp shows the sharp alone", "[staff][accidental]")
{
    BarAccidentals bar(0);
    CHECK(bar.decide(P(F, 2, 4), false) == AccidentalKind::DoubleSharp);
    CHECK(bar.decide(P(F, 1, 4), false) == AccidentalKind::Sharp);
}

TEST_CASE("the destination of a tie shows nothing but sets the state", "[staff][accidental]")
{
    BarAccidentals bar(0);
    CHECK(bar.decide(P(F, 1, 4), false) == AccidentalKind::Sharp);
    CHECK(bar.decide(P(F, 1, 4), true) == AccidentalKind::None);

    // A destination that disagrees with the state (a tie into the next bar, which starts from the key signature) shows no
    // sign but sets the state (as in Guitar Pro 8): the untied note after it needs none, a natural after it does.
    BarAccidentals next(0);
    CHECK(next.decide(P(F, 1, 4), true) == AccidentalKind::None);
    CHECK(next.currentAlter(F, 4) == 1);
    CHECK(next.decide(P(F, 1, 4), false) == AccidentalKind::None);
    CHECK(next.decide(P(F, 0, 4), false) == AccidentalKind::Natural);
    CHECK(next.decide(P(F, 1, 5), false) == AccidentalKind::Sharp); // another octave: its own sign
}

TEST_CASE("each bar starts from the key signature again", "[staff][accidental]")
{
    BarAccidentals first(0);
    CHECK(first.decide(P(F, 1, 4), false) == AccidentalKind::Sharp);
    BarAccidentals second(0);
    CHECK(second.decide(P(F, 1, 4), false) == AccidentalKind::Sharp);
}

TEST_CASE("accidental state is safe for out-of-range pitches", "[staff][accidental]")
{
    BarAccidentals bar(0);
    CHECK(bar.decide(P(99, 99, 999), false) == AccidentalKind::DoubleSharp);
    CHECK(bar.decide(P(-9, -9, -999), false) == AccidentalKind::DoubleFlat);
    CHECK(bar.currentAlter(99, 999) == 2);
    CHECK(bar.currentAlter(-1, -999) == -2);
}

TEST_CASE("which accidentals can share a column", "[staff][accidental][chord]")
{
    // A sharp needs 5.6 steps of room (6): sharps a sixth apart are fine, a fifth apart collide.
    CHECK_FALSE(accidentalsCollide(10, AccidentalKind::Sharp, 4, AccidentalKind::Sharp));
    CHECK(accidentalsCollide(9, AccidentalKind::Sharp, 4, AccidentalKind::Sharp));
    CHECK(accidentalsCollide(4, AccidentalKind::Sharp, 4, AccidentalKind::Sharp)); // same position
    // Flats are shorter (4.9 steps): five steps are enough.
    CHECK_FALSE(accidentalsCollide(5, AccidentalKind::Flat, 0, AccidentalKind::Flat));
    CHECK(accidentalsCollide(4, AccidentalKind::Flat, 0, AccidentalKind::Flat));
    CHECK_FALSE(accidentalsCollide(0, AccidentalKind::None, 0, AccidentalKind::Sharp));
}

TEST_CASE("one accidental goes next to the noteheads", "[staff][accidental][chord]")
{
    const std::vector<AccidentalItem> items{{3, AccidentalKind::Sharp}};
    const auto placed = placeAccidentals(items);
    REQUIRE(placed.size() == 1);
    CHECK(placed[0].column == 0);
    CHECK(placed[0].rightEdgeOffset == Approx(kAccidentalNoteGap));
    CHECK(placeAccidentals({}).empty());
}

TEST_CASE("accidentals that are far apart share a column", "[staff][accidental][chord]")
{
    const std::vector<AccidentalItem> items{{10, AccidentalKind::Flat}, {4, AccidentalKind::Sharp}};
    const auto placed = placeAccidentals(items);
    CHECK(placed[0].column == 0);
    CHECK(placed[1].column == 0);
    CHECK(placed[0].rightEdgeOffset == Approx(placed[1].rightEdgeOffset));
}

TEST_CASE("accidentals a third apart use two columns, the higher one next to the noteheads", "[staff][accidental][chord]")
{
    const std::vector<AccidentalItem> items{{4, AccidentalKind::Sharp}, {6, AccidentalKind::Sharp}};
    const auto placed = placeAccidentals(items);
    CHECK(placed[1].column == 0); // the highest goes first
    CHECK(placed[0].column == 1);
    // The second column starts after the widest glyph of the first and the gap between columns.
    CHECK(placed[1].rightEdgeOffset == Approx(kAccidentalNoteGap));
    CHECK(placed[0].rightEdgeOffset == Approx(kAccidentalNoteGap + 0.996 + kAccidentalColumnGap));
}

TEST_CASE("accidentals of a stacked triad zig-zag over three columns", "[staff][accidental][chord]")
{
    const std::vector<AccidentalItem> items{
        {0, AccidentalKind::Sharp}, {2, AccidentalKind::Sharp}, {4, AccidentalKind::Sharp}};
    const auto placed = placeAccidentals(items);
    CHECK(placed[2].column == 0); // highest
    CHECK(placed[0].column == 1); // lowest
    CHECK(placed[1].column == 2); // the middle collides with both
}

TEST_CASE("accidentals of four stacked notes reuse the first column for the lowest", "[staff][accidental][chord]")
{
    const std::vector<AccidentalItem> items{{0, AccidentalKind::Sharp},
                                            {2, AccidentalKind::Sharp},
                                            {4, AccidentalKind::Sharp},
                                            {6, AccidentalKind::Sharp}};
    const auto placed = placeAccidentals(items);
    CHECK(placed[3].column == 0);
    CHECK(placed[0].column == 0); // six steps below the highest: it fits next to the noteheads
    CHECK(placed[2].column == 1);
    CHECK(placed[1].column == 2);
}

TEST_CASE("no two accidentals of a chord overlap, whatever the chord", "[staff][accidental][chord]")
{
    // Every chord of up to 5 notes on adjacent and spread positions, with mixed signs.
    const AccidentalKind kinds[] = {AccidentalKind::Sharp, AccidentalKind::Flat, AccidentalKind::Natural,
                                    AccidentalKind::DoubleSharp, AccidentalKind::DoubleFlat};
    for (int count = 1; count <= 5; ++count)
    {
        for (int gap = 0; gap <= 7; ++gap)
        {
            std::vector<AccidentalItem> items;
            for (int i = 0; i < count; ++i)
                items.push_back({i * gap, kinds[static_cast<std::size_t>(i) % 5]});
            const auto placed = placeAccidentals(items);
            REQUIRE(placed.size() == items.size());
            for (std::size_t a = 0; a < items.size(); ++a)
            {
                for (std::size_t b = a + 1; b < items.size(); ++b)
                {
                    if (placed[a].column != placed[b].column)
                        continue;
                    const bool aHigher = items[a].position >= items[b].position;
                    const auto& hi = aHigher ? items[a] : items[b];
                    const auto& lo = aHigher ? items[b] : items[a];
                    REQUIRE_FALSE(accidentalsCollide(hi.position, hi.kind, lo.position, lo.kind));
                }
            }
        }
    }
}

TEST_CASE("accidentals at the same position never share a column", "[staff][accidental][chord]")
{
    const std::vector<AccidentalItem> items{{4, AccidentalKind::Sharp}, {4, AccidentalKind::Natural}};
    const auto placed = placeAccidentals(items);
    CHECK(placed[0].column != placed[1].column);
}
