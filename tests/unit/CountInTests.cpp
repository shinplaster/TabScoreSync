// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// The count-in of the standalone app (design 3.3): the pre-roll of StandaloneTransport, the clicks of the metronome in
// it, and the plan of the message thread (bar head, time signature, tempo, pickup).

#include "TestSupport.h"

#include "core/sync/CountInPlan.h"
#include "core/sync/RepeatRange.h"
#include "core/sync/StandaloneMetronome.h"
#include "core/sync/StandaloneTransport.h"
#include "core/sync/TransportSnapshot.h"
#include "core/timeline/RepeatExpander.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <memory>
#include <vector>

using namespace tss::test;
using Catch::Approx;

namespace
{

constexpr double kSampleRate = 48000.0;
constexpr int kBlock = 480; // 10 ms

CountIn countInOf(int beats, int perBar = 4, double beatSeconds = 0.5)
{
    return CountIn{beats, perBar, beatSeconds};
}

/** The count-in segments of a block. */
std::vector<TransportSegment> countInSegments(const StandaloneBlock& block)
{
    std::vector<TransportSegment> found;
    for (int i = 0; i < block.segmentCount; ++i)
        if (block.segments[static_cast<std::size_t>(i)].countIn)
            found.push_back(block.segments[static_cast<std::size_t>(i)]);
    return found;
}

ScoreModel barsOf(int count, int numerator = 4, int denominator = 4)
{
    ScoreModel score;
    for (int i = 0; i < count; ++i)
    {
        MasterBar bar;
        bar.timeSig.numerator = numerator;
        bar.timeSig.denominator = denominator;
        score.masterBars.push_back(bar);
    }
    return score;
}

} // namespace

// ------------------------------------------------------------------------------------------------
// StandaloneTransport
// ------------------------------------------------------------------------------------------------

TEST_CASE("StandaloneTransport: a count-in holds the play head, then playing starts in the right sample",
          "[sync][standalone][countin]")
{
    StandaloneTransport transport;
    // 4 beats of 0.005 s: 20 ms of count-in, i.e. two 10 ms blocks.
    transport.startWithCountIn(3.0, countInOf(4, 4, 0.005));

    auto block = transport.advanceBlock(kBlock, kSampleRate);
    CHECK(block.state.seconds == 3.0);
    CHECK(block.state.isPlaying);
    CHECK(block.state.countingIn);
    CHECK(block.state.countInBeat == 0.0);
    CHECK(block.state.countInBeats == 4);
    CHECK(block.state.countInSecondsPerBeat == Approx(0.005));
    REQUIRE(block.segmentCount == 1);
    CHECK(block.segments[0].countIn);
    CHECK(block.segments[0].countInStartBeat == 0.0);
    CHECK(block.segments[0].countInEndBeat == Approx(2.0));
    CHECK(block.segments[0].samplesPerBeat == Approx(240.0));
    CHECK(block.endSeconds == 3.0); // the play head waited

    // The second block finishes the count-in exactly at its end: no movement yet.
    block = transport.advanceBlock(kBlock, kSampleRate);
    CHECK(block.state.countingIn);
    CHECK(block.state.countInBeat == Approx(2.0));
    CHECK(block.endSeconds == 3.0);

    // Then playing.
    block = transport.advanceBlock(kBlock, kSampleRate);
    CHECK_FALSE(block.state.countingIn);
    CHECK(block.state.seconds == 3.0);
    CHECK(block.endSeconds == Approx(3.01));
}

TEST_CASE("StandaloneTransport: a count-in that ends inside a block is followed by a playing segment",
          "[sync][standalone][countin]")
{
    StandaloneTransport transport;
    transport.startWithCountIn(1.0, countInOf(3, 3, 0.002)); // 6 ms of count-in in a 10 ms block
    const auto block = transport.advanceBlock(kBlock, kSampleRate);
    REQUIRE(block.segmentCount == 2);
    CHECK(block.segments[0].countIn);
    CHECK(block.segments[0].countInEndBeat == 3.0);
    CHECK_FALSE(block.segments[1].countIn);
    CHECK(block.segments[1].startSeconds == 1.0);
    CHECK(block.segments[1].startSample == Approx(288.0));
    CHECK(block.segments[1].endSeconds == Approx(1.004));
    CHECK(block.endSeconds == block.segments[1].endSeconds);
}

