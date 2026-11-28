// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// Repeat playback of the standalone app: the loop of StandaloneTransport (wraps, segments, wrapCount), the clicks of
// the metronome at a wrap, the helpers of the message thread (fold, latency compensation) and the repeat range in PPQ
// with the trial limit.

#include "TestSupport.h"

#include "core/sync/RepeatRange.h"
#include "core/sync/StandaloneLoop.h"
#include "core/sync/StandaloneMetronome.h"
#include "core/sync/StandaloneTransport.h"
#include "core/sync/TransportSnapshot.h"
#include "core/timeline/RepeatExpander.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <vector>

using namespace tss::test;
using Catch::Approx;

namespace
{

constexpr double kSampleRate = 48000.0;
constexpr int kBlock = 480; // 10 ms
constexpr double kBlockSeconds = kBlock / kSampleRate;

StandaloneLoop loopOf(double start, double end, std::uint64_t validFrom = 0)
{
    return StandaloneLoop{true, start, end, validFrom};
}

/** Plays `transport` until the next block would pass `seconds` (at rate 1, 10 ms blocks). */
StandaloneBlock playTo(StandaloneTransport& transport, double seconds)
{
    StandaloneBlock block = transport.advanceBlock(kBlock, kSampleRate);
    while (block.endSeconds + kBlockSeconds <= seconds && block.state.wrapCount == 0 && block.segmentCount == 1)
        block = transport.advanceBlock(kBlock, kSampleRate);
    return block;
}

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

} // namespace

// ------------------------------------------------------------------------------------------------
// StandaloneTransport
// ------------------------------------------------------------------------------------------------

TEST_CASE("StandaloneTransport: without a loop a block has one segment and nothing wraps", "[sync][standalone][repeat]")
{
    StandaloneTransport transport;
    auto block = transport.advanceBlock(kBlock, kSampleRate);
    CHECK(block.segmentCount == 1);
    CHECK(block.segments[0].startSeconds == 0.0);
    CHECK(block.segments[0].endSeconds == 0.0); // stopped: one empty segment
    CHECK(block.state.wrapCount == 0);

    transport.setPlaying(true);
    block = transport.advanceBlock(kBlock, kSampleRate);
    CHECK(block.segmentCount == 1);
    CHECK(block.segments[0].startSeconds == block.state.seconds);
    CHECK(block.segments[0].endSeconds == block.endSeconds);
    CHECK(block.segments[0].startSample == 0.0);
}

TEST_CASE("StandaloneTransport: the play head wraps at the end of the loop in the right sample",
          "[sync][standalone][repeat]")
{
    StandaloneTransport transport;
    transport.setLoop(loopOf(1.0, 2.0));
    transport.seekAndSetPlaying(1.995, true); // 5 ms before the end: the next 10 ms block wraps in its middle
    const auto block = transport.advanceBlock(kBlock, kSampleRate);

    CHECK(block.state.seconds == 1.995);
    CHECK(block.state.wrapCount == 0); // counted up to the START of the block
    REQUIRE(block.segmentCount == 2);
    CHECK(block.segments[0].startSeconds == 1.995);
    CHECK(block.segments[0].endSeconds == 2.0);
    CHECK(block.segments[1].startSeconds == 1.0);
    CHECK(block.segments[1].startSample == Approx(240.0).margin(1e-6));
    CHECK(block.segments[1].endSeconds == Approx(1.005).margin(1e-12));
    CHECK(block.endSeconds == block.segments[1].endSeconds);

    // The next block starts where this one ended, and reports the wrap.
    const auto next = transport.advanceBlock(kBlock, kSampleRate);
    CHECK(next.state.seconds == block.endSeconds);
    CHECK(next.state.wrapCount == 1);
    CHECK(next.segmentCount == 1);
}

