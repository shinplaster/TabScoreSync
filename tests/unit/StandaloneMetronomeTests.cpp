// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/sync/MetronomeSettings.h"
#include "core/sync/StandaloneMetronome.h"
#include "core/sync/StandaloneTransport.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <juce_core/juce_core.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <limits>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace tss::core;
using Catch::Approx;

namespace tss::core
{

/** Reaches into the SeqLock of a StandaloneMetronome to simulate a writer that is stuck in the middle of a write. */
struct StandaloneMetronomeTestAccess
{
    static std::atomic<std::uint64_t>& sequence(StandaloneMetronome& m)
    {
        return m.sequence;
    }
};

} // namespace tss::core

namespace
{

constexpr double kSampleRate = 48000.0;

using ClickList = std::vector<ClickPoint>;

std::shared_ptr<const ClickList> makeClicks(std::initializer_list<double> seconds, double secondsPerPpq = 0.5)
{
    auto list = std::make_shared<ClickList>();
    bool first = true;
    for (const double t : seconds)
    {
        list->push_back(ClickPoint{t / secondsPerPpq, t, first});
        first = false;
    }
    return list;
}

ClickSource sourceOf(const std::shared_ptr<const ClickList>& list)
{
    return ClickSource{list, list->data(), list->size()};
}

MetronomeBlock blockOf(double start, double end, double rate = 1.0, bool playing = true, std::uint64_t generation = 0)
{
    return MetronomeBlock::continuous(start, end, rate, playing, generation);
}

/** One mono (or stereo) buffer that process() adds to. */
struct Buffers
{
    explicit Buffers(int samples, int channels = 2)
        : data(static_cast<std::size_t>(channels), std::vector<float>(static_cast<std::size_t>(samples), 0.0f))
    {
        for (auto& channel : data)
            pointers.push_back(channel.data());
    }

    std::vector<std::vector<float>> data;
    std::vector<float*> pointers;
};

void run(StandaloneMetronome& metronome, const MetronomeBlock& block, Buffers& buffers)
{
    metronome.process(block, buffers.pointers.data(), static_cast<int>(buffers.pointers.size()),
                      static_cast<int>(buffers.data[0].size()), kSampleRate);
}

/** A metronome that is on, at full volume, with `list` valid at once in the score's seconds. */
StandaloneMetronome& arm(StandaloneMetronome& metronome, const std::shared_ptr<const ClickList>& list,
                         std::uint64_t validFrom = 0, bool manual = false, double bpm = 120.0, double volume = 1.0)
{
    metronome.setSchedule(sourceOf(list), manual, bpm, validFrom);
    metronome.setSettings(MetronomeSettings{true, volume});
    return metronome;
}

std::size_t firstNonZero(const std::vector<float>& samples)
{
    for (std::size_t i = 0; i < samples.size(); ++i)
        if (samples[i] != 0.0f)
            return i;
    return samples.size();
}

float peak(const std::vector<float>& samples)
{
    float value = 0.0f;
    for (const float sample : samples)
        value = std::max(value, std::abs(sample));
    return value;
}

} // namespace

TEST_CASE("metronomeGain: perceptual curve, 0 is silent", "[metronome]")
{
    CHECK(metronomeGain(0.0) == 0.0f);
    CHECK(metronomeGain(-1.0) == 0.0f);
    CHECK(metronomeGain(0.0005) == 0.0f);
    CHECK(metronomeGain(std::numeric_limits<double>::quiet_NaN()) == 0.0f);
    CHECK(metronomeGain(1.0) == Approx(1.0f));
    CHECK(metronomeGain(7.0) == Approx(1.0f)); // forced into range
    CHECK(metronomeGain(0.5) == Approx(0.1f)); // -20 dB
    CHECK(metronomeGain(0.7) == Approx(std::pow(10.0, -12.0 / 20.0)));
    float previous = 0.0f;
    for (int i = 1; i <= 100; ++i)
    {
        const float gain = metronomeGain(i / 100.0);
        CHECK(gain > previous);
        previous = gain;
    }
    CHECK(sanitizedMetronome(MetronomeSettings{true, 9.0}).volume == 1.0);
    CHECK(sanitizedMetronome(MetronomeSettings{true, -3.0}).volume == 0.0);
    CHECK(sanitizedMetronome(MetronomeSettings{true, std::numeric_limits<double>::quiet_NaN()}).volume ==
          kDefaultMetronomeVolume);
    CHECK_FALSE(MetronomeSettings{}.enabled);
    CHECK(MetronomeSettings{}.volume == 0.7);
}

