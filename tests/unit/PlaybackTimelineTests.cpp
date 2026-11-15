// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "FixtureExpectations.h"
#include "TestSupport.h"

#include "core/timeline/PlaybackTimeline.h"
#include "core/timeline/RepeatExpander.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <limits>
#include <vector>

using namespace tss::test;
using Catch::Approx;

namespace
{

ScoreModel scoreWithSignatures(const std::vector<std::pair<int, int>>& signatures)
{
    ScoreModel score;
    for (const auto& [num, den] : signatures)
    {
        MasterBar bar;
        bar.timeSig.numerator = num;
        bar.timeSig.denominator = den;
        score.masterBars.push_back(bar);
    }
    return score;
}

PlaybackTimeline plainTimeline(const ScoreModel& score)
{
    return PlaybackTimeline(score, identityExpansion(score).bars);
}

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kNan = std::numeric_limits<double>::quiet_NaN();

} // namespace

TEST_CASE("PlaybackTimeline accumulates start positions of mixed time signatures", "[timeline]")
{
    // 4/4, 3/4, 6/8, 7/8, 2/4 -> lengths 4, 3, 3, 3.5, 2 quarter notes.
    const auto score = scoreWithSignatures({{4, 4}, {3, 4}, {6, 8}, {7, 8}, {2, 4}});
    const auto timeline = plainTimeline(score);

    REQUIRE(timeline.entries().size() == 5);
    CHECK_FALSE(timeline.empty());
    CHECK(timeline.skippedBars() == 0);
    const std::vector<double> starts = {0.0, 4.0, 7.0, 10.0, 13.5};
    const std::vector<double> lengths = {4.0, 3.0, 3.0, 3.5, 2.0};
    for (std::size_t i = 0; i < 5; ++i)
    {
        CHECK(timeline.entries()[i].startPpq == starts[i]);
        CHECK(timeline.entries()[i].lengthPpq == lengths[i]);
        CHECK(timeline.entries()[i].masterBarIndex == static_cast<int>(i));
        CHECK(timeline.entries()[i].pass == 1);
    }
    CHECK(timeline.totalLengthPpq() == 15.5);
}

TEST_CASE("PlaybackTimeline of the rhythm fixture", "[timeline]")
{
    const auto loaded = loadFixture("rhythm");
    REQUIRE(loaded.ok());
    const auto timeline = plainTimeline(*loaded.score);
    // 4/4 4/4 3/4 6/8 7/8 4/4 4/4 2/4 4/4
    CHECK(timeline.totalLengthPpq() == 4 + 4 + 3 + 3 + 3.5 + 4 + 4 + 2 + 4);
    REQUIRE(timeline.entries().size() == 9);
    CHECK(timeline.entries()[4].startPpq == 14.0);
    CHECK(timeline.entries()[4].lengthPpq == 3.5);
}

TEST_CASE("PlaybackTimeline of an expanded score", "[timeline]")
{
    const auto loaded = loadFixture("repeats");
    REQUIRE(loaded.ok());
    const auto expansion = expandRepeats(*loaded.score);
    const PlaybackTimeline timeline(*loaded.score, expansion.bars);

    REQUIRE(timeline.entries().size() == expectations::kRepeatsOrder.size());
    for (std::size_t i = 0; i < timeline.entries().size(); ++i)
    {
        CHECK(timeline.entries()[i].masterBarIndex + 1 == expectations::kRepeatsOrder[i]);
        CHECK(timeline.entries()[i].startPpq == 4.0 * static_cast<double>(i));
        CHECK(timeline.entries()[i].pass == expansion.bars[i].pass);
    }
    CHECK(timeline.totalLengthPpq() == 60.0);
}

