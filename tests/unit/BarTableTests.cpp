// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// The per-bar tables of PlaybackTimeline (first and last entry of every master bar) and what uses them: the section keys,
// BarSeek and the bar ranges. The old linear searches are kept here as references: the table-based code must give the same
// answers on every fixture and on synthetic orders (skipped bars, repeats, jumps), and a hostile shape (10 000 bars, a 160 000
// entry order that never reaches most of them; security review 1.0.0, finding 1) must stay fast.

#include "TestSupport.h"

#include "core/license/TrialLimit.h"
#include "core/sync/BarRange.h"
#include "core/timeline/BarNavigation.h"
#include "core/timeline/BarSeek.h"
#include "core/timeline/RepeatExpander.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <vector>

using namespace tss::test;

namespace
{

// ---- The old implementations (linear scans), as references -------------------------------------------------------------

std::optional<std::size_t> refFirstEntry(const PlaybackTimeline& timeline, int bar)
{
    const auto& entries = timeline.entries();
    for (std::size_t i = 0; i < entries.size(); ++i)
        if (entries[i].masterBarIndex == bar)
            return i;
    return std::nullopt;
}

std::optional<std::size_t> refLastEntry(const PlaybackTimeline& timeline, int bar)
{
    const auto& entries = timeline.entries();
    for (std::size_t i = entries.size(); i-- > 0;)
        if (entries[i].masterBarIndex == bar)
            return i;
    return std::nullopt;
}

std::optional<double> refFirstOccurrenceStartPpq(const PlaybackTimeline& timeline, int bar)
{
    if (const auto index = refFirstEntry(timeline, bar))
        return *index == 0 ? 0.0 : timeline.entries()[*index].startPpq;
    return std::nullopt;
}

std::optional<std::size_t> refEntryOfBarFrom(const PlaybackTimeline& timeline, int bar, std::size_t first)
{
    const auto& entries = timeline.entries();
    for (std::size_t i = first; i < entries.size(); ++i)
        if (entries[i].masterBarIndex == bar)
            return i;
    return std::nullopt;
}

std::optional<BarRangePlacement> refPlaceBarRange(const PlaybackTimeline& timeline, const BarRange& range)
{
    if (timeline.empty() || range.fromIndex > range.toIndex || range.fromIndex < 0)
        return std::nullopt;
    std::optional<std::size_t> start;
    int firstBar = range.fromIndex;
    for (; firstBar <= range.toIndex && !start; ++firstBar)
        start = refEntryOfBarFrom(timeline, firstBar, 0);
    if (!start)
        return std::nullopt;
    --firstBar;
    std::optional<std::size_t> end;
    for (int lastBar = range.toIndex; lastBar >= firstBar && !end; --lastBar)
        end = refEntryOfBarFrom(timeline, lastBar, *start);
    if (!end)
        return std::nullopt;
    const auto& entries = timeline.entries();
    BarRangePlacement placement;
    placement.startEntry = *start;
    placement.endEntry = *end;
    placement.ppq.startPpq = *start == 0 ? 0.0 : entries[*start].startPpq;
    placement.ppq.endPpq = entries[*end].startPpq + entries[*end].lengthPpq;
    return placement;
}

LimitedBarRange refLimitBarRange(const PlaybackTimeline& timeline, const BarRange& range,
                                 std::optional<std::size_t> limitEntry)
{
    if (!limitEntry)
        return {range, false};
    const auto placement = refPlaceBarRange(timeline, range);
    if (!placement)
        return {range, false};
    if (placement->endEntry < *limitEntry)
        return {range, false};
    for (int last = range.toIndex - 1; last >= range.fromIndex; --last)
    {
        const BarRange shorter{range.fromIndex, last};
        if (const auto shorterPlacement = refPlaceBarRange(timeline, shorter);
            shorterPlacement && shorterPlacement->endEntry < *limitEntry)
            return {shorter, true};
    }
    const auto& entries = timeline.entries();
    if (*limitEntry == 0 || *limitEntry > entries.size())
        return {range, false};
    const int lastFree = entries[*limitEntry - 1].masterBarIndex;
    return {BarRange{lastFree, lastFree}, true};
}

double refEntryHead(const PlaybackTimeline& timeline, std::size_t index)
{
    return index == 0 ? 0.0 : timeline.entries()[index].startPpq;
}

std::optional<std::size_t> refEntryAt(const PlaybackTimeline& timeline, double ppq)
{
    if (timeline.empty())
        return std::nullopt;
    const auto position = timeline.locate(ppq);
    if (!position)
        return std::size_t{0};
    return position->entryIndex;
}

SectionTarget refNextSection(const ScoreModel& score, const PlaybackTimeline& timeline, double currentPpq)
{
    const auto starts = sectionStarts(score);
    if (starts.empty())
        return {true, std::nullopt};
    const auto index = refEntryAt(timeline, currentPpq);
    if (!index)
        return {};
    const int current = timeline.entries()[*index].masterBarIndex;
    for (const int start : starts)
        if (start > current)
            if (const auto ppq = refFirstOccurrenceStartPpq(timeline, start))
                return {false, ppq};
    return {};
}

std::optional<double> refSongStartUnlessThere(double currentPpq, double tolerance)
{
    if (std::isfinite(currentPpq) && currentPpq - 0.0 > tolerance)
        return 0.0;
    return std::nullopt;
}

SectionTarget refPreviousSection(const ScoreModel& score, const PlaybackTimeline& timeline, double currentPpq,
                                 double headTolerance)
{
    const auto starts = sectionStarts(score);
    if (starts.empty())
        return {true, std::nullopt};
    const auto index = refEntryAt(timeline, currentPpq);
    if (!index)
        return {};
    const auto& entries = timeline.entries();
    const int current = entries[*index].masterBarIndex;
    const auto after = std::upper_bound(starts.begin(), starts.end(), current);
    if (after == starts.begin())
        return {false, refSongStartUnlessThere(currentPpq, headTolerance)};
    const int section = *(after - 1);
    for (std::size_t i = *index + 1; i-- > 0;)
    {
        if (entries[i].masterBarIndex != section)
            continue;
        const double head = refEntryHead(timeline, i);
        if (std::isfinite(currentPpq) && currentPpq - head > headTolerance)
            return {false, head};
        break;
    }
    for (auto it = after - 1; it != starts.begin();)
    {
        --it;
        if (const auto ppq = refFirstOccurrenceStartPpq(timeline, *it))
            return {false, ppq};
    }
    return {false, refSongStartUnlessThere(currentPpq, headTolerance)};
}

// ---- Helpers --------------------------------------------------------------------------------------------------------------

ScoreModel barsOf(int count)
{
    ScoreModel score;
    for (int i = 0; i < count; ++i)
    {
        MasterBar bar;
        bar.timeSig.numerator = 4;
        bar.timeSig.denominator = 4;
        score.masterBars.push_back(bar);
    }
    return score;
}

/** A small deterministic generator (the tests must not depend on the platform's random engines). */
struct Lcg
{
    std::uint32_t state;
    std::uint32_t next()
    {
        state = state * 1664525u + 1013904223u;
        return state >> 8;
    }
};

bool samePlacement(const std::optional<BarRangePlacement>& a, const std::optional<BarRangePlacement>& b)
{
    if (a.has_value() != b.has_value())
        return false;
    return !a || (a->startEntry == b->startEntry && a->endEntry == b->endEntry && a->ppq.startPpq == b->ppq.startPpq &&
                  a->ppq.endPpq == b->ppq.endPpq);
}

/** Every table-based answer on `timeline` against the references. */
void checkAgainstReferences(const ScoreModel& score, const PlaybackTimeline& timeline, std::uint32_t seed)
{
    const int bars = static_cast<int>(score.masterBars.size());

    // The tables themselves, also for indices that are out of range.
    for (int bar = -2; bar <= bars + 2; ++bar)
    {
        CHECK(timeline.firstEntryOfBar(bar) == refFirstEntry(timeline, bar));
        CHECK(timeline.lastEntryOfBar(bar) == refLastEntry(timeline, bar));
        CHECK(firstEntryOfMasterBar(timeline, bar) == refFirstEntry(timeline, bar));
        CHECK(firstOccurrenceStartPpq(timeline, bar) == refFirstOccurrenceStartPpq(timeline, bar));
        for (const std::size_t from : {std::size_t{0}, std::size_t{1}, timeline.entries().size() / 2,
                                       timeline.entries().size() - std::min<std::size_t>(1, timeline.entries().size()),
                                       timeline.entries().size(), timeline.entries().size() + 3})
            CHECK(timeline.firstEntryOfBarFrom(bar, from) == refEntryOfBarFrom(timeline, bar, from));
    }

    // The limits to try: none, the trial's, and some of every size around the entries.
    const std::size_t count = timeline.entries().size();
    std::vector<std::optional<std::size_t>> limits{std::nullopt, tss::core::license::trialLimitEntry(timeline, score),
                                                   tss::core::license::trialLimitEntry(timeline, score, 3),
                                                   std::size_t{0}, std::size_t{1}, count, count + 1};
    Lcg rng{seed};
    for (int i = 0; i < 4 && count > 0; ++i)
        limits.push_back(static_cast<std::size_t>(rng.next() % count));

    // Ranges: all of them for a small score, a spread of them for a large one.
    const int step = std::max(1, bars / 12);
    for (int from = -1; from < bars + 1; from += step)
        for (int to = from - 1; to < bars + 1; to += step)
        {
            const BarRange range{from, to};
            CHECK(samePlacement(placeBarRange(timeline, range), refPlaceBarRange(timeline, range)));
            for (const auto& limit : limits)
            {
                const auto got = limitBarRange(timeline, range, limit);
                const auto want = refLimitBarRange(timeline, range, limit);
                CHECK(got.range == want.range);
                CHECK(got.clamped == want.clamped);
            }
        }

    // The section keys from a position in every entry (and before and after the song).
    std::vector<double> positions{-1.0, timeline.totalLengthPpq() + 1.0};
    for (std::size_t i = 0; i < count; i += std::max<std::size_t>(1, count / 60))
    {
        positions.push_back(timeline.entries()[i].startPpq);
        positions.push_back(timeline.entries()[i].startPpq + timeline.entries()[i].lengthPpq / 2.0);
    }
    for (const double ppq : positions)
        for (const double tolerance : {1.0e-4, 1.0})
        {
            const auto next = nextSectionTarget(score, timeline, ppq);
            const auto wantNext = refNextSection(score, timeline, ppq);
            CHECK(next.noSections == wantNext.noSections);
            CHECK(next.ppq == wantNext.ppq);
            const auto previous = previousSectionTarget(score, timeline, ppq, tolerance);
            const auto wantPrevious = refPreviousSection(score, timeline, ppq, tolerance);
            CHECK(previous.noSections == wantPrevious.noSections);
            CHECK(previous.ppq == wantPrevious.ppq);
        }
}

void markSections(ScoreModel& score, std::uint32_t seed)
{
    Lcg rng{seed};
    for (auto& bar : score.masterBars)
        if (rng.next() % 4 == 0)
            bar.section = Section{"A", ""};
}

} // namespace

