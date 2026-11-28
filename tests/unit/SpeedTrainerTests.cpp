// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// The speed trainer of the standalone app (design 3.4): the speeds of the passes, and the change of the transport at
// a wrap (a new rate in the sample of the wrap, or the stop after the last pass).

#include "core/sync/SpeedTrainer.h"
#include "core/sync/StandaloneTransport.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <vector>

using namespace tss::core;
using Catch::Approx;

namespace
{

constexpr double kSampleRate = 48000.0;
constexpr int kBlock = 480; // 10 ms

PracticeSettings trainerOf(int from, int to, int step, int every = 1, bool stop = false)
{
    PracticeSettings settings;
    settings.trainer = true;
    settings.trainerFrom = from;
    settings.trainerTo = to;
    settings.trainerStep = step;
    settings.trainerEvery = every;
    settings.trainerStopAtEnd = stop;
    return settings;
}

} // namespace

// ------------------------------------------------------------------------------------------------
// The speeds of the passes
// ------------------------------------------------------------------------------------------------

TEST_CASE("Speed trainer: the speed rises by the step and stops at To", "[practice][trainer]")
{
    // The example of the design: 60 -> 100 by 7.
    const auto settings = trainerOf(60, 100, 7);
    CHECK(trainerStepCount(settings) == 7);
    const std::vector<double> expected{0.60, 0.67, 0.74, 0.81, 0.88, 0.95, 1.00, 1.00, 1.00};
    for (int pass = 1; pass <= static_cast<int>(expected.size()); ++pass)
        CHECK(trainerRateOfPass(settings, pass) == Approx(expected[static_cast<std::size_t>(pass - 1)]));
    CHECK(trainerRateOfPass(settings, 0) == Approx(0.60)); // before pass 1 counts as pass 1
    CHECK(trainerStepOfPass(settings, 50) == 6);
}

TEST_CASE("Speed trainer: every n passes", "[practice][trainer]")
{
    const auto settings = trainerOf(50, 70, 10, 3);
    CHECK(trainerStepCount(settings) == 3);
    const std::vector<double> expected{0.5, 0.5, 0.5, 0.6, 0.6, 0.6, 0.7, 0.7, 0.7, 0.7};
    for (int pass = 1; pass <= static_cast<int>(expected.size()); ++pass)
        CHECK(trainerRateOfPass(settings, pass) == Approx(expected[static_cast<std::size_t>(pass - 1)]));
}

TEST_CASE("Speed trainer: Keep goes on, Stop ends after the first pass at To", "[practice][trainer]")
{
    CHECK_FALSE(trainerFinalPass(trainerOf(60, 100, 5)).has_value());
    CHECK(trainerFinalPass(trainerOf(60, 100, 5, 1, true)) == 9);  // 60 65 ... 100: the 9th pass is the first at 100
    CHECK(trainerFinalPass(trainerOf(60, 100, 7, 1, true)) == 7);
    CHECK(trainerFinalPass(trainerOf(50, 70, 10, 3, true)) == 7);  // 50 50 50 60 60 60 70
    CHECK(trainerFinalPass(trainerOf(80, 80, 5, 4, true)) == 1);   // one speed only
}

TEST_CASE("Speed trainer: Keep / Stop choose like a radio pair", "[practice][trainer]")
{
    // The clicks in the order the panel gets them: turning one button on first sends a click for the other one as it
    // is turned off, then one for the clicked button (now on). Only the last one chooses.
    struct Click
    {
        bool stop;
        bool on;
    };
    const auto endAfter = [](bool stopAtEnd, const std::vector<Click>& clicks)
    {
        for (const auto& click : clicks)
            if (const auto chosen = trainerStopAtEndOfClick(click.stop, click.on))
                stopAtEnd = *chosen;
        return stopAtEnd;
    };
    CHECK_FALSE(trainerStopAtEndOfClick(false, false).has_value()); // Keep turned off by Stop
    CHECK_FALSE(trainerStopAtEndOfClick(true, false).has_value());  // Stop turned off by Keep
    CHECK(endAfter(false, {{false, false}, {true, true}}));         // Keep -> Stop
    CHECK_FALSE(endAfter(true, {{true, false}, {false, true}}));    // Stop -> Keep
    CHECK_FALSE(endAfter(false, {{false, true}}));                  // Keep again: stays Keep
    CHECK(endAfter(true, {{true, true}}));                          // Stop again: stays Stop
    // Keep -> Stop -> Keep comes back to Keep.
    CHECK_FALSE(endAfter(false, {{false, false}, {true, true}, {true, false}, {false, true}}));
}

