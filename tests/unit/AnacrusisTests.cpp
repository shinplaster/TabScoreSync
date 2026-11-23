// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// Phase 7a: a pickup bar (GPIF MasterBar/Anacrusis). It is as long as its notes and stands at the END of a full bar: the
// timeline starts with its missing beats, so the bars after it fall on the bar lines of full bars. As in Guitar Pro 8's score
// the pickup has no number and the first full bar is bar 1, the bar of the anchor (decisions of 2026-11-24). The parser, the
// timeline, the sync mapper, the click schedule, the tempo map, the seek, the beams and the bar numbers.

#include "TestSupport.h"

#include "core/layout/BeamGrouping.h"
#include "core/layout/FontMetrics.h"
#include "core/layout/LayoutEngine.h"
#include "core/sync/ClickSchedule.h"
#include "core/sync/SyncMapper.h"
#include "core/timeline/BarSeek.h"
#include "core/timeline/PlaybackTimeline.h"
#include "core/timeline/RepeatExpander.h"
#include "core/timeline/TempoMap.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <string>
#include <variant>
#include <vector>

using namespace tss::test;
using Catch::Approx;

namespace
{

bool anyWarningContains(const LoadResult& result, const std::string& text)
{
    return std::any_of(result.warnings.begin(), result.warnings.end(),
                       [&](const std::string& w) { return w.find(text) != std::string::npos; });
}

/** `count` bars of `num`/`den`; the first is a pickup of `pickupWhole` whole notes (0: no pickup). */
ScoreModel pickupScore(std::size_t count, Rational pickupWhole, int num = 4, int den = 4)
{
    ScoreModel score;
    for (std::size_t b = 0; b < count; ++b)
    {
        MasterBar bar;
        bar.timeSig.numerator = num;
        bar.timeSig.denominator = den;
        score.masterBars.push_back(bar);
    }
    if (pickupWhole > Rational(0))
    {
        score.masterBars[0].anacrusis = true;
        score.masterBars[0].pickupDuration = pickupWhole;
    }
    return score;
}

PlaybackTimeline timelineOf(const ScoreModel& score, bool expand = false)
{
    return PlaybackTimeline(score, expand ? expandRepeats(score).bars : identityExpansion(score).bars);
}

std::string pickupMasterBar(const std::string& extra)
{
    return "<MasterBar><Time>4/4</Time><Bars>0</Bars>" + extra + "</MasterBar>";
}

} // namespace

TEST_CASE("Anacrusis: the model measures a pickup only when it is shorter than its time signature", "[anacrusis][model]")
{
    MasterBar bar;
    CHECK_FALSE(bar.isPickup());
    CHECK(bar.duration() == Rational(1));
    CHECK(bar.pickupLeadIn() == Rational(0));

    bar.anacrusis = true;
    CHECK_FALSE(bar.isPickup()); // no length measured
    CHECK(bar.duration() == Rational(1));

    bar.pickupDuration = Rational(1, 4);
    CHECK(bar.isPickup());
    CHECK(bar.duration() == Rational(1, 4));
    CHECK(bar.fullDuration() == Rational(1));
    CHECK(bar.pickupLeadIn() == Rational(3, 4));

    bar.pickupDuration = Rational(1); // as long as the bar: a normal bar
    CHECK_FALSE(bar.isPickup());
    bar.pickupDuration = Rational(5, 4);
    CHECK_FALSE(bar.isPickup());
    CHECK(bar.duration() == Rational(1));
}

TEST_CASE("Anacrusis: the parser measures the longest voice of the first bar", "[anacrusis][gpif][synthetic]")
{
    // Bar 1 holds two quarter notes (beats 0 and 1 of voice 0); the time signature is 4/4.
    GpifBuilder g;
    g.voices = "<Voice id=\"0\"><Beats>0 1</Beats></Voice><Voice id=\"1\"><Beats>0 1 2 3</Beats></Voice>";
    g.bars = "<Bar id=\"0\"><Clef>G2</Clef><Voices>0 -1 -1 -1</Voices></Bar>"
             "<Bar id=\"1\"><Clef>G2</Clef><Voices>1 -1 -1 -1</Voices></Bar>";
    g.masterBars = "<MasterBar><Time>4/4</Time><Bars>0</Bars><Anacrusis/></MasterBar>"
                   "<MasterBar><Time>4/4</Time><Bars>1</Bars></MasterBar>";
    const auto r = loadFromZip(g.str());
    REQUIRE(r.ok());
    const auto& first = r.score->masterBars[0];
    CHECK(first.anacrusis);
    CHECK(first.isPickup());
    CHECK(first.pickupDuration == Rational(1, 2));
    CHECK(first.duration() == Rational(1, 2));
    CHECK_FALSE(r.score->masterBars[1].anacrusis);
}

