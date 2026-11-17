// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/sync/StandalonePosition.h"
#include "core/timeline/RepeatExpander.h"
#include "core/sync/SyncMapper.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <limits>

#include <vector>

using namespace tss::core;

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

ScorePosition positionAt(const ScoreModel& score, const PlaybackTimeline& timeline, double ppq)
{
    const SyncSettings settings;
    return SyncMapper(timeline, score, settings).map(ppq);
}

} // namespace

TEST_CASE("A pending seek is resolved by the generation the audio thread reports", "[standalone][position]")
{
    const PendingSeek pending{5, 12.0};
    CHECK_FALSE(isSeekApplied(pending, 0));
    CHECK_FALSE(isSeekApplied(pending, 4));
    CHECK(isSeekApplied(pending, 5));
    CHECK(isSeekApplied(pending, 6)); // a later seek supersedes it
    CHECK(isSeekApplied(pending, std::numeric_limits<std::uint64_t>::max()));
}

TEST_CASE("A new tempo keeps the same PPQ", "[standalone][position]")
{
    const auto score = fourBars();
    const PlaybackTimeline timeline(score, identityExpansion(score).bars);
    const auto origin = rebaseOrigin(9.5, positionAt(score, timeline, 9.5));
    CHECK(rebaseTargetPpq(origin, false, timeline) == 9.5);
    // Also at the end, and without a score.
    CHECK(rebaseTargetPpq(rebaseOrigin(16.0, positionAt(score, timeline, 16.0)), false, timeline) == 16.0);
    CHECK(rebaseTargetPpq(rebaseOrigin(3.0, std::nullopt), false, PlaybackTimeline()) == 3.0);
}

TEST_CASE("A new playback order goes to the first pass of the current bar", "[standalone][position]")
{
    const auto score = fourBars();
    const PlaybackTimeline flat(score, identityExpansion(score).bars);
    // Order with a repeat: 0 1 2 1 2 3.
    const PlaybackTimeline repeated(score, std::vector<ExpandedBar>{{0, 1}, {1, 1}, {2, 1}, {1, 2}, {2, 2}, {3, 1}});

    // Playing the second pass of bar 1 (entry 3, ppq 12..16, 13.0 is in it): the flat order has bar 1 at 4.
    const auto second = rebaseOrigin(13.0, positionAt(score, repeated, 13.0));
    REQUIRE(second.masterBarIndex.has_value());
    CHECK(*second.masterBarIndex == 1);
    CHECK_FALSE(second.atEnd);
    CHECK(rebaseTargetPpq(second, true, flat) == 4.0);

    // From the flat order into the repeated one: the first pass of bar 2 is at 8.
    CHECK(rebaseTargetPpq(rebaseOrigin(9.0, positionAt(score, flat, 9.0)), true, repeated) == 8.0);
    // Bar 3 is played once, at 20 in the repeated order.
    CHECK(rebaseTargetPpq(rebaseOrigin(13.0, positionAt(score, flat, 13.0)), true, repeated) == 20.0);
}

TEST_CASE("A new playback order keeps the end position at the end", "[standalone][position]")
{
    const auto score = fourBars();
    const PlaybackTimeline flat(score, identityExpansion(score).bars);
    const PlaybackTimeline repeated(score, std::vector<ExpandedBar>{{0, 1}, {1, 1}, {2, 1}, {1, 2}, {2, 2}, {3, 1}});

    const auto atEnd = rebaseOrigin(16.0, positionAt(score, flat, 16.0));
    REQUIRE(atEnd.masterBarIndex.has_value());
    CHECK(atEnd.atEnd);
    CHECK(rebaseTargetPpq(atEnd, true, repeated) == 24.0);
    CHECK(rebaseTargetPpq(rebaseOrigin(24.0, positionAt(score, repeated, 24.0)), true, flat) == 16.0);
}

TEST_CASE("A new playback order without a bar has no target", "[standalone][position]")
{
    const auto score = fourBars();
    const PlaybackTimeline flat(score, identityExpansion(score).bars);
    CHECK_FALSE(rebaseTargetPpq(rebaseOrigin(5.0, std::nullopt), true, flat).has_value());

    // A bar that the new order does not play: the start.
    const PlaybackTimeline partial(score, std::vector<ExpandedBar>{{0, 1}, {1, 1}});
    CHECK(rebaseTargetPpq(rebaseOrigin(13.0, positionAt(score, flat, 13.0)), true, partial) == 0.0);
}