TEST_CASE("Speed trainer: the settings are forced into range", "[practice][trainer]")
{
    // From > To are swapped (no falling trainer), the step is 1..10, every 1..99, the speeds 10..200.
    const auto swapped = sanitizedPractice(trainerOf(120, 70, 5));
    CHECK(swapped.trainerFrom == 70);
    CHECK(swapped.trainerTo == 120);
    const auto wild = sanitizedPractice(trainerOf(1, 900, 0, 0));
    CHECK(wild.trainerFrom == kMinTrainerPercent);
    CHECK(wild.trainerTo == kMaxTrainerPercent);
    CHECK(wild.trainerStep == kMinTrainerStep);
    CHECK(wild.trainerEvery == kMinTrainerEvery);
    CHECK(sanitizedPractice(trainerOf(60, 100, 50, 500)).trainerStep == kMaxTrainerStep);
    CHECK(sanitizedPractice(trainerOf(60, 100, 50, 500)).trainerEvery == kMaxTrainerEvery);
    CHECK(trainerRateOfPass(trainerOf(1, 900, 0, 0), 1) == Approx(0.10));
}

// ------------------------------------------------------------------------------------------------
// The transport at a wrap
// ------------------------------------------------------------------------------------------------

TEST_CASE("StandaloneTransport: an armed wrap switches the rate in its sample", "[sync][standalone][trainer]")
{
    StandaloneTransport transport;
    transport.setRate(0.5);
    transport.setLoop(StandaloneLoop{true, 1.0, 2.0, 0});
    transport.seekAndSetPlaying(1.9975, true); // 2.5 ms of score at 0.5 = 5 ms of audio before the end
    transport.setAtWrap(0, 0.8, false);

    auto block = transport.advanceBlock(kBlock, kSampleRate);
    REQUIRE(block.segmentCount == 2);
    CHECK(block.segments[1].startSample == Approx(240.0));
    // The other 240 samples run at 0.8: 4 ms of score.
    CHECK(block.segments[1].endSeconds == Approx(1.004));

    // The rate holds although the message thread has not set it yet...
    block = transport.advanceBlock(kBlock, kSampleRate);
    CHECK(block.state.rate == Approx(0.8));
    CHECK(block.endSeconds - block.state.seconds == Approx(0.008));
    // ...and the wrap is not armed again.
    CHECK(block.state.wrapCount == 1);

    // The message thread takes over (the same speed): nothing changes. Another speed applies at once.
    transport.setRate(0.8);
    CHECK(transport.advanceBlock(kBlock, kSampleRate).state.rate == Approx(0.8));
    transport.setRate(1.2);
    CHECK(transport.advanceBlock(kBlock, kSampleRate).state.rate == Approx(1.2));
}

TEST_CASE("StandaloneTransport: a change armed for another wrap waits for it", "[sync][standalone][trainer]")
{
    StandaloneTransport transport;
    transport.setLoop(StandaloneLoop{true, 0.0, 0.1, 0});
    transport.setPlaying(true);
    transport.setAtWrap(2, 1.5, false); // the third wrap (wrap count 2 while the pass plays)

    std::vector<double> ratesAtWraps;
    std::uint64_t lastWraps = 0;
    for (int i = 0; i < 40; ++i)
    {
        const auto block = transport.advanceBlock(kBlock, kSampleRate);
        if (block.state.wrapCount != lastWraps)
        {
            ratesAtWraps.push_back(block.state.rate);
            lastWraps = block.state.wrapCount;
        }
    }
    REQUIRE(ratesAtWraps.size() >= 4);
    CHECK(ratesAtWraps[0] == Approx(1.0));
    CHECK(ratesAtWraps[1] == Approx(1.0));
    CHECK(ratesAtWraps[2] == Approx(1.5));
    CHECK(ratesAtWraps[3] == Approx(1.5));
}

