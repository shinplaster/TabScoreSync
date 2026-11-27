// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// The bar range of the practice panel: printed numbers, placement on the playback order, the trial limit, Home, and
// the practice settings.

#include "TestSupport.h"

#include "core/license/TrialLimit.h"
#include "core/sync/BarRange.h"
#include "core/sync/PracticeSettings.h"
#include "core/timeline/RepeatExpander.h"

#include <catch2/catch_test_macros.hpp>

#include <limits>
#include <vector>

using namespace tss::test;

namespace
{

ScoreModel barsOf(int count, bool pickup = false)
{
    ScoreModel score;
    for (int i = 0; i < count; ++i)
    {
        MasterBar bar;
        bar.timeSig.numerator = 4;
        bar.timeSig.denominator = 4;
        score.masterBars.push_back(bar);
    }
    if (pickup && count > 0)
    {
        score.masterBars[0].anacrusis = true;
        score.masterBars[0].pickupDuration = Rational(1, 4);
    }
    return score;
}

PlaybackTimeline flat(const ScoreModel& score)
{
    return PlaybackTimeline(score, identityExpansion(score).bars);
}

PlaybackTimeline orderOf(const ScoreModel& score, std::initializer_list<int> bars)
{
    std::vector<ExpandedBar> order;
    std::vector<int> passes(score.masterBars.size(), 0);
    for (const int bar : bars)
        order.push_back({bar, ++passes[static_cast<std::size_t>(bar)]});
    return PlaybackTimeline(score, order);
}

} // namespace

TEST_CASE("masterBarIndexOfPrinted inverts printedBarNumber and rounds to the score", "[practice][range]")
{
    const auto plain = barsOf(10);
    CHECK(masterBarIndexOfPrinted(plain, 1) == 0);
    CHECK(masterBarIndexOfPrinted(plain, 5) == 4);
    CHECK(masterBarIndexOfPrinted(plain, 0) == 0);    // below the first bar
    CHECK(masterBarIndexOfPrinted(plain, 99) == 9);   // past the last
    CHECK(masterBarIndexOfPrinted(plain, -7) == 0);
    CHECK(masterBarIndexOfPrinted(plain, std::numeric_limits<int>::min()) == 0);
    CHECK(masterBarIndexOfPrinted(plain, std::numeric_limits<int>::max()) == 9);

    const auto pickup = barsOf(10, true);
    CHECK(masterBarIndexOfPrinted(pickup, 0) == 0); // the pickup
    CHECK(masterBarIndexOfPrinted(pickup, 1) == 1);
    CHECK(masterBarIndexOfPrinted(pickup, 9) == 9);
    for (int index = 0; index < 10; ++index)
        CHECK(masterBarIndexOfPrinted(pickup, printedBarNumber(pickup, index)) == index);

    CHECK(masterBarIndexOfPrinted(ScoreModel{}, 3) == -1);
}

TEST_CASE("barRangeFromPrinted puts the numbers in order and rounds them", "[practice][range]")
{
    const auto score = barsOf(12);
    CHECK(barRangeFromPrinted(score, 5, 10) == BarRange{4, 9});
    CHECK(barRangeFromPrinted(score, 10, 5) == BarRange{4, 9});
    CHECK(barRangeFromPrinted(score, 0, 40) == BarRange{0, 11});
    CHECK(barRangeFromPrinted(score, 7, 7) == BarRange{6, 6});
    CHECK_FALSE(barRangeFromPrinted(ScoreModel{}, 1, 2).has_value());
}

TEST_CASE("placeBarRange: a flat order", "[practice][range]")
{
    const auto score = barsOf(12);
    const auto timeline = flat(score);
    const auto placement = placeBarRange(timeline, {4, 9});
    REQUIRE(placement.has_value());
    CHECK(placement->startEntry == 4);
    CHECK(placement->endEntry == 9);
    CHECK(placement->ppq.startPpq == 16.0);
    CHECK(placement->ppq.endPpq == 40.0);

    const auto single = placeBarRange(timeline, {0, 0});
    REQUIRE(single.has_value());
    CHECK(single->ppq.startPpq == 0.0);
    CHECK(single->ppq.endPpq == 4.0);

    CHECK_FALSE(placeBarRange(timeline, {5, 4}).has_value());
    CHECK_FALSE(placeBarRange(timeline, {-1, 4}).has_value());
    CHECK_FALSE(placeBarRange(PlaybackTimeline{}, {0, 0}).has_value());
}

