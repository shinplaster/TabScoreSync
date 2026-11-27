// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// The tempo of a score with an audio track (Guitar Pro 8 sync points): placing the sync points on a playback timeline,
// the step tempo between them and the audio time of a position (AudioSyncMap; practice design 4.2).

#include "TestSupport.h"

#include "core/timeline/AudioSyncMap.h"
#include "core/timeline/PlaybackTimeline.h"
#include "core/timeline/RepeatExpander.h"
#include "core/timeline/TempoMap.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cmath>
#include <limits>
#include <optional>
#include <random>
#include <vector>

using namespace tss::test;
using Catch::Approx;

namespace
{

constexpr double kRate = kGpifAudioFrameRate;

/** `bars` bars of 4/4 with an audio track whose FramePadding is `padding` frames. */
ScoreModel audioScore(int bars, double padding = 0.0)
{
    ScoreModel score;
    for (int i = 0; i < bars; ++i)
    {
        MasterBar bar;
        bar.timeSig.numerator = 4;
        bar.timeSig.denominator = 4;
        score.masterBars.push_back(bar);
    }
    BackingTrack track;
    track.framePadding = padding;
    track.embeddedFilePath = "Content/Assets/test.wav";
    score.backingTrack = track;
    return score;
}

SyncPoint syncAt(int bar, double ratio, double seconds, std::optional<double> modified = std::nullopt,
                 int occurrence = 0, std::optional<double> original = std::nullopt)
{
    SyncPoint sp;
    sp.barIndex = bar;
    sp.positionRatio = ratio;
    sp.barOccurrence = occurrence;
    sp.frameOffset = seconds * kRate;
    sp.modifiedTempo = modified;
    sp.originalTempo = original;
    return sp;
}

PlaybackTimeline flatTimeline(const ScoreModel& score)
{
    return PlaybackTimeline(score, identityExpansion(score).bars);
}

PlaybackTimeline expandedTimeline(const ScoreModel& score)
{
    return PlaybackTimeline(score, expandRepeats(score).bars);
}

/** The audio time of every kept point is reproduced by the map (the offset is constant). */
void checkPointsReproduced(const AudioSyncMap& map, double tolerance = 1.0e-9)
{
    for (const auto& p : map.points())
    {
        CHECK(map.audioSecondsAtPpq(p.ppq).value() == Approx(p.audioSeconds).margin(tolerance));
        CHECK(map.tempoMap().secondsToPpq(p.audioSeconds - map.audioOffsetSeconds()) ==
              Approx(p.ppq).margin(tolerance));
    }
}

} // namespace

TEST_CASE("AudioSyncMap is empty without an audio track, sync points or timeline", "[audiosync]")
{
    auto score = audioScore(4);
    CHECK(AudioSyncMap(score, flatTimeline(score), SyncOrder::PlayOrder).empty()); // no sync points

    score.syncPoints.push_back(syncAt(0, 0.0, 0.0, 120.0));
    CHECK_FALSE(AudioSyncMap(score, flatTimeline(score), SyncOrder::PlayOrder).empty());
    CHECK(AudioSyncMap(score, PlaybackTimeline(), SyncOrder::PlayOrder).empty()); // no timeline

    score.backingTrack.reset(); // sync points without an audio track are not used
    const AudioSyncMap none(score, flatTimeline(score), SyncOrder::PlayOrder);
    CHECK(none.empty());
    CHECK(none.tempoMap().bpmAt(0.0) == 120.0);
    CHECK(none.audioOffsetSeconds() == 0.0);

    const AudioSyncMap defaultMap;
    CHECK(defaultMap.empty());
    CHECK(defaultMap.points().empty());
}