TEST_CASE("StandaloneMetronome: a click starts at its sample, on every channel", "[metronome]")
{
    StandaloneMetronome metronome;
    const auto list = makeClicks({0.005});
    arm(metronome, list);

    Buffers buffers(480);
    run(metronome, blockOf(0.0, 0.01), buffers);
    CHECK(metronome.startedClickCount() == 1);
    // 5 ms at 48 kHz is sample 240; the first sample of the oscillator is 0, the next one is not.
    CHECK(firstNonZero(buffers.data[0]) == 241);
    CHECK(buffers.data[0] == buffers.data[1]);
    CHECK(peak(buffers.data[0]) > 0.1f);
}

TEST_CASE("StandaloneMetronome: the playback rate scales the position of the click", "[metronome]")
{
    StandaloneMetronome metronome;
    const auto list = makeClicks({0.010});
    arm(metronome, list);

    Buffers buffers(480); // 10 ms of audio = 20 ms of score at rate 2
    run(metronome, blockOf(0.0, 0.02, 2.0), buffers);
    CHECK(metronome.startedClickCount() == 1);
    CHECK(firstNonZero(buffers.data[0]) == 241); // 10 ms of score = 5 ms of audio = sample 240
}

TEST_CASE("StandaloneMetronome: half-open blocks start every click exactly once", "[metronome]")
{
    // Clicks 10 ms apart and blocks of 480 samples: the clicks sit on (or a rounding error from) the block boundaries.
    for (const int blockSize : {480, 479, 37, 1024, 3})
    {
        StandaloneMetronome metronome;
        auto list = std::make_shared<ClickList>();
        for (int i = 0; i < 300; ++i)
            list->push_back(ClickPoint{i * 0.02, i * 0.01, i % 4 == 0});
        arm(metronome, list);

        StandaloneTransport transport;
        transport.setPlaying(true);
        Buffers buffers(blockSize);
        const double blockSeconds = blockSize / kSampleRate;
        const int blocks = static_cast<int>(2.0 / blockSeconds);
        double lastEnd = 0.0;
        for (int i = 0; i < blocks; ++i)
        {
            const auto block = transport.advanceBlock(blockSize, kSampleRate);
            CHECK(block.state.seconds == lastEnd); // consecutive blocks share the boundary double
            lastEnd = block.endSeconds;
            std::fill(buffers.data[0].begin(), buffers.data[0].end(), 0.0f);
            run(metronome, blockOf(block.state.seconds, block.endSeconds, block.state.rate, block.state.isPlaying),
                buffers);
        }
        // The window of a block is [start - tolerance, end - tolerance): every click below lastEnd - tolerance is in
        // exactly one block.
        std::uint64_t expected = 0;
        for (const auto& click : *list)
            expected += click.seconds < lastEnd - StandaloneMetronome::kToleranceSeconds ? 1 : 0;
        INFO("block size " << blockSize);
        CHECK(metronome.startedClickCount() == expected);
        CHECK(expected >= static_cast<std::uint64_t>(lastEnd / 0.01) - 1);
    }
}