TEST_CASE("placeBarRange: inside a repeat it covers the first pass; past it, both passes", "[practice][range]")
{
    // Bars 5-8 (indices 4..7) are played twice: 1 2 3 4 | 5 6 7 8 | 5 6 7 8 | 9 10.
    const auto score = barsOf(10);
    const auto timeline = orderOf(score, {0, 1, 2, 3, 4, 5, 6, 7, 4, 5, 6, 7, 8, 9});

    const auto inside = placeBarRange(timeline, {4, 7});
    REQUIRE(inside.has_value());
    CHECK(inside->startEntry == 4);
    CHECK(inside->endEntry == 7);

    // "5-9" goes through 5 6 7 8 5 6 7 8 9 (design 3.2).
    const auto across = placeBarRange(timeline, {4, 8});
    REQUIRE(across.has_value());
    CHECK(across->startEntry == 4);
    CHECK(across->endEntry == 12);
    CHECK(across->ppq.startPpq == 16.0);
    CHECK(across->ppq.endPpq == 52.0);
}

TEST_CASE("placeBarRange: bars that are never played are replaced by played ones", "[practice][range]")
{
    // A jump skips bars 3 and 4 (indices 2, 3): 1 2 5 6.
    const auto score = barsOf(6);
    const auto timeline = orderOf(score, {0, 1, 4, 5});

    const auto startSkipped = placeBarRange(timeline, {2, 5}); // starts on a skipped bar: from bar 5 (index 4)
    REQUIRE(startSkipped.has_value());
    CHECK(startSkipped->startEntry == 2);
    CHECK(startSkipped->endEntry == 3);

    const auto endSkipped = placeBarRange(timeline, {0, 3}); // ends on a skipped bar: up to bar 2 (index 1)
    REQUIRE(endSkipped.has_value());
    CHECK(endSkipped->startEntry == 0);
    CHECK(endSkipped->endEntry == 1);

    CHECK_FALSE(placeBarRange(timeline, {2, 3}).has_value()); // nothing of it is played
}

TEST_CASE("placeBarRange: a range from the pickup starts at 0 (the missing beats)", "[practice][range]")
{
    const auto score = barsOf(5, true);
    const auto timeline = flat(score);
    REQUIRE(timeline.leadInPpq() == 3.0);
    const auto placement = placeBarRange(timeline, {0, 2});
    REQUIRE(placement.has_value());
    CHECK(placement->ppq.startPpq == 0.0);
    CHECK(placement->ppq.endPpq == timeline.entries()[2].startPpq + timeline.entries()[2].lengthPpq);

    const auto later = placeBarRange(timeline, {1, 2});
    REQUIRE(later.has_value());
    CHECK(later->ppq.startPpq == timeline.entries()[1].startPpq);
}