TEST_CASE("StandaloneTransport: the rate scales the sample of the wrap", "[sync][standalone][repeat]")
{
    StandaloneTransport transport;
    transport.setRate(0.5);
    transport.setLoop(loopOf(0.0, 1.0));
    transport.seekAndSetPlaying(0.9975, true); // 2.5 ms of score = 5 ms of audio = 240 samples at half speed
    const auto block = transport.advanceBlock(kBlock, kSampleRate);
    REQUIRE(block.segmentCount == 2);
    CHECK(block.segments[1].startSample == Approx(240.0).margin(1e-6));
    CHECK(block.segments[1].endSeconds == Approx(0.0025).margin(1e-12));
}

TEST_CASE("StandaloneTransport: reaching the end exactly at the end of a block wraps at once",
          "[sync][standalone][repeat]")
{
    StandaloneTransport transport;
    transport.setLoop(loopOf(0.5, 1.0));
    transport.seekAndSetPlaying(0.75, true); // exactly one block before the end (12000 samples = 0.25 s, exact in binary)
    const auto block = transport.advanceBlock(12000, kSampleRate);
    REQUIRE(block.segmentCount == 2);
    CHECK(block.segments[0].endSeconds == 1.0);
    CHECK(block.segments[1].startSeconds == 0.5);
    CHECK(block.segments[1].endSeconds == 0.5); // empty: the click at the start belongs to the next block
    CHECK(block.endSeconds == 0.5);
    CHECK(transport.advanceBlock(kBlock, kSampleRate).state.wrapCount == 1);
}

TEST_CASE("StandaloneTransport: a long run stays inside the loop, blocks share their boundaries",
          "[sync][standalone][repeat]")
{
    StandaloneTransport transport;
    transport.setRate(1.37);
    transport.setLoop(loopOf(0.25, 1.75));
    transport.setPlaying(true); // starts at 0, before the range: plays into it

    double previousEnd = 0.0;
    std::uint64_t wraps = 0;
    for (int i = 0; i < 20000; ++i) // 200 s of audio, 274 s of score: about 182 passes of 1.5 s
    {
        const auto block = transport.advanceBlock(kBlock, kSampleRate);
        CHECK(block.state.seconds == previousEnd);
        CHECK(block.state.wrapCount == wraps);
        for (int s = 0; s < block.segmentCount; ++s)
        {
            const auto& segment = block.segments[static_cast<std::size_t>(s)];
            CHECK(segment.endSeconds >= segment.startSeconds);
            if (i > 200)
            {
                CHECK(segment.startSeconds >= 0.25);
                CHECK(segment.endSeconds <= 1.75);
            }
        }
        wraps += static_cast<std::uint64_t>(block.segmentCount - 1);
        previousEnd = block.endSeconds;
    }
    const double scoreSeconds = 20000 * kBlockSeconds * 1.37;
    const auto expected = static_cast<std::uint64_t>((scoreSeconds - 1.75) / 1.5) + 1;
    CHECK(wraps == expected);
}

TEST_CASE("StandaloneTransport: a play head after the range plays on, one before it wraps at the end",
          "[sync][standalone][repeat]")
{
    StandaloneTransport transport;
    transport.setLoop(loopOf(1.0, 2.0));

    SECTION("after the range")
    {
        transport.seekAndSetPlaying(2.5, true);
        for (int i = 0; i < 100; ++i)
            CHECK(transport.advanceBlock(kBlock, kSampleRate).segmentCount == 1);
        const auto block = transport.advanceBlock(kBlock, kSampleRate);
        CHECK(block.state.seconds == Approx(3.5));
        CHECK(block.state.wrapCount == 0);
    }
    SECTION("exactly at the end of the range")
    {
        transport.seekAndSetPlaying(2.0, true);
        const auto block = transport.advanceBlock(kBlock, kSampleRate);
        CHECK(block.segmentCount == 1);
        CHECK(block.endSeconds > 2.0);
    }
    SECTION("before the range")
    {
        transport.seekAndSetPlaying(0.0, true);
        const auto block = playTo(transport, 3.0);
        CHECK(block.segmentCount == 2);
        CHECK(block.segments[1].startSeconds == 1.0);
    }
}