TEST_CASE("StandaloneMetronome: a manual tempo places the clicks by ppq", "[metronome]")
{
    StandaloneMetronome metronome;
    // The score has clicks at 0.5 s per ppq, the manual tempo is 60 BPM: one second per ppq.
    const auto list = makeClicks({0.0, 0.5, 1.0, 1.5, 2.0}, 0.5);
    arm(metronome, list, 0, true, 60.0);

    Buffers buffers(4800);
    run(metronome, blockOf(0.95, 1.05), buffers); // ppq 1 is at 1.0 s
    CHECK(metronome.startedClickCount() == 1);
    CHECK(firstNonZero(buffers.data[0]) == 2401);

    run(metronome, blockOf(1.45, 1.55), buffers); // nothing: ppq 1.5 would be at 1.5 s, but the clicks are at whole ppq
    CHECK(metronome.startedClickCount() == 1);

    // The same range in score seconds would have started the clicks at 1.0 and 1.5.
    StandaloneMetronome scoreMetronome;
    arm(scoreMetronome, list);
    run(scoreMetronome, blockOf(0.95, 1.55), buffers);
    CHECK(scoreMetronome.startedClickCount() == 2);
}

TEST_CASE("StandaloneMetronome: silent until the transport has applied the seek of the schedule", "[metronome]")
{
    StandaloneMetronome metronome;
    const auto list = makeClicks({0.005});
    arm(metronome, list, /*validFrom=*/3);

    Buffers buffers(480);
    run(metronome, blockOf(0.0, 0.01, 1.0, true, 2), buffers);
    CHECK(metronome.startedClickCount() == 0);
    CHECK(peak(buffers.data[0]) == 0.0f);

    run(metronome, blockOf(0.0, 0.01, 1.0, true, 3), buffers);
    CHECK(metronome.startedClickCount() == 1);
    run(metronome, blockOf(0.0, 0.01, 1.0, true, 7), buffers); // a later seek counts, too
    CHECK(metronome.startedClickCount() == 2);
}

TEST_CASE("StandaloneMetronome: nothing sounds when off, silent, paused or without a schedule", "[metronome]")
{
    const auto list = makeClicks({0.005});
    Buffers buffers(480);

    SECTION("never configured")
    {
        StandaloneMetronome metronome;
        run(metronome, blockOf(0.0, 0.01), buffers);
        CHECK(metronome.startedClickCount() == 0);
    }
    SECTION("off")
    {
        StandaloneMetronome metronome;
        arm(metronome, list);
        metronome.setSettings(MetronomeSettings{false, 1.0});
        run(metronome, blockOf(0.0, 0.01), buffers);
        CHECK(metronome.startedClickCount() == 0);
        CHECK(peak(buffers.data[0]) == 0.0f);
    }
    SECTION("volume 0")
    {
        StandaloneMetronome metronome;
        arm(metronome, list, 0, false, 120.0, 0.0);
        run(metronome, blockOf(0.0, 0.01), buffers);
        CHECK(metronome.startedClickCount() == 0);
        CHECK(peak(buffers.data[0]) == 0.0f);
    }
    SECTION("paused")
    {
        StandaloneMetronome metronome;
        arm(metronome, list);
        run(metronome, blockOf(0.0, 0.0, 1.0, false), buffers);
        run(metronome, blockOf(0.0, 0.01, 1.0, false), buffers);
        CHECK(metronome.startedClickCount() == 0);
    }
    SECTION("an empty schedule")
    {
        StandaloneMetronome metronome;
        metronome.setSchedule(ClickSource{}, false, 120.0, 0);
        metronome.setSettings(MetronomeSettings{true, 1.0});
        run(metronome, blockOf(0.0, 0.01), buffers);
        CHECK(metronome.startedClickCount() == 0);
    }
    SECTION("no channels or no samples is harmless")
    {
        StandaloneMetronome metronome;
        arm(metronome, list);
        metronome.process(blockOf(0.0, 0.01), nullptr, 0, 480, kSampleRate);
        metronome.process(blockOf(0.0, 0.01), buffers.pointers.data(), 2, 0, kSampleRate);
        metronome.process(blockOf(0.0, 0.01), buffers.pointers.data(), 2, 480, 0.0);
        CHECK(metronome.startedClickCount() == 0);
    }
}