TEST_CASE("StandaloneTransport: the rate stretches a count-in", "[sync][standalone][countin]")
{
    StandaloneTransport transport;
    transport.setRate(0.5);
    transport.startWithCountIn(0.0, countInOf(4, 4, 0.005)); // 5 ms of score per beat = 10 ms of audio at half speed
    const auto block = transport.advanceBlock(kBlock, kSampleRate);
    CHECK(block.state.countInSecondsPerBeat == Approx(0.01));
    REQUIRE(block.segmentCount == 1);
    CHECK(block.segments[0].countInEndBeat == Approx(1.0));
}

TEST_CASE("StandaloneTransport: stopping or seeking ends a count-in", "[sync][standalone][countin]")
{
    StandaloneTransport transport;
    transport.startWithCountIn(2.0, countInOf(8, 4, 0.5));
    CHECK(transport.advanceBlock(kBlock, kSampleRate).state.countingIn);

    SECTION("stop: Space during the count-in")
    {
        transport.setPlaying(false);
        const auto block = transport.advanceBlock(kBlock, kSampleRate);
        CHECK_FALSE(block.state.countingIn);
        CHECK(block.endSeconds == 2.0);
        // Playing again without a count-in request plays at once.
        transport.setPlaying(true);
        CHECK_FALSE(transport.advanceBlock(kBlock, kSampleRate).state.countingIn);
    }
    SECTION("a seek (a click on a bar) plays from there without a count-in")
    {
        transport.seek(5.0);
        const auto block = transport.advanceBlock(kBlock, kSampleRate);
        CHECK_FALSE(block.state.countingIn);
        CHECK(block.state.seconds == 5.0);
        CHECK(block.endSeconds > 5.0);
    }
}

TEST_CASE("StandaloneTransport: an unusable count-in plays at once", "[sync][standalone][countin]")
{
    for (const auto& countIn : {countInOf(0), countInOf(4, 0), countInOf(4, 4, 0.0), countInOf(4, 4, 1.0e6),
                                countInOf(kMaxCountInBeats + 1), countInOf(4, 4, std::nan(""))})
    {
        CHECK_FALSE(isUsableCountIn(countIn));
        StandaloneTransport transport;
        transport.startWithCountIn(1.0, countIn);
        const auto block = transport.advanceBlock(kBlock, kSampleRate);
        CHECK_FALSE(block.state.countingIn);
        CHECK(block.state.isPlaying);
        CHECK(block.endSeconds > 1.0);
    }
}

TEST_CASE("StandaloneTransport: a count-in before every pass runs at every wrap", "[sync][standalone][countin][repeat]")
{
    StandaloneTransport transport;
    StandaloneLoop loop{true, 1.0, 2.0, 0};
    loop.passCountIn = countInOf(2, 2, 0.0025); // 5 ms
    transport.setLoop(loop);
    transport.seekAndSetPlaying(1.995, true);

    // 5 ms of playing up to the end, then 5 ms of count-in at the start of the range.
    auto block = transport.advanceBlock(kBlock, kSampleRate);
    REQUIRE(block.segmentCount == 2);
    CHECK_FALSE(block.segments[0].countIn);
    CHECK(block.segments[0].endSeconds == 2.0);
    CHECK(block.segments[1].countIn);
    CHECK(block.segments[1].startSeconds == 1.0);
    CHECK(block.segments[1].startSample == Approx(240.0));
    CHECK(block.segments[1].countInEndBeat == 2.0);
    CHECK(block.endSeconds == 1.0);

    // The next block plays from the start of the range.
    block = transport.advanceBlock(kBlock, kSampleRate);
    CHECK_FALSE(block.state.countingIn);
    CHECK(block.state.wrapCount == 1);
    CHECK(block.endSeconds == Approx(1.01));
}