TEST_CASE("the bar tables hold the first and the last entry of every bar", "[timeline][seek][tables]")
{
    const auto score = barsOf(6);
    // 0 1 2 3 1 2 5 : bar 4 is never played, bars 1 and 2 are played twice.
    std::vector<ExpandedBar> order{{0, 1}, {1, 1}, {2, 1}, {3, 1}, {1, 2}, {2, 2}, {5, 1}};
    const PlaybackTimeline timeline(score, order);
    CHECK(timeline.firstEntryOfBar(0) == 0u);
    CHECK(timeline.firstEntryOfBar(1) == 1u);
    CHECK(timeline.lastEntryOfBar(1) == 4u);
    CHECK(timeline.firstEntryOfBar(2) == 2u);
    CHECK(timeline.lastEntryOfBar(2) == 5u);
    CHECK(timeline.firstEntryOfBar(3) == timeline.lastEntryOfBar(3));
    CHECK_FALSE(timeline.firstEntryOfBar(4).has_value());
    CHECK_FALSE(timeline.lastEntryOfBar(4).has_value());
    CHECK(timeline.lastEntryOfBar(5) == 6u);
    CHECK(timeline.firstEntryOfBarFrom(1, 0) == 1u);
    CHECK(timeline.firstEntryOfBarFrom(1, 2) == 4u);
    CHECK(timeline.firstEntryOfBarFrom(1, 4) == 4u);
    CHECK_FALSE(timeline.firstEntryOfBarFrom(1, 5).has_value());
    CHECK_FALSE(timeline.firstEntryOfBarFrom(4, 0).has_value());
    CHECK_FALSE(timeline.firstEntryOfBarFrom(-1, 0).has_value());
    CHECK_FALSE(timeline.firstEntryOfBar(6).has_value());
    CHECK_FALSE(timeline.firstEntryOfBar(-1).has_value());
    CHECK(timeline.playedBarLimit() == 6);

    const PlaybackTimeline empty;
    CHECK_FALSE(empty.firstEntryOfBar(0).has_value());
    CHECK(empty.playedBarLimit() == 0);

    // A copy carries the tables (a LoadedScore moves and copies its timelines).
    const PlaybackTimeline copy = timeline;
    CHECK(copy.firstEntryOfBar(2) == 2u);
}