TEST_CASE("AudioSyncMap with one sync point: ModifiedTempo everywhere, FramePadding as the offset", "[audiosync]")
{
    // The common case of the files seen so far: one sync point at the start of bar 1 (frame 0) and a negative
    // FramePadding, so that bar 1 is 1.5 s into the audio.
    auto score = audioScore(8, -1.5 * kRate);
    score.syncPoints.push_back(syncAt(0, 0.0, 0.0, 142.0, 0, 142.0));
    // A tempo change of the score is ignored: the sync points give the tempo.
    TempoChange change;
    change.barIndex = 4;
    change.bpmQuarter = 90.0;
    score.tempos.push_back(change);

    const AudioSyncMap map(score, flatTimeline(score), SyncOrder::PlayOrder);
    REQUIRE(map.points().size() == 1);
    CHECK(map.points()[0].ppq == 0.0);
    CHECK(map.points()[0].audioSeconds == Approx(1.5));
    CHECK(map.audioOffsetSeconds() == Approx(1.5));
    CHECK(map.tempoMap().bpmAt(0.0) == 142.0);
    CHECK(map.tempoMap().bpmAt(20.0) == 142.0);
    CHECK(map.audioSecondsAtPpq(4.0).value() == Approx(1.5 + 4.0 * 60.0 / 142.0));
    CHECK(map.unplacedCount() == 0);
    CHECK(map.rejectedCount() == 0);
}

TEST_CASE("AudioSyncMap: a positive FramePadding makes the audio start after bar 1", "[audiosync]")
{
    auto score = audioScore(4, 0.5 * kRate);
    score.syncPoints.push_back(syncAt(0, 0.0, 0.0, 120.0));
    const AudioSyncMap map(score, flatTimeline(score), SyncOrder::PlayOrder);
    CHECK(map.audioOffsetSeconds() == Approx(-0.5));
    CHECK(map.audioSecondsAtPpq(1.0).value() == Approx(0.0)); // the first beat of audio is at the second beat of bar 1
}

TEST_CASE("AudioSyncMap: the tempo between sync points comes from their audio times", "[audiosync]")
{
    // Bar 1 at 0 s, bar 3 at 4 s (8 quarters at 120), bar 4 beat 3 at 7.6 s (6 quarters at 100); 90 after the last
    // point.
    auto score = audioScore(8, -2.0 * kRate);
    score.syncPoints.push_back(syncAt(0, 0.0, 0.0, 120.0));
    score.syncPoints.push_back(syncAt(2, 0.0, 4.0, 100.0));
    score.syncPoints.push_back(syncAt(3, 0.5, 7.6, 90.0));

    const AudioSyncMap map(score, flatTimeline(score), SyncOrder::PlayOrder);
    REQUIRE(map.points().size() == 3);
    CHECK(map.points()[1].ppq == 8.0);
    CHECK(map.points()[2].ppq == 14.0);
    CHECK(map.points()[2].entryIndex == 3);
    CHECK(map.tempoMap().bpmAt(4.0) == Approx(120.0));
    CHECK(map.tempoMap().bpmAt(10.0) == Approx(100.0));
    CHECK(map.tempoMap().bpmAt(20.0) == Approx(90.0));
    CHECK(map.audioOffsetSeconds() == Approx(2.0));
    checkPointsReproduced(map);
    // After the last point: 90 BPM.
    CHECK(map.audioSecondsAtPpq(20.0).value() == Approx(2.0 + 7.6 + 6.0 * 60.0 / 90.0));
    // Score seconds and audio seconds differ by the constant offset everywhere.
    for (double ppq = 0.0; ppq < 30.0; ppq += 0.37)
        CHECK(map.audioSecondsAtPpq(ppq).value() - map.tempoMap().ppqToSeconds(ppq) == Approx(2.0));
}

TEST_CASE("AudioSyncMap: the gap tempo wins over a ModifiedTempo that disagrees", "[audiosync]")
{
    auto score = audioScore(4);
    score.syncPoints.push_back(syncAt(0, 0.0, 0.0, 50.0)); // the gap says 120
    score.syncPoints.push_back(syncAt(2, 0.0, 4.0, 150.0));
    const AudioSyncMap map(score, flatTimeline(score), SyncOrder::PlayOrder);
    CHECK(map.tempoMap().bpmAt(1.0) == Approx(120.0));
    CHECK(map.tempoMap().bpmAt(9.0) == Approx(150.0));
    checkPointsReproduced(map);
}

TEST_CASE("AudioSyncMap: before the first sync point its ModifiedTempo holds", "[audiosync]")
{
    auto score = audioScore(4);
    score.syncPoints.push_back(syncAt(1, 0.0, 3.0, 150.0)); // bar 2 at 3 s
    const AudioSyncMap map(score, flatTimeline(score), SyncOrder::PlayOrder);
    REQUIRE(map.points().size() == 1);
    CHECK(map.points()[0].ppq == 4.0);
    CHECK(map.tempoMap().bpmAt(0.0) == 150.0);
    CHECK(map.audioOffsetSeconds() == Approx(3.0 - 4.0 * 60.0 / 150.0));
    checkPointsReproduced(map);
}