TEST_CASE("StandaloneMetronome: a click that a seek lands on with a rounding error is not lost", "[metronome]")
{
    StandaloneMetronome metronome;
    const auto list = makeClicks({1.0});
    arm(metronome, list);
    Buffers buffers(480);
    run(metronome, blockOf(1.0 + 1.0e-12, 1.01), buffers);
    CHECK(metronome.startedClickCount() == 1);
    CHECK(firstNonZero(buffers.data[0]) == 1); // at the start of the block (its first sample is the oscillator's 0)
}

TEST_CASE("StandaloneMetronome: the tail of a click goes on while stopped", "[metronome]")
{
    StandaloneMetronome metronome;
    arm(metronome, makeClicks({0.0}));
    Buffers first(240);
    run(metronome, blockOf(0.0, 0.005), first);
    Buffers second(240);
    run(metronome, blockOf(0.005, 0.005, 1.0, false), second);
    CHECK(peak(second.data[0]) > 0.0f);
    CHECK(metronome.startedClickCount() == 1);

    // After 30 ms there is nothing left.
    Buffers tail(4800);
    run(metronome, blockOf(0.005, 0.005, 1.0, false), tail);
    Buffers silence(480);
    run(metronome, blockOf(0.005, 0.005, 1.0, false), silence);
    CHECK(peak(silence.data[0]) == 0.0f);
}

TEST_CASE("StandaloneMetronome: the output is finite, within range, louder on the accent", "[metronome]")
{
    StandaloneMetronome metronome;
    auto list = std::make_shared<ClickList>();
    for (int i = 0; i < 20; ++i)
        list->push_back(ClickPoint{i * 1.0, 0.02 + i * 0.5, i % 4 == 0});
    arm(metronome, list);

    Buffers buffers(
        4800); // 100 ms blocks: every click starts at sample 960 of its block, with room for the whole click
    float accentPeak = 0.0f;
    float normalPeak = 0.0f;
    double position = 0.0;
    for (int block = 0; block < 100; ++block)
    {
        std::fill(buffers.data[0].begin(), buffers.data[0].end(), 0.0f);
        std::fill(buffers.data[1].begin(), buffers.data[1].end(), 0.0f);
        const auto before = metronome.startedClickCount();
        run(metronome, blockOf(position, position + 0.1), buffers);
        for (const float sample : buffers.data[0])
            REQUIRE(std::isfinite(sample));
        const float blockPeak = peak(buffers.data[0]);
        CHECK(blockPeak <= StandaloneMetronome::kAccentLevel);
        if (metronome.startedClickCount() > before)
        {
            const bool accent = (before % 4) == 0;
            (accent ? accentPeak : normalPeak) = std::max(accent ? accentPeak : normalPeak, blockPeak);
        }
        position += 0.1;
    }
    CHECK(metronome.startedClickCount() == 20);
    CHECK(accentPeak > normalPeak);
    CHECK(normalPeak > 0.3f);
    CHECK(normalPeak <= StandaloneMetronome::kNormalLevel);
    CHECK(accentPeak > 0.7f);
}

TEST_CASE("StandaloneMetronome: the volume is latched at the start of the click", "[metronome]")
{
    StandaloneMetronome metronome;
    arm(metronome, makeClicks({0.0, 0.5}), 0, false, 120.0, 1.0);
    Buffers loud(480);
    run(metronome, blockOf(0.0, 0.01), loud);
    const float loudPeak = peak(loud.data[0]);

    metronome.setSettings(MetronomeSettings{true, 0.5});
    Buffers rest(480);
    run(metronome, blockOf(0.01, 0.02), rest); // the same click goes on at its own gain
    // The click is 10 ms old: its envelope is at 10% (-20 dB). Had the new gain been applied to it, it would be at 1%.
    CHECK(peak(rest.data[0]) > loudPeak * 0.05f);
    CHECK(peak(rest.data[0]) < loudPeak * 0.2f);

    Buffers quiet(480);
    run(metronome, blockOf(0.499, 0.509), quiet); // the next click is 20 dB down
    CHECK(peak(quiet.data[0]) < loudPeak * 0.2f);
    CHECK(peak(quiet.data[0]) > 0.0f);
}

