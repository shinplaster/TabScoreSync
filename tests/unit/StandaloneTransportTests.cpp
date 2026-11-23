// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/sync/CursorEstimator.h"
#include "core/sync/StandaloneTransport.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <limits>
#include <thread>

using namespace tss::core;
using Catch::Approx;

namespace tss::core
{

/** Reaches into the SeqLock of a StandaloneTransport to simulate a writer that is stuck in the middle of a write. */
struct StandaloneTransportTestAccess
{
    static std::atomic<std::uint64_t>& sequence(StandaloneTransport& t)
    {
        return t.sequence;
    }
    static std::atomic<std::uint64_t>& playingFlag(StandaloneTransport& t)
    {
        return t.playingFlag;
    }
    static std::atomic<std::uint64_t>& generation(StandaloneTransport& t)
    {
        return t.generation;
    }
};

} // namespace tss::core

namespace
{

constexpr double kSampleRate = 48000.0;
constexpr int kBlock = 480; // 10 ms

void runBlocks(StandaloneTransport& transport, int count)
{
    for (int i = 0; i < count; ++i)
        transport.advance(kBlock, kSampleRate);
}

} // namespace

TEST_CASE("StandaloneTransport starts stopped at 0", "[sync][standalone]")
{
    StandaloneTransport transport;
    const auto state = transport.advance(kBlock, kSampleRate);
    CHECK(state.hasPosition);
    CHECK(state.hasSeconds);
    CHECK(state.seconds == 0.0);
    CHECK(state.rate == 1.0);
    CHECK_FALSE(state.isPlaying);
    CHECK(state.seekGeneration == 0);

    runBlocks(transport, 10);
    CHECK(transport.advance(kBlock, kSampleRate).seconds == 0.0);
}

TEST_CASE("StandaloneTransport advances by the audio time while playing", "[sync][standalone]")
{
    StandaloneTransport transport;
    transport.setPlaying(true);

    // The state reports the position at the START of the block.
    const auto first = transport.advance(kBlock, kSampleRate);
    CHECK(first.isPlaying);
    CHECK(first.seconds == 0.0);
    runBlocks(transport, 99);
    const auto next = transport.advance(kBlock, kSampleRate);
    CHECK(next.seconds == Approx(1.0).epsilon(1e-9));

    transport.setPlaying(false);
    const auto paused = transport.advance(kBlock, kSampleRate);
    CHECK_FALSE(paused.isPlaying);
    const double frozen = paused.seconds;
    runBlocks(transport, 5);
    CHECK(transport.advance(kBlock, kSampleRate).seconds == frozen);
}

TEST_CASE("StandaloneTransport applies the rate while advancing", "[sync][standalone]")
{
    StandaloneTransport transport;
    transport.setRate(0.5);
    transport.setPlaying(true);
    runBlocks(transport, 100); // 1 s of audio at half speed
    auto state = transport.advance(kBlock, kSampleRate);
    CHECK(state.rate == 0.5);
    CHECK(state.seconds == Approx(0.5).epsilon(1e-9));

    // A change of the rate keeps the position and only changes the speed from there on.
    transport.setRate(2.0);
    state = transport.advance(kBlock, kSampleRate);
    CHECK(state.seconds == Approx(0.505).epsilon(1e-9));
    runBlocks(transport, 99);
    CHECK(transport.advance(kBlock, kSampleRate).seconds == Approx(2.505).epsilon(1e-9));
}

TEST_CASE("StandaloneTransport forces the rate into range", "[sync][standalone]")
{
    StandaloneTransport transport;
    transport.setRate(50.0);
    CHECK(transport.advance(kBlock, kSampleRate).rate == kMaxPlaybackRate);
    transport.setRate(0.0);
    CHECK(transport.advance(kBlock, kSampleRate).rate == kMinPlaybackRate);
    transport.setRate(std::numeric_limits<double>::quiet_NaN());
    CHECK(transport.advance(kBlock, kSampleRate).rate == 1.0);
}

TEST_CASE("StandaloneTransport seeks and reports the generation", "[sync][standalone]")
{
    StandaloneTransport transport;
    transport.setPlaying(true);
    runBlocks(transport, 10);

    const auto generation = transport.seek(42.5);
    CHECK(generation == 1);
    auto state = transport.advance(kBlock, kSampleRate);
    CHECK(state.seekGeneration == 1);
    CHECK(state.seconds == 42.5);
    CHECK(state.isPlaying); // a seek does not change the play state
    state = transport.advance(kBlock, kSampleRate);
    CHECK(state.seconds == Approx(42.51).epsilon(1e-9));
    CHECK(state.seekGeneration == 1);

    // Seeking while paused stays paused.
    transport.setPlaying(false);
    transport.seek(7.0);
    state = transport.advance(kBlock, kSampleRate);
    CHECK(state.seconds == 7.0);
    CHECK_FALSE(state.isPlaying);
    CHECK(transport.advance(kBlock, kSampleRate).seconds == 7.0);

    // Seeking to the same place again is a new seek.
    CHECK(transport.seek(7.0) == 3);
    CHECK(transport.advance(kBlock, kSampleRate).seekGeneration == 3);
}