TEST_CASE("AudioSyncMap: fallbacks when ModifiedTempo is missing", "[audiosync]")
{
    SECTION("the tempo of the neighbouring gap")
    {
        auto score = audioScore(4);
        score.syncPoints.push_back(syncAt(1, 0.0, 2.0));
        score.syncPoints.push_back(syncAt(2, 0.0, 4.0));
        const AudioSyncMap map(score, flatTimeline(score), SyncOrder::PlayOrder);
        CHECK(map.tempoMap().bpmAt(0.0) == Approx(120.0));  // before: the first gap
        CHECK(map.tempoMap().bpmAt(13.0) == Approx(120.0)); // after: the last gap
    }
    SECTION("OriginalTempo, then 120")
    {
        auto score = audioScore(4);
        score.syncPoints.push_back(syncAt(0, 0.0, 0.0, std::nullopt, 0, 97.0));
        CHECK(AudioSyncMap(score, flatTimeline(score), SyncOrder::PlayOrder).tempoMap().bpmAt(5.0) == 97.0);
        score.syncPoints.front().originalTempo.reset();
        CHECK(AudioSyncMap(score, flatTimeline(score), SyncOrder::PlayOrder).tempoMap().bpmAt(5.0) == 120.0);
    }
    SECTION("an out-of-range ModifiedTempo is not used")
    {
        auto score = audioScore(4);
        score.syncPoints.push_back(syncAt(0, 0.0, 0.0, 5000.0, 0, 80.0));
        CHECK(AudioSyncMap(score, flatTimeline(score), SyncOrder::PlayOrder).tempoMap().bpmAt(5.0) == 80.0);
    }
}

TEST_CASE("AudioSyncMap: BarOccurrence selects the pass of a repeated bar", "[audiosync][repeats]")
{
    // Bars 1-2 | ||: 3-4 :|| x2 | 5: play order 1 2 3 4 3 4 5 (entries 0..6).
    auto score = audioScore(5);
    score.masterBars[2].repeatStart = true;
    score.masterBars[3].repeatEndCount = 2;
    score.syncPoints.push_back(syncAt(0, 0.0, 0.0, 120.0));
    score.syncPoints.push_back(syncAt(2, 0.0, 12.0, 80.0, 1)); // bar 3, second time: entry 4 at 16 quarters
    score.syncPoints.push_back(syncAt(4, 0.0, 15.0, 80.0));    // bar 5: entry 6 at 24 quarters

    const auto expanded = expandedTimeline(score);
    REQUIRE(expanded.entries().size() == 7);
    const AudioSyncMap map(score, expanded, SyncOrder::PlayOrder);
    REQUIRE(map.points().size() == 3);
    CHECK(map.points()[1].entryIndex == 4);
    CHECK(map.points()[1].ppq == 16.0);
    CHECK(map.points()[1].barOccurrence == 1);
    CHECK(map.tempoMap().bpmAt(1.0) == Approx(80.0));   // 16 quarters in 12 s
    CHECK(map.tempoMap().bpmAt(17.0) == Approx(160.0)); // 8 quarters in 3 s
    CHECK(map.unplacedCount() == 0);
    checkPointsReproduced(map);

    // The score order plays bar 3 once: the second pass is not there. The audio between bar 1 and bar 5 holds the
    // replayed bars, so the score order takes each point's ModifiedTempo instead of the gap (16 quarters in 15 s would
    // be 64 BPM).
    const AudioSyncMap flat(score, flatTimeline(score), SyncOrder::ScoreOrder);
    CHECK(flat.points().size() == 2);
    CHECK(flat.unplacedCount() == 1);
    CHECK(flat.tempoMap().bpmAt(1.0) == 120.0);
    CHECK(flat.tempoMap().bpmAt(17.0) == 80.0);
    CHECK_FALSE(flat.audioAligned());
    CHECK_FALSE(flat.audioSecondsAtPpq(1.0).has_value());

    // An occurrence beyond the passes of the order.
    score.syncPoints.push_back(syncAt(3, 0.0, 14.0, 80.0, 5));
    CHECK(AudioSyncMap(score, expanded, SyncOrder::PlayOrder).unplacedCount() == 1);
}