TEST_CASE("StandaloneMetronome: a block starts at most kMaxClicksPerBlock clicks", "[metronome]")
{
    StandaloneMetronome metronome;
    auto list = std::make_shared<ClickList>();
    for (int i = 0; i < 5000; ++i)
        list->push_back(ClickPoint{i * 1.0e-6, i * 1.0e-6, false});
    arm(metronome, list);
    Buffers buffers(480);
    run(metronome, blockOf(0.0, 0.01), buffers);
    CHECK(metronome.startedClickCount() == static_cast<std::uint64_t>(StandaloneMetronome::kMaxClicksPerBlock));
}

TEST_CASE("StandaloneMetronome: a write in progress costs the block's clicks, never a stale read", "[metronome]")
{
    StandaloneMetronome metronome;
    const auto list = makeClicks({0.005});
    arm(metronome, list);
    auto& sequence = StandaloneMetronomeTestAccess::sequence(metronome);

    Buffers buffers(480);
    sequence.fetch_add(1); // odd: the writer is stuck in the middle of a write
    for (int i = 0; i < 5; ++i)
        run(metronome, blockOf(0.0, 0.01), buffers);
    CHECK(metronome.startedClickCount() == 0);

    sequence.fetch_add(1); // the write completes
    run(metronome, blockOf(0.0, 0.01), buffers);
    CHECK(metronome.startedClickCount() == 1);
}

TEST_CASE("StandaloneMetronome: a replaced schedule is released only after the audio has moved on", "[metronome]")
{
    StandaloneMetronome metronome;
    auto first = makeClicks({0.005});
    std::weak_ptr<const ClickList> watch = first;
    arm(metronome, first);
    first.reset();
    REQUIRE_FALSE(watch.expired()); // the metronome keeps it

    Buffers buffers(480);
    run(metronome, blockOf(0.0, 0.01), buffers); // the audio thread is using the first schedule

    // Replace it (message thread): the old one is retired, not released.
    metronome.setSchedule(sourceOf(makeClicks({0.5})), false, 120.0, 0);
    CHECK(metronome.retiredCount() == 1);
    CHECK_FALSE(watch.expired());
    metronome.collectRetired();
    CHECK_FALSE(watch.expired());

    run(metronome, blockOf(0.01, 0.02), buffers); // one block later: still held (one block of margin)
    metronome.collectRetired();
    CHECK_FALSE(watch.expired());
    CHECK(metronome.retiredCount() == 1);

    run(metronome, blockOf(0.02, 0.03), buffers);
    metronome.collectRetired();
    CHECK(watch.expired());
    CHECK(metronome.retiredCount() == 0);
}

TEST_CASE("StandaloneMetronome: the same owner needs no retiring, other owners wait for the audio", "[metronome]")
{
    StandaloneMetronome metronome;
    auto list = makeClicks({0.005, 0.5});
    metronome.setSchedule(sourceOf(list), false, 120.0, 0);
    // Another array of the same owner, a new seek generation, a settings change: nothing is retired.
    metronome.setSchedule(ClickSource{list, list->data() + 1, 1}, false, 120.0, 4);
    metronome.setSettings(MetronomeSettings{true, 0.3});
    CHECK(metronome.retiredCount() == 0);

    // Different owners while the audio has not advanced: they wait in the list (the audio may be using them).
    std::weak_ptr<const ClickList> watch;
    {
        auto other = makeClicks({1.0});
        watch = other;
        metronome.setSchedule(sourceOf(other), false, 120.0, 0);
    }
    metronome.setSchedule(sourceOf(makeClicks({2.0})), false, 120.0, 0);
    list.reset();
    CHECK(metronome.retiredCount() == 2); // the first list and `other`
    CHECK_FALSE(watch.expired());
    metronome.collectRetired(); // no block has been counted: nothing is due
    CHECK(metronome.retiredCount() == 2);
}

