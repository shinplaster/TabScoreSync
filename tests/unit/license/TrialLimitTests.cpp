// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/license/TrialLimit.h"
#include "core/sync/SyncMapper.h"
#include "core/timeline/PlaybackTimeline.h"
#include "core/timeline/RepeatExpander.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using namespace tss::core;
using namespace tss::core::license;
using Catch::Approx;

namespace
{

/** `count` bars of 4/4; the first is a pickup of `pickupQuarters` quarter notes when it is not 0. */
ScoreModel fourFourScore(std::size_t count, int pickupQuarters = 0)
{
    ScoreModel score;
    for (std::size_t b = 0; b < count; ++b)
    {
        MasterBar bar;
        bar.timeSig.numerator = 4;
        bar.timeSig.denominator = 4;
        score.masterBars.push_back(bar);
    }
    if (pickupQuarters > 0)
    {
        score.masterBars[0].anacrusis = true;
        score.masterBars[0].pickupDuration = Rational(pickupQuarters, 4);
    }
    return score;
}

ScorePosition mapLimited(const PlaybackTimeline& timeline, const ScoreModel& score, double scorePpq)
{
    SyncSettings settings;
    settings.anchorDawPpq = timeline.barOnePpq(); // DAW position == score position
    const auto mapped = SyncMapper(timeline, score, settings).map(scorePpq);
    const auto limit = trialLimitEntry(timeline, score);
    return limit ? applyTrialLimit(mapped, timeline, score, *limit) : mapped;
}

} // namespace

TEST_CASE("Trial limit: a short song is followed to the end", "[license][limit]")
{
    const auto score = fourFourScore(32);
    const PlaybackTimeline timeline(score, identityExpansion(score).bars);
    CHECK_FALSE(trialLimitEntry(timeline, score).has_value());
}

TEST_CASE("Trial limit: bar 33 is held at the end of bar 32", "[license][limit]")
{
    const auto score = fourFourScore(40);
    const PlaybackTimeline timeline(score, identityExpansion(score).bars);
    const auto limit = trialLimitEntry(timeline, score);
    REQUIRE(limit.has_value());
    CHECK(*limit == 32);
    CHECK(trialLimitPpq(timeline, *limit) == Approx(128.0));

    const auto inside = mapLimited(timeline, score, 4.0 * 31 + 1.5); // bar 32, beat 2
    CHECK(inside.barNumber == 32);
    CHECK_FALSE(inside.trialLimited);
    CHECK(inside.beatIndex == 1);

    for (const double ppq : {128.0, 128.0 - 0.5e-6, 130.0, 159.99, 1000.0})
    {
        CAPTURE(ppq);
        const auto held = mapLimited(timeline, score, ppq);
        CHECK(held.trialLimited);
        CHECK(held.barNumber == 32);
        CHECK(held.entryIndex == 31);
        CHECK(held.beatIndex == 3);
        CHECK(held.beatFraction == Approx(1.0));
        CHECK(held.inBarPpq == Approx(4.0));
    }

    // Before the start: unchanged.
    CHECK_FALSE(mapLimited(timeline, score, -4.0).trialLimited);
}

TEST_CASE("Trial limit: a pickup is bar 0 and does not count", "[license][limit]")
{
    const auto score = fourFourScore(40, 1); // pickup + bars 1..39
    const PlaybackTimeline timeline(score, identityExpansion(score).bars);
    const auto limit = trialLimitEntry(timeline, score);
    REQUIRE(limit.has_value());
    CHECK(*limit == 33); // entries 0 (pickup) .. 32 (bar 32) are free
    CHECK(printedBarNumber(score, timeline.entries()[*limit].masterBarIndex) == 33);

    const auto held = mapLimited(timeline, score, timeline.entries()[*limit].startPpq + 1.0);
    CHECK(held.trialLimited);
    CHECK(held.barNumber == 32);
}

TEST_CASE("Trial limit: after bar 33 the cursor stays held, even when a D.S. goes back", "[license][limit]")
{
    // Bars 1..34; bar 34 has "D.S." back to a segno on bar 2 (owner's rule (b), 2026-11-26).
    auto score = fourFourScore(34);
    score.masterBars[1].targets.push_back(DirectionTarget::Segno);
    score.masterBars[33].jumps.push_back(DirectionJump::DaSegno);
    const auto order = expandRepeats(score);
    const PlaybackTimeline timeline(score, order.bars);
    REQUIRE(timeline.entries().size() > 34); // the jump plays bars 2.. again

    const auto limit = trialLimitEntry(timeline, score);
    REQUIRE(limit.has_value());
    CHECK(*limit == 32);

    // Entry 35 is bar 2 played again after the jump: still held at the end of bar 32.
    const auto& replayed = timeline.entries()[35];
    CHECK(printedBarNumber(score, replayed.masterBarIndex) <= 32);
    const auto held = mapLimited(timeline, score, replayed.startPpq + 1.0);
    CHECK(held.trialLimited);
    CHECK(held.entryIndex == 31);
}

TEST_CASE("Trial limit: repeats inside the first 32 bars are followed", "[license][limit]")
{
    // Bars 1..4 repeated 4 times, then bars 5..40: the instances of bars 1..32 before bar 33 are free.
    auto score = fourFourScore(40);
    score.masterBars[0].repeatStart = true;
    score.masterBars[3].repeatEndCount = 4;
    const PlaybackTimeline timeline(score, expandRepeats(score).bars);
    const auto limit = trialLimitEntry(timeline, score);
    REQUIRE(limit.has_value());
    CHECK(*limit == 16 + 28); // 16 repeated entries, then bars 5..32
    CHECK_FALSE(mapLimited(timeline, score, timeline.entries()[*limit - 1].startPpq + 1.0).trialLimited);
    CHECK(mapLimited(timeline, score, timeline.entries()[*limit].startPpq).trialLimited);
}
