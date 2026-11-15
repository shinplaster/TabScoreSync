// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "FixtureExpectations.h"
#include "TestSupport.h"

#include "core/sync/SyncMapper.h"
#include "core/timeline/PlaybackTimeline.h"
#include "core/timeline/RepeatExpander.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <limits>

using namespace tss::test;
using Catch::Approx;

namespace
{

struct Loaded
{
    ScoreModel score;
    PlaybackTimeline timeline;
};

Loaded loadWithTimeline(const std::string& name, bool expand)
{
    const auto result = loadFixture(name);
    REQUIRE(result.ok());
    Loaded loaded;
    loaded.score = *result.score;
    const auto order = expand ? expandRepeats(loaded.score) : identityExpansion(loaded.score);
    loaded.timeline = PlaybackTimeline(loaded.score, order.bars);
    return loaded;
}

ScorePosition mapAt(const Loaded& loaded, const SyncSettings& settings, double dawPpq)
{
    return SyncMapper(loaded.timeline, loaded.score, settings).map(dawPpq);
}

} // namespace

TEST_CASE("SyncMapper reports NoScore for an empty timeline", "[sync][mapper]")
{
    const ScoreModel score;
    const PlaybackTimeline timeline;
    const SyncSettings settings;
    const auto position = SyncMapper(timeline, score, settings).map(5.0);
    CHECK(position.status == SyncStatus::NoScore);
}

TEST_CASE("SyncMapper follows the repeats fixture", "[sync][mapper]")
{
    const auto loaded = loadWithTimeline("repeats", true);
    const SyncSettings settings; // anchor 0

    // Bar instance i of the expanded order starts at 4 * i. Check the middle of each instance.
    for (std::size_t i = 0; i < expectations::kRepeatsOrder.size(); ++i)
    {
        const auto position = mapAt(loaded, settings, 4.0 * static_cast<double>(i) + 2.5);
        CAPTURE(i);
        CHECK(position.status == SyncStatus::Inside);
        CHECK(position.entryIndex == i);
        CHECK(position.barNumber == expectations::kRepeatsOrder[i]);
        CHECK(position.masterBarIndex == position.barNumber - 1);
        CHECK(position.inBarPpq == Approx(2.5));
        CHECK(position.beatIndex == 2);
        CHECK(position.beatFraction == Approx(0.5));
        CHECK(position.timeSig.numerator == 4);
    }

    // Passes: the 4th instance (second time through bars 2-3) is pass 2.
    CHECK(mapAt(loaded, settings, 4.0 * 1 + 1).pass == 1);
    CHECK(mapAt(loaded, settings, 4.0 * 3 + 1).pass == 2);
}

TEST_CASE("SyncMapper without repeat expansion shows each bar once", "[sync][mapper]")
{
    const auto loaded = loadWithTimeline("repeats", false);
    const SyncSettings settings;
    const auto position = mapAt(loaded, settings, 4.0 * 3 + 1);
    CHECK(position.status == SyncStatus::Inside);
    CHECK(position.barNumber == 4);
    CHECK(position.pass == 1);
    CHECK(mapAt(loaded, settings, 4.0 * 8 + 1).status == SyncStatus::AfterEnd);
}

TEST_CASE("SyncMapper applies the anchor", "[sync][mapper]")
{
    const auto loaded = loadWithTimeline("simple_44", false);
    SyncSettings settings;
    settings.anchorDawPpq = 16.0; // score bar 1 starts in DAW bar 5

    const auto before = mapAt(loaded, settings, 15.0);
    CHECK(before.status == SyncStatus::BeforeStart);
    CHECK(before.barNumber == 1);
    CHECK(before.inBarPpq == 0.0);
    CHECK(before.beatIndex == 0);
    CHECK(before.beatFraction == 0.0);

    const auto first = mapAt(loaded, settings, 16.0);
    CHECK(first.status == SyncStatus::Inside);
    CHECK(first.barNumber == 1);
    CHECK(first.beatIndex == 0);

    const auto second = mapAt(loaded, settings, 16.0 + 4.0 + 1.25);
    CHECK(second.status == SyncStatus::Inside);
    CHECK(second.barNumber == 2);
    CHECK(second.beatIndex == 1);
    CHECK(second.beatFraction == Approx(0.25));

    // A negative anchor (score starts before DAW position 0).
    settings.anchorDawPpq = -8.0;
    CHECK(mapAt(loaded, settings, 0.0).barNumber == 3);
}