TEST_CASE("Anacrusis: Guitar Pro 8 stores the pickup in the master track", "[anacrusis][gpif][synthetic]")
{
    GpifBuilder g;
    g.voices = "<Voice id=\"0\"><Beats>0</Beats></Voice>"; // one quarter note
    g.masterBars = pickupMasterBar("") + pickupMasterBar("");
    g.automations = "</Automations><Anacrusis /><Automations>"; // (an element of MasterTrack next to Automations)
    const auto r = loadFromZip(g.str());
    REQUIRE(r.ok());
    CHECK(r.score->masterBars[0].isPickup());
    CHECK(r.score->masterBars[0].pickupDuration == Rational(1, 4));
    CHECK_FALSE(r.score->masterBars[1].anacrusis);
}

TEST_CASE("Anacrusis: anacrusis.gp (Guitar Pro 8)", "[anacrusis][fixture]")
{
    // Guitar and bass, 4/4, 6 bars. Bar 1 is a pickup of two eighths on the guitar (the bass has no voice in it); Fine in
    // bar 5, D.C. al Fine in bar 6.
    const auto loaded = loadFixture("anacrusis");
    REQUIRE(loaded.ok());
    const auto& score = *loaded.score;
    REQUIRE(score.tracks.size() == 2);
    REQUIRE(score.masterBars.size() == 6);
    CHECK(score.masterBars[0].isPickup());
    CHECK(score.masterBars[0].pickupDuration == Rational(1, 4));
    for (std::size_t b = 1; b < 6; ++b)
        CHECK_FALSE(score.masterBars[b].anacrusis);

    const PlaybackTimeline timeline(score, expandRepeats(score).bars);
    std::vector<int> order;
    for (const auto& entry : timeline.entries())
        order.push_back(entry.masterBarIndex + 1);
    // Guitar Pro 8 (anacrusis.mid): the pickup plays at 3.0 after three silent beats, bar 2 at 4.0, and the D.C. goes
    // back to bar 2 at 24.0 (the pickup is not played again).
    CHECK(order == std::vector<int>{1, 2, 3, 4, 5, 6, 2, 3, 4, 5});
    CHECK(timeline.leadInPpq() == 3.0);
    CHECK(timeline.entries()[0].startPpq == 3.0);
    CHECK(timeline.entries()[1].startPpq == 4.0);
    CHECK(timeline.entries()[6].startPpq == 24.0);
    CHECK(timeline.totalLengthPpq() == 40.0);
}