TEST_CASE("StandaloneTransport: blocks share their boundaries through count-ins and wraps",
          "[sync][standalone][countin][repeat]")
{
    StandaloneTransport transport;
    transport.setRate(1.3);
    StandaloneLoop loop{true, 0.5, 1.7, 0};
    loop.passCountIn = countInOf(3, 3, 0.11);
    transport.setLoop(loop);
    transport.startWithCountIn(0.5, countInOf(4, 4, 0.11));

    double previousEnd = 0.5;
    double previousBeat = 0.0;
    bool previousCounting = false;
    for (int i = 0; i < 6000; ++i)
    {
        const auto block = transport.advanceBlock(kBlock, kSampleRate);
        CHECK(block.state.seconds == previousEnd);
        double sample = -1.0;
        for (int s = 0; s < block.segmentCount; ++s)
        {
            const auto& segment = block.segments[static_cast<std::size_t>(s)];
            CHECK(segment.startSample >= sample); // in order
            sample = segment.startSample;
            if (segment.countIn)
            {
                CHECK(segment.startSeconds == segment.endSeconds);
                CHECK(segment.countInEndBeat >= segment.countInStartBeat);
            }
            else if (i > 10)
            {
                CHECK(segment.startSeconds >= 0.5);
                CHECK(segment.endSeconds <= 1.7);
            }
        }
        // A count-in that goes on into the next block starts where it stopped.
        if (previousCounting && block.state.countingIn)
            CHECK(block.state.countInBeat == previousBeat);
        previousCounting = block.segments[static_cast<std::size_t>(block.segmentCount - 1)].countIn &&
                           block.segments[static_cast<std::size_t>(block.segmentCount - 1)].countInEndBeat <
                               static_cast<double>(block.segments[static_cast<std::size_t>(block.segmentCount - 1)].countInBeats);
        previousBeat = block.segments[static_cast<std::size_t>(block.segmentCount - 1)].countInEndBeat;
        previousEnd = block.endSeconds;
    }
}

TEST_CASE("TransportSnapshot carries the count-in", "[sync][standalone][countin]")
{
    TransportSnapshot snapshot;
    TransportState state;
    state.hasSeconds = true;
    state.countingIn = true;
    state.countInBeat = 2.75;
    state.countInBeats = 7;
    state.countInBeatsPerBar = 3;
    state.countInSecondsPerBeat = 0.42;
    snapshot.write(state);
    const auto read = snapshot.read();
    REQUIRE(read.has_value());
    CHECK(read->countingIn);
    CHECK(read->countInBeat == 2.75);
    CHECK(read->countInBeats == 7);
    CHECK(read->countInBeatsPerBar == 3);
    CHECK(read->countInSecondsPerBeat == 0.42);

    // The estimator holds the cursor during a count-in.
    TransportState playing = *read;
    playing.isPlaying = true;
    playing.hasPosition = true;
    CHECK_FALSE(secondsEstimatorInput(playing).isPlaying);
    playing.countingIn = false;
    CHECK(secondsEstimatorInput(playing).isPlaying);
}

// ------------------------------------------------------------------------------------------------
// StandaloneMetronome
// ------------------------------------------------------------------------------------------------

namespace
{

struct CountInRun
{
    std::shared_ptr<std::vector<ClickPoint>> clicks = std::make_shared<std::vector<ClickPoint>>();
    StandaloneMetronome metronome;
    std::vector<float> samples = std::vector<float>(kBlock, 0.0f);
    float* pointer = samples.data();

    explicit CountInRun(bool clickOn, double volume = 1.0)
    {
        clicks->push_back(ClickPoint{0.0, 0.0, true});
        metronome.setSchedule(ClickSource{clicks, clicks->data(), clicks->size()}, false, 120.0, 0);
        metronome.setSettings(MetronomeSettings{clickOn, volume});
    }