TEST_CASE("SyncMapper pins the position after the end", "[sync][mapper]")
{
    const auto loaded = loadWithTimeline("simple_44", false);
    const std::size_t bars = loaded.score.masterBars.size();
    const SyncSettings settings;

    for (const double ppq : {4.0 * static_cast<double>(bars), 1.0e9, std::numeric_limits<double>::infinity()})
    {
        CAPTURE(ppq);
        const auto position = mapAt(loaded, settings, ppq);
        CHECK(position.status == SyncStatus::AfterEnd);
        CHECK(position.barNumber == static_cast<int>(bars));
        CHECK(position.inBarPpq == 4.0);
        CHECK(position.beatIndex == 3);
        CHECK(position.beatFraction == 1.0);
    }
}

TEST_CASE("SyncMapper handles non-finite input", "[sync][mapper]")
{
    const auto loaded = loadWithTimeline("simple_44", false);
    SyncSettings settings;
    CHECK(mapAt(loaded, settings, std::numeric_limits<double>::quiet_NaN()).status == SyncStatus::BeforeStart);
    CHECK(mapAt(loaded, settings, -std::numeric_limits<double>::infinity()).status == SyncStatus::BeforeStart);

    // A non-finite anchor is treated as 0 instead of poisoning the result.
    settings.anchorDawPpq = std::numeric_limits<double>::quiet_NaN();
    CHECK(mapAt(loaded, settings, 5.0).barNumber == 2);
}

TEST_CASE("SyncMapper follows time signature changes of rhythm.gp", "[sync][mapper]")
{
    // 4/4 4/4 3/4 6/8 7/8 4/4 4/4 2/4 4/4
    const auto loaded = loadWithTimeline("rhythm", false);
    const SyncSettings settings;

    SECTION("3/4: three quarter-note beats")
    {
        const auto position = mapAt(loaded, settings, 8.0 + 2.5);
        CHECK(position.barNumber == 3);
        CHECK(position.timeSig.numerator == 3);
        CHECK(position.timeSig.denominator == 4);
        CHECK(position.beatIndex == 2);
        CHECK(position.beatFraction == Approx(0.5));
    }
    SECTION("6/8: six eighth-note beats of 0.5 quarter notes")
    {
        // Bar 4 starts at 11.
        const auto position = mapAt(loaded, settings, 11.0 + 1.75);
        CHECK(position.barNumber == 4);
        CHECK(position.timeSig.numerator == 6);
        CHECK(position.timeSig.denominator == 8);
        CHECK(position.beatIndex == 3);
        CHECK(position.beatFraction == Approx(0.5));
        // Last eighth of the bar.
        const auto last = mapAt(loaded, settings, 11.0 + 2.9);
        CHECK(last.beatIndex == 5);
    }
    SECTION("7/8: seven beats and the bar ends at 3.5 quarter notes")
    {
        // Bar 5 starts at 14.
        const auto position = mapAt(loaded, settings, 14.0 + 3.25);
        CHECK(position.barNumber == 5);
        CHECK(position.beatIndex == 6);
        CHECK(position.beatFraction == Approx(0.5));
        // The next bar starts at 17.5.
        CHECK(mapAt(loaded, settings, 17.5).barNumber == 6);
        CHECK(mapAt(loaded, settings, 17.49).barNumber == 5);
    }
    SECTION("2/4")
    {
        // Bar 8 starts after 4+4+3+3+3.5+4+4 = 25.5 quarter notes.
        const auto position = mapAt(loaded, settings, 25.5 + 1.0);
        CHECK(position.barNumber == 8);
        CHECK(position.beatIndex == 1);
        CHECK(position.timeSig.numerator == 2);
    }
}