TEST_CASE("the bar tables skip entries that the timeline leaves out", "[timeline][seek][tables]")
{
    auto score = barsOf(4);
    score.masterBars[2].timeSig.numerator = 0; // a bar without a length is left out of the timeline
    std::vector<ExpandedBar> order{{0, 1}, {2, 1}, {9, 1}, {-1, 1}, {1, 1}, {3, 1}};
    const PlaybackTimeline timeline(score, order);
    REQUIRE(timeline.entries().size() == 3);
    CHECK(timeline.firstEntryOfBar(0) == 0u);
    CHECK(timeline.firstEntryOfBar(1) == 1u); // the indices are of the entries that are kept
    CHECK(timeline.firstEntryOfBar(3) == 2u);
    CHECK_FALSE(timeline.firstEntryOfBar(2).has_value());
    CHECK_FALSE(timeline.firstEntryOfBar(9).has_value());
}

TEST_CASE("table-based lookups equal the linear searches on every fixture", "[timeline][seek][tables][fixture]")
{
    const juce::File dir{juce::String::fromUTF8(TSS_FIXTURES_DIR)};
    const auto files = dir.findChildFiles(juce::File::findFiles, false, "*.gp");
    REQUIRE_FALSE(files.isEmpty());
    int checked = 0;
    for (const auto& file : files)
    {
        INFO(file.getFileName().toStdString());
        const auto loaded = loadScore(file);
        if (!loaded.ok())
            continue;
        ScoreModel score = *loaded.score;
        markSections(score, 7); // most fixtures have no section marks: add some, so that the section keys do something
        const auto expanded = expandRepeats(score);
        checkAgainstReferences(score, PlaybackTimeline(score, expanded.bars), 11);
        checkAgainstReferences(score, PlaybackTimeline(score, identityExpansion(score).bars), 13);
        // The marks of the file itself, too.
        checkAgainstReferences(*loaded.score, PlaybackTimeline(*loaded.score, expandRepeats(*loaded.score).bars), 17);
        ++checked;
    }
    CHECK(checked > 10);
}