TEST_CASE("Anacrusis: a full first bar, a flag on a later bar and an explicit false are normal bars",
          "[anacrusis][gpif][synthetic]")
{
    SECTION("the first bar is full: played as a full bar, with a warning")
    {
        GpifBuilder g; // the default bar has four quarter notes
        g.masterBars = pickupMasterBar("<Anacrusis/>");
        const auto r = loadFromZip(g.str());
        REQUIRE(r.ok());
        CHECK_FALSE(r.score->masterBars[0].anacrusis);
        CHECK(r.score->masterBars[0].duration() == Rational(1));
        CHECK(anyWarningContains(r, "not shorter than its time signature"));
    }
    SECTION("a track that only rests in the pickup does not make it longer")
    {
        // Track 1 plays a quarter note; track 2 has a whole rest in bar 1.
        GpifBuilder g;
        g.rhythms = "<Rhythm id=\"0\"><NoteValue>Quarter</NoteValue></Rhythm><Rhythm id=\"1\"><NoteValue>Whole</NoteValue></Rhythm>";
        g.beats = "<Beat id=\"0\"><Rhythm ref=\"0\"/><Notes>0</Notes></Beat><Beat id=\"1\"><Rhythm ref=\"1\"/></Beat>";
        g.voices = "<Voice id=\"0\"><Beats>0</Beats></Voice><Voice id=\"1\"><Beats>1</Beats></Voice>";
        g.bars = "<Bar id=\"0\"><Clef>G2</Clef><Voices>0 -1 -1 -1</Voices></Bar>"
                 "<Bar id=\"1\"><Clef>G2</Clef><Voices>1 -1 -1 -1</Voices></Bar>";
        g.tracks += "<Track id=\"1\"><Name>B</Name><InstrumentSet><Type>steelGuitar</Type></InstrumentSet>"
                    "<Staves><Staff><Properties /></Staff></Staves></Track>";
        g.masterBars = "<MasterBar><Time>4/4</Time><Bars>0 1</Bars></MasterBar>";
        g.automations = "</Automations><Anacrusis /><Automations>";
        const auto r = loadFromZip(g.str());
        REQUIRE(r.ok());
        REQUIRE(r.score->tracks.size() == 2);
        CHECK(r.score->masterBars[0].isPickup());
        CHECK(r.score->masterBars[0].pickupDuration == Rational(1, 4));
    }
    SECTION("a later bar: ignored with a warning")
    {
        GpifBuilder g;
        g.masterBars = pickupMasterBar("") + pickupMasterBar("<Anacrusis/>");
        const auto r = loadFromZip(g.str());
        REQUIRE(r.ok());
        CHECK_FALSE(r.score->masterBars[1].anacrusis);
        CHECK(anyWarningContains(r, "not the first bar is ignored"));
    }
    SECTION("an explicit false")
    {
        GpifBuilder g;
        g.voices = "<Voice id=\"0\"><Beats>0</Beats></Voice>";
        g.masterBars = pickupMasterBar("<Anacrusis>false</Anacrusis>");
        const auto r = loadFromZip(g.str());
        REQUIRE(r.ok());
        CHECK_FALSE(r.score->masterBars[0].anacrusis);
    }
}

TEST_CASE("Anacrusis: the timeline starts with the missing beats of the pickup", "[anacrusis][timeline]")
{
    const auto score = pickupScore(3, Rational(1, 4)); // a pickup of one beat in 4/4
    const auto timeline = timelineOf(score);
    REQUIRE(timeline.entries().size() == 3);
    CHECK(timeline.leadInPpq() == 3.0);
    CHECK(timeline.entries()[0].startPpq == 3.0);
    CHECK(timeline.entries()[0].lengthPpq == 1.0);
    CHECK(timeline.entries()[0].leadInPpq == 3.0);
    // Bar 2 falls on the second bar line of full bars.
    CHECK(timeline.entries()[1].startPpq == 4.0);
    CHECK(timeline.entries()[1].leadInPpq == 0.0);
    CHECK(timeline.entries()[2].startPpq == 8.0);
    CHECK(timeline.totalLengthPpq() == 12.0);

    // The missing beats are before the start; the pickup itself is inside.
    CHECK(timeline.locate(0.0)->status == TimelineStatus::BeforeStart);
    CHECK(timeline.locate(2.9)->status == TimelineStatus::BeforeStart);
    const auto atPickup = timeline.locate(3.0);
    CHECK(atPickup->status == TimelineStatus::Inside);
    CHECK(atPickup->entryIndex == 0);
    CHECK(atPickup->inBarPpq == 0.0);
    CHECK(timeline.locate(3.0 - 1.0e-9)->status == TimelineStatus::Inside); // a rounding error short of the pickup
    CHECK(timeline.locate(4.5)->entryIndex == 1);

    // Without a pickup nothing changes.
    const auto plain = timelineOf(pickupScore(3, Rational(0)));
    CHECK(plain.leadInPpq() == 0.0);
    CHECK(plain.entries()[1].startPpq == 4.0);
}