TEST_CASE("PlaybackTimeline::locate", "[timeline]")
{
    const auto score = scoreWithSignatures({{4, 4}, {3, 4}, {6, 8}});
    const auto timeline = plainTimeline(score); // [0,4) [4,7) [7,10)

    SECTION("positions inside bars")
    {
        auto p = timeline.locate(0.0);
        REQUIRE(p);
        CHECK(p->status == TimelineStatus::Inside);
        CHECK(p->entryIndex == 0);
        CHECK(p->inBarPpq == 0.0);

        p = timeline.locate(3.5);
        REQUIRE(p);
        CHECK(p->status == TimelineStatus::Inside);
        CHECK(p->entryIndex == 0);
        CHECK(p->inBarPpq == Approx(3.5));

        p = timeline.locate(4.0);
        REQUIRE(p);
        CHECK(p->entryIndex == 1);
        CHECK(p->inBarPpq == 0.0);

        p = timeline.locate(9.999);
        REQUIRE(p);
        CHECK(p->status == TimelineStatus::Inside);
        CHECK(p->entryIndex == 2);
        CHECK(p->inBarPpq == Approx(2.999));
    }
    SECTION("before the start")
    {
        for (const double ppq : {-0.001, -100.0, -kInf, kNan})
        {
            CAPTURE(ppq);
            const auto p = timeline.locate(ppq);
            REQUIRE(p);
            CHECK(p->status == TimelineStatus::BeforeStart);
            CHECK(p->entryIndex == 0);
            CHECK(p->inBarPpq == 0.0);
        }
    }
    SECTION("after the end")
    {
        for (const double ppq : {10.0, 10.5, 1.0e12, kInf})
        {
            CAPTURE(ppq);
            const auto p = timeline.locate(ppq);
            REQUIRE(p);
            CHECK(p->status == TimelineStatus::AfterEnd);
            CHECK(p->entryIndex == 2);
            CHECK(p->inBarPpq == 3.0);
        }
    }
}

TEST_CASE("PlaybackTimeline::locate finds every bar of a long timeline", "[timeline]")
{
    ScoreModel score;
    score.masterBars.resize(5000);
    const auto timeline = plainTimeline(score);
    for (std::size_t i = 0; i < 5000; ++i)
    {
        const auto p = timeline.locate(4.0 * static_cast<double>(i) + 1.0);
        REQUIRE(p);
        REQUIRE(p->entryIndex == i);
        REQUIRE(p->inBarPpq == Approx(1.0));
    }
}

TEST_CASE("PlaybackTimeline ignores unusable bars", "[timeline]")
{
    auto score = scoreWithSignatures({{4, 4}, {0, 4}, {3, 0}, {-3, 4}, {4, 4}});
    ExpansionResult expansion = identityExpansion(score);
    expansion.bars.push_back({99, 1}); // out of range
    expansion.bars.push_back({-1, 1});

    const PlaybackTimeline timeline(score, expansion.bars);
    REQUIRE(timeline.entries().size() == 2);
    CHECK(timeline.skippedBars() == 5);
    CHECK(timeline.entries()[0].startPpq == 0.0);
    CHECK(timeline.entries()[1].startPpq == 4.0);
    CHECK(timeline.entries()[1].masterBarIndex == 4);
    CHECK(timeline.totalLengthPpq() == 8.0);

    const auto p = timeline.locate(5.0);
    REQUIRE(p);
    CHECK(p->entryIndex == 1);
    CHECK(p->inBarPpq == Approx(1.0));
}

TEST_CASE("PlaybackTimeline empty cases", "[timeline]")
{
    PlaybackTimeline defaultTimeline;
    CHECK(defaultTimeline.empty());
    CHECK(defaultTimeline.totalLengthPpq() == 0.0);
    CHECK_FALSE(defaultTimeline.locate(0.0).has_value());
    CHECK_FALSE(defaultTimeline.locate(kNan).has_value());

    const ScoreModel score;
    const PlaybackTimeline fromEmpty(score, {});
    CHECK(fromEmpty.empty());
    CHECK_FALSE(fromEmpty.locate(1.0).has_value());

    // Only unusable bars: still empty, and locate does not crash.
    const auto zero = scoreWithSignatures({{0, 4}});
    const auto timeline = plainTimeline(zero);
    CHECK(timeline.empty());
    CHECK(timeline.skippedBars() == 1);
    CHECK_FALSE(timeline.locate(0.0).has_value());
}

