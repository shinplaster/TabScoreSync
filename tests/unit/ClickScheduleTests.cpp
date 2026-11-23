// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/CancellationToken.h"
#include "core/model/ScoreModel.h"
#include "core/sync/ClickSchedule.h"
#include "core/timeline/PlaybackTimeline.h"
#include "core/timeline/RepeatExpander.h"
#include "core/timeline/TempoMap.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <utility>
#include <vector>

using namespace tss::core;
using Catch::Approx;

namespace
{

MasterBar barOf(int numerator, int denominator)
{
    MasterBar bar;
    bar.timeSig.numerator = numerator;
    bar.timeSig.denominator = denominator;
    return bar;
}

ScoreModel scoreOf(std::initializer_list<std::pair<int, int>> signatures)
{
    ScoreModel score;
    for (const auto& [numerator, denominator] : signatures)
        score.masterBars.push_back(barOf(numerator, denominator));
    return score;
}

ClickSchedule scheduleOf(const ScoreModel& score, bool expand = false, const CancellationToken* cancel = nullptr)
{
    const auto order = expand ? expandRepeats(score).bars : identityExpansion(score).bars;
    const PlaybackTimeline timeline(score, order);
    return buildClickSchedule(score, timeline, TempoMap(score, timeline), cancel);
}

TempoChange change(int bar, double ratio, double bpm, bool linear = false)
{
    TempoChange c;
    c.barIndex = bar;
    c.positionRatio = ratio;
    c.bpmQuarter = bpm;
    c.linear = linear;
    return c;
}

} // namespace

TEST_CASE("ClickSchedule: 4/4 clicks on every quarter note with the accent on the first", "[click][metronome]")
{
    const auto schedule = scheduleOf(scoreOf({{4, 4}, {4, 4}}));
    REQUIRE(schedule.clicks.size() == 8);
    CHECK_FALSE(schedule.truncated);
    for (std::size_t i = 0; i < schedule.clicks.size(); ++i)
    {
        CHECK(schedule.clicks[i].ppq == Approx(static_cast<double>(i)));
        CHECK(schedule.clicks[i].seconds == Approx(0.5 * static_cast<double>(i))); // 120 BPM by default
        CHECK(schedule.clicks[i].accent == (i % 4 == 0));
    }
}

TEST_CASE("ClickSchedule: the denominator sets the beat", "[click][metronome]")
{
    SECTION("6/8 clicks six times, once per eighth note")
    {
        const auto schedule = scheduleOf(scoreOf({{6, 8}}));
        REQUIRE(schedule.clicks.size() == 6);
        for (std::size_t i = 0; i < 6; ++i)
        {
            CHECK(schedule.clicks[i].ppq == Approx(0.5 * static_cast<double>(i)));
            CHECK(schedule.clicks[i].accent == (i == 0));
        }
    }
    SECTION("3/4 clicks three times")
    {
        const auto schedule = scheduleOf(scoreOf({{3, 4}}));
        REQUIRE(schedule.clicks.size() == 3);
        CHECK(schedule.clicks[2].ppq == Approx(2.0));
    }
    SECTION("7/8, 2/2 and 5/16")
    {
        CHECK(scheduleOf(scoreOf({{7, 8}})).clicks.size() == 7);
        const auto half = scheduleOf(scoreOf({{2, 2}}));
        REQUIRE(half.clicks.size() == 2);
        CHECK(half.clicks[1].ppq == Approx(2.0));
        CHECK(scheduleOf(scoreOf({{5, 16}})).clicks.size() == 5);
    }
}

TEST_CASE("ClickSchedule: a change of time signature changes the beat from that bar on", "[click][metronome]")
{
    const auto schedule = scheduleOf(scoreOf({{4, 4}, {6, 8}, {3, 4}}));
    // 4 + 6 + 3 clicks; the bars start at ppq 0, 4 and 7.
    REQUIRE(schedule.clicks.size() == 13);
    CHECK(schedule.clicks[4].ppq == Approx(4.0));
    CHECK(schedule.clicks[4].accent);
    CHECK(schedule.clicks[5].ppq == Approx(4.5));
    CHECK_FALSE(schedule.clicks[5].accent);
    CHECK(schedule.clicks[10].ppq == Approx(7.0));
    CHECK(schedule.clicks[10].accent);
    CHECK(schedule.clicks[12].ppq == Approx(9.0));
}