TEST_CASE("StandaloneTransport: switching the loop off or on takes effect at the next block",
          "[sync][standalone][repeat]")
{
    StandaloneTransport transport;
    transport.setLoop(loopOf(0.0, 1.0));
    transport.seekAndSetPlaying(0.995, true);
    CHECK(transport.advanceBlock(kBlock, kSampleRate).segmentCount == 2);

    transport.seekAndSetPlaying(0.995, true);
    transport.setLoop(StandaloneLoop{});
    const auto off = transport.advanceBlock(kBlock, kSampleRate);
    CHECK(off.segmentCount == 1);
    CHECK(off.endSeconds == Approx(1.005));

    // A seek does not reset the wrap count.
    transport.setLoop(loopOf(0.0, 1.0));
    transport.seekAndSetPlaying(0.995, true);
    transport.advanceBlock(kBlock, kSampleRate);
    CHECK(transport.advanceBlock(kBlock, kSampleRate).state.wrapCount == 2);
}

TEST_CASE("StandaloneTransport: a loop waits for the seek it was tagged with", "[sync][standalone][repeat]")
{
    StandaloneTransport transport;
    transport.seekAndSetPlaying(0.995, true);
    const auto tag = transport.nextSeekGeneration();
    transport.setLoop(loopOf(0.0, 1.0, tag));
    // The seek with that generation has not been issued yet: the old position runs past the end of the new range.
    CHECK(transport.advanceBlock(kBlock, kSampleRate).segmentCount == 1);

    CHECK(transport.seek(0.995) == tag);
    CHECK(transport.advanceBlock(kBlock, kSampleRate).segmentCount == 2);
}

TEST_CASE("StandaloneTransport: unusable loops are ignored", "[sync][standalone][repeat]")
{
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    for (const auto& loop : {StandaloneLoop{false, 0.0, 1.0, 0}, loopOf(1.0, 1.0), loopOf(1.0, 0.5),
                             loopOf(0.9995, 1.0), loopOf(nan, 1.0), loopOf(0.0, nan), loopOf(0.0, inf),
                             loopOf(-1.0, 1.0), loopOf(0.0, kMaxStandaloneSeconds * 2.0)})
    {
        CHECK_FALSE(isUsableLoop(loop, kMaxStandaloneSeconds));
        StandaloneTransport transport;
        transport.setLoop(loop);
        transport.seekAndSetPlaying(0.995, true);
        const auto block = transport.advanceBlock(kBlock, kSampleRate);
        CHECK(block.segmentCount == 1);
        CHECK(block.endSeconds == Approx(1.005));
    }
    CHECK(isUsableLoop(loopOf(0.0, kMinLoopSeconds), kMaxStandaloneSeconds));
}

TEST_CASE("StandaloneTransport: a tiny range in a large block folds the rest and counts every wrap",
          "[sync][standalone][repeat][robustness]")
{
    StandaloneTransport transport;
    transport.setRate(2.0);
    transport.setLoop(loopOf(0.1, 0.1 + 0.002)); // 2 ms range: an 8192-sample block at 48 kHz covers 341 ms of score
    transport.seekAndSetPlaying(0.1, true);

    std::uint64_t lastWraps = 0;
    for (int i = 0; i < 50; ++i)
    {
        const auto block = transport.advanceBlock(8192, kSampleRate);
        CHECK(block.segmentCount == kMaxBlockSegments);
        CHECK(block.endSeconds >= 0.1);
        CHECK(block.endSeconds < 0.102);
        CHECK(block.state.wrapCount >= lastWraps);
        lastWraps = block.state.wrapCount;
    }
    // 50 blocks of 8192 samples at rate 2: 17.07 s of score in 2 ms passes. The fold may round one wrap either way.
    const double expected = 50.0 * 8192.0 / kSampleRate * 2.0 / 0.002;
    const auto reported = static_cast<double>(transport.advanceBlock(1, kSampleRate).state.wrapCount);
    CHECK(reported == Approx(expected).margin(2.0));
}

