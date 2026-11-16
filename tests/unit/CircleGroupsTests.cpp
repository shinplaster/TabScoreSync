// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/CircleGroups.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <vector>

using namespace tss::core;
using Catch::Approx;

namespace
{

CircleInput note(int voice, int string, bool circled = true, double textHalfWidth = 0.31, double textHalfHeight = 0.47)
{
    CircleInput input;
    input.voice = voice;
    input.string = string;
    input.circled = circled;
    input.textHalfWidth = textHalfWidth;
    input.textHalfHeight = textHalfHeight;
    input.singleHalfWidth = std::max(textHalfHeight + 0.05 + 0.05, textHalfWidth + 0.28);
    input.singleHalfHeight = textHalfHeight + 0.05;
    return input;
}

CircleGroups group(const std::vector<CircleInput>& notes)
{
    return groupCircles(notes);
}

/** True when the (padded) corner of every number box of the shape's members is inside the ellipse. */
bool enclosesAll(const CircleShape& shape, const std::vector<CircleInput>& notes, double pad)
{
    for (const CircleInput& n : notes)
    {
        if (!n.circled)
            continue;
        const double y = std::abs(static_cast<double>(n.string) - shape.centreString) + n.textHalfHeight + pad;
        const double x = n.textHalfWidth + pad;
        const double value = (x / shape.halfWidth) * (x / shape.halfWidth) + (y / shape.halfHeight) * (y / shape.halfHeight);
        if (value > 1.0 + 1.0e-9)
            return false;
    }
    return true;
}

} // namespace

TEST_CASE("CircleGroups: nothing circled, nothing grouped", "[layout][circle][groups]")
{
    CHECK(group({}).shapes.empty());
    const std::vector<CircleInput> plain = {note(0, 1, false), note(0, 2, false)};
    const auto groups = group(plain);
    CHECK(groups.shapes.empty());
    REQUIRE(groups.shapeOfNote.size() == 2);
    CHECK(groups.shapeOfNote[0] == -1);
    CHECK(groups.shapeOfNote[1] == -1);
}

TEST_CASE("CircleGroups: a single circled number keeps its own circle", "[layout][circle][groups]")
{
    const std::vector<CircleInput> notes = {note(0, 3, true, 0.62, 0.47)};
    const auto groups = group(notes);
    REQUIRE(groups.shapes.size() == 1);
    const CircleShape& shape = groups.shapes[0];
    CHECK(shape.count == 1);
    CHECK(shape.halfWidth == Approx(notes[0].singleHalfWidth));
    CHECK(shape.halfHeight == Approx(notes[0].singleHalfHeight));
    CHECK(shape.centreString == Approx(3.0));
    CHECK(shape.firstString == 3);
    CHECK(shape.lastString == 3);
    CHECK(shape.reachBeyondEnds() == Approx(notes[0].singleHalfHeight));
    CHECK(groups.shapeOfNote[0] == 0);
}

TEST_CASE("CircleGroups: the circled notes of one voice share one ellipse, other voices get their own", "[layout][circle][groups]")
{
    const std::vector<CircleInput> notes = {note(0, 1), note(0, 2), note(1, 4), note(0, 6, false), note(2, 5), note(2, 6)};
    const auto groups = group(notes);
    REQUIRE(groups.shapes.size() == 3);
    // Sorted by (first string, voice): voice 0 (1..2), voice 1 (4), voice 2 (5..6).
    CHECK(groups.shapes[0].voice == 0);
    CHECK(groups.shapes[0].count == 2);
    CHECK(groups.shapes[0].firstString == 1);
    CHECK(groups.shapes[0].lastString == 2);
    CHECK(groups.shapes[1].voice == 1);
    CHECK(groups.shapes[1].count == 1);
    CHECK(groups.shapes[2].voice == 2);
    CHECK(groups.shapes[2].count == 2);
    CHECK(groups.shapeOfNote == std::vector<int>{0, 0, 1, -1, 2, 2});
}

