// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/BeamGrouping.h"

#include <catch2/catch_test_macros.hpp>

#include <vector>

using namespace tss::core;

namespace
{

/** Eighth notes (all beamable) at the given starts, counted in eighths. */
std::vector<BeamBeat> eighths(std::initializer_list<int> startsInEighths, int unit = 8)
{
    std::vector<BeamBeat> beats;
    for (const int s : startsInEighths)
        beats.push_back({Rational(s, unit), true});
    return beats;
}

MasterBar masterBar(int numerator, int denominator)
{
    MasterBar bar;
    bar.timeSig = {numerator, denominator};
    return bar;
}

bool sameGroups(const std::vector<BeamGroup>& groups, std::initializer_list<std::pair<int, int>> expected)
{
    if (groups.size() != expected.size())
        return false;
    std::size_t i = 0;
    for (const auto& [first, count] : expected)
    {
        if (groups[i].first != static_cast<std::size_t>(first) || groups[i].count != static_cast<std::size_t>(count))
            return false;
        ++i;
    }
    return true;
}

} // namespace

TEST_CASE("Beams: stem kind and number of flags follow the note value", "[layout][beams]")
{
    CHECK(stemKindOf(Rational(1, 1)) == StemKind::None);
    CHECK(stemKindOf(Rational(2, 1)) == StemKind::None);
    CHECK(stemKindOf(Rational(1, 2)) == StemKind::Short);
    CHECK(stemKindOf(Rational(1, 4)) == StemKind::Full);
    CHECK(stemKindOf(Rational(1, 64)) == StemKind::Full);

    CHECK(beamLevelOf(Rational(1, 1)) == 0);
    CHECK(beamLevelOf(Rational(1, 4)) == 0);
    CHECK(beamLevelOf(Rational(1, 8)) == 1);
    CHECK(beamLevelOf(Rational(1, 16)) == 2);
    CHECK(beamLevelOf(Rational(1, 32)) == 3);
    CHECK(beamLevelOf(Rational(1, 64)) == 4);
    CHECK(beamLevelOf(Rational(1, 128)) == 5);
    CHECK(beamLevelOf(Rational(1, 4096)) == kMaxBeamLevel);
    CHECK(beamLevelOf(Rational()) == kMaxBeamLevel);
}

TEST_CASE("Beams: the default segment of a time signature", "[layout][beams]")
{
    CHECK(BeamBoundaries::defaultSegmentLength(4, 4) == Rational(1, 4));
    CHECK(BeamBoundaries::defaultSegmentLength(3, 4) == Rational(1, 4));
    CHECK(BeamBoundaries::defaultSegmentLength(2, 2) == Rational(1, 2));
    CHECK(BeamBoundaries::defaultSegmentLength(7, 8) == Rational(1, 8)); // 7 is not divisible by 3
    CHECK(BeamBoundaries::defaultSegmentLength(3, 8) == Rational(1, 8)); // 3 is not greater than 3
    CHECK(BeamBoundaries::defaultSegmentLength(6, 8) == Rational(3, 8)); // compound
    CHECK(BeamBoundaries::defaultSegmentLength(9, 8) == Rational(3, 8));
    CHECK(BeamBoundaries::defaultSegmentLength(12, 8) == Rational(3, 8));
    CHECK(BeamBoundaries::defaultSegmentLength(6, 4) == Rational(1, 4)); // denominator below 8: simple
    CHECK(BeamBoundaries::defaultSegmentLength(0, 4) == Rational(1, 4));
    CHECK(BeamBoundaries::defaultSegmentLength(4, 0) == Rational(1, 4));
}

TEST_CASE("Beams: a simple meter beams one beat at a time", "[layout][beams]")
{
    const auto boundaries = BeamBoundaries::forMasterBar(masterBar(4, 4));
    CHECK_FALSE(boundaries.isOverride());
    const auto groups = groupBeams(eighths({0, 1, 2, 3, 4, 5, 6, 7}), boundaries);
    CHECK(sameGroups(groups, {{0, 2}, {2, 2}, {4, 2}, {6, 2}}));
}