TEST_CASE("TransportSnapshot carries the wrap count", "[sync][standalone][repeat]")
{
    TransportSnapshot snapshot;
    TransportState state;
    state.hasSeconds = true;
    state.wrapCount = 123456789012ull;
    snapshot.write(state);
    const auto read = snapshot.read();
    REQUIRE(read.has_value());
    CHECK(read->wrapCount == 123456789012ull);
}

// ------------------------------------------------------------------------------------------------
// StandaloneMetronome at a wrap
// ------------------------------------------------------------------------------------------------

namespace
{

struct ClickRun
{
    std::shared_ptr<std::vector<ClickPoint>> clicks = std::make_shared<std::vector<ClickPoint>>();
    StandaloneMetronome metronome;
    std::vector<std::vector<float>> channels{std::vector<float>(kBlock, 0.0f)};
    std::vector<float*> pointers{channels[0].data()};

    explicit ClickRun(std::initializer_list<double> seconds)
    {
        bool first = true;
        for (const double t : seconds)
        {
            clicks->push_back(ClickPoint{t * 2.0, t, first});
            first = false;
        }
        metronome.setSchedule(ClickSource{clicks, clicks->data(), clicks->size()}, false, 120.0, 0);
        metronome.setSettings(MetronomeSettings{true, 1.0});
    }

    void process(const StandaloneBlock& block)
    {
        std::fill(channels[0].begin(), channels[0].end(), 0.0f);
        metronome.process(MetronomeBlock::fromTransport(block), pointers.data(), 1, kBlock, kSampleRate);
    }

    std::size_t firstSound() const
    {
        for (std::size_t i = 0; i < channels[0].size(); ++i)
            if (channels[0][i] != 0.0f)
                return i;
        return channels[0].size();
    }
};

} // namespace

TEST_CASE("StandaloneMetronome: the click at the start of the range sounds in the sample of the wrap",
          "[metronome][repeat]")
{
    ClickRun run({1.0, 1.5, 2.0}); // 2.0 is the first beat of the bar after the range
    StandaloneTransport transport;
    transport.setLoop(loopOf(1.0, 2.0));
    transport.seekAndSetPlaying(1.995, true);
    const auto block = transport.advanceBlock(kBlock, kSampleRate);
    REQUIRE(block.segmentCount == 2);

    const auto before = run.metronome.startedClickCount();
    run.process(block);
    CHECK(run.metronome.startedClickCount() == before + 1); // the click at 1.0, not the one at 2.0
    CHECK(run.firstSound() == 241); // the click starts at sample 240 with sin(0) = 0, as in the other metronome tests
}

TEST_CASE("StandaloneMetronome: every pass of the range clicks every beat once", "[metronome][repeat]")
{
    // A 2-bar range of 4/4 at 120 BPM: 8 clicks per pass of 4 s, and one click outside the range (at 4.0).
    ClickRun run({0.0, 0.5, 1.0, 1.5, 2.0, 2.5, 3.0, 3.5, 4.0});
    StandaloneTransport transport;
    transport.setRate(1.13);
    transport.setLoop(loopOf(0.0, 4.0));
    transport.setPlaying(true);

    const auto start = run.metronome.startedClickCount();
    std::uint64_t wraps = 0;
    for (int i = 0; i < 6000; ++i) // 60 s of audio: about 16.9 passes
    {
        const auto block = transport.advanceBlock(kBlock, kSampleRate);
        wraps += static_cast<std::uint64_t>(block.segmentCount - 1);
        run.process(block);
    }
    const double played = 6000 * kBlockSeconds * 1.13;
    const double inLastPass = played - 4.0 * static_cast<double>(wraps);
    const auto clicksInLastPass = static_cast<std::uint64_t>(std::floor(inLastPass / 0.5)) + 1;
    CHECK(run.metronome.startedClickCount() - start == wraps * 8 + clicksInLastPass);
}

// ------------------------------------------------------------------------------------------------
// Message thread helpers
// ------------------------------------------------------------------------------------------------