TEST_CASE("StandaloneTransport: only the last of several seeks matters, none is lost", "[sync][standalone]")
{
    StandaloneTransport transport;
    transport.seek(1.0);
    transport.seek(2.0);
    transport.seek(3.0);
    const auto state = transport.advance(kBlock, kSampleRate);
    CHECK(state.seconds == 3.0);
    CHECK(state.seekGeneration == 3);
}

TEST_CASE("StandaloneTransport applies a seek and a play state change together", "[sync][standalone]")
{
    StandaloneTransport transport;
    transport.setPlaying(true);
    runBlocks(transport, 3);

    transport.seekAndSetPlaying(10.0, false);
    auto state = transport.advance(kBlock, kSampleRate);
    CHECK(state.seconds == 10.0);
    CHECK_FALSE(state.isPlaying);

    transport.seekAndSetPlaying(20.0, true);
    state = transport.advance(kBlock, kSampleRate);
    CHECK(state.seconds == 20.0);
    CHECK(state.isPlaying);
    CHECK(transport.command().seekGeneration == 2);
    CHECK(transport.command().playing);
}

TEST_CASE("StandaloneTransport forces seeks into range", "[sync][standalone]")
{
    StandaloneTransport transport;
    transport.seek(-5.0);
    CHECK(transport.advance(kBlock, kSampleRate).seconds == 0.0);
    transport.seek(std::numeric_limits<double>::quiet_NaN());
    CHECK(transport.advance(kBlock, kSampleRate).seconds == 0.0);
    transport.seek(std::numeric_limits<double>::infinity());
    CHECK(transport.advance(kBlock, kSampleRate).seconds == kMaxStandaloneSeconds);
    transport.seek(1.0e300);
    CHECK(transport.advance(kBlock, kSampleRate).seconds == kMaxStandaloneSeconds);
}

TEST_CASE("StandaloneTransport ignores blocks that cannot be timed", "[sync][standalone]")
{
    StandaloneTransport transport;
    transport.setPlaying(true);
    transport.advance(0, kSampleRate);
    transport.advance(-5, kSampleRate);
    transport.advance(kBlock, 0.0);
    transport.advance(kBlock, -44100.0);
    transport.advance(kBlock, std::numeric_limits<double>::quiet_NaN());
    transport.advance(kBlock, std::numeric_limits<double>::infinity());
    CHECK(transport.advance(kBlock, kSampleRate).seconds == 0.0);
}

TEST_CASE("StandaloneTransport never runs past the limit", "[sync][standalone]")
{
    StandaloneTransport transport;
    transport.seek(kMaxStandaloneSeconds - 0.001);
    transport.setPlaying(true);
    runBlocks(transport, 10);
    CHECK(transport.advance(kBlock, kSampleRate).seconds == kMaxStandaloneSeconds);
}