TEST_CASE("StandaloneMetronome: a stopped audio device lets go of the retired sources, a running one does not",
          "[metronome]")
{
    StandaloneMetronome metronome;
    auto first = makeClicks({0.1});
    std::weak_ptr<const ClickList> watchFirst = first;
    arm(metronome, first);
    first.reset();

    // Running (the default): a replaced source waits for the audio.
    auto second = makeClicks({0.2});
    std::weak_ptr<const ClickList> watchSecond = second;
    metronome.setSchedule(sourceOf(second), false, 120.0, 0);
    second.reset();
    CHECK(metronome.retiredCount() == 1);
    CHECK_FALSE(watchFirst.expired());

    // The device stops (releaseResources): the next collect releases everything, on this (the message) thread.
    metronome.setAudioRunning(false);
    metronome.collectRetired();
    CHECK(metronome.retiredCount() == 0);
    CHECK(watchFirst.expired());
    CHECK_FALSE(watchSecond.expired()); // the current source stays

    // While it stays stopped, a load does not pile up: the replaced source goes at once.
    metronome.setSchedule(sourceOf(makeClicks({0.3})), false, 120.0, 0);
    CHECK(metronome.retiredCount() == 0);
    CHECK(watchSecond.expired());

    // The device runs again (prepareToPlay): replaced sources wait for the block counter again.
    metronome.setAudioRunning(true);
    auto fourth = makeClicks({0.4});
    std::weak_ptr<const ClickList> watchFourth = fourth;
    metronome.setSchedule(sourceOf(fourth), false, 120.0, 0);
    fourth.reset();
    metronome.setSchedule(sourceOf(makeClicks({0.5})), false, 120.0, 0);
    CHECK(metronome.retiredCount() == 2); // the third (still in the list) and the fourth
    CHECK_FALSE(watchFourth.expired());
}

TEST_CASE("scheduleValidFromGeneration: wait for the seek that follows, else for the seeks issued so far",
          "[metronome][standalone]")
{
    CHECK(scheduleValidFromGeneration(true, 0) == 1);
    CHECK(scheduleValidFromGeneration(true, 5) == 6);
    CHECK(scheduleValidFromGeneration(false, 0) == 0);
    CHECK(scheduleValidFromGeneration(false, 5) == 5);

    // It agrees with the transport: the first form is the number that the next seek gets.
    StandaloneTransport transport;
    for (int i = 0; i < 3; ++i)
    {
        const auto tag = scheduleValidFromGeneration(true, transport.command().seekGeneration);
        CHECK(tag == transport.nextSeekGeneration());

        // Silent until the transport has applied that seek, then the clicks play.
        StandaloneMetronome metronome;
        const auto list = makeClicks({0.005});
        arm(metronome, list, tag);
        transport.setPlaying(true);
        Buffers buffers(480);
        auto block = transport.advanceBlock(480, kSampleRate);
        const auto before = metronome.startedClickCount();
        run(metronome, blockOf(0.0, 0.01, 1.0, true, block.state.seekGeneration), buffers);
        CHECK(metronome.startedClickCount() == before); // the seek has not been issued yet
        CHECK(transport.seek(0.0) == tag);
        block = transport.advanceBlock(480, kSampleRate);
        CHECK(block.state.seekGeneration == tag);
        run(metronome, blockOf(0.0, 0.01, 1.0, true, block.state.seekGeneration), buffers);
        CHECK(metronome.startedClickCount() == before + 1);
    }
}

namespace
{

/** A click array that the stress test can tell is dead: its destructor turns every click into an accent. */
struct PoolSlot
{
    std::vector<ClickPoint> clicks;
    std::atomic<bool> inUse{false};
};

struct PoolOwner
{
    explicit PoolOwner(PoolSlot& slotToUse)
        : slot(slotToUse)
    {
    }
    ~PoolOwner()
    {
        // The array is dead from here on: a reader that still uses it plays accents, and the test notices.
        for (auto& click : slot.clicks)
            click.accent = true;
        slot.inUse.store(false);
    }
    PoolSlot& slot;
};

} // namespace