TEST_CASE("Beams: odd meters over eighths are grouped 3, 3+2, 2+2+3 ...", "[layout][beams]")
{
    const auto groupsOf = [](int numerator)
    {
        std::vector<BeamBeat> beats;
        for (int i = 0; i < numerator; ++i)
            beats.push_back({Rational(i, 8), true});
        return groupBeams(beats, BeamBoundaries::forMasterBar(masterBar(numerator, 8)));
    };
    CHECK(sameGroups(groupsOf(3), {{0, 3}}));
    CHECK(sameGroups(groupsOf(5), {{0, 3}, {3, 2}}));
    CHECK(sameGroups(groupsOf(7), {{0, 2}, {2, 2}, {4, 3}}));
    CHECK(sameGroups(groupsOf(11), {{0, 2}, {2, 2}, {4, 2}, {6, 2}, {8, 3}}));
    // Compound meters keep the dotted beat, simple meters the beat.
    CHECK(sameGroups(groupsOf(6), {{0, 3}, {3, 3}}));
    CHECK(sameGroups(groupsOf(9), {{0, 3}, {3, 3}, {6, 3}}));
    CHECK(sameGroups(groupsOf(12), {{0, 3}, {3, 3}, {6, 3}, {9, 3}}));
    // 4/8 and 2/8 are simple: one beat is an eighth, nothing is beamed.
    CHECK(groupsOf(4).empty());
    CHECK(groupsOf(2).empty());

    // The default is not an override of the bar, and a huge odd numerator does not allocate groups.
    CHECK_FALSE(BeamBoundaries::forMasterBar(masterBar(7, 8)).isOverride());
    CHECK_NOTHROW(BeamBoundaries::forMasterBar(masterBar(2147483647, 8)));
    // Odd numerators over other denominators keep the plain period.
    CHECK(groupBeams(eighths({0, 1, 2, 3, 4}, 16), BeamBoundaries::forMasterBar(masterBar(5, 16))).empty()); // a sixteenth per beat
}

TEST_CASE("Beams: a compound meter beams a dotted beat", "[layout][beams]")
{
    const auto groups = groupBeams(eighths({0, 1, 2, 3, 4, 5}), BeamBoundaries::forMasterBar(masterBar(6, 8)));
    CHECK(sameGroups(groups, {{0, 3}, {3, 3}}));
}

TEST_CASE("Beams: the beam groups of the bar are used when they add up to the bar", "[layout][beams]")
{
    MasterBar bar = masterBar(7, 8);
    bar.beamGroups = {2, 2, 3};
    bar.beamGroupUnit = 8;
    const auto boundaries = BeamBoundaries::forMasterBar(bar);
    CHECK(boundaries.isOverride());
    CHECK(sameGroups(groupBeams(eighths({0, 1, 2, 3, 4, 5, 6}), boundaries), {{0, 2}, {2, 2}, {4, 3}}));

    bar.beamGroups = {3, 2, 2};
    CHECK(sameGroups(groupBeams(eighths({0, 1, 2, 3, 4, 5, 6}), BeamBoundaries::forMasterBar(bar)), {{0, 3}, {3, 2}, {5, 2}}));
}