TEST_CASE("AudioSyncMap: points are taken in play order, whatever the file order", "[audiosync]")
{
    auto score = audioScore(4);
    score.syncPoints.push_back(syncAt(2, 0.0, 4.0, 120.0));
    score.syncPoints.push_back(syncAt(0, 0.0, 0.0, 120.0));
    score.syncPoints.push_back(syncAt(1, 0.5, 3.0, 120.0)); // 6 quarters in 3 s: 120
    const AudioSyncMap map(score, flatTimeline(score), SyncOrder::PlayOrder);
    REQUIRE(map.points().size() == 3);
    CHECK(map.points()[0].ppq == 0.0);
    CHECK(map.points()[1].ppq == 6.0);
    CHECK(map.points()[2].ppq == 8.0);
    CHECK(map.rejectedCount() == 0);
}

TEST_CASE("AudioSyncMap drops points that go back or need an impossible tempo", "[audiosync][robustness]")
{
    auto score = audioScore(8);
    score.syncPoints.push_back(syncAt(0, 0.0, 0.0, 120.0));
    score.syncPoints.push_back(syncAt(1, 0.0, -1.0, 120.0)); // earlier in the audio
    score.syncPoints.push_back(syncAt(2, 0.0, 4.0, 120.0));
    score.syncPoints.push_back(syncAt(2, 0.0, 5.0, 120.0));    // the same position again
    score.syncPoints.push_back(syncAt(3, 0.0, 4.0001, 120.0)); // 4 quarters in 0.1 ms: far above 1000 BPM
    score.syncPoints.push_back(syncAt(4, 0.0, 1000.0, 120.0)); // 8 quarters in 996 s: below 1 BPM
    score.syncPoints.push_back(syncAt(5, 0.0, 8.0, 120.0));    // 12 quarters in 4 s: 180, fine
    const AudioSyncMap map(score, flatTimeline(score), SyncOrder::PlayOrder);
    REQUIRE(map.points().size() == 3);
    CHECK(map.points()[2].ppq == 20.0);
    CHECK(map.rejectedCount() == 4);
    CHECK(map.tempoMap().bpmAt(10.0) == Approx(180.0));
    checkPointsReproduced(map);
}

TEST_CASE("AudioSyncMap: sync points outside the score or with odd numbers never break it", "[audiosync][robustness]")
{
    auto score = audioScore(4);
    score.syncPoints.push_back(syncAt(-1, 0.0, 0.0, 120.0));
    score.syncPoints.push_back(syncAt(99, 0.0, 0.0, 120.0));
    auto nanRatio = syncAt(0, std::numeric_limits<double>::quiet_NaN(), 1.0, 120.0);
    score.syncPoints.push_back(nanRatio);
    auto inf = syncAt(1, 0.0, 0.0, 120.0);
    inf.frameOffset = std::numeric_limits<double>::infinity();
    score.syncPoints.push_back(inf);
    const AudioSyncMap map(score, flatTimeline(score), SyncOrder::PlayOrder);
    CHECK(map.unplacedCount() == 2);
    CHECK(map.rejectedCount() == 1);
    REQUIRE(map.points().size() == 1);
    CHECK(map.points()[0].ppq == 0.0); // a NaN position counts as the start of the bar
    CHECK(std::isfinite(map.audioSecondsAtPpq(1.0e15).value()));
    CHECK(std::isfinite(map.audioSecondsAtPpq(-5.0).value()));
}

TEST_CASE("AudioSyncMap with a pickup: the lead-in is played at the tempo before the first point",
          "[audiosync][anacrusis]")
{
    // A pickup of one quarter in 4/4: the timeline starts with three quarters of lead-in; the pickup's entry starts
    // at 3.
    auto score = audioScore(4, -1.0 * kRate);
    score.masterBars[0].anacrusis = true;
    score.masterBars[0].pickupDuration = Rational(1, 4);
    score.syncPoints.push_back(syncAt(0, 0.0, 0.0, 60.0)); // the pickup's note is 1 s into the audio
    score.syncPoints.push_back(syncAt(1, 0.0, 1.0, 60.0)); // bar 1 one quarter later at 60 BPM

    const auto timeline = flatTimeline(score);
    REQUIRE(timeline.leadInPpq() == 3.0);
    const AudioSyncMap map(score, timeline, SyncOrder::PlayOrder);
    REQUIRE(map.points().size() == 2);
    CHECK(map.points()[0].ppq == 3.0);
    CHECK(map.points()[1].ppq == 4.0);
    CHECK(map.tempoMap().bpmAt(0.0) == 60.0);
    CHECK(map.audioOffsetSeconds() == Approx(1.0 - 3.0)); // position 0 is 3 quarters (3 s) before the pickup
    checkPointsReproduced(map);
}