TEST_CASE("Anacrusis: a pickup played again after a jump has no gap", "[anacrusis][timeline]")
{
    // 6/8 with a pickup of one eighth that carries the Segno; bar 3 jumps back to it (D.S.). (A D.C. does not play the
    // pickup again.)
    auto score = pickupScore(3, Rational(1, 8), 6, 8);
    score.masterBars[0].targets = {DirectionTarget::Segno};
    score.masterBars[2].jumps = {DirectionJump::DaSegno};
    const auto timeline = timelineOf(score, true);
    REQUIRE(timeline.entries().size() == 6);
    CHECK(timeline.entries()[0].startPpq == 2.5);
    CHECK(timeline.entries()[1].startPpq == 3.0);
    CHECK(timeline.entries()[2].startPpq == 6.0);
    // After the D.C. the pickup follows bar 3 directly and is still half a quarter long.
    CHECK(timeline.entries()[3].masterBarIndex == 0);
    CHECK(timeline.entries()[3].startPpq == 9.0);
    CHECK(timeline.entries()[3].lengthPpq == 0.5);
    CHECK(timeline.entries()[3].leadInPpq == 2.5);
    CHECK(timeline.entries()[4].startPpq == 9.5);
}

TEST_CASE("Anacrusis: the anchor is bar 1, the first full bar; the pickup is bar 0", "[anacrusis][sync]")
{
    const auto score = pickupScore(3, Rational(1, 4));
    CHECK(printedBarNumber(score, 0) == 0);
    CHECK(printedBarNumber(score, 1) == 1);
    CHECK(printedBarNumber(pickupScore(3, Rational(0)), 0) == 1);

    const auto timeline = timelineOf(score);
    CHECK(timeline.barOnePpq() == 4.0);
    CHECK(timelineOf(pickupScore(3, Rational(0))).barOnePpq() == 0.0);
    SyncSettings settings;
    settings.anchorDawPpq = 16.0; // DAW bar 5 in 4/4 is bar 1 of the score
    const SyncMapper mapper(timeline, score, settings);

    // The pickup is the last beat of DAW bar 4; bar 1 of the score (the first full bar) is DAW bar 5.
    const auto before = mapper.map(12.5);
    CHECK(before.status == SyncStatus::BeforeStart);
    CHECK(before.barNumber == 0);
    CHECK(before.masterBarIndex == 0);
    const auto pickup = mapper.map(15.5);
    CHECK(pickup.status == SyncStatus::Inside);
    CHECK(pickup.barNumber == 0);
    CHECK(pickup.inBarPpq == Approx(0.5));
    CHECK(pickup.beatIndex == 3); // beat 4 of its bar
    CHECK(pickup.beatFraction == Approx(0.5));
    const auto bar1 = mapper.map(16.0);
    CHECK(bar1.masterBarIndex == 1);
    CHECK(bar1.barNumber == 1);
    CHECK(bar1.beatIndex == 0);
    CHECK(bar1.inBarPpq == 0.0);

    // Without a pickup the anchor is the start of the first bar, as before.
    const auto plainScore = pickupScore(3, Rational(0));
    const auto plainTimeline = timelineOf(plainScore);
    const SyncMapper plain(plainTimeline, plainScore, settings);
    CHECK(plain.map(16.0).barNumber == 1);
    CHECK(plain.map(16.0).status == SyncStatus::Inside);
    CHECK(plain.map(15.9).status == SyncStatus::BeforeStart);
}

TEST_CASE("Anacrusis: the metronome counts the missing beats in", "[anacrusis][click][metronome]")
{
    SECTION("a pickup of one beat in 4/4")
    {
        const auto score = pickupScore(2, Rational(1, 4));
        const auto timeline = timelineOf(score);
        const auto schedule = buildClickSchedule(score, timeline, TempoMap(score, timeline));
        std::vector<double> ppqs;
        std::vector<bool> accents;
        for (const auto& click : schedule.clicks)
        {
            ppqs.push_back(click.ppq);
            accents.push_back(click.accent);
        }
        CHECK(ppqs == std::vector<double>{0.0, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0});
        CHECK(accents == std::vector<bool>{true, false, false, false, true, false, false, false});
    }
    SECTION("a pickup of three eighths in 4/4: the pickup starts between two clicks")
    {
        const auto score = pickupScore(2, Rational(3, 8));
        const auto timeline = timelineOf(score);
        CHECK(timeline.leadInPpq() == 2.5);
        const auto schedule = buildClickSchedule(score, timeline, TempoMap(score, timeline));
        std::vector<double> ppqs;
        for (const auto& click : schedule.clicks)
            ppqs.push_back(click.ppq);
        CHECK(ppqs == std::vector<double>{0.0, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0});
    }
    SECTION("a pickup played again after a D.S. clicks only from its own start, without an accent")
    {
        auto score = pickupScore(2, Rational(1, 4));
        score.masterBars[0].targets = {DirectionTarget::Segno};
        score.masterBars[1].jumps = {DirectionJump::DaSegno};
        const auto timeline = timelineOf(score, true);
        const auto schedule = buildClickSchedule(score, timeline, TempoMap(score, timeline));
        std::vector<double> ppqs;
        std::vector<bool> accents;
        for (const auto& click : schedule.clicks)
        {
            ppqs.push_back(click.ppq);
            accents.push_back(click.accent);
        }
        // 0..3 count in, pickup at 3, bar 2 at 4..7, the pickup again at 8, bar 2 at 9..12.
        CHECK(ppqs == std::vector<double>{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12});
        CHECK(accents == std::vector<bool>{true, false, false, false, true, false, false, false, false, true, false,
                                           false, false});
    }
}