TEST_CASE("StandaloneMetronome: the audio thread only ever reads a live array while the message thread replaces and "
          "retires",
          "[metronome][threads]")
{
    constexpr int kSlots = 16;
    constexpr int kClicksPerSlot = 8;
    constexpr int kReaderBlocks = 20000;
    // The reader goes on until the writer has really replaced the array this many times: how many replacements fit into
    // 20000 blocks depends on how the threads are scheduled (under load the reader can finish first). The wall-clock cap
    // only keeps a broken writer from hanging the test.
    constexpr int kMinPublishes = 50;
    constexpr auto kSafetyCap = std::chrono::seconds(20);

    std::vector<PoolSlot> pool(kSlots);
    for (auto& slot : pool)
    {
        slot.clicks.resize(kClicksPerSlot);
        for (int i = 0; i < kClicksPerSlot; ++i)
            slot.clicks[static_cast<std::size_t>(i)] = ClickPoint{i * 0.002, 0.001 + i * 0.001, false};
    }

    StandaloneMetronome metronome;
    metronome.setSettings(MetronomeSettings{true, 1.0});
    int nextSlot = 0;
    const auto publishNext = [&]
    {
        // The next free slot in round-robin order (a dead slot stays poisoned as long as possible).
        for (int tries = 0; tries < kSlots; ++tries)
        {
            auto& slot = pool[static_cast<std::size_t>(nextSlot)];
            nextSlot = (nextSlot + 1) % kSlots;
            if (slot.inUse.exchange(true))
                continue;
            for (int i = 0; i < kClicksPerSlot; ++i)
                slot.clicks[static_cast<std::size_t>(i)].accent = false; // alive
            auto owner = std::shared_ptr<const PoolOwner>(new PoolOwner(slot));
            metronome.setSchedule(ClickSource{owner, slot.clicks.data(), slot.clicks.size()}, false, 120.0, 0);
            return true;
        }
        return false;
    };
    REQUIRE(publishNext());

    std::atomic<bool> done{false};
    std::atomic<int> deadReads{0};
    std::atomic<int> goodBlocks{0};
    std::atomic<int> oddBlocks{0};
    std::atomic<int> publishedCount{0};
    std::atomic<int> readerBlocksDone{0};
    std::atomic<bool> timedOut{false};

    std::thread reader(
        [&]
        {
            Buffers buffers(480);
            const auto deadline = std::chrono::steady_clock::now() + kSafetyCap;
            for (int block = 0; block < kReaderBlocks || publishedCount.load() < kMinPublishes; ++block)
            {
                if ((block & 255) == 0 && std::chrono::steady_clock::now() > deadline)
                {
                    timedOut.store(true);
                    break;
                }
                std::fill(buffers.data[0].begin(), buffers.data[0].end(), 0.0f);
                std::fill(buffers.data[1].begin(), buffers.data[1].end(), 0.0f);
                const auto before = metronome.startedClickCount();
                run(metronome, blockOf(0.0, 0.01), buffers);
                const auto started = metronome.startedClickCount() - before;
                // Live arrays are all normal clicks: an accent can only come from a dead array.
                if (peak(buffers.data[0]) > StandaloneMetronome::kNormalLevel + 1.0e-6f)
                    deadReads.fetch_add(1);
                if (started == static_cast<std::uint64_t>(kClicksPerSlot))
                    goodBlocks.fetch_add(1);
                else if (started != 0) // 0 is a read that failed during a write
                    oddBlocks.fetch_add(1);
                readerBlocksDone.fetch_add(1);
            }
            done.store(true);
        });

    int publishes = 0;
    while (!done.load())
    {
        if (publishNext())
        {
            ++publishes;
            publishedCount.store(publishes);
        }
        metronome.collectRetired();
        if (publishes % 7 == 0)
            metronome.setSettings(MetronomeSettings{true, 1.0});
        std::this_thread::yield();
    }
    reader.join();

    INFO("the writer published " << publishes << " times; the reader did " << readerBlocksDone.load() << " blocks");
    CHECK_FALSE(timedOut.load()); // the writer could not publish enough replacements within the safety cap
    CHECK(deadReads.load() == 0);
    CHECK(oddBlocks.load() == 0);
    CHECK(goodBlocks.load() > readerBlocksDone.load() / 2); // most blocks read a record
    CHECK(publishes >= kMinPublishes);                      // and the writer really did replace the array while it ran
    CHECK(readerBlocksDone.load() >= kReaderBlocks);
    CHECK(metronome.blockCount() == static_cast<std::uint64_t>(readerBlocksDone.load()));

    // The audio has stopped: everything that is left is released at once.
    metronome.setAudioRunning(false);
    metronome.collectRetired();
    CHECK(metronome.retiredCount() == 0);
}