TEST_CASE("table-based lookups equal the linear searches on synthetic orders", "[timeline][seek][tables]")
{
    Lcg rng{12345};
    for (int round = 0; round < 60; ++round)
    {
        const int bars = 1 + static_cast<int>(rng.next() % 14);
        auto score = barsOf(bars);
        markSections(score, rng.next());
        // Any sequence of bars: skipped bars, repeats, backward jumps.
        std::vector<ExpandedBar> order;
        const int length = 1 + static_cast<int>(rng.next() % 40);
        std::vector<int> passes(static_cast<std::size_t>(bars), 0);
        for (int i = 0; i < length; ++i)
        {
            const int bar = static_cast<int>(rng.next() % static_cast<std::uint32_t>(bars));
            order.push_back({bar, ++passes[static_cast<std::size_t>(bar)]});
        }
        INFO("round " << round);
        checkAgainstReferences(score, PlaybackTimeline(score, order), rng.next());
    }
}

namespace
{

/** `bars` bars; the order plays bars 0..played-1 `passes` times over (the shape of the review's finding). */
PlaybackTimeline hostileTimeline(ScoreModel& score, int bars, int played, int passes)
{
    score = barsOf(bars);
    std::vector<ExpandedBar> order;
    order.reserve(static_cast<std::size_t>(played) * static_cast<std::size_t>(passes));
    for (int pass = 1; pass <= passes; ++pass)
        for (int bar = 0; bar < played; ++bar)
            order.push_back({bar, pass});
    return PlaybackTimeline(score, order);
}

double secondsSince(std::chrono::steady_clock::time_point started)
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
}

} // namespace