TEST_CASE("SyncMapper on a synthetic score with a time signature of 5/16", "[sync][mapper]")
{
    ScoreModel score;
    MasterBar bar;
    bar.timeSig = {5, 16}; // 1.25 quarter notes, five beats of 0.25
    score.masterBars = {bar, bar};
    const PlaybackTimeline timeline(score, identityExpansion(score).bars);
    const SyncSettings settings;
    const SyncMapper mapper(timeline, score, settings);

    const auto position = mapper.map(1.25 + 0.6);
    CHECK(position.status == SyncStatus::Inside);
    CHECK(position.barNumber == 2);
    CHECK(position.beatIndex == 2);
    CHECK(position.beatFraction == Approx(0.4));
}

TEST_CASE("SyncMapper tolerates rounding errors at bar and beat boundaries", "[sync][mapper]")
{
    // Five 4/4 bars without repeats.
    ScoreModel score;
    score.masterBars.resize(5);
    const auto timeline = PlaybackTimeline(score, identityExpansion(score).bars);
    SyncSettings settings;
    settings.anchorDawPpq = 0.0;
    const SyncMapper mapper(timeline, score, settings);

    SECTION("a hair short of the start of bar 5")
    {
        const auto position = mapper.map(15.999999999999998);
        CHECK(position.status == SyncStatus::Inside);
        CHECK(position.barNumber == 5);
        CHECK(position.beatIndex == 0);
        CHECK(position.beatFraction == 0.0);
        CHECK(position.inBarPpq == 0.0);
    }
    SECTION("a hair short of beat 3 of bar 2")
    {
        const auto position = mapper.map(6.0 - 2.0e-15);
        CHECK(position.barNumber == 2);
        CHECK(position.beatIndex == 2);
        CHECK(position.beatFraction == 0.0);
    }
    SECTION("clearly inside a beat is not snapped")
    {
        const auto position = mapper.map(6.0 - 0.01);
        CHECK(position.beatIndex == 1);
        CHECK(position.beatFraction == Approx(0.99));
    }
    SECTION("a hair short of the end of the score stays in the last beat")
    {
        const auto position = mapper.map(20.0 - 1.0e-9);
        CHECK(position.status == SyncStatus::AfterEnd);
        CHECK(position.beatIndex == 3);
        CHECK(position.beatFraction == 1.0);
    }
    SECTION("an anchor shifts the boundary consistently")
    {
        SyncSettings shifted;
        shifted.anchorDawPpq = 8.0;
        const SyncMapper shiftedMapper(timeline, score, shifted);
        const auto position = shiftedMapper.map(24.0 - 2.0e-15); // score ppq 16 minus a rounding error
        CHECK(position.barNumber == 5);
        CHECK(position.beatFraction == 0.0);
    }
}

TEST_CASE("SyncMapper never reports a negative zero", "[sync][mapper]")
{
    const auto loaded = loadWithTimeline("simple_44", false);
    const SyncSettings settings; // anchor 0

    // -0.0 and a tiny negative position (within the tolerance) both land on the start of bar 1.
    for (const double ppq : {-0.0, -1.0e-9})
    {
        CAPTURE(ppq);
        const auto position = mapAt(loaded, settings, ppq);
        CHECK(position.status == SyncStatus::Inside);
        CHECK(position.inBarPpq == 0.0);
        CHECK_FALSE(std::signbit(position.inBarPpq));
        CHECK(position.beatFraction == 0.0);
        CHECK_FALSE(std::signbit(position.beatFraction));
    }

    const auto located = loaded.timeline.locate(-0.0);
    REQUIRE(located.has_value());
    CHECK_FALSE(std::signbit(located->inBarPpq));
}