TEST_CASE("ClickSchedule: the clicks follow the repeat expansion", "[click][metronome]")
{
    auto score = scoreOf({{4, 4}, {3, 4}, {4, 4}});
    score.masterBars[1].repeatStart = true;
    score.masterBars[2].repeatEndCount = 2;

    const auto flat = scheduleOf(score, false);
    const auto expanded = scheduleOf(score, true);
    CHECK(flat.clicks.size() == 11);
    // Bar 1 and bar 2 are played twice: 4 + 2 * (3 + 4) clicks.
    CHECK(expanded.clicks.size() == 18);
    // The second pass starts at ppq 4 + 3 + 4 = 11 with the accent of the 3/4 bar.
    bool found = false;
    for (const auto& click : expanded.clicks)
        found = found || (click.ppq == Approx(11.0) && click.accent);
    CHECK(found);
}

TEST_CASE("ClickSchedule: seconds follow the tempo map, including ramps", "[click][metronome][tempomap]")
{
    auto score = scoreOf({{4, 4}, {4, 4}, {4, 4}});
    score.tempos = {change(0, 0.0, 60.0), change(1, 0.0, 120.0, true), change(2, 0.0, 240.0)};
    const PlaybackTimeline timeline(score, identityExpansion(score).bars);
    const TempoMap map(score, timeline);
    const auto schedule = buildClickSchedule(score, timeline, map);

    REQUIRE(schedule.clicks.size() == 12);
    double previous = -1.0;
    for (const auto& click : schedule.clicks)
    {
        CHECK(click.seconds == map.ppqToSeconds(click.ppq));
        CHECK(click.seconds > previous);
        previous = click.seconds;
    }
    CHECK(schedule.clicks[1].seconds == Approx(1.0)); // 60 BPM in bar 1
    CHECK(schedule.clicks[4].seconds == Approx(4.0));
    // The ramp of bar 2 runs from 120 to 240 BPM: its clicks come closer together.
    CHECK(schedule.clicks[7].seconds - schedule.clicks[6].seconds <
          schedule.clicks[5].seconds - schedule.clicks[4].seconds);
}

TEST_CASE("ClickSchedule: an empty timeline gives no clicks", "[click][metronome]")
{
    const ScoreModel empty;
    const PlaybackTimeline timeline;
    const auto schedule = buildClickSchedule(empty, timeline, TempoMap());
    CHECK(schedule.clicks.empty());
    CHECK_FALSE(schedule.truncated);
}

TEST_CASE("ClickSchedule: an entry of an unknown bar is skipped and a cancelled build stops", "[click][metronome]")
{
    const auto score = scoreOf({{4, 4}, {4, 4}});
    const PlaybackTimeline timeline(score, identityExpansion(score).bars);
    const ScoreModel fewerBars = scoreOf({{4, 4}}); // the timeline names bar 1, which this model does not have
    CHECK(buildClickSchedule(fewerBars, timeline, TempoMap()).clicks.size() == 4);

    CancellationToken token;
    token.cancel();
    CHECK(scheduleOf(score, false, &token).clicks.empty());
}

TEST_CASE("ClickSchedule: the number of clicks is capped", "[click][metronome]")
{
    // 262145 bars of 4 beats are 1048580 clicks, above the cap.
    ScoreModel score;
    score.masterBars.assign(262145, barOf(4, 4));
    const auto schedule = scheduleOf(score);
    CHECK(schedule.truncated);
    CHECK(schedule.clicks.size() == ClickSchedule::kMaxClicks);
    CHECK(schedule.clicks.back().seconds > schedule.clicks.front().seconds);
}