TEST_CASE("a hostile order does not make the section keys and bar ranges slow", "[timeline][seek][tables][security]")
{
    // 10 000 bars, bars 0..159 played 999 times (159 840 entries, as the expansion's cap leaves it), the other 9 840 bars never
    // played and all of them a section. The linear searches took about 4 s for one key press on this.
    ScoreModel score;
    const auto timeline = hostileTimeline(score, 10000, 160, 999);
    for (int bar = 161; bar < 10000; ++bar)
        score.masterBars[static_cast<std::size_t>(bar)].section = Section{"S", ""};
    score.masterBars[100].section = Section{"S", ""}; // one that is played
    REQUIRE(timeline.entries().size() == 159840);
    REQUIRE(timeline.playedBarLimit() == 160);

    const auto started = std::chrono::steady_clock::now();

    // Down from the start: past the played section there is nothing to go to; every unplayed section is looked up once.
    const auto next = nextSectionTarget(score, timeline, 0.0);
    CHECK(next.ppq == timeline.entries()[100].startPpq);
    const auto beyond = nextSectionTarget(score, timeline, timeline.entries()[110].startPpq);
    CHECK_FALSE(beyond.ppq.has_value());
    CHECK_FALSE(beyond.noSections);
    // Up from the very end: back to the section's head (this play), then to the start.
    const double last = timeline.entries().back().startPpq + 1.0;
    CHECK(previousSectionTarget(score, timeline, last, 1.0e-4).ppq.has_value());
    CHECK(previousSectionTarget(score, timeline, 0.0, 1.0e-4).ppq == std::nullopt);

    // Ranges that start on or consist of bars that are never played, and whole-score ranges with a limit.
    CHECK_FALSE(placeBarRange(timeline, {161, 9999}).has_value());
    const auto wide = placeBarRange(timeline, {0, 9999});
    REQUIRE(wide.has_value());
    CHECK(wide->startEntry == 0);
    CHECK(wide->endEntry == 159);
    const auto limited = limitBarRange(timeline, {0, 9999}, std::size_t{32});
    CHECK(limited.clamped);
    CHECK(limited.range == BarRange{0, 31});
    // A limit that no bar of the range fits under: the last free bar on its own.
    const auto lateStart = limitBarRange(timeline, {150, 9999}, std::size_t{100});
    CHECK(lateStart.clamped);
    CHECK(lateStart.range == BarRange{99, 99});
    const auto none = limitBarRange(timeline, {140, 9999}, std::size_t{10});
    CHECK(none.clamped);
    CHECK(none.range == BarRange{9, 9});

    // Ranges from outside the score (the range may come from anywhere): the loops stop at the bars that are played.
    constexpr int kHuge = std::numeric_limits<int>::max();
    const auto huge = placeBarRange(timeline, {0, kHuge});
    REQUIRE(huge.has_value());
    CHECK(huge->startEntry == 0);
    CHECK(huge->endEntry == 159);
    CHECK_FALSE(placeBarRange(timeline, {kHuge, kHuge}).has_value());
    CHECK_FALSE(placeBarRange(timeline, {kHuge - 1, kHuge}).has_value());
    const auto hugeLimited = limitBarRange(timeline, {0, kHuge}, std::size_t{32});
    CHECK(hugeLimited.clamped);
    CHECK(hugeLimited.range == BarRange{0, 31});

    CHECK(secondsSince(started) < 1.0);
}

TEST_CASE("a range whose bars are played before its start, not after, is not slow", "[timeline][seek][tables][security]")
{
    // Bars 5000..9999 once, then bar 0 and the rest of them in order of a long tail: the range 0..9999 starts at bar 0 (entry
    // 5000), and every bar from 5000 on is played only before that start. Each of them used to be searched for to the end.
    auto score = barsOf(10000);
    std::vector<ExpandedBar> order;
    for (int bar = 5000; bar < 10000; ++bar)
        order.push_back({bar, 1});
    for (int pass = 1; pass <= 30; ++pass)
        for (int bar = 0; bar < 5000; ++bar)
            if (order.size() < 160000)
                order.push_back({bar, pass});
    const PlaybackTimeline timeline(score, order);

    const auto started = std::chrono::steady_clock::now();
    const auto placement = placeBarRange(timeline, {0, 9999});
    REQUIRE(placement.has_value());
    CHECK(placement->startEntry == 5000);
    // The highest bar of the range that is played at or after the start is 4999, in the first pass after it.
    CHECK(placement->endEntry == 5000 + 4999);
    const auto limited = limitBarRange(timeline, {0, 9999}, std::size_t{5100});
    CHECK(limited.clamped);
    CHECK(limited.range == BarRange{0, 99});
    CHECK(secondsSince(started) < 1.0);

    // The same shape in small, against the references (they are too slow for the large one).
    auto smallScore = barsOf(40);
    std::vector<ExpandedBar> smallOrder;
    for (int bar = 20; bar < 40; ++bar)
        smallOrder.push_back({bar, 1});
    for (int pass = 1; pass <= 3; ++pass)
        for (int bar = 0; bar < 20; ++bar)
            smallOrder.push_back({bar, pass});
    markSections(smallScore, 5);
    checkAgainstReferences(smallScore, PlaybackTimeline(smallScore, smallOrder), 3);
}