TEST_CASE("AudioSyncMap reproduces many sync points exactly", "[audiosync]")
{
    std::mt19937 random(12345);
    std::uniform_real_distribution<double> bpm(40.0, 240.0);
    std::uniform_int_distribution<int> quarter(0, 3);

    auto score = audioScore(400, -3.3 * kRate);
    double seconds = 0.0;
    double lastPpq = 0.0;
    for (int bar = 0; bar < 400; ++bar)
    {
        const double ratio = quarter(random) / 4.0;
        const double ppq = bar * 4.0 + ratio * 4.0;
        seconds += (ppq - lastPpq) * 60.0 / bpm(random);
        lastPpq = ppq;
        score.syncPoints.push_back(syncAt(bar, ratio, seconds, 120.0));
    }
    const AudioSyncMap map(score, flatTimeline(score), SyncOrder::PlayOrder);
    CHECK(map.points().size() == 400);
    CHECK(map.rejectedCount() == 0);
    checkPointsReproduced(map, 1.0e-7);
}

TEST_CASE("AudioSyncMap: the most sync points on a long play order stay fast", "[audiosync][robustness]")
{
    // 2,000 bars played ten times (repeat x10) with 10,000 sync points on the later passes.
    auto score = audioScore(2000);
    score.masterBars.front().repeatStart = true;
    score.masterBars.back().repeatEndCount = 10;
    double seconds = 0.0;
    for (int occurrence = 0; occurrence < 5; ++occurrence)
        for (int bar = 0; bar < 2000; ++bar)
        {
            score.syncPoints.push_back(syncAt(bar, 0.0, seconds, 120.0, occurrence + 5));
            seconds += 2.0;
        }
    const auto timeline = expandedTimeline(score);
    const auto started = std::chrono::steady_clock::now();
    const AudioSyncMap map(score, timeline, SyncOrder::PlayOrder);
    const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
    CHECK(map.points().size() == 10'000);
    CHECK(elapsed < 1.0);
}

TEST_CASE("AudioSyncMap in score order: each point holds its own tempo", "[audiosync]")
{
    auto score = audioScore(6, -1.0 * kRate);
    score.syncPoints.push_back(syncAt(1, 0.0, 2.0, 90.0));
    score.syncPoints.push_back(syncAt(2, 0.0, 9.0, std::nullopt, 0, 100.0)); // OriginalTempo
    score.syncPoints.push_back(syncAt(3, 0.0, 1.0)); // no tempo: the one before holds; going back in audio is fine here
    score.syncPoints.push_back(syncAt(3, 0.0, 12.0, 60.0)); // the same position again: dropped
    const AudioSyncMap map(score, flatTimeline(score), SyncOrder::ScoreOrder);
    REQUIRE(map.points().size() == 3);
    CHECK(map.rejectedCount() == 1);
    CHECK(map.tempoMap().bpmAt(0.0) == 90.0); // the first point's tempo covers the start
    CHECK(map.tempoMap().bpmAt(5.0) == 90.0);
    CHECK(map.tempoMap().bpmAt(9.0) == 100.0);
    CHECK(map.tempoMap().bpmAt(13.0) == 100.0);
    CHECK_FALSE(map.audioAligned());
    CHECK(map.audioOffsetSeconds() == 0.0);

    // Without repeats the play order gives the same tempo when ModifiedTempo matches the gaps.
    auto plain = audioScore(4);
    plain.syncPoints.push_back(syncAt(0, 0.0, 0.0, 120.0));
    plain.syncPoints.push_back(syncAt(2, 0.0, 4.0, 60.0));
    const AudioSyncMap play(plain, flatTimeline(plain), SyncOrder::PlayOrder);
    const AudioSyncMap scoreOrder(plain, flatTimeline(plain), SyncOrder::ScoreOrder);
    for (double ppq = 0.0; ppq < 16.0; ppq += 0.5)
        CHECK(play.tempoMap().ppqToSeconds(ppq) == Approx(scoreOrder.tempoMap().ppqToSeconds(ppq)));
}
