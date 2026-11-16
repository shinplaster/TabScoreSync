// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/TupletGrouping.h"

#include <catch2/catch_test_macros.hpp>

#include <vector>

using namespace tss::core;

namespace
{

/** A tuplet beat of `value` in a num:den tuplet. */
TupletBeat tuplet(int valueDen, int num, int den)
{
    TupletBeat beat;
    beat.noteValue = Rational(1, valueDen);
    beat.duration = Rational(1, valueDen) * Rational(den, num);
    beat.numerator = num;
    beat.denominator = den;
    return beat;
}

TupletBeat plain(int valueDen)
{
    TupletBeat beat;
    beat.noteValue = Rational(1, valueDen);
    beat.duration = beat.noteValue;
    return beat;
}

} // namespace

TEST_CASE("Tuplets: three eighth triplets form one group", "[layout][tuplets]")
{
    const std::vector<TupletBeat> beats = {tuplet(8, 3, 2), tuplet(8, 3, 2), tuplet(8, 3, 2)};
    const auto groups = groupTuplets(beats);
    REQUIRE(groups.size() == 1);
    CHECK(groups[0].first == 0);
    CHECK(groups[0].count == 3);
    CHECK(groups[0].numerator == 3);
    CHECK(groups[0].denominator == 2);
}

TEST_CASE("Tuplets: six sixteenth triplets (3:2) are two groups of three", "[layout][tuplets]")
{
    std::vector<TupletBeat> beats;
    for (int i = 0; i < 6; ++i)
        beats.push_back(tuplet(16, 3, 2));
    const auto groups = groupTuplets(beats);
    REQUIRE(groups.size() == 2);
    CHECK(groups[0].first == 0);
    CHECK(groups[0].count == 3);
    CHECK(groups[1].first == 3);
    CHECK(groups[1].count == 3);
}

TEST_CASE("Tuplets: six sixteenths in the time of four (6:4) are one group of six", "[layout][tuplets]")
{
    std::vector<TupletBeat> beats;
    for (int i = 0; i < 6; ++i)
        beats.push_back(tuplet(16, 6, 4));
    const auto groups = groupTuplets(beats);
    REQUIRE(groups.size() == 1);
    CHECK(groups[0].count == 6);
    CHECK(groups[0].numerator == 6);
}

TEST_CASE("Tuplets: quintuplets, and plain notes between tuplets", "[layout][tuplets]")
{
    std::vector<TupletBeat> beats;
    for (int i = 0; i < 5; ++i)
        beats.push_back(tuplet(16, 5, 4));
    beats.push_back(plain(8));
    for (int i = 0; i < 3; ++i)
        beats.push_back(tuplet(8, 3, 2));
    const auto groups = groupTuplets(beats);
    REQUIRE(groups.size() == 2);
    CHECK(groups[0].first == 0);
    CHECK(groups[0].count == 5);
    CHECK(groups[1].first == 6);
    CHECK(groups[1].count == 3);
}

TEST_CASE("Tuplets: a different ratio starts a new group", "[layout][tuplets]")
{
    const std::vector<TupletBeat> beats = {tuplet(8, 3, 2), tuplet(8, 3, 2), tuplet(8, 5, 4), tuplet(8, 5, 4)};
    const auto groups = groupTuplets(beats);
    REQUIRE(groups.size() == 2);
    CHECK(groups[0].count == 2); // incomplete: the group ends where the ratio changes
    CHECK(groups[1].first == 2);
    CHECK(groups[1].numerator == 5);
}

TEST_CASE("Tuplets: a beat that would overshoot the tuplet starts the next group", "[layout][tuplets]")
{
    // Triplet quarters (3:2, 1/6 each): the first group is 1/2 long, the fourth beat starts a new one.
    std::vector<TupletBeat> beats;
    for (int i = 0; i < 4; ++i)
        beats.push_back(tuplet(4, 3, 2));
    const auto groups = groupTuplets(beats);
    REQUIRE(groups.size() == 2);
    CHECK(groups[0].count == 3);
    CHECK(groups[1].first == 3);
    CHECK(groups[1].count == 1);
}

TEST_CASE("Tuplets: invalid ratios are not tuplets", "[layout][tuplets]")
{
    CHECK_FALSE(isTupletBeat(plain(8)));
    CHECK_FALSE(isTupletBeat(tuplet(8, 3, 3)));
    CHECK_FALSE(isTupletBeat(tuplet(8, 1, 2)));
    CHECK_FALSE(isTupletBeat(tuplet(8, 200, 2)));
    CHECK_FALSE(isTupletBeat(tuplet(8, 3, 0)));
    CHECK_FALSE(isTupletBeat(tuplet(8, -3, 2)));
    CHECK(isTupletBeat(tuplet(8, 2, 3)));
    CHECK(groupTuplets({}).empty());

    const std::vector<TupletBeat> beats = {tuplet(8, 3, 0), tuplet(8, 3, 0)};
    CHECK(groupTuplets(beats).empty());
}

TEST_CASE("Tuplets: a group is covered by a beam only when they match exactly", "[layout][tuplets]")
{
    const std::vector<BeamGroup> beams = {{0, 3}, {5, 2}};
    CHECK(tupletCoveredByBeam({0, 3, 3, 2}, beams));
    CHECK_FALSE(tupletCoveredByBeam({0, 2, 3, 2}, beams)); // the beam is longer
    CHECK_FALSE(tupletCoveredByBeam({1, 2, 3, 2}, beams)); // starts inside a beam
    CHECK_FALSE(tupletCoveredByBeam({3, 2, 3, 2}, beams)); // no beam there
    CHECK(tupletCoveredByBeam({5, 2, 3, 2}, beams));
    CHECK_FALSE(tupletCoveredByBeam({0, 3, 3, 2}, {}));
}

TEST_CASE("Tuplets: a long run is grouped in linear time", "[layout][tuplets]")
{
    std::vector<TupletBeat> beats;
    for (int i = 0; i < 90000; ++i)
        beats.push_back(tuplet(8, 3, 2));
    const auto groups = groupTuplets(beats);
    CHECK(groups.size() == 30000);
}