TEST_CASE("CircleGroups: a note that is not circled does not join the group of its neighbours", "[layout][circle][groups]")
{
    // Voice 0 has half notes on strings 1 and 3, voice 1 a quarter note on string 2 between them.
    const std::vector<CircleInput> notes = {note(0, 1), note(1, 2, false), note(0, 3)};
    const auto groups = group(notes);
    REQUIRE(groups.shapes.size() == 1);
    CHECK(groups.shapes[0].count == 2);
    CHECK(groups.shapes[0].firstString == 1);
    CHECK(groups.shapes[0].lastString == 3);
    CHECK(groups.shapeOfNote == std::vector<int>{0, -1, 0});
}

TEST_CASE("CircleGroups: the ellipse of a chord encloses every number box and is a true ellipse", "[layout][circle][groups]")
{
    const std::vector<std::vector<CircleInput>> chords = {
        {note(0, 1), note(0, 2)},
        {note(0, 4), note(0, 5), note(0, 6)},
        {note(0, 1), note(0, 4)},
        {note(0, 1), note(0, 6)},
        {note(0, 2, true, 0.62, 0.47), note(0, 3, true, 0.31, 0.47), note(0, 5, true, 0.93, 0.66)}, // "12", "5", "(<12>)"
        {note(0, 1, true, 1.2, 0.66), note(0, 12, true, 0.31, 0.47)},
    };
    for (const auto& chord : chords)
    {
        const auto groups = group(chord);
        REQUIRE(groups.shapes.size() == 1);
        const CircleShape& shape = groups.shapes[0];
        INFO("strings " << shape.firstString << ".." << shape.lastString);
        CHECK(enclosesAll(shape, chord, 0.05));

        // Never smaller than the single circle of any of its numbers, and it reaches beyond the ends.
        for (const CircleInput& n : chord)
        {
            CHECK(shape.halfWidth >= n.singleHalfWidth - 1.0e-9);
            CHECK(shape.halfHeight >= n.singleHalfHeight - 1.0e-9);
        }
        const double ends = 0.5 * (shape.lastString - shape.firstString);
        CHECK(shape.halfHeight > ends + 0.47); // above the top digits and below the bottom ones
        CHECK(shape.reachBeyondEnds() >= 0.52 - 1.0e-9);
        CHECK(shape.centreString == Approx(0.5 * (shape.firstString + shape.lastString)));
    }

    // Taller chords are wider than a single circle (accepted) and wider than shorter ones.
    const auto two = group({note(0, 1), note(0, 2)}).shapes[0];
    const auto six = group({note(0, 1), note(0, 6)}).shapes[0];
    CHECK(two.halfWidth > note(0, 1).singleHalfWidth);
    CHECK(six.halfWidth > two.halfWidth);
}

TEST_CASE("CircleGroups: the shape of a chord does not depend on the order of the input", "[layout][circle][groups]")
{
    const auto a = group({note(0, 2), note(0, 5), note(0, 3)}).shapes[0];
    const auto b = group({note(0, 3), note(0, 2), note(0, 5)}).shapes[0];
    CHECK(a.halfWidth == Approx(b.halfWidth));
    CHECK(a.halfHeight == Approx(b.halfHeight));
    CHECK(a.centreString == Approx(b.centreString));
}

TEST_CASE("CircleGroups: the knockout row of a string inside the ellipse", "[layout][circle][groups]")
{
    const auto chord = group({note(0, 1), note(0, 4)}).shapes[0];
    // Rows of the two note strings are knocked out across the inside, widest in the middle.
    const double top = chordRowHalfWidth(chord, 1.0 - chord.centreString, 0.2);
    const double bottom = chordRowHalfWidth(chord, 4.0 - chord.centreString, 0.2);
    const double middle = chordRowHalfWidth(chord, 0.0, 0.2);
    CHECK(top == Approx(bottom));
    CHECK(middle > top);
    CHECK(middle < chord.halfWidth);
    CHECK(top > 0.0);
    // The row of a number is wide enough to cover the whole number (the corners were inside the ellipse).
    CHECK(top > 0.31 + 0.05 - 0.05);

    // A row that does not fit, and a shape without size.
    CHECK(chordRowHalfWidth(chord, chord.halfHeight, 0.2) == 0.0);
    CHECK(chordRowHalfWidth(CircleShape{}, 0.0, 0.2) == 0.0);
    // The symmetric offset gives the same width.
    CHECK(chordRowHalfWidth(chord, 1.0, 0.2) == Approx(chordRowHalfWidth(chord, -1.0, 0.2)));
}