TEST_CASE("Beams: beam groups that do not add up to the bar fall back to the default", "[layout][beams]")
{
    MasterBar bar = masterBar(4, 4);
    bar.beamGroupUnit = 8;

    SECTION("too short")
    {
        bar.beamGroups = {2, 2, 2};
        CHECK_FALSE(BeamBoundaries::forMasterBar(bar).isOverride());
    }
    SECTION("too long")
    {
        bar.beamGroups = {2, 2, 2, 2, 2};
        CHECK_FALSE(BeamBoundaries::forMasterBar(bar).isOverride());
    }
    SECTION("a non positive size")
    {
        bar.beamGroups = {4, 0, 4};
        CHECK_FALSE(BeamBoundaries::forMasterBar(bar).isOverride());
        bar.beamGroups = {-4, 12};
        CHECK_FALSE(BeamBoundaries::forMasterBar(bar).isOverride());
    }
    SECTION("a bad unit")
    {
        bar.beamGroups = {2, 2, 2, 2};
        bar.beamGroupUnit = 0;
        CHECK_FALSE(BeamBoundaries::forMasterBar(bar).isOverride());
        bar.beamGroupUnit = 100000;
        CHECK_FALSE(BeamBoundaries::forMasterBar(bar).isOverride());
    }
    SECTION("too many groups")
    {
        bar.beamGroups.assign(1000, 1);
        bar.beamGroupUnit = 1000 % 1024;
        CHECK_FALSE(BeamBoundaries::forMasterBar(bar).isOverride());
    }
    SECTION("an empty list")
    {
        bar.beamGroups.clear();
        CHECK_FALSE(BeamBoundaries::forMasterBar(bar).isOverride());
    }
}

TEST_CASE("Beams: a rest or a long note breaks a beam, a note alone gets no beam", "[layout][beams]")
{
    const auto boundaries = BeamBoundaries::forMasterBar(masterBar(4, 4));
    std::vector<BeamBeat> beats = {
        {Rational(0, 8), true},  {Rational(1, 8), false}, // an eighth rest
        {Rational(2, 8), true},  {Rational(3, 8), true},
        {Rational(4, 8), false}, // a quarter note (not beamable) at the start of a beat
        {Rational(6, 8), true},  {Rational(7, 8), true},
    };
    CHECK(sameGroups(groupBeams(beats, boundaries), {{2, 2}, {5, 2}}));
}

TEST_CASE("Beams: notes in different segments are not joined even without a gap", "[layout][beams]")
{
    // Sixteenths: 4 per beat; the beam stops at each beat.
    std::vector<BeamBeat> beats;
    for (int i = 0; i < 8; ++i)
        beats.push_back({Rational(i, 16), true});
    CHECK(sameGroups(groupBeams(beats, BeamBoundaries::forMasterBar(masterBar(4, 4))), {{0, 4}, {4, 4}}));
}

TEST_CASE("Beams: a beam never starts a segment late: dotted eighth + sixteenth", "[layout][beams]")
{
    // dotted eighth at 0, sixteenth at 3/16: both are in the first beat.
    std::vector<BeamBeat> beats = {{Rational(0, 1), true}, {Rational(3, 16), true}, {Rational(1, 4), true}, {Rational(5, 16), true}};
    CHECK(sameGroups(groupBeams(beats, BeamBoundaries::forMasterBar(masterBar(4, 4))), {{0, 2}, {2, 2}}));
}

TEST_CASE("Beams: degenerate input is harmless", "[layout][beams]")
{
    CHECK(groupBeams({}, BeamBoundaries::forMasterBar(masterBar(4, 4))).empty());

    MasterBar absurd = masterBar(2147483647, 1);
    const auto boundaries = BeamBoundaries::forMasterBar(absurd);
    CHECK(boundaries.segmentOf(Rational(-1, 4)) == 0);
    CHECK(boundaries.segmentOf(Rational(5, 1)) == 5);
    CHECK(BeamBoundaries::periodic(Rational()).segmentOf(Rational(3, 4)) == 0);
    CHECK(BeamBoundaries::periodic(Rational(-1, 4)).segmentOf(Rational(3, 4)) == 0);
    CHECK(BeamBoundaries::explicitEnds({}).segmentOf(Rational(3, 4)) == 0);

    // Huge components must not overflow.
    CHECK_NOTHROW(BeamBoundaries::periodic(Rational(1, 4)).segmentOf(Rational(9223372036854775807LL, 3)));
}