TEST_CASE("StandaloneTransport: a stop armed at a wrap holds the play head at the start of the range",
          "[sync][standalone][trainer]")
{
    StandaloneTransport transport;
    transport.setLoop(StandaloneLoop{true, 1.0, 2.0, 0});
    transport.seekAndSetPlaying(1.995, true);
    transport.setAtWrap(0, 0.0, true);

    auto block = transport.advanceBlock(kBlock, kSampleRate);
    CHECK(block.segments[0].endSeconds == 2.0);
    CHECK(block.endSeconds == 1.0);

    for (int i = 0; i < 10; ++i)
    {
        block = transport.advanceBlock(kBlock, kSampleRate);
        CHECK_FALSE(block.state.isPlaying); // held, although the command still says "playing"
        CHECK(block.endSeconds == 1.0);
    }
    CHECK(transport.command().playing);

    // The message thread stops, then plays again: from the start of the range.
    transport.setPlaying(false);
    transport.advanceBlock(kBlock, kSampleRate);
    transport.clearAtWrap();
    transport.setPlaying(true);
    block = transport.advanceBlock(kBlock, kSampleRate);
    CHECK(block.state.isPlaying);
    CHECK(block.state.seconds == 1.0);
    CHECK(block.endSeconds > 1.0);
}

TEST_CASE("StandaloneTransport: a seek or a new count-in ends a held stop", "[sync][standalone][trainer][countin]")
{
    StandaloneTransport transport;
    transport.setLoop(StandaloneLoop{true, 1.0, 2.0, 0});
    transport.seekAndSetPlaying(1.995, true);
    transport.setAtWrap(0, 0.0, true);
    transport.advanceBlock(kBlock, kSampleRate);
    REQUIRE_FALSE(transport.advanceBlock(kBlock, kSampleRate).state.isPlaying);
    transport.clearAtWrap();

    SECTION("seek")
    {
        transport.seek(1.5);
        CHECK(transport.advanceBlock(kBlock, kSampleRate).state.isPlaying);
    }
    SECTION("count-in")
    {
        transport.startWithCountIn(1.0, CountIn{2, 2, 0.5});
        const auto block = transport.advanceBlock(kBlock, kSampleRate);
        CHECK(block.state.isPlaying);
        CHECK(block.state.countingIn);
    }
}

TEST_CASE("StandaloneTransport: a count-in before the pass runs at the new speed", "[sync][standalone][trainer][countin]")
{
    StandaloneTransport transport;
    StandaloneLoop loop{true, 1.0, 2.0, 0};
    loop.passCountIn = CountIn{4, 4, 0.01}; // 10 ms of score per beat
    transport.setLoop(loop);
    transport.seekAndSetPlaying(1.995, true);
    transport.setAtWrap(0, 2.0, false);

    const auto block = transport.advanceBlock(kBlock, kSampleRate);
    REQUIRE(block.segmentCount == 2);
    REQUIRE(block.segments[1].countIn);
    // At rate 2 a beat of 10 ms of score is 5 ms of audio: 240 samples.
    CHECK(block.segments[1].samplesPerBeat == Approx(240.0));
}

TEST_CASE("StandaloneTransport: the segments carry the rate a wrap switched to", "[sync][standalone][trainer]")
{
    StandaloneTransport transport;
    transport.setRate(0.5);
    transport.setLoop(StandaloneLoop{true, 1.0, 2.0, 0});
    transport.seekAndSetPlaying(1.9975, true);
    transport.setAtWrap(0, 2.0, false);
    const auto block = transport.advanceBlock(kBlock, kSampleRate);
    REQUIRE(block.segmentCount == 2);
    CHECK(block.segments[0].rate == Approx(0.5));
    CHECK(block.segments[1].rate == Approx(2.0));
    CHECK(block.state.rate == Approx(0.5)); // the state is the start of the block
}

TEST_CASE("StandaloneTransport: disarming lets go of a stop at a wrap", "[sync][standalone][trainer]")
{
    StandaloneTransport transport;
    transport.setLoop(StandaloneLoop{true, 1.0, 2.0, 0});
    transport.seekAndSetPlaying(1.995, true);
    transport.setAtWrap(0, 0.0, true);
    transport.advanceBlock(kBlock, kSampleRate);
    REQUIRE_FALSE(transport.advanceBlock(kBlock, kSampleRate).state.isPlaying);
    // The trainer is switched off just as it stopped: playing goes on from the start of the range.
    transport.clearAtWrap();
    const auto block = transport.advanceBlock(kBlock, kSampleRate);
    CHECK(block.state.isPlaying);
    CHECK(block.state.seconds == 1.0);
    CHECK(block.endSeconds > 1.0);
}