    void process(const StandaloneBlock& block)
    {
        std::fill(samples.begin(), samples.end(), 0.0f);
        metronome.process(MetronomeBlock::fromTransport(block), &pointer, 1, kBlock, kSampleRate);
    }
};

} // namespace

TEST_CASE("StandaloneMetronome: a count-in clicks every beat, also with the click off", "[metronome][countin]")
{
    for (const bool clickOn : {false, true})
    {
        CountInRun run(clickOn);
        StandaloneTransport transport;
        transport.startWithCountIn(10.0, countInOf(4, 4, 0.0025)); // 4 clicks, 120 samples apart, in one block
        const auto block = transport.advanceBlock(kBlock, kSampleRate);
        const auto before = run.metronome.countInClickCount();
        run.process(block);
        CHECK(run.metronome.countInClickCount() - before == 4);
        // The first click at sample 0 (its first sample is sin(0) = 0): sound from sample 1.
        CHECK(run.samples[0] == 0.0f);
        CHECK(run.samples[1] != 0.0f);
    }
}

TEST_CASE("StandaloneMetronome: count-in clicks across blocks are played once each", "[metronome][countin]")
{
    CountInRun run(false);
    StandaloneTransport transport;
    transport.setRate(0.8);
    transport.startWithCountIn(0.0, countInOf(12, 3, 0.0173)); // beats that do not fit the blocks
    const auto start = run.metronome.countInClickCount();
    for (int i = 0; i < 200; ++i)
        run.process(transport.advanceBlock(kBlock, kSampleRate));
    CHECK(run.metronome.countInClickCount() - start == 12);
}

TEST_CASE("StandaloneMetronome: a silent volume plays no count-in", "[metronome][countin]")
{
    CountInRun run(true, 0.0);
    StandaloneTransport transport;
    transport.startWithCountIn(0.0, countInOf(4, 4, 0.0025));
    run.process(transport.advanceBlock(kBlock, kSampleRate));
    CHECK(run.metronome.countInClickCount() == 0);
}

// ------------------------------------------------------------------------------------------------
// planCountIn
// ------------------------------------------------------------------------------------------------

TEST_CASE("planCountIn goes back to the start of the bar and counts its beats", "[sync][countin]")
{
    const auto score = barsOf(8);
    const PlaybackTimeline timeline(score, identityExpansion(score).bars);
    const auto map = TempoMap::constant(120.0);

    const auto plan = planCountIn(timeline, score, map, 17.5, 1, true); // bar 5, beat 2.5
    REQUIRE(plan.has_value());
    CHECK(plan->startPpq == 16.0);
    CHECK(plan->masterBarIndex == 4);
    CHECK(plan->countIn.beats == 4);
    CHECK(plan->countIn.beatsPerBar == 4);
    CHECK(plan->countIn.beatSeconds == Approx(0.5));

    const auto two = planCountIn(timeline, score, map, 16.0, 2, true);
    REQUIRE(two.has_value());
    CHECK(two->startPpq == 16.0);
    CHECK(two->countIn.beats == 8);

    // Bars forced into 1..8.
    CHECK(planCountIn(timeline, score, map, 0.0, 0, true)->countIn.beats == 4);
    CHECK(planCountIn(timeline, score, map, 0.0, 99, true)->countIn.beats == 32);
    // Past the end: the last bar.
    CHECK(planCountIn(timeline, score, map, 1000.0, 1, true)->masterBarIndex == 7);
    CHECK_FALSE(planCountIn(PlaybackTimeline{}, score, map, 0.0, 1, true).has_value());
}