TEST_CASE("Anacrusis: the missing beats are played at the tempo of the start", "[anacrusis][tempomap]")
{
    auto score = pickupScore(2, Rational(1, 4));
    score.tempos = {{0, 0.0, 60.0, 2, false}, {1, 0.0, 120.0, 2, false}};
    const auto timeline = timelineOf(score);
    const TempoMap map(score, timeline);
    CHECK(map.bpmAt(0.0) == 60.0);
    CHECK(map.ppqToSeconds(3.0) == Approx(3.0)); // three beats at 60 BPM
    CHECK(map.ppqToSeconds(4.0) == Approx(4.0));
    CHECK(map.ppqToSeconds(6.0) == Approx(5.0)); // then 120 BPM
}

TEST_CASE("Anacrusis: seeking to the pickup starts at its missing beats", "[anacrusis][seek]")
{
    const auto score = pickupScore(3, Rational(1, 4));
    const auto timeline = timelineOf(score);
    CHECK(firstOccurrenceStartPpq(timeline, 0) == 0.0);
    CHECK(firstOccurrenceStartPpq(timeline, 1) == 4.0);
    CHECK(firstEntryOfMasterBar(timeline, 0) == std::size_t{0});
}

TEST_CASE("Anacrusis: the beams of a pickup follow the beats of its full bar", "[anacrusis][beams]")
{
    // A pickup of three eighths in 4/4: it starts on the "and" of beat 3, so its first eighth is alone in its beat and the
    // other two share beat 4.
    MasterBar bar;
    bar.anacrusis = true;
    bar.pickupDuration = Rational(3, 8);
    const auto boundaries = BeamBoundaries::forMasterBar(bar);
    CHECK(boundaries.segmentOf(Rational(0)) != boundaries.segmentOf(Rational(1, 8)));
    CHECK(boundaries.segmentOf(Rational(1, 8)) == boundaries.segmentOf(Rational(2, 8)));

    // A normal bar is unchanged.
    MasterBar normal;
    const auto plain = BeamBoundaries::forMasterBar(normal);
    CHECK(plain.segmentOf(Rational(0)) == plain.segmentOf(Rational(1, 8)));
}

TEST_CASE("Anacrusis: the pickup has no bar number, the first full bar is 1", "[anacrusis][layout]")
{
    const auto loaded = loadFixture("anacrusis");
    REQUIRE(loaded.ok());
    LayoutSettings settings;
    settings.availableWidth = 1400.0;
    const auto layout = layoutScore(*loaded.score, settings, FontMetrics::nominal());
    REQUIRE(layout.has_value());
    std::vector<std::string> numbers;
    for (const auto& system : layout->systems)
        for (const auto& primitive : system.primitives)
            if (const auto* text = std::get_if<Text>(&primitive); text != nullptr && text->role == TextRole::BarNumber)
                numbers.push_back(text->utf8);
    CHECK(numbers == std::vector<std::string>{"1", "2", "3", "4", "5"});
    // The pickup is narrower than a full bar and is one beat long.
    const auto& bars = layout->systems.front().bars;
    REQUIRE(bars.size() >= 2);
    CHECK(bars[0].lengthPpq == 1.0);
    CHECK(bars[0].rect.w < bars[1].rect.w);
}
