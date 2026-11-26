// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/license/TrialLimit.h"
#include "core/sync/SyncMapper.h"
#include "core/timeline/PlaybackTimeline.h"
#include "core/timeline/RepeatExpander.h"

#include "../TestSupport.h"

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

TEST_CASE("Trial limit: a pickup does not count", "[license][limit]")
{
    const auto score = fourFourScore(40, 1); // pickup + bars 1..39
    const PlaybackTimeline timeline(score, identityExpansion(score).bars);
    const auto limit = trialLimitEntry(timeline, score);
    REQUIRE(limit.has_value());
    CHECK(*limit == 33); // entries 0 (pickup) .. 32 (bar 32) are free: 32 full bars
    CHECK(printedBarNumber(score, timeline.entries()[*limit].masterBarIndex) == 33);

    const auto held = mapLimited(timeline, score, timeline.entries()[*limit].startPpq + 1.0);
    CHECK(held.trialLimited);
    CHECK(held.barNumber == 32);
}

TEST_CASE("Trial limit: with a pickup and a D.C., the full bars played count", "[license][limit]")
{
    // Pickup + bars 1..19; "D.C." on bar 19 plays bars 1..19 again (Guitar Pro 8 does not play the pickup again).
    auto score = fourFourScore(20, 1);
    score.masterBars[19].jumps.push_back(DirectionJump::DaCapo);
    const PlaybackTimeline timeline(score, expandRepeats(score).bars);
    REQUIRE(timeline.entries().size() == 39);

    const auto limit = trialLimitEntry(timeline, score);
    REQUIRE(limit.has_value());
    // The pickup (not counted), 19 bars, then bars 1..13 of the second time: bar 14 is the 33rd counted bar.
    CHECK(*limit == 33);
    CHECK(printedBarNumber(score, timeline.entries()[*limit].masterBarIndex) == 14);
}

TEST_CASE("Trial limit: after 32 played bars the cursor stays held, even when a D.S. goes back", "[license][limit]")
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

    // Back before the limit (the DAW moved back): followed again.
    CHECK_FALSE(mapLimited(timeline, score, timeline.entries()[20].startPpq + 1.0).trialLimited);
}

TEST_CASE("Trial limit: repeated bars count as played bars", "[license][limit]")
{
    // Bars 1..4 played 4 times, then bars 5..40: 16 entries of the repeat, then bars 5..20 are the 32 free bars.
    auto score = fourFourScore(40);
    score.masterBars[0].repeatStart = true;
    score.masterBars[3].repeatEndCount = 4;
    const PlaybackTimeline timeline(score, expandRepeats(score).bars);
    const auto limit = trialLimitEntry(timeline, score);
    REQUIRE(limit.has_value());
    CHECK(*limit == 32);
    CHECK(printedBarNumber(score, timeline.entries()[*limit].masterBarIndex) == 21);
    CHECK_FALSE(mapLimited(timeline, score, timeline.entries()[*limit - 1].startPpq + 1.0).trialLimited);

    const auto held = mapLimited(timeline, score, timeline.entries()[*limit].startPpq);
    CHECK(held.trialLimited);
    CHECK(held.entryIndex == 31);
    CHECK(held.barNumber == 20);

    // Not expanded: the printed bars, so bar 33 is the limit.
    const PlaybackTimeline flat(score, identityExpansion(score).bars);
    const auto flatLimit = trialLimitEntry(flat, score);
    REQUIRE(flatLimit.has_value());
    CHECK(*flatLimit == 32);
    CHECK(printedBarNumber(score, flat.entries()[*flatLimit].masterBarIndex) == 33);
}

TEST_CASE("Trial limit: a D.C. counts the bars played again", "[license][limit]")
{
    // Bars 1..20 with "D.C." on bar 20: 40 entries, the second time through bars 1..12 completes the 32 bars.
    auto score = fourFourScore(20);
    score.masterBars[19].jumps.push_back(DirectionJump::DaCapo);
    const PlaybackTimeline timeline(score, expandRepeats(score).bars);
    REQUIRE(timeline.entries().size() == 40);
    const auto limit = trialLimitEntry(timeline, score);
    REQUIRE(limit.has_value());
    CHECK(*limit == 32);
    CHECK(printedBarNumber(score, timeline.entries()[*limit].masterBarIndex) == 13);

    // Not expanded the song has 20 bars only: followed to the end.
    const PlaybackTimeline flat(score, identityExpansion(score).bars);
    CHECK_FALSE(trialLimitEntry(flat, score).has_value());
}

TEST_CASE("Trial limit: repeat_endings.gp stops after 32 of its 33 played bars", "[license][limit]")
{
    // 16 printed bars, 33 entries in Guitar Pro's playback order (PR #42): entry 33 (printed bar 16) is not followed.
    const auto result = tss::test::loadFixture("repeat_endings");
    REQUIRE(result.ok());
    const auto& score = *result.score;
    const PlaybackTimeline timeline(score, expandRepeats(score).bars);
    REQUIRE(timeline.entries().size() == 33);

    const auto limit = trialLimitEntry(timeline, score);
    REQUIRE(limit.has_value());
    CHECK(*limit == 32);
    CHECK(printedBarNumber(score, timeline.entries()[32].masterBarIndex) == 16);

    const auto held = mapLimited(timeline, score, timeline.entries()[32].startPpq + 2.0);
    CHECK(held.trialLimited);
    CHECK(held.entryIndex == 31);
    CHECK(held.barNumber == 10);

    const PlaybackTimeline flat(score, identityExpansion(score).bars);
    CHECK_FALSE(trialLimitEntry(flat, score).has_value());
}