TEST_CASE("PlaybackTimeline does not accumulate rounding error", "[timeline]")
{
    // 3/16 bars have a length of 0.75 quarter notes (exact), 5/12 bars 5/3 (inexact in binary).
    ScoreModel score;
    for (int i = 0; i < 100000; ++i)
    {
        MasterBar bar;
        bar.timeSig = {5, 12};
        score.masterBars.push_back(bar);
    }
    const auto timeline = plainTimeline(score);
    REQUIRE(timeline.entries().size() == 100000);
    // Exact value of the start of bar 99999: 99999 * 5/3 = 166665.
    CHECK(timeline.entries()[99999].startPpq == 166665.0);
    CHECK(timeline.totalLengthPpq() == Approx(100000.0 * 5.0 / 3.0).epsilon(1e-15));
}

TEST_CASE("PlaybackTimeline survives absurd time signatures", "[timeline]")
{
    // Pairwise different large prime denominators make the exact sum overflow 64 bits quickly; the
    // timeline must fall back to floating point and keep strictly increasing starts.
    ScoreModel score;
    const int primes[] = {1000003, 1000033, 1000037, 1000039, 1000081, 1000099, 1000117, 1000121};
    for (int round = 0; round < 3; ++round)
    {
        for (const int p : primes)
        {
            MasterBar bar;
            bar.timeSig = {1, p};
            score.masterBars.push_back(bar);
        }
    }
    const auto timeline = plainTimeline(score);
    REQUIRE(timeline.entries().size() == 24);
    for (std::size_t i = 1; i < timeline.entries().size(); ++i)
        CHECK(timeline.entries()[i].startPpq >= timeline.entries()[i - 1].startPpq);
    CHECK(std::isfinite(timeline.totalLengthPpq()));
    const auto p = timeline.locate(1.0e-6);
    REQUIRE(p);
}

TEST_CASE("PlaybackTimeline treats a rounding error below a bar start as the bar start", "[timeline]")
{
    // Five 4/4 bars: starts 0, 4, 8, 12, 16 and a total of 20.
    const auto score = scoreWithSignatures({{4, 4}, {4, 4}, {4, 4}, {4, 4}, {4, 4}});
    const auto timeline = plainTimeline(score);

    SECTION("a hair short of the start of bar 5")
    {
        const auto position = timeline.locate(15.999999999999998);
        REQUIRE(position.has_value());
        CHECK(position->status == TimelineStatus::Inside);
        CHECK(position->entryIndex == 4);
        CHECK(position->inBarPpq == 0.0);
    }
    SECTION("the tolerance is 1e-6 quarter notes")
    {
        CHECK(timeline.locate(16.0 - 5.0e-7)->entryIndex == 4);
        CHECK(timeline.locate(16.0 - 5.0e-7)->inBarPpq == 0.0);
        CHECK(timeline.locate(16.0 - 2.0e-6)->entryIndex == 3);
        CHECK(timeline.locate(16.0 - 2.0e-6)->inBarPpq == Approx(4.0 - 2.0e-6));
    }
    SECTION("exact boundaries and the middle of a bar are unchanged")
    {
        CHECK(timeline.locate(16.0)->entryIndex == 4);
        CHECK(timeline.locate(16.0)->inBarPpq == 0.0);
        CHECK(timeline.locate(17.5)->entryIndex == 4);
        CHECK(timeline.locate(17.5)->inBarPpq == Approx(1.5));
    }
    SECTION("just before the start of the score")
    {
        const auto position = timeline.locate(-1.0e-12);
        REQUIRE(position.has_value());
        CHECK(position->status == TimelineStatus::Inside);
        CHECK(position->entryIndex == 0);
        CHECK(position->inBarPpq == 0.0);
        CHECK(timeline.locate(-1.0e-3)->status == TimelineStatus::BeforeStart);
    }
    SECTION("a hair short of the end of the score")
    {
        const auto position = timeline.locate(19.999999999999996);
        REQUIRE(position.has_value());
        CHECK(position->status == TimelineStatus::AfterEnd);
        CHECK(position->entryIndex == 4);
        CHECK(position->inBarPpq == 4.0);
        CHECK(timeline.locate(19.9)->status == TimelineStatus::Inside);
    }
}