TEST_CASE("secondsEstimatorInput lets CursorEstimator smooth standalone seconds", "[sync][standalone][cursor]")
{
    constexpr std::int64_t kMs = 1'000'000;
    TransportState state;
    state.hasPosition = true;
    state.hasSeconds = true;
    state.seconds = 10.0;
    state.rate = 0.5;
    state.isPlaying = true;
    state.wallTimeNs = 100 * kMs;
    state.blockCounter = 1;

    CursorEstimator estimator;
    // 10 ms after the block at half speed: 5 ms of score time.
    CHECK(estimator.update(secondsEstimatorInput(state), 110 * kMs) == Approx(10.005));
    // The extrapolation is limited to 200 ms of audio time.
    estimator.reset();
    CHECK(estimator.update(secondsEstimatorInput(state), 600 * kMs) == Approx(10.0 + 0.2 * 0.5));
    // A stale snapshot counts as stopped.
    estimator.reset();
    CHECK(estimator.update(secondsEstimatorInput(state), 100 * kMs + 2'000 * kMs) == 10.0);

    // Stopped: exactly the reported seconds.
    state.isPlaying = false;
    estimator.reset();
    CHECK(estimator.update(secondsEstimatorInput(state), 150 * kMs) == 10.0);

    // A state of a host transport is not usable.
    TransportState host;
    host.hasPosition = true;
    CHECK_FALSE(secondsEstimatorInput(host).hasPosition);
}

TEST_CASE("StandaloneTransport keeps the last command while the writer is mid-write", "[sync][standalone]")
{
    StandaloneTransport transport;
    transport.seekAndSetPlaying(5.0, true);
    transport.setRate(0.5);
    auto state = transport.advance(kBlock, kSampleRate);
    REQUIRE(state.isPlaying);
    REQUIRE(state.seekGeneration == 1);
    REQUIRE(state.rate == 0.5);

    // The writer is in the middle of publishing "pause, seek generation 99": the counter is odd and the fields
    // are half written. The audio thread must give up after kMaxReadAttempts attempts and go on with what it had.
    auto& sequence = StandaloneTransportTestAccess::sequence(transport);
    REQUIRE((sequence.load() & 1u) == 0);
    sequence.fetch_add(1);
    StandaloneTransportTestAccess::playingFlag(transport).store(0);
    StandaloneTransportTestAccess::generation(transport).store(99);

    double previous = state.seconds;
    for (int i = 0; i < 5; ++i)
    {
        state = transport.advance(kBlock, kSampleRate);
        CHECK(state.isPlaying);
        CHECK(state.seekGeneration == 1);
        CHECK(state.rate == 0.5);
        CHECK(state.seconds > previous); // keeps playing on from where it was: no seek, no pause
        previous = state.seconds;
    }

    // The write completes: the new command is picked up.
    sequence.fetch_add(1);
    state = transport.advance(kBlock, kSampleRate);
    CHECK_FALSE(state.isPlaying);
    CHECK(state.seekGeneration == 99);
}

TEST_CASE("StandaloneTransport commands never tear under contention", "[sync][standalone][threads]")
{
    StandaloneTransport transport;
    std::atomic<bool> stop{false};
    std::atomic<std::uint64_t> torn{0};
    std::atomic<std::uint64_t> maxGeneration{0};

    // The "audio thread": every state must be consistent. Each seek goes to generation * 10 seconds while
    // paused at rate 1, so a mix of two commands would show.
    std::thread audio(
        [&]
        {
            std::uint64_t last = 0;
            while (!stop.load())
            {
                const auto state = transport.advance(kBlock, kSampleRate);
                if (state.seekGeneration < last)
                    torn.fetch_add(1);
                last = state.seekGeneration;
                if (state.seekGeneration > 0 && (state.isPlaying || state.rate != 1.0 ||
                                                 state.seconds != static_cast<double>(state.seekGeneration) * 10.0))
                    torn.fetch_add(1);
                maxGeneration.store(last);
            }
        });

    for (int i = 1; i <= 200000; ++i)
        transport.seekAndSetPlaying(static_cast<double>(i) * 10.0, false);
    stop.store(true);
    audio.join();

    CHECK(torn.load() == 0);
    // The last seek is picked up by the next block.
    CHECK(transport.advance(kBlock, kSampleRate).seekGeneration == 200000);
}

TEST_CASE("StandaloneTransport::advanceBlock reports the range of the block", "[sync][standalone][metronome]")
{
    StandaloneTransport transport;

    // Stopped: the block is empty.
    auto block = transport.advanceBlock(kBlock, kSampleRate);
    CHECK_FALSE(block.state.isPlaying);
    CHECK(block.endSeconds == block.state.seconds);

    // Playing: [seconds, endSeconds) is what the block covers, and the next block starts at the very same double.
    transport.setPlaying(true);
    transport.setRate(0.75);
    double previousEnd = 0.0;
    for (int i = 0; i < 1000; ++i)
    {
        block = transport.advanceBlock(kBlock, kSampleRate);
        CHECK(block.state.seconds == previousEnd);
        CHECK(block.endSeconds == Approx(block.state.seconds + kBlock / kSampleRate * 0.75));
        CHECK(block.state.rate == 0.75);
        previousEnd = block.endSeconds;
    }
    CHECK(transport.advance(kBlock, kSampleRate).seconds == previousEnd);

    // A seek starts the next block somewhere else.
    transport.seek(42.0);
    block = transport.advanceBlock(kBlock, kSampleRate);
    CHECK(block.state.seconds == 42.0);
    CHECK(block.state.seekGeneration == 1);

    // The block that ends at the clamp stays there.
    transport.seek(kMaxStandaloneSeconds);
    block = transport.advanceBlock(kBlock, kSampleRate);
    CHECK(block.endSeconds == kMaxStandaloneSeconds);
}

TEST_CASE("StandaloneTransport::nextSeekGeneration tells the number the next seek will get",
          "[sync][standalone][metronome]")
{
    StandaloneTransport transport;
    CHECK(transport.nextSeekGeneration() == 1);
    CHECK(transport.nextSeekGeneration() == 1); // asking does not use it up
    CHECK(transport.seek(1.0) == 1);
    CHECK(transport.nextSeekGeneration() == 2);
    transport.setPlaying(true); // not a seek
    CHECK(transport.nextSeekGeneration() == 2);
    CHECK(transport.seekAndSetPlaying(2.0, false) == 2);
    CHECK(transport.nextSeekGeneration() == 3);
}