TEST_CASE("planCountIn follows the time signature and the tempo at the start of the bar", "[sync][countin]")
{
    const auto score = barsOf(4, 6, 8);
    const PlaybackTimeline timeline(score, identityExpansion(score).bars);
    // 6/8 at 90 quarter notes per minute: an eighth note is 1/3 s.
    const auto plan = planCountIn(timeline, score, TempoMap::constant(90.0), 3.2, 1, true);
    REQUIRE(plan.has_value());
    CHECK(plan->startPpq == 3.0);
    CHECK(plan->countIn.beats == 6);
    CHECK(plan->countIn.beatsPerBar == 6);
    CHECK(plan->countIn.beatSeconds == Approx(1.0 / 3.0));

    // A tempo change inside the bar is not followed: the tempo at its start.
    auto changing = barsOf(4);
    changing.tempos.push_back(TempoChange{0, 0.0, 120.0});
    changing.tempos.push_back(TempoChange{1, 0.5, 60.0}); // the middle of bar 2
    const PlaybackTimeline changingTimeline(changing, identityExpansion(changing).bars);
    const TempoMap changingMap(changing, changingTimeline);
    const auto steady = planCountIn(changingTimeline, changing, changingMap, 6.5, 1, true); // in bar 2, after the change
    REQUIRE(steady.has_value());
    CHECK(steady->startPpq == 4.0);
    CHECK(steady->countIn.beatSeconds == Approx(0.5)); // 120 BPM at the start of bar 2
}

TEST_CASE("planCountIn counts the missing beats of a pickup at the start", "[sync][countin]")
{
    auto score = barsOf(4);
    score.masterBars[0].anacrusis = true;
    score.masterBars[0].pickupDuration = Rational(1, 4); // one beat: three are missing
    const PlaybackTimeline timeline(score, identityExpansion(score).bars);
    REQUIRE(timeline.leadInPpq() == 3.0);
    const auto map = TempoMap::constant(120.0);

    // "1 2 3 4 / 1 2 3", then the pickup.
    const auto plan = planCountIn(timeline, score, map, 0.0, 1, true);
    REQUIRE(plan.has_value());
    CHECK(plan->startPpq == 3.0);
    CHECK(plan->countIn.beats == 7);
    CHECK(plan->masterBarIndex == 0);

    // Before every pass: the play head waits at the start of the range (0), the bars only.
    const auto pass = planCountIn(timeline, score, map, 0.0, 1, false);
    REQUIRE(pass.has_value());
    CHECK(pass->startPpq == 0.0);
    CHECK(pass->countIn.beats == 4);

    // A missing part that is not whole beats (an eighth-note pickup): the bars only, from 0.
    auto eighth = barsOf(4);
    eighth.masterBars[0].anacrusis = true;
    eighth.masterBars[0].pickupDuration = Rational(1, 8);
    const PlaybackTimeline eighthTimeline(eighth, identityExpansion(eighth).bars);
    const auto rests = planCountIn(eighthTimeline, eighth, map, 0.0, 1, true);
    REQUIRE(rests.has_value());
    CHECK(rests->startPpq == 0.0);
    CHECK(rests->countIn.beats == 4);
}

TEST_CASE("StandaloneMetronome: count-in clicks start on their samples, the first of each bar accented",
          "[metronome][countin]")
{
    CountInRun run(false);
    StandaloneTransport transport;
    transport.startWithCountIn(0.0, countInOf(8, 4, 0.0025)); // 120 samples per beat, four clicks per 480-sample block
    run.process(transport.advanceBlock(kBlock, kSampleRate));

    // Each click starts with sin(0) = 0 on its first sample, so its sound begins one sample later; just before it the
    // previous click is still sounding (or, before the first, nothing).
    const auto peakOf = [&run](int from)
    {
        float peak = 0.0f;
        for (int i = from; i < from + 20; ++i)
            peak = std::max(peak, std::abs(run.samples[static_cast<std::size_t>(i)]));
        return peak;
    };
    CHECK(run.samples[0] == 0.0f);
    for (const int start : {0, 120, 240, 360})
        CHECK(run.samples[static_cast<std::size_t>(start + 1)] != 0.0f);
    // The accent (beat 0) is louder than the plain beats 1-3, which are equal.
    CHECK(peakOf(1) > peakOf(121) * 1.3f);
    CHECK(peakOf(121) == Approx(peakOf(241)).epsilon(0.01));

    // The next block starts the second bar: its first click is an accent again.
    const auto beatOne = peakOf(241);
    run.process(transport.advanceBlock(kBlock, kSampleRate));
    CHECK(peakOf(1) > beatOne * 1.3f);
}