TEST_CASE("limitBarRange keeps a range within the free bars", "[practice][range][license]")
{
    const auto score = barsOf(40);
    const auto timeline = flat(score);
    const auto limit = license::trialLimitEntry(timeline, score); // entry 32 (bar 33)
    REQUIRE(limit == 32u);

    SECTION("no limit, or a range before it: unchanged")
    {
        CHECK(limitBarRange(timeline, {4, 39}, std::nullopt).range == BarRange{4, 39});
        CHECK_FALSE(limitBarRange(timeline, {4, 39}, std::nullopt).clamped);
        const auto inside = limitBarRange(timeline, {4, 31}, limit);
        CHECK(inside.range == BarRange{4, 31});
        CHECK_FALSE(inside.clamped);
    }
    SECTION("a range that reaches past the limit ends at the last free bar")
    {
        const auto cut = limitBarRange(timeline, {4, 39}, limit);
        CHECK(cut.range == BarRange{4, 31});
        CHECK(cut.clamped);
    }
    SECTION("a range wholly past the limit becomes the last free bar")
    {
        const auto cut = limitBarRange(timeline, {35, 38}, limit);
        CHECK(cut.range == BarRange{31, 31});
        CHECK(cut.clamped);
    }
    SECTION("with repeats the limit counts played bars")
    {
        // 1..20 played twice: entry 32 is the 13th bar of the second pass.
        const auto twenty = barsOf(20);
        std::vector<ExpandedBar> order;
        for (int pass = 1; pass <= 2; ++pass)
            for (int bar = 0; bar < 20; ++bar)
                order.push_back({bar, pass});
        const PlaybackTimeline repeated(twenty, order);
        const auto repeatedLimit = license::trialLimitEntry(repeated, twenty);
        REQUIRE(repeatedLimit == 32u);
        // A range on the first pass is free whatever its bars are.
        CHECK_FALSE(limitBarRange(repeated, {14, 19}, repeatedLimit).clamped);
    }
}

TEST_CASE("homeTargetPpq: the start of the range, then the start of the song", "[practice][range]")
{
    CHECK(homeTargetPpq(std::nullopt, 37.0, 1e-4) == 0.0);
    CHECK(homeTargetPpq(16.0, 37.0, 1e-4) == 16.0);
    CHECK(homeTargetPpq(16.0, 16.0, 1e-4) == 0.0);
    CHECK(homeTargetPpq(16.0, 16.00005, 1e-4) == 0.0);
    CHECK(homeTargetPpq(16.0, 3.0, 1e-4) == 16.0); // before the range: to its start
    CHECK(homeTargetPpq(std::numeric_limits<double>::quiet_NaN(), 5.0, 1e-4) == 0.0);
}

TEST_CASE("sanitizedPractice keeps the bar range in order and in range", "[practice][state]")
{
    PracticeSettings settings;
    settings.hasBars = true;
    settings.rangeMode = RepeatRangeMode::Bars;
    settings.fromBar = 12;
    settings.toBar = 3;
    auto clean = sanitizedPractice(settings);
    CHECK(clean.fromBar == 3);
    CHECK(clean.toBar == 12);
    CHECK(clean.repeatsBars());

    settings.fromBar = -5;
    settings.toBar = kMaxPracticeBarNumber + 10;
    clean = sanitizedPractice(settings);
    CHECK(clean.fromBar == 0);
    CHECK(clean.toBar == kMaxPracticeBarNumber);

    // No bars: the whole song.
    settings.hasBars = false;
    clean = sanitizedPractice(settings);
    CHECK(clean.rangeMode == RepeatRangeMode::WholeSong);
    CHECK_FALSE(clean.repeatsBars());
    CHECK(clean.fromBar == 1);
    CHECK(clean.toBar == 1);
}

TEST_CASE("limitBarRange shortens a range across a repeat to the free bars", "[practice][range][license]")
{
    // 30 bars, bars 1-10 played twice: entries 0-9 and 10-19 are bars 1-10, entries 20-39 bars 11-30.
    const auto score = barsOf(30);
    std::vector<ExpandedBar> order;
    for (int pass = 1; pass <= 2; ++pass)
        for (int bar = 0; bar < 10; ++bar)
            order.push_back({bar, pass});
    for (int bar = 10; bar < 30; ++bar)
        order.push_back({bar, 1});
    const PlaybackTimeline timeline(score, order);
    const auto limit = license::trialLimitEntry(timeline, score);
    REQUIRE(limit == 32u); // bar 23 (index 22)

    // Bars 6-26: its end is entry 35. The latest end bar that keeps it before entry 32 is bar 22 (index 21, entry 31).
    const auto cut = limitBarRange(timeline, {5, 25}, limit);
    CHECK(cut.clamped);
    CHECK(cut.range == BarRange{5, 21});
    const auto placement = placeBarRange(timeline, cut.range);
    REQUIRE(placement.has_value());
    CHECK(placement->endEntry == 31);
}