TEST_CASE("StandaloneMetronome: renders a WAV for listening when TSS_METRONOME_WAV is set", "[metronome]")
{
    const std::string path =
        juce::SystemStats::getEnvironmentVariable("TSS_METRONOME_WAV", juce::String()).toStdString();
    if (path.empty())
    {
        SUCCEED("TSS_METRONOME_WAV is not set");
        return;
    }

    // 6 bars of 4/4 at 100 BPM, then 4 bars of 6/8 at 140 BPM (the eighth note is the beat), through the real
    // transport and the real block loop at 48 kHz in blocks of 256 samples.
    auto list = std::make_shared<ClickList>();
    double seconds = 0.0;
    double ppq = 0.0;
    for (int bar = 0; bar < 6; ++bar)
        for (int beat = 0; beat < 4; ++beat, ppq += 1.0, seconds += 0.6)
            list->push_back(ClickPoint{ppq, seconds, beat == 0});
    for (int bar = 0; bar < 4; ++bar)
        for (int beat = 0; beat < 6; ++beat, ppq += 0.5, seconds += 60.0 / 140.0 * 0.5)
            list->push_back(ClickPoint{ppq, seconds, beat == 0});
    StandaloneMetronome metronome;
    arm(metronome, list, 0, false, 120.0, 0.7);

    StandaloneTransport transport;
    transport.setPlaying(true);
    const int blockSize = 256;
    const int totalBlocks = static_cast<int>(seconds * kSampleRate / blockSize) + 100;
    std::vector<std::int16_t> pcm;
    Buffers buffers(blockSize, 2);
    for (int block = 0; block < totalBlocks; ++block)
    {
        for (auto& channel : buffers.data)
            std::fill(channel.begin(), channel.end(), 0.0f);
        const auto advanced = transport.advanceBlock(blockSize, kSampleRate);
        run(metronome, blockOf(advanced.state.seconds, advanced.endSeconds, advanced.state.rate, true), buffers);
        for (int i = 0; i < blockSize; ++i)
            pcm.push_back(static_cast<std::int16_t>(
                std::lround(std::clamp(buffers.data[0][static_cast<std::size_t>(i)], -1.0f, 1.0f) * 32767.0f)));
    }

    // A 16-bit mono PCM WAV file.
    std::ofstream out(path, std::ios::binary);
    REQUIRE(out.good());
    const auto put32 = [&out](std::uint32_t v) { out.write(reinterpret_cast<const char*>(&v), 4); };
    const auto put16 = [&out](std::uint16_t v) { out.write(reinterpret_cast<const char*>(&v), 2); };
    const auto dataBytes = static_cast<std::uint32_t>(pcm.size() * 2);
    out.write("RIFF", 4);
    put32(36 + dataBytes);
    out.write("WAVEfmt ", 8);
    put32(16);
    put16(1);
    put16(1);
    put32(48000);
    put32(48000 * 2);
    put16(2);
    put16(16);
    out.write("data", 4);
    put32(dataBytes);
    out.write(reinterpret_cast<const char*>(pcm.data()), static_cast<std::streamsize>(dataBytes));
    CHECK(out.good());
}
