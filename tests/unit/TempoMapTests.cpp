// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "FixtureExpectations.h"
#include "TestSupport.h"

#include "core/timeline/PlaybackTimeline.h"
#include "core/timeline/RepeatExpander.h"
#include "core/timeline/TempoMap.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cmath>
#include <limits>
#include <vector>

using namespace tss::test;
using Catch::Approx;

namespace
{

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kNan = std::numeric_limits<double>::quiet_NaN();

/** `bars` bars of 4/4 (4 quarter notes each) with the given tempo changes. */
ScoreModel scoreOf(int bars, std::vector<TempoChange> tempos)
{
    ScoreModel score;
    for (int i = 0; i < bars; ++i)
    {
        MasterBar bar;
        bar.timeSig.numerator = 4;
        bar.timeSig.denominator = 4;
        score.masterBars.push_back(bar);
    }
    score.tempos = std::move(tempos);
    return score;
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

TempoMap mapOf(const ScoreModel& score)
{
    const PlaybackTimeline timeline(score, identityExpansion(score).bars);
    return TempoMap(score, timeline);
}

/** Midpoint rule integral of 60 / bpmAt(x) over [0, ppq]. */
double numericSeconds(const TempoMap& map, double ppq, int steps = 200000)
{
    double sum = 0.0;
    const double dx = ppq / steps;
    for (int i = 0; i < steps; ++i)
        sum += 60.0 / map.bpmAt((i + 0.5) * dx) * dx;
    return sum;
}

} // namespace

TEST_CASE("TempoMap without tempo changes is a constant 120 BPM", "[tempomap]")
{
    const TempoMap defaultMap;
    const auto map = mapOf(scoreOf(4, {}));
    for (const TempoMap* m : {&defaultMap, &map})
    {
        CHECK(m->empty());
        CHECK(m->size() == 0);
        CHECK_FALSE(m->truncated());
        CHECK(m->ppqToSeconds(0.0) == 0.0);
        CHECK(m->ppqToSeconds(4.0) == Approx(2.0));
        CHECK(m->ppqToSeconds(2.5) == Approx(1.25));
        CHECK(m->secondsToPpq(3.0) == Approx(6.0));
        CHECK(m->bpmAt(0.0) == 120.0);
        CHECK(m->bpmAt(1000.0) == 120.0);
    }
}

TEST_CASE("TempoMap::constant", "[tempomap]")
{
    const auto map = TempoMap::constant(90.0);
    CHECK(map.size() == 1);
    CHECK(map.ppqToSeconds(6.0) == Approx(4.0));
    CHECK(map.secondsToPpq(4.0) == Approx(6.0));
    CHECK(map.bpmAt(123.0) == 90.0);
    CHECK(TempoMap::constant(kNan).bpmAt(0.0) == 120.0);
    CHECK(TempoMap::constant(0.0).bpmAt(0.0) == TempoMap::kMinBpm);
    CHECK(TempoMap::constant(1.0e9).bpmAt(0.0) == TempoMap::kMaxBpm);
}

TEST_CASE("TempoMap steps hold their tempo until the next change", "[tempomap]")
{
    // Bars 0-1 at 60, bars 2-3 at 120, then 240.
    const auto map = mapOf(scoreOf(6, {change(0, 0.0, 60.0), change(2, 0.0, 120.0), change(4, 0.0, 240.0)}));
    REQUIRE(map.size() == 3);
    CHECK(map.points()[0].ppq == 0.0);
    CHECK(map.points()[1].ppq == 8.0);
    CHECK(map.points()[2].ppq == 16.0);
    CHECK(map.points()[1].seconds == Approx(8.0));
    CHECK(map.points()[2].seconds == Approx(12.0));

    CHECK(map.bpmAt(0.0) == 60.0);
    CHECK(map.bpmAt(7.999) == 60.0);
    CHECK(map.bpmAt(8.0) == 120.0);
    CHECK(map.bpmAt(15.999) == 120.0);
    CHECK(map.bpmAt(16.0) == 240.0);
    CHECK(map.bpmAt(1.0e6) == 240.0);

    CHECK(map.ppqToSeconds(4.0) == Approx(4.0));
    CHECK(map.ppqToSeconds(8.0) == Approx(8.0));
    CHECK(map.ppqToSeconds(12.0) == Approx(10.0));
    CHECK(map.ppqToSeconds(16.0) == Approx(12.0));
    CHECK(map.ppqToSeconds(24.0) == Approx(14.0));
    // Beyond the last point the last tempo goes on.
    CHECK(map.ppqToSeconds(24.0 + 240.0) == Approx(14.0 + 60.0));
    CHECK(map.secondsToPpq(14.0 + 60.0) == Approx(264.0));
}

TEST_CASE("TempoMap uses 120 BPM before the first change", "[tempomap]")
{
    const auto map = mapOf(scoreOf(4, {change(1, 0.0, 60.0)}));
    REQUIRE(map.size() == 1);
    CHECK(map.points()[0].ppq == 4.0);
    CHECK(map.bpmAt(0.0) == 120.0);
    CHECK(map.bpmAt(3.9) == 120.0);
    CHECK(map.bpmAt(4.0) == 60.0);
    CHECK(map.ppqToSeconds(4.0) == Approx(2.0));
    CHECK(map.ppqToSeconds(8.0) == Approx(6.0));
    CHECK(map.secondsToPpq(6.0) == Approx(8.0));
    CHECK(map.secondsToPpq(1.0) == Approx(2.0));
}

TEST_CASE("TempoMap places a change in the middle of a bar", "[tempomap]")
{
    const auto map = mapOf(scoreOf(3, {change(1, 0.5, 60.0), change(2, 0.25, 240.0)}));
    REQUIRE(map.size() == 2);
    CHECK(map.points()[0].ppq == Approx(6.0));
    CHECK(map.points()[1].ppq == Approx(9.0));
    // 0..6 at 120 (3 s), 6..9 at 60 (3 s), then 240.
    CHECK(map.ppqToSeconds(6.0) == Approx(3.0));
    CHECK(map.ppqToSeconds(9.0) == Approx(6.0));
    CHECK(map.ppqToSeconds(13.0) == Approx(7.0));
    CHECK(map.bpmAt(5.99) == 120.0);
    CHECK(map.bpmAt(6.01) == 60.0);
}

TEST_CASE("TempoMap ramps linearly in PPQ to the next change", "[tempomap]")
{
    // 60 BPM at the start of bar 0 ramping to 120 BPM at the start of bar 1 (4 quarter notes).
    const auto map = mapOf(scoreOf(3, {change(0, 0.0, 60.0, true), change(1, 0.0, 120.0)}));
    REQUIRE(map.size() == 2);
    CHECK(map.points()[0].linear);

    CHECK(map.bpmAt(0.0) == Approx(60.0));
    CHECK(map.bpmAt(1.0) == Approx(75.0));
    CHECK(map.bpmAt(2.0) == Approx(90.0));
    CHECK(map.bpmAt(4.0) == Approx(120.0));
    CHECK(map.bpmAt(6.0) == Approx(120.0));

    // Analytic: 60 * length / (b1 - b0) * ln(b1 / b0) = 60 * 4 / 60 * ln 2.
    const double rampSeconds = 4.0 * std::log(2.0);
    CHECK(map.points()[1].seconds == Approx(rampSeconds).epsilon(1e-12));
    CHECK(map.ppqToSeconds(4.0) == Approx(rampSeconds).epsilon(1e-12));
    CHECK(map.ppqToSeconds(8.0) == Approx(rampSeconds + 2.0));

    // Against a numeric integral of the tempo curve.
    for (const double ppq : {0.5, 1.0, 2.0, 3.3, 4.0})
        CHECK(map.ppqToSeconds(ppq) == Approx(numericSeconds(map, ppq)).epsilon(1e-6));

    // A ramp down.
    const auto down = mapOf(scoreOf(2, {change(0, 0.0, 200.0, true), change(1, 0.5, 50.0)}));
    for (const double ppq : {0.5, 2.0, 5.0, 6.0})
        CHECK(down.ppqToSeconds(ppq) == Approx(numericSeconds(down, ppq)).epsilon(1e-6));
}

TEST_CASE("TempoMap ramp between equal tempos is a constant", "[tempomap]")
{
    const auto map = mapOf(scoreOf(2, {change(0, 0.0, 100.0, true), change(1, 0.0, 100.0)}));
    CHECK(map.ppqToSeconds(4.0) == Approx(2.4));
    CHECK(map.ppqToSeconds(2.0) == Approx(1.2));
    CHECK(map.secondsToPpq(1.2) == Approx(2.0));
    CHECK(map.bpmAt(2.0) == Approx(100.0));

    // Nearly equal: the series fallback must stay continuous.
    const auto close = mapOf(scoreOf(2, {change(0, 0.0, 100.0, true), change(1, 0.0, 100.0 + 1.0e-9)}));
    CHECK(close.ppqToSeconds(4.0) == Approx(2.4).epsilon(1e-9));
}

TEST_CASE("TempoMap treats a vanishing ramp as a step and never returns NaN", "[tempomap]")
{
    // A linear change followed by one that is a denormal-short distance away (positionRatio 1e-310 of a bar).
    const auto tiny = mapOf(scoreOf(2, {change(0, 0.0, 60.0, true), change(0, 1.0e-310, 240.0)}));
    REQUIRE(tiny.size() == 2);
    for (const double ppq : {0.0, 1.0e-310, 1.0e-9, 1.0, 4.0, 1.0e6})
    {
        CHECK(std::isfinite(tiny.ppqToSeconds(ppq)));
        CHECK(std::isfinite(tiny.bpmAt(ppq)));
    }
    for (const double seconds : {0.0, 1.0e-12, 1.0, 100.0, 1.0e9})
        CHECK(std::isfinite(tiny.secondsToPpq(seconds)));
    CHECK(tiny.secondsToPpq(0.0) == 0.0);
    CHECK(tiny.bpmAt(0.0) == 60.0);   // the ramp is a step: 60 until the next point...
    CHECK(tiny.bpmAt(1.0) == 240.0);  // ...and 240 from there on
    CHECK(tiny.ppqToSeconds(4.0) == Approx(4.0 * 60.0 / 240.0).epsilon(1e-6));
    CHECK(tiny.secondsToPpq(tiny.ppqToSeconds(3.0)) == Approx(3.0));

    // A ramp that is just long enough is still a ramp.
    const auto shortRamp = mapOf(scoreOf(1, {change(0, 0.0, 60.0, true), change(0, 1.0e-9 / 4.0 * 1.5, 240.0)}));
    CHECK(std::isfinite(shortRamp.secondsToPpq(0.0)));
    CHECK(std::isfinite(shortRamp.ppqToSeconds(1.0)));
}

TEST_CASE("TempoMap handles ramps whose points coincide", "[tempomap]")
{
    // Both changes at the same place (the same bar start, or the end of a bar and the start of the next one).
    const auto same = mapOf(scoreOf(2, {change(0, 0.0, 60.0, true), change(0, 0.0, 120.0)}));
    REQUIRE(same.size() == 2);
    CHECK(same.points()[0].ppq == same.points()[1].ppq);
    for (const double ppq : {0.0, 1.0, 4.0, 8.0})
    {
        CHECK(std::isfinite(same.ppqToSeconds(ppq)));
        CHECK(same.bpmAt(ppq) == 120.0); // the later change wins at the shared position
    }
    CHECK(same.secondsToPpq(0.0) == 0.0);
    CHECK(same.ppqToSeconds(4.0) == Approx(2.0));

    const auto edge = mapOf(scoreOf(2, {change(0, 1.0, 100.0, true), change(1, 0.0, 200.0)}));
    CHECK(edge.points()[0].ppq == edge.points()[1].ppq);
    CHECK(edge.ppqToSeconds(8.0) == Approx(4.0 * 60.0 / 120.0 + 4.0 * 60.0 / 200.0));
    CHECK(edge.secondsToPpq(edge.ppqToSeconds(6.0)) == Approx(6.0));
}

TEST_CASE("TempoMap holds the tempo of a linear change without a next change", "[tempomap]")
{
    const auto map = mapOf(scoreOf(2, {change(1, 0.0, 60.0, true)}));
    CHECK(map.bpmAt(100.0) == 60.0);
    CHECK(map.ppqToSeconds(12.0) == Approx(2.0 + 8.0));
    CHECK(map.secondsToPpq(10.0) == Approx(12.0));
}

TEST_CASE("TempoMap puts a point on every pass of a repeated bar", "[tempomap]")
{
    // Bars 0 and 1 are played twice; bar 1 sets 60 BPM at its start, bar 0 sets 240 at the middle.
    const auto score = scoreOf(2, {change(0, 0.5, 240.0), change(1, 0.0, 60.0)});
    const std::vector<ExpandedBar> order = {{0, 1}, {1, 1}, {0, 2}, {1, 2}};
    const PlaybackTimeline timeline(score, order);
    const TempoMap map(score, timeline);

    REQUIRE(map.size() == 4);
    const double expectedPpq[] = {2.0, 4.0, 10.0, 12.0};
    const double expectedBpm[] = {240.0, 60.0, 240.0, 60.0};
    for (std::size_t i = 0; i < 4; ++i)
    {
        CHECK(map.points()[i].ppq == Approx(expectedPpq[i]));
        CHECK(map.points()[i].bpm == expectedBpm[i]);
    }
    // 0..2 at 120 (1 s), 2..4 at 240 (0.5 s), 4..10 at 60 (6 s), 10..12 at 240 (0.5 s), then 60.
    CHECK(map.ppqToSeconds(12.0) == Approx(8.0));
    CHECK(map.ppqToSeconds(16.0) == Approx(12.0));
    CHECK(map.bpmAt(11.0) == 240.0);
    CHECK(map.bpmAt(13.0) == 60.0);
}

TEST_CASE("TempoMap follows the order of the timeline it is given", "[tempomap]")
{
    const auto score = scoreOf(3, {change(2, 0.0, 60.0)});
    const PlaybackTimeline flat(score, identityExpansion(score).bars);
    const TempoMap flatMap(score, flat);
    REQUIRE(flatMap.size() == 1);
    CHECK(flatMap.points()[0].ppq == 8.0);

    // Bar 2 is played right after bar 0 (bar 1 is not in this order).
    const PlaybackTimeline reordered(score, std::vector<ExpandedBar>{{0, 1}, {2, 1}});
    const TempoMap reorderedMap(score, reordered);
    REQUIRE(reorderedMap.size() == 1);
    CHECK(reorderedMap.points()[0].ppq == 4.0);

    // Bars that are never played contribute nothing.
    const PlaybackTimeline skipped(score, std::vector<ExpandedBar>{{0, 1}, {1, 1}});
    CHECK(TempoMap(score, skipped).empty());
    CHECK(TempoMap(score, PlaybackTimeline()).empty());
}

TEST_CASE("TempoMap ppqToSeconds and secondsToPpq are inverses", "[tempomap]")
{
    const auto score = scoreOf(8, {change(0, 0.0, 90.0), change(1, 0.5, 200.0, true), change(3, 0.0, 70.0),
                                   change(4, 0.0, 70.0, true), change(6, 0.25, 300.0, true), change(7, 0.0, 40.0)});
    const auto map = mapOf(score);
    for (double ppq = 0.0; ppq <= 40.0; ppq += 0.37)
    {
        const double seconds = map.ppqToSeconds(ppq);
        CHECK(map.secondsToPpq(seconds) == Approx(ppq).margin(1e-9));
    }
    for (double seconds = 0.0; seconds <= 60.0; seconds += 0.53)
    {
        const double ppq = map.secondsToPpq(seconds);
        CHECK(map.ppqToSeconds(ppq) == Approx(seconds).margin(1e-9));
    }

    // Monotonic.
    double previous = -1.0;
    for (double ppq = 0.0; ppq <= 40.0; ppq += 0.01)
    {
        const double seconds = map.ppqToSeconds(ppq);
        REQUIRE(seconds >= previous);
        previous = seconds;
    }
}

TEST_CASE("TempoMap clamps unusual inputs", "[tempomap]")
{
    const auto map = mapOf(scoreOf(2, {change(0, 0.0, 60.0)}));
    CHECK(map.ppqToSeconds(-5.0) == 0.0);
    CHECK(map.ppqToSeconds(kNan) == 0.0);
    CHECK(map.ppqToSeconds(-kInf) == 0.0);
    CHECK(map.secondsToPpq(-5.0) == 0.0);
    CHECK(map.secondsToPpq(kNan) == 0.0);
    CHECK(map.secondsToPpq(-kInf) == 0.0);
    CHECK(map.bpmAt(kNan) == 60.0);
    CHECK(map.bpmAt(-1.0) == 60.0);

    CHECK(std::isfinite(map.ppqToSeconds(kInf)));
    CHECK(map.ppqToSeconds(kInf) == Approx(map.ppqToSeconds(TempoMap::kMaxInput)));
    CHECK(std::isfinite(map.secondsToPpq(kInf)));
    CHECK(map.bpmAt(kInf) == 60.0);
}

TEST_CASE("TempoMap clamps and skips unusable tempos", "[tempomap]")
{
    const auto score = scoreOf(6, {change(0, 0.0, 0.0), change(1, 0.0, kNan), change(2, 0.0, 5000.0),
                                   change(3, 0.0, -50.0), change(4, kNan, 100.0), change(5, 7.0, 100.0),
                                   change(-1, 0.0, 100.0), change(99, 0.0, 100.0)});
    const auto map = mapOf(score);
    // The NaN tempo and the change at the negative bar are skipped; the change of the bar that does not
    // exist is never played.
    REQUIRE(map.size() == 5);
    CHECK(map.points()[0].bpm == TempoMap::kMinBpm);
    CHECK(map.points()[1].bpm == TempoMap::kMaxBpm);
    CHECK(map.points()[2].bpm == TempoMap::kMinBpm);
    CHECK(map.points()[3].bpm == 100.0);
    CHECK(map.points()[3].ppq == 16.0); // a NaN position counts as the start of the bar
    CHECK(map.points()[4].bpm == 100.0);
    CHECK(map.points()[4].ppq == 24.0); // a position above 1 counts as the end of the bar
    for (const auto& point : map.points())
        CHECK(std::isfinite(point.seconds));
}

TEST_CASE("TempoMap keeps points in order even when the model is not", "[tempomap]")
{
    // Out of order in the model.
    const auto score = scoreOf(3, {change(2, 0.0, 60.0), change(0, 0.5, 240.0), change(1, 0.0, 120.0)});
    const auto map = mapOf(score);
    REQUIRE(map.size() == 3);
    double previous = -1.0;
    for (const auto& point : map.points())
    {
        CHECK(point.ppq >= previous);
        previous = point.ppq;
    }
    CHECK(map.points()[0].bpm == 240.0);
    CHECK(map.points()[2].bpm == 60.0);
}

TEST_CASE("TempoMap limits the number of points", "[tempomap]")
{
    // One bar with a tempo change, played over and over.
    const auto score = scoreOf(1, {change(0, 0.0, 100.0)});
    const std::size_t passes = TempoMap::kMaxPoints + 10;
    std::vector<ExpandedBar> order(passes, ExpandedBar{0, 1});
    const PlaybackTimeline timeline(score, order);
    REQUIRE(timeline.entries().size() == passes);

    const auto start = std::chrono::steady_clock::now();
    const TempoMap map(score, timeline);
    const auto elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();

    CHECK(map.truncated());
    CHECK(map.size() == TempoMap::kMaxPoints);
    CHECK(elapsed < 5.0);
    // Still usable beyond the cut: the last tempo goes on.
    CHECK(map.bpmAt(1.0e9) == 100.0);
    CHECK(std::isfinite(map.ppqToSeconds(1.0e9)));
    CHECK(map.secondsToPpq(map.ppqToSeconds(1000.0)) == Approx(1000.0));

    CHECK_FALSE(mapOf(scoreOf(4, {change(0, 0.0, 100.0)})).truncated());
}

TEST_CASE("tempo.gp: the TempoMap of the fixture", "[tempomap][fixture]")
{
    const auto loaded = loadFixture("tempo");
    REQUIRE(loaded.ok());
    const auto& score = *loaded.score;
    REQUIRE(score.masterBars.size() == 8);
    const PlaybackTimeline timeline(score, identityExpansion(score).bars);
    const TempoMap map(score, timeline);

    // Changes: 100 at bar 1, 140 at bar 3, 80 in the middle of bar 5, 80 ramping at bar 6 to 160 at bar 8.
    REQUIRE(map.size() == 5);
    const double expectedPpq[] = {0.0, 8.0, 18.0, 20.0, 28.0};
    for (std::size_t i = 0; i < 5; ++i)
        CHECK(map.points()[i].ppq == Approx(expectedPpq[i]));

    CHECK(map.bpmAt(0.0) == 100.0);
    CHECK(map.bpmAt(9.0) == 140.0);
    CHECK(map.bpmAt(17.0) == 140.0);
    CHECK(map.bpmAt(19.0) == 80.0);
    CHECK(map.bpmAt(20.0) == 80.0);
    CHECK(map.bpmAt(24.0) == Approx(120.0)); // halfway through the 80 -> 160 ramp
    CHECK(map.bpmAt(28.0) == 160.0);
    CHECK(map.bpmAt(31.0) == 160.0);

    // 8 ppq at 100, 8 at 140, 2 at 140, 2 at 80, then the ramp 80 -> 160 over 8 ppq.
    const double toBar7 = 8.0 * 60.0 / 100.0 + 10.0 * 60.0 / 140.0 + 2.0 * 60.0 / 80.0;
    CHECK(map.ppqToSeconds(20.0) == Approx(toBar7));
    const double ramp = 60.0 * 8.0 / 80.0 * std::log(2.0);
    CHECK(map.ppqToSeconds(28.0) == Approx(toBar7 + ramp));
    CHECK(map.ppqToSeconds(32.0) == Approx(toBar7 + ramp + 4.0 * 60.0 / 160.0));
    CHECK(map.ppqToSeconds(24.0) == Approx(numericSeconds(map, 24.0)).epsilon(1e-6));
    CHECK(map.secondsToPpq(map.ppqToSeconds(25.5)) == Approx(25.5));

    // The expanded timeline of a score without repeats gives the same map.
    const auto expanded = expandRepeats(score);
    const TempoMap expandedMap(score, PlaybackTimeline(score, expanded.bars));
    CHECK(expandedMap.size() == map.size());
    CHECK(expandedMap.ppqToSeconds(30.0) == Approx(map.ppqToSeconds(30.0)));
}

TEST_CASE("TempoMap::fromSteps holds each tempo until the next point", "[tempomap]")
{
    const std::vector<TempoPoint> steps = {{0.0, 120.0, true, 99.0}, {8.0, 60.0, false, 0.0}, {12.0, 240.0, false, 0.0}};
    const auto map = TempoMap::fromSteps(steps);
    REQUIRE(map.size() == 3);
    CHECK_FALSE(map.truncated());
    CHECK(map.bpmAt(4.0) == 120.0); // the linear flag of the input is ignored
    CHECK(map.bpmAt(10.0) == 60.0);
    CHECK(map.bpmAt(100.0) == 240.0);
    CHECK(map.ppqToSeconds(8.0) == Approx(4.0));
    CHECK(map.ppqToSeconds(12.0) == Approx(8.0));
    CHECK(map.ppqToSeconds(16.0) == Approx(9.0));
    CHECK(map.secondsToPpq(9.0) == Approx(16.0));
    CHECK(map.points()[1].seconds == Approx(4.0)); // seconds of the input are recomputed
}

TEST_CASE("TempoMap::fromSteps cleans up its input", "[tempomap]")
{
    SECTION("the first tempo covers the start")
    {
        const std::vector<TempoPoint> steps = {{4.0, 60.0, false, 0.0}, {8.0, 120.0, false, 0.0}};
        const auto map = TempoMap::fromSteps(steps);
        CHECK(map.points()[0].ppq == 0.0);
        CHECK(map.bpmAt(0.0) == 60.0);
        CHECK(map.ppqToSeconds(8.0) == Approx(8.0));
    }
    SECTION("non-finite points are skipped, backward positions raised, tempos clamped")
    {
        const std::vector<TempoPoint> steps = {{0.0, 100.0, false, 0.0},  {kNan, 50.0, false, 0.0}, {4.0, kInf, false, 0.0},
                                               {6.0, 5000.0, false, 0.0}, {2.0, 0.5, false, 0.0},   {-3.0, 80.0, false, 0.0}};
        const auto map = TempoMap::fromSteps(steps);
        REQUIRE(map.size() == 4);
        CHECK(map.points()[1].ppq == 6.0);
        CHECK(map.points()[1].bpm == TempoMap::kMaxBpm);
        CHECK(map.points()[2].ppq == 6.0); // 2.0 would go backwards
        CHECK(map.points()[2].bpm == TempoMap::kMinBpm);
        CHECK(map.points()[3].ppq == 6.0); // a negative position is clamped to 0, then raised
        CHECK(std::isfinite(map.ppqToSeconds(1.0e9)));
    }
    SECTION("no usable point gives the constant 120 BPM map")
    {
        CHECK(TempoMap::fromSteps({}).bpmAt(3.0) == 120.0);
        const std::vector<TempoPoint> steps = {{kNan, 80.0, false, 0.0}};
        const auto map = TempoMap::fromSteps(steps);
        CHECK(map.empty());
        CHECK(map.bpmAt(3.0) == 120.0);
    }
}
