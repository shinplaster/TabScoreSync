// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "TestSupport.h"

#include "core/timeline/BarNavigation.h"
#include "core/timeline/RepeatExpander.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using namespace tss::test;
using Catch::Approx;

namespace
{

constexpr double kPaused = 1.0e-4;

/** `count` bars of 4/4; the first is a pickup of one quarter note when `pickup`. */
ScoreModel bars(int count, bool pickup = false)
{
    ScoreModel score;
    for (int i = 0; i < count; ++i)
    {
        MasterBar bar;
        bar.timeSig.numerator = 4;
        bar.timeSig.denominator = 4;
        score.masterBars.push_back(bar);
    }
    if (pickup)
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

/** Bars 0..9 where 4..7 (bar numbers 5..8) are played twice: 0 1 2 3 4 5 6 7 4 5 6 7 8 9. */
PlaybackTimeline withRepeat(const ScoreModel& score)
{
    std::vector<ExpandedBar> order;
    for (int i = 0; i < 8; ++i)
        order.push_back({i, 1});
    for (int i = 4; i < 8; ++i)
        order.push_back({i, 2});
    order.push_back({8, 1});
    order.push_back({9, 1});
    return PlaybackTimeline(score, order);
}

void addSection(ScoreModel& score, int bar, const char* letter)
{
    score.masterBars[static_cast<std::size_t>(bar)].section = Section{letter, ""};
}

} // namespace

TEST_CASE("Right goes to the next bar in printed order and stops after the last", "[navigation]")
{
    const auto score = bars(4);
    const auto timeline = flat(score);
    CHECK(nextBarTarget(timeline, 0.0) == 4.0);
    CHECK(nextBarTarget(timeline, 5.5) == 8.0);           // from inside bar 2
    CHECK(nextBarTarget(timeline, 12.0) == std::nullopt); // the last bar
    CHECK(nextBarTarget(timeline, 16.0) == std::nullopt); // at the end
    CHECK(nextBarTarget(PlaybackTimeline(), 0.0) == std::nullopt);
}

TEST_CASE("Left goes to the head of this bar first, then to the previous bar", "[navigation]")
{
    const auto score = bars(4);
    const auto timeline = flat(score);
    CHECK(previousBarTarget(timeline, 9.5, kPaused) == 8.0);          // inside bar 3: its head
    CHECK(previousBarTarget(timeline, 8.0, kPaused) == 4.0);          // at its head: the bar before
    CHECK(previousBarTarget(timeline, 4.00001, kPaused) == 0.0);      // within the tolerance counts as the head
    CHECK(previousBarTarget(timeline, 1.0, kPaused) == 0.0);          // the first bar: its head
    CHECK(previousBarTarget(timeline, 0.0, kPaused) == std::nullopt); // already at the start
    CHECK(previousBarTarget(timeline, 16.0, kPaused) == 12.0);        // at the end: the head of the last bar
}

TEST_CASE("While playing, the first beat of a bar counts as its head", "[navigation]")
{
    const auto score = bars(4);
    const auto timeline = flat(score);
    const double playing = headTolerancePpq(score, timeline, 8.5, true);
    CHECK(playing == Approx(1.0)); // a quarter note in 4/4
    CHECK(previousBarTarget(timeline, 8.5, playing) == 4.0);
    CHECK(previousBarTarget(timeline, 9.5, playing) == 8.0);
    CHECK(headTolerancePpq(score, timeline, 8.5, false) == Approx(kPaused));

    auto eighths = bars(2);
    eighths.masterBars[1].timeSig.numerator = 6;
    eighths.masterBars[1].timeSig.denominator = 8;
    CHECK(headTolerancePpq(eighths, flat(eighths), 4.2, true) == Approx(1.5)); // a dotted quarter: the beat of 6/8
    eighths.masterBars[1].timeSig.numerator = 7;
    CHECK(headTolerancePpq(eighths, flat(eighths), 4.2, true) == Approx(0.5)); // 7/8: an eighth
    eighths.masterBars[1].timeSig.numerator = 3;
    CHECK(headTolerancePpq(eighths, flat(eighths), 4.2, true) == Approx(0.5)); // 3/8: an eighth

    // A pickup of one quarter in 4/4: half of it (so that Left can go back to its head while playing).
    const auto pickup = bars(2, true);
    CHECK(headTolerancePpq(pickup, flat(pickup), 3.2, true) == Approx(0.5));
}

TEST_CASE("Right and Left never visit the second pass of a repeat", "[navigation]")
{
    const auto score = bars(10);
    const auto timeline = withRepeat(score);
    // Pressing Right from the start walks 0 1 2 ... 9 once each.
    double here = 0.0;
    std::vector<double> visited{here};
    while (const auto next = nextBarTarget(timeline, here))
    {
        here = *next;
        visited.push_back(here);
    }
    CHECK(visited == std::vector<double>{0, 4, 8, 12, 16, 20, 24, 28, 48, 52});

    // On the second pass of bar 6 (index 5, entry 9 at 36): Right goes to the first pass of bar 7.
    CHECK(nextBarTarget(timeline, 37.0) == 24.0);
    // Left: first the head of THIS pass, then the first pass of bar 5.
    CHECK(previousBarTarget(timeline, 37.0, kPaused) == 36.0);
    CHECK(previousBarTarget(timeline, 36.0, kPaused) == 16.0);
}

TEST_CASE("Expand repeats off: the printed order is the playback order", "[navigation]")
{
    const auto score = bars(10);
    const auto timeline = flat(score);
    CHECK(nextBarTarget(timeline, 28.0) == 32.0);
    CHECK(previousBarTarget(timeline, 32.0, kPaused) == 28.0);
}

TEST_CASE("Bars that are never played are skipped", "[navigation]")
{
    const auto score = bars(5);
    // Bar index 2 is never played (a jump goes past it).
    const PlaybackTimeline timeline(score, std::vector<ExpandedBar>{{0, 1}, {1, 1}, {3, 1}, {4, 1}});
    CHECK(nextBarTarget(timeline, 4.0) == 8.0); // from bar index 1 to index 3
    CHECK(previousBarTarget(timeline, 8.0, kPaused) == 4.0);
    CHECK(lastBarTarget(timeline) == 12.0);
}

TEST_CASE("A pickup: Left from bar 1 goes to the start of the pickup", "[navigation]")
{
    const auto score = bars(3, true);
    const auto timeline = flat(score);
    // The pickup (one quarter) starts at 3 after its lead-in; bar 1 starts at 4.
    REQUIRE(timeline.entries()[1].startPpq == Approx(4.0));
    CHECK(previousBarTarget(timeline, 4.0, kPaused) == 0.0); // the first play of the pickup starts at 0
    CHECK(nextBarTarget(timeline, 0.0) == 4.0);
    CHECK(previousBarTarget(timeline, 3.5, kPaused) == 0.0); // inside the pickup: its head
    CHECK(previousBarTarget(timeline, 0.0, kPaused) == std::nullopt);
}

TEST_CASE("Down goes to the next section mark in printed order", "[navigation][sections]")
{
    auto score = bars(10);
    addSection(score, 0, "A");
    addSection(score, 4, "B");
    addSection(score, 8, "C");
    const auto timeline = withRepeat(score);

    CHECK(sectionStarts(score) == std::vector<int>{0, 4, 8});
    CHECK(nextSectionTarget(score, timeline, 0.0).ppq == 16.0);
    CHECK(nextSectionTarget(score, timeline, 37.0).ppq == 48.0); // the second pass of B: on to C
    const auto atEnd = nextSectionTarget(score, timeline, 49.0);
    CHECK_FALSE(atEnd.noSections);
    CHECK(atEnd.ppq == std::nullopt); // after the last section
}

TEST_CASE("Up goes to the head of this section first, as this play passed it", "[navigation][sections]")
{
    auto score = bars(10);
    addSection(score, 0, "A");
    addSection(score, 4, "B");
    addSection(score, 8, "C");
    const auto timeline = withRepeat(score);

    // In the second pass of B (bar index 6 at 40): back to where this pass started B (entry 8 at 32).
    CHECK(previousSectionTarget(score, timeline, 40.0, kPaused).ppq == 32.0);
    // At that head: the previous section, A, at 0.
    CHECK(previousSectionTarget(score, timeline, 32.0, kPaused).ppq == 0.0);
    // In the first pass of B: its first head.
    CHECK(previousSectionTarget(score, timeline, 20.0, kPaused).ppq == 16.0);
    // Inside A: its head; at its head nothing before it.
    CHECK(previousSectionTarget(score, timeline, 6.0, kPaused).ppq == 0.0);
    CHECK(previousSectionTarget(score, timeline, 0.0, kPaused).ppq == std::nullopt);
}

TEST_CASE("Up before the first section mark goes to the start of the song", "[navigation][sections]")
{
    auto score = bars(6);
    addSection(score, 2, "Verse");
    const auto timeline = flat(score);
    CHECK(previousSectionTarget(score, timeline, 5.0, kPaused).ppq == 0.0);
    CHECK(previousSectionTarget(score, timeline, 8.0, kPaused).ppq == 0.0); // at the head of the only section
    CHECK(nextSectionTarget(score, timeline, 0.0).ppq == 8.0);
}

TEST_CASE("A score without section marks: Up and Down say so", "[navigation][sections]")
{
    const auto score = bars(4);
    const auto timeline = flat(score);
    CHECK(sectionStarts(score).empty());
    CHECK(nextSectionTarget(score, timeline, 0.0).noSections);
    CHECK(previousSectionTarget(score, timeline, 6.0, kPaused).noSections);
    CHECK(nextSectionTarget(score, timeline, 0.0).ppq == std::nullopt);
}

TEST_CASE("End goes to the last bar of the range, then to the last bar", "[navigation][end]")
{
    const auto score = bars(10);
    const auto timeline = withRepeat(score);
    // The last bar in printed order is index 9 (at 52), not the end of the song.
    CHECK(lastBarTarget(timeline) == 52.0);
    CHECK(endTarget(timeline, std::nullopt, 0.0, kPaused) == 52.0);
    // A range whose last entry is entry 11 (bar index 7, second pass, at 44).
    CHECK(endTarget(timeline, std::size_t{11}, 0.0, kPaused) == 44.0);
    CHECK(endTarget(timeline, std::size_t{11}, 44.0, kPaused) == 52.0); // the second press
    CHECK(endTarget(timeline, std::size_t{11}, 44.6, 1.0) == 52.0);     // while playing: within the first beat
    CHECK(endTarget(timeline, std::size_t{11}, 45.5, 1.0) == 44.0);     // later in that bar: its head again
    CHECK(endTarget(timeline, std::size_t{11}, 43.5, 1.0) == 44.0);     // before it
    CHECK(endTarget(timeline, std::size_t{99}, 0.0, kPaused) == 52.0);  // no such entry: as without a range
    CHECK(endTarget(PlaybackTimeline(), std::nullopt, 0.0, kPaused) == std::nullopt);
}

TEST_CASE("End in the limited mode stops at the last free entry", "[navigation][end][license]")
{
    const auto score = bars(10);
    const auto timeline = withRepeat(score);
    // The limit is entry 8 (the first one that is not free): the last free entry, 7, starts at 28.
    CHECK(endTargetWithinLimit(timeline, 52.0, std::size_t{8}) == 28.0);
    CHECK(endTargetWithinLimit(timeline, 20.0, std::size_t{8}) == 20.0); // before the limit: unchanged
    CHECK(endTargetWithinLimit(timeline, 52.0, std::nullopt) == 52.0);
    CHECK(endTargetWithinLimit(timeline, 52.0, std::size_t{0}) == 0.0);
}

TEST_CASE("A page scrolls the visible part less 40 pixels", "[navigation][scroll]")
{
    CHECK(pageScrollStep(false, 1100, 600, 0.0) == 560);
    CHECK(pageScrollStep(true, 1100, 600, 120.0) == 940); // a row: less the pinned header
    CHECK(pageScrollStep(false, 1100, 30, 0.0) == 1);
    CHECK(pageScrollStep(true, 100, 600, 120.0) == 1);
}
