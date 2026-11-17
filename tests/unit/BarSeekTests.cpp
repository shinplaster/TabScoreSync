// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "FixtureExpectations.h"
#include "TestSupport.h"

#include "core/timeline/BarSeek.h"
#include "core/timeline/RepeatExpander.h"

#include <catch2/catch_test_macros.hpp>

using namespace tss::test;

namespace
{

ScoreModel fourBars()
{
    ScoreModel score;
    for (int i = 0; i < 4; ++i)
    {
        MasterBar bar;
        bar.timeSig.numerator = 4;
        bar.timeSig.denominator = 4;
        score.masterBars.push_back(bar);
    }
    return score;
}

} // namespace

TEST_CASE("firstOccurrenceStartPpq finds the start of a bar in a flat timeline", "[timeline][seek]")
{
    const auto score = fourBars();
    const PlaybackTimeline timeline(score, identityExpansion(score).bars);
    for (int bar = 0; bar < 4; ++bar)
    {
        CHECK(firstEntryOfMasterBar(timeline, bar) == static_cast<std::size_t>(bar));
        CHECK(firstOccurrenceStartPpq(timeline, bar) == 4.0 * bar);
    }
    CHECK_FALSE(firstOccurrenceStartPpq(timeline, 4).has_value());
    CHECK_FALSE(firstOccurrenceStartPpq(timeline, -1).has_value());
}

TEST_CASE("firstOccurrenceStartPpq uses the first pass of a repeated bar", "[timeline][seek]")
{
    const auto score = fourBars();
    // 0 1 2 1 2 3: bars 1 and 2 are played twice.
    const PlaybackTimeline timeline(score, std::vector<ExpandedBar>{{0, 1}, {1, 1}, {2, 1}, {1, 2}, {2, 2}, {3, 1}});
    CHECK(firstEntryOfMasterBar(timeline, 1) == 1u);
    CHECK(firstOccurrenceStartPpq(timeline, 1) == 4.0);
    CHECK(firstOccurrenceStartPpq(timeline, 2) == 8.0);
    CHECK(firstOccurrenceStartPpq(timeline, 3) == 20.0);
}

TEST_CASE("firstOccurrenceStartPpq handles bars that are not played and empty timelines", "[timeline][seek]")
{
    const auto score = fourBars();
    const PlaybackTimeline timeline(score, std::vector<ExpandedBar>{{2, 1}, {0, 1}});
    CHECK(firstOccurrenceStartPpq(timeline, 2) == 0.0);
    CHECK(firstOccurrenceStartPpq(timeline, 0) == 4.0);
    CHECK_FALSE(firstOccurrenceStartPpq(timeline, 1).has_value());
    CHECK_FALSE(firstOccurrenceStartPpq(PlaybackTimeline(), 0).has_value());
}

TEST_CASE("firstOccurrenceStartPpq on the repeats fixture", "[timeline][seek][fixture]")
{
    const auto loaded = loadFixture("repeats");
    REQUIRE(loaded.ok());
    const auto expanded = expandRepeats(*loaded.score);
    const PlaybackTimeline timeline(*loaded.score, expanded.bars);
    for (std::size_t i = 0; i < timeline.entries().size(); ++i)
    {
        const int bar = timeline.entries()[i].masterBarIndex;
        const auto first = firstEntryOfMasterBar(timeline, bar);
        REQUIRE(first.has_value());
        CHECK(*first <= i);
        CHECK(timeline.entries()[*first].masterBarIndex == bar);
        if (timeline.entries()[i].pass == 1)
            CHECK(firstOccurrenceStartPpq(timeline, bar) <= timeline.entries()[i].startPpq);
    }
}