TEST_CASE("foldIntoLoop folds an estimate past the end back to the start", "[sync][standalone][repeat]")
{
    const auto loop = loopOf(2.0, 6.0);
    CHECK(foldIntoLoop(5.9, 5.8, loop) == 5.9);
    CHECK(foldIntoLoop(6.0, 5.8, loop) == Approx(2.0));
    CHECK(foldIntoLoop(6.15, 5.95, loop) == Approx(2.15));
    // The transport reported a position outside the range: no wrap, no fold.
    CHECK(foldIntoLoop(7.0, 6.9, loop) == 7.0);
    CHECK(foldIntoLoop(6.1, 6.0, loop) == 6.1);
    // Before the range: the estimate runs into the range, then folds.
    CHECK(foldIntoLoop(1.9, 1.8, loop) == 1.9);
    // No loop.
    CHECK(foldIntoLoop(6.1, 5.9, StandaloneLoop{}) == 6.1);
    // The result stays inside the range.
    CHECK(foldIntoLoop(1.0e6, 5.9, loop) < 6.0);
}

TEST_CASE("compensatedLoopSeconds draws the end of the range while its sound is on the way",
          "[sync][standalone][repeat]")
{
    const auto loop = loopOf(2.0, 6.0);
    // 100 ms latency at rate 1: 50 ms after the wrap the speakers still play the range's last 50 ms.
    CHECK(compensatedLoopSeconds(2.05, 0.1, 1.0, loop, kMaxStandaloneSeconds) == Approx(5.95));
    // At rate 2 the latency is 200 ms of score.
    CHECK(compensatedLoopSeconds(2.05, 0.1, 2.0, loop, kMaxStandaloneSeconds) == Approx(5.85));
    // Well inside the range: the plain shift.
    CHECK(compensatedLoopSeconds(3.0, 0.1, 1.0, loop, kMaxStandaloneSeconds) == Approx(2.9));
    // No floor at the place where the playing started (unlike compensatedSeconds).
    CHECK(compensatedLoopSeconds(2.1, 0.1, 1.0, loop, kMaxStandaloneSeconds) == Approx(2.0));
    // A latency longer than the range never goes before its start.
    CHECK(compensatedLoopSeconds(2.05, 0.9, 1.0, loopOf(2.0, 2.5), kMaxStandaloneSeconds) == Approx(2.0));
    // Outside the range or without a loop: the plain shift, never below 0.
    CHECK(compensatedLoopSeconds(7.0, 0.1, 1.0, loop, kMaxStandaloneSeconds) == Approx(6.9));
    CHECK(compensatedLoopSeconds(0.05, 0.1, 1.0, StandaloneLoop{}, kMaxStandaloneSeconds) == 0.0);
    // Bad latency and rate values are sanitised.
    CHECK(compensatedLoopSeconds(3.0, std::numeric_limits<double>::quiet_NaN(), 1.0, loop, kMaxStandaloneSeconds) ==
          3.0);
    CHECK(compensatedLoopSeconds(3.0, 0.1, -1.0, loop, kMaxStandaloneSeconds) == Approx(2.9));
    CHECK(std::isnan(compensatedLoopSeconds(std::numeric_limits<double>::quiet_NaN(), 0.1, 1.0, loop,
                                            kMaxStandaloneSeconds)));
}

// ------------------------------------------------------------------------------------------------
// The repeat range in PPQ
// ------------------------------------------------------------------------------------------------

TEST_CASE("wholeSongRepeatRange covers the timeline from 0 to its end", "[sync][standalone][repeat]")
{
    const auto score = barsOf(5);
    const PlaybackTimeline timeline(score, identityExpansion(score).bars);
    const auto range = wholeSongRepeatRange(timeline);
    REQUIRE(range.has_value());
    CHECK(range->startPpq == 0.0);
    CHECK(range->endPpq == 20.0);

    CHECK_FALSE(wholeSongRepeatRange(PlaybackTimeline{}).has_value());
}