TEST_CASE("StandaloneMetronome: a count-in before every pass clicks at every wrap", "[metronome][countin][repeat]")
{
    CountInRun run(false);
    StandaloneTransport transport;
    StandaloneLoop loop{true, 0.0, 0.5, 0};
    loop.passCountIn = countInOf(2, 2, 0.05);
    transport.setLoop(loop);
    transport.setPlaying(true);

    const auto start = run.metronome.countInClickCount();
    std::uint64_t wraps = 0;
    for (int i = 0; i < 1000; ++i) // 10 s: each pass is 0.5 s of playing and 0.1 s of count-in
    {
        const auto block = transport.advanceBlock(kBlock, kSampleRate);
        run.process(block);
        wraps = block.state.wrapCount;
    }
    // Every wrap that is over has played its two clicks; the last one may still be counting in.
    const auto clicks = run.metronome.countInClickCount() - start;
    CHECK(clicks >= 2 * (wraps > 0 ? wraps - 1 : 0));
    CHECK(clicks <= 2 * (wraps + 1));
    CHECK(wraps >= 15);
}

TEST_CASE("planCountIn at the start of a range of bars counts in the range's first bar", "[sync][countin][repeat]")
{
    // Repeat bars 5-6 of a score whose bar 5 is 3/4: playing from bar 2 jumps to bar 5, and the count-in that goes
    // before it counts bar 5 (three beats), with the play head waiting at its start.
    auto score = barsOf(8);
    score.masterBars[4].timeSig.numerator = 3;
    const PlaybackTimeline timeline(score, identityExpansion(score).bars);
    const auto map = TempoMap::constant(100.0);
    const RepeatRangePpq range{timeline.entries()[4].startPpq, timeline.entries()[5].startPpq + timeline.entries()[5].lengthPpq};
    const double start = repeatPlayStartPpq(range, 5.0, 1.0e-6);
    REQUIRE(start == 16.0);
    const auto plan = planCountIn(timeline, score, map, start, 1, true);
    REQUIRE(plan.has_value());
    CHECK(plan->startPpq == 16.0);
    CHECK(plan->masterBarIndex == 4);
    CHECK(plan->countIn.beats == 3);
    CHECK(plan->countIn.beatSeconds == Approx(0.6));
}

TEST_CASE("StandaloneMetronome: a click after a wrap that switched the rate sounds at the new rate",
          "[metronome][trainer]")
{
    // A click 2 ms of score after the start of the range.
    StandaloneMetronome metronome;
    auto clicks = std::make_shared<std::vector<ClickPoint>>();
    clicks->push_back(ClickPoint{2.004, 1.002, true});
    metronome.setSchedule(ClickSource{clicks, clicks->data(), clicks->size()}, false, 120.0, 0);
    metronome.setSettings(MetronomeSettings{true, 1.0});

    StandaloneTransport transport;
    transport.setRate(0.5);
    transport.setLoop(StandaloneLoop{true, 1.0, 2.0, 0});
    transport.seekAndSetPlaying(1.9975, true); // the wrap at sample 240
    transport.setAtWrap(0, 2.0, false);
    std::vector<float> samples(kBlock, 0.0f);
    float* pointer = samples.data();
    metronome.process(MetronomeBlock::fromTransport(transport.advanceBlock(kBlock, kSampleRate)), &pointer, 1, kBlock,
                      kSampleRate);
    // At rate 2, 2 ms of score is 1 ms of audio: 48 samples after the wrap. The click starts with sin(0) = 0.
    std::size_t first = samples.size();
    for (std::size_t i = 0; i < samples.size(); ++i)
        if (samples[i] != 0.0f)
        {
            first = i;
            break;
        }
    CHECK(first == 289);
}