TEST_CASE("wholeSongRepeatRange starts at 0 with a pickup (the missing beats included)", "[sync][standalone][repeat]")
{
    auto score = barsOf(3);
    score.masterBars[0].anacrusis = true; // a pickup of one beat: the timeline puts its 3 missing beats before it
    score.masterBars[0].pickupDuration = Rational(1, 4);
    const PlaybackTimeline timeline(score, identityExpansion(score).bars);
    REQUIRE(timeline.leadInPpq() == 3.0);
    const auto range = wholeSongRepeatRange(timeline);
    REQUIRE(range.has_value());
    CHECK(range->startPpq == 0.0);
    CHECK(range->endPpq == timeline.totalLengthPpq());
}

TEST_CASE("repeatRangeWithinLimit: decided by position", "[sync][standalone][repeat][license]")
{
    const RepeatRangePpq range{4.0, 20.0};
    CHECK(repeatRangeWithinLimit(range, std::nullopt) == range);
    CHECK(repeatRangeWithinLimit(range, 128.0) == range);
    CHECK(repeatRangeWithinLimit(range, 20.0) == range); // ends exactly at the limit
    CHECK_FALSE(repeatRangeWithinLimit(range, 19.999).has_value());
    CHECK_FALSE(repeatRangeWithinLimit(range, std::numeric_limits<double>::quiet_NaN()).has_value());
}

TEST_CASE("loopForRange converts the range with the tempo map", "[sync][standalone][repeat]")
{
    const auto map = TempoMap::constant(90.0);
    const auto loop = loopForRange(RepeatRangePpq{3.0, 9.0}, map, 7);
    CHECK(loop.enabled);
    CHECK(loop.startSeconds == Approx(2.0));
    CHECK(loop.endSeconds == Approx(6.0));
    CHECK(loop.validFromSeekGeneration == 7);

    const auto none = loopForRange(std::nullopt, map, 3);
    CHECK_FALSE(none.enabled);
    CHECK(none.validFromSeekGeneration == 3);
    CHECK_FALSE(loopForRange(RepeatRangePpq{5.0, 5.0}, map, 0).enabled);
    CHECK_FALSE(loopForRange(RepeatRangePpq{std::numeric_limits<double>::quiet_NaN(), 5.0}, map, 0).enabled);
}

TEST_CASE("repeatPlayStartPpq: playing starts in the range of bars", "[sync][standalone][repeat]")
{
    const RepeatRangePpq range{16.0, 40.0}; // bars 5-10 of a 4/4 score
    constexpr double tolerance = 1.0e-6;
    // Before the range, after it, at its end, past the end of the score: the start of the range.
    CHECK(repeatPlayStartPpq(range, 0.0, tolerance) == 16.0);
    CHECK(repeatPlayStartPpq(range, 15.5, tolerance) == 16.0);
    CHECK(repeatPlayStartPpq(range, 40.0, tolerance) == 16.0);
    CHECK(repeatPlayStartPpq(range, 52.0, tolerance) == 16.0);
    CHECK(repeatPlayStartPpq(range, 1.0e9, tolerance) == 16.0);
    // Inside it: where it is (a position a rounding error below the start counts as inside).
    CHECK(repeatPlayStartPpq(range, 16.0, tolerance) == 16.0);
    CHECK(repeatPlayStartPpq(range, 15.9999999, tolerance) == 15.9999999);
    CHECK(repeatPlayStartPpq(range, 27.25, tolerance) == 27.25);
    CHECK(repeatPlayStartPpq(range, 39.9999999, tolerance) == 16.0); // at the end within the tolerance
    // Unusable input.
    CHECK(repeatPlayStartPpq(range, std::numeric_limits<double>::quiet_NaN(), tolerance) == 16.0);
    CHECK(repeatPlayStartPpq(RepeatRangePpq{8.0, 8.0}, 7.0, tolerance) == 8.0); // an empty range: its start
    // A tolerance that is not usable counts as none.
    CHECK(repeatPlayStartPpq(range, 15.9999999, std::numeric_limits<double>::quiet_NaN()) == 16.0);
    CHECK(repeatPlayStartPpq(range, 15.9999999, -1.0) == 16.0);
}
