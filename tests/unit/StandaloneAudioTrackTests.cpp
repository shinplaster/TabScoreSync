// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// The audio track of the standalone app on the audio thread (embedded audio PR 6): reading the decoded audio at the
// transport position, the fades, the repeat wrap, the conditions that keep it silent and the lifetime of the buffers.

#include "core/sync/AudioTrackSettings.h"
#include "core/sync/AudioTrackStatus.h"
#include "core/sync/StandaloneAudioTrack.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <thread>
#include <vector>

using namespace tss::core;
using Catch::Approx;

namespace tss::core
{

struct StandaloneAudioTrackTestAccess
{
    static std::atomic<std::uint64_t>& sequence(StandaloneAudioTrack& track)
    {
        return track.sequence;
    }
};

} // namespace tss::core

namespace
{

constexpr double kRate = 48000.0;
constexpr int kFade = 240; // kFadeSeconds at 48 kHz
constexpr std::uint64_t kToken = 0x1234;

/** A stereo buffer whose left sample at frame n is n (mod 30000) and whose right sample is its negative. */
struct Pcm
{
    std::vector<std::int16_t> samples;

    explicit Pcm(std::size_t frames)
    {
        samples.resize(frames * 2);
        for (std::size_t n = 0; n < frames; ++n)
        {
            samples[2 * n] = static_cast<std::int16_t>(n % 30000);
            samples[2 * n + 1] = static_cast<std::int16_t>(-static_cast<int>(n % 30000));
        }
    }
};

AudioTrackBuffer bufferOf(const std::shared_ptr<const Pcm>& pcm, double rate = kRate, std::uint64_t token = kToken)
{
    AudioTrackBuffer buffer;
    buffer.owner = pcm;
    buffer.samples = pcm->samples.data();
    buffer.frames = pcm->samples.size() / 2;
    buffer.sampleRate = rate;
    buffer.scoreToken = token;
    return buffer;
}

AudioTrackMapping mappingOf(double offset = 0.0, float gain = 1.0f, std::uint64_t token = kToken)
{
    AudioTrackMapping mapping;
    mapping.playable = true;
    mapping.offsetSeconds = offset;
    mapping.gain = gain;
    mapping.scoreToken = token;
    return mapping;
}

/** The frame that output sample `value` (left channel, gain 1, no fade) came from, modulo 30000 (see Pcm). */
int frameFromSample(float value)
{
    return static_cast<int>(std::lround(value * 32768.0f));
}

/** What frameFromSample gives for frame n. */
int at(int n)
{
    return n % 30000;
}

struct Output
{
    std::vector<float> left, right;
    explicit Output(int n)
        : left(static_cast<std::size_t>(n), 0.0f)
        , right(static_cast<std::size_t>(n), 0.0f)
    {
    }
    float* channels[2] = {nullptr, nullptr};
    float* const* pointers()
    {
        channels[0] = left.data();
        channels[1] = right.data();
        return channels;
    }
};

MetronomeBlock playing(double startSeconds, int samples, double rate = 1.0, std::uint64_t generation = 0)
{
    return MetronomeBlock::continuous(startSeconds, startSeconds + samples * rate / kRate, rate, true, generation);
}

/** Runs consecutive blocks of `blockSize` from `startSeconds` and returns the left channel. */
std::vector<float> run(StandaloneAudioTrack& track, double startSeconds, int blocks, int blockSize = 256)
{
    std::vector<float> all;
    double t = startSeconds;
    for (int b = 0; b < blocks; ++b)
    {
        Output out(blockSize);
        track.process(playing(t, blockSize), out.pointers(), 2, blockSize, kRate);
        all.insert(all.end(), out.left.begin(), out.left.end());
        t += blockSize / kRate;
    }
    return all;
}

} // namespace

TEST_CASE("StandaloneAudioTrack plays the frame of the transport position, after a fade-in", "[audiotrack]")
{
    auto pcm = std::make_shared<const Pcm>(48000);
    StandaloneAudioTrack track;
    track.setBuffer(bufferOf(pcm));
    track.setMapping(mappingOf(0.25)); // audio seconds = score seconds + 0.25

    const auto left = run(track, 0.0, 8);
    // After the fade-in, sample i is frame 12000 + i (0.25 s at 48 kHz).
    for (int i = kFade + 1; i < 8 * 256; i += 97)
        CHECK(frameFromSample(left[static_cast<std::size_t>(i)]) == at(12000 + i));
    // During the fade-in the level rises from 0.
    CHECK(left[0] == 0.0f);
    CHECK(std::abs(left[kFade / 2]) < std::abs(static_cast<float>(12000 + kFade / 2) / 32768.0f));
    CHECK(track.isSounding());
}

TEST_CASE("StandaloneAudioTrack: before and after the audio there is silence", "[audiotrack]")
{
    auto pcm = std::make_shared<const Pcm>(4800); // 0.1 s
    StandaloneAudioTrack track;
    track.setBuffer(bufferOf(pcm));
    track.setMapping(mappingOf(-0.05)); // the audio starts 0.05 s after score position 0

    const auto left = run(track, 0.0, 30, 256); // 0.16 s
    for (int i = 0; i < 2400; ++i)
        CHECK(left[static_cast<std::size_t>(i)] == 0.0f);
    CHECK(frameFromSample(left[2400 + 300]) == 300);
    for (int i = 2400 + 4800 + 1; i < 30 * 256; ++i)
        CHECK(left[static_cast<std::size_t>(i)] == 0.0f);
}

TEST_CASE("StandaloneAudioTrack: consecutive blocks continue without a fade", "[audiotrack]")
{
    auto pcm = std::make_shared<const Pcm>(48000);
    StandaloneAudioTrack track;
    track.setBuffer(bufferOf(pcm));
    track.setMapping(mappingOf());
    // Odd block sizes, the seconds accumulated as the transport does.
    double t = 0.0;
    std::vector<float> left;
    for (int n : {100, 257, 64, 999, 33, 512, 1, 480})
    {
        Output out(n);
        track.process(playing(t, n), out.pointers(), 2, n, kRate);
        left.insert(left.end(), out.left.begin(), out.left.end());
        t += n / kRate;
    }
    for (std::size_t i = kFade + 1; i < left.size(); ++i)
        REQUIRE(frameFromSample(left[i]) == at(static_cast<int>(i)));
}

TEST_CASE("StandaloneAudioTrack: a seek crossfades from the old position to the new one", "[audiotrack]")
{
    auto pcm = std::make_shared<const Pcm>(96000);
    StandaloneAudioTrack track;
    track.setBuffer(bufferOf(pcm));
    track.setMapping(mappingOf());
    run(track, 0.0, 4);

    // Jump to 1 s: the new position fades in while the old one (frame 1024 on) fades out.
    Output out(1024);
    track.process(playing(1.0, 1024), out.pointers(), 2, 1024, kRate);
    const float oldAtStart = 1024.0f / 32768.0f;
    CHECK(out.left[0] == Approx(oldAtStart).margin(1.0e-4)); // all old, no new yet
    for (int i = kFade + 1; i < 1024; i += 50)
        CHECK(frameFromSample(out.left[static_cast<std::size_t>(i)]) == at(48000 + i));
}

TEST_CASE("StandaloneAudioTrack: a wrap of the repeat range starts the range at the sample of the wrap", "[audiotrack]")
{
    auto pcm = std::make_shared<const Pcm>(96000);
    StandaloneAudioTrack track;
    track.setBuffer(bufferOf(pcm));
    track.setMapping(mappingOf());
    run(track, 1.0 - 4 * 256 / kRate, 4); // up to 1.0 s, playing steadily

    // The block wraps after 100 samples back to 0.5 s.
    MetronomeBlock block = playing(1.0, 512);
    block.segmentCount = 2;
    block.segments[0] = TransportSegment{1.0, 1.0 + 100 / kRate, 0.0};
    block.segments[1] = TransportSegment{0.5, 0.5 + 412 / kRate, 100.0};
    Output out(512);
    track.process(block, out.pointers(), 2, 512, kRate);
    for (int i = 0; i < 100; ++i)
        CHECK(frameFromSample(out.left[static_cast<std::size_t>(i)]) == at(48000 + i));
    // After the crossfade, the range start.
    CHECK(frameFromSample(out.left[100 + kFade + 10]) == at(24000 + kFade + 10));
}

TEST_CASE("StandaloneAudioTrack: a count-in is silent, the audio starts with the play head", "[audiotrack]")
{
    auto pcm = std::make_shared<const Pcm>(96000);
    StandaloneAudioTrack track;
    track.setBuffer(bufferOf(pcm));
    track.setMapping(mappingOf());

    // Started with a count-in at 0.5 s: the play head waits there for a whole block, then for 300 samples of the next
    // one, and moves from there (design decision Q6: only the clicks sound during a count-in).
    TransportSegment countIn{0.5, 0.5, 0.0};
    countIn.countIn = true;
    countIn.countInStartBeat = 0.0;
    countIn.countInEndBeat = 0.5;
    countIn.samplesPerBeat = 1024.0;
    countIn.countInBeats = 4;
    MetronomeBlock waiting = playing(0.5, 512);
    waiting.segments[0] = countIn;
    waiting.segments[0].endSeconds = 0.5;
    Output first(512);
    track.process(waiting, first.pointers(), 2, 512, kRate);
    for (float value : first.left)
        REQUIRE(value == 0.0f);
    CHECK_FALSE(track.isSounding());

    MetronomeBlock block = playing(0.5, 1024);
    block.segmentCount = 2;
    block.segments[0] = countIn;
    block.segments[0].countInStartBeat = 0.5;
    block.segments[0].countInEndBeat = 0.5 + 300.0 / 1024.0;
    block.segments[1] = TransportSegment{0.5, 0.5 + 724 / kRate, 300.0, 1.0};
    Output out(1024);
    track.process(block, out.pointers(), 2, 1024, kRate);
    for (int i = 0; i < 300; ++i)
        REQUIRE(out.left[static_cast<std::size_t>(i)] == 0.0f);
    // The play head's position fades in from the end of the count-in.
    CHECK(frameFromSample(out.left[300 + kFade + 10]) == at(24000 + kFade + 10));
    CHECK(track.isSounding());
}

TEST_CASE("StandaloneAudioTrack: a count-in before a pass of the range fades the audio out", "[audiotrack]")
{
    auto pcm = std::make_shared<const Pcm>(96000);
    StandaloneAudioTrack track;
    track.setBuffer(bufferOf(pcm));
    track.setMapping(mappingOf());
    run(track, 1.0 - 4 * 256 / kRate, 4); // up to 1.0 s, playing steadily

    // "Before every pass": the range ends after 100 samples, then the play head waits at its start for the count-in.
    MetronomeBlock block = playing(1.0, 512);
    block.segmentCount = 2;
    block.segments[0] = TransportSegment{1.0, 1.0 + 100 / kRate, 0.0, 1.0};
    block.segments[1] = TransportSegment{0.5, 0.5, 100.0};
    block.segments[1].countIn = true;
    block.segments[1].countInEndBeat = 412.0 / 1024.0;
    block.segments[1].samplesPerBeat = 1024.0;
    block.segments[1].countInBeats = 4;
    Output out(512);
    track.process(block, out.pointers(), 2, 512, kRate);
    for (int i = 0; i < 100; ++i)
        CHECK(frameFromSample(out.left[static_cast<std::size_t>(i)]) == at(48000 + i));
    CHECK(std::abs(out.left[100 + kFade / 2]) < (48100.0f - 30000.0f + kFade) / 32768.0f);
    for (int i = 100 + kFade + 1; i < 512; ++i)
        REQUIRE(out.left[static_cast<std::size_t>(i)] == 0.0f);
    CHECK_FALSE(track.isSounding());
}

TEST_CASE("StandaloneAudioTrack: a wrap that changes the rate (the speed trainer) takes the segment's rate",
          "[audiotrack]")
{
    auto pcm = std::make_shared<const Pcm>(96000);
    StandaloneAudioTrack track;
    track.setBuffer(bufferOf(pcm));
    track.setMapping(mappingOf());

    // From 90 % up to 100 % at the wrap: silent before it (a buffer without a stretch kit reads
    // only at rate 1), the range start after it.
    MetronomeBlock up = playing(1.0, 512, 0.9);
    up.segmentCount = 2;
    up.segments[0] = TransportSegment{1.0, 1.0 + 100 * 0.9 / kRate, 0.0, 0.9};
    up.segments[1] = TransportSegment{0.5, 0.5 + 412 / kRate, 100.0, 1.0};
    Output out(512);
    track.process(up, out.pointers(), 2, 512, kRate);
    for (int i = 0; i < 100; ++i)
        REQUIRE(out.left[static_cast<std::size_t>(i)] == 0.0f);
    CHECK(frameFromSample(out.left[100 + kFade + 10]) == at(24000 + kFade + 10));

    // And back down to 90 % at the next wrap: the audio fades out there.
    MetronomeBlock down = playing(0.5 + 412 / kRate, 512);
    down.segmentCount = 2;
    down.segments[0] = TransportSegment{0.5 + 412 / kRate, 0.5 + 512 / kRate, 0.0, 1.0};
    down.segments[1] = TransportSegment{0.5, 0.5 + 412 * 0.9 / kRate, 100.0, 0.9};
    Output next(512);
    track.process(down, next.pointers(), 2, 512, kRate);
    CHECK(frameFromSample(next.left[50]) == at(24000 + 412 + 50));
    for (int i = 100 + kFade + 1; i < 512; ++i)
        REQUIRE(next.left[static_cast<std::size_t>(i)] == 0.0f);
}

TEST_CASE("StandaloneAudioTrack: stopping fades out instead of cutting", "[audiotrack]")
{
    auto pcm = std::make_shared<const Pcm>(48000);
    StandaloneAudioTrack track;
    track.setBuffer(bufferOf(pcm));
    track.setMapping(mappingOf());
    run(track, 0.0, 4);

    Output out(512);
    track.process(MetronomeBlock::continuous(1024 / kRate, 1024 / kRate, 1.0, false, 0), out.pointers(), 2, 512, kRate);
    CHECK(out.left[0] == Approx(1024.0f / 32768.0f).margin(1.0e-4));
    CHECK(std::abs(out.left[kFade / 2]) < 1100.0f / 32768.0f);
    for (int i = kFade + 1; i < 512; ++i)
        CHECK(out.left[static_cast<std::size_t>(i)] == 0.0f);
    CHECK_FALSE(track.isSounding());
}

TEST_CASE("StandaloneAudioTrack stays silent unless every condition holds", "[audiotrack]")
{
    auto pcm = std::make_shared<const Pcm>(48000);
    const auto silent = [&](auto setup, const MetronomeBlock& block)
    {
        StandaloneAudioTrack track;
        setup(track);
        Output out(512);
        track.process(block, out.pointers(), 2, 512, kRate);
        track.process(block, out.pointers(), 2, 512, kRate);
        return std::all_of(out.left.begin(), out.left.end(), [](float v) { return v == 0.0f; });
    };
    const auto normal = playing(0.5, 512);

    CHECK_FALSE(silent(
        [&](StandaloneAudioTrack& t)
        {
            t.setBuffer(bufferOf(pcm));
            t.setMapping(mappingOf());
        },
        normal));
    CHECK(silent([&](StandaloneAudioTrack&) {}, normal));                               // nothing published
    CHECK(silent([&](StandaloneAudioTrack& t) { t.setMapping(mappingOf()); }, normal)); // no buffer
    CHECK(silent(
        [&](StandaloneAudioTrack& t)
        {
            t.setBuffer(bufferOf(pcm));
            auto m = mappingOf();
            m.playable = false;
            t.setMapping(m);
        },
        normal));
    CHECK(silent(
        [&](StandaloneAudioTrack& t)
        {
            t.setBuffer(bufferOf(pcm, kRate, 7));
            t.setMapping(mappingOf());
        },
        normal)); // the buffer of another score
    CHECK(silent(
        [&](StandaloneAudioTrack& t)
        {
            t.setBuffer(bufferOf(pcm, 44100.0));
            t.setMapping(mappingOf());
        },
        normal)); // another sample rate
    CHECK(silent(
        [&](StandaloneAudioTrack& t)
        {
            t.setBuffer(bufferOf(pcm));
            t.setMapping(mappingOf(0.0, 0.0f));
        },
        normal)); // volume 0
    CHECK(silent(
        [&](StandaloneAudioTrack& t)
        {
            t.setBuffer(bufferOf(pcm));
            t.setMapping(mappingOf());
        },
        playing(0.5, 512, 0.5))); // 50 % without stretchers
    CHECK(silent(
        [&](StandaloneAudioTrack& t)
        {
            t.setBuffer(bufferOf(pcm));
            auto m = mappingOf();
            m.validFromSeekGeneration = 3;
            t.setMapping(m);
        },
        playing(0.5, 512, 1.0, 2))); // the seek it waits for is not applied yet
    CHECK(silent(
        [&](StandaloneAudioTrack& t)
        {
            t.setBuffer(bufferOf(pcm));
            auto m = mappingOf();
            m.offsetSeconds = std::numeric_limits<double>::quiet_NaN();
            t.setMapping(m);
        },
        normal));
}

TEST_CASE("StandaloneAudioTrack: one output channel gets the average of left and right", "[audiotrack]")
{
    auto pcm = std::make_shared<const Pcm>(48000); // right = -left: the average is 0
    StandaloneAudioTrack track;
    track.setBuffer(bufferOf(pcm));
    track.setMapping(mappingOf());
    std::vector<float> mono(512, 0.25f);
    float* channels[1] = {mono.data()};
    track.process(playing(0.0, 512), channels, 1, 512, kRate);
    for (float v : mono)
        CHECK(v == Approx(0.25f));
}

TEST_CASE("StandaloneAudioTrack: a write in progress costs new audio, never a stale read", "[audiotrack]")
{
    auto pcm = std::make_shared<const Pcm>(48000);
    StandaloneAudioTrack track;
    track.setBuffer(bufferOf(pcm));
    track.setMapping(mappingOf());
    run(track, 0.0, 4);
    auto& sequence = StandaloneAudioTrackTestAccess::sequence(track);
    const auto saved = sequence.load();
    sequence.store(saved + 1); // stuck "write in progress"
    Output out(512);
    track.process(playing(1024 / kRate, 512), out.pointers(), 2, 512, kRate);
    // The previous block's buffer fades out within this block; nothing after the fade.
    for (int i = kFade + 1; i < 512; ++i)
        CHECK(out.left[static_cast<std::size_t>(i)] == 0.0f);
    sequence.store(saved);
}

TEST_CASE("StandaloneAudioTrack: a replaced buffer is released only after the audio has moved on", "[audiotrack]")
{
    auto first = std::make_shared<const Pcm>(4800);
    std::weak_ptr<const Pcm> watch = first;
    StandaloneAudioTrack track;
    track.setAudioRunning(true);
    track.setBuffer(bufferOf(first));
    track.setMapping(mappingOf());
    first.reset();
    run(track, 0.0, 1);

    track.setBuffer(bufferOf(std::make_shared<const Pcm>(4800)));
    CHECK(track.retiredCount() == 1);
    CHECK_FALSE(watch.expired());
    run(track, 0.0, 1);
    track.collectRetired();
    CHECK_FALSE(watch.expired()); // one block of margin
    run(track, 0.0, 1);
    track.collectRetired();
    CHECK(watch.expired());

    // A stopped device lets go at once.
    auto third = std::make_shared<const Pcm>(4800);
    std::weak_ptr<const Pcm> watchThird = third;
    track.setBuffer(bufferOf(third));
    third.reset();
    track.setAudioRunning(false);
    track.setBuffer({});
    CHECK(watchThird.expired());
}

TEST_CASE("StandaloneAudioTrack: the audio thread reads only live buffers while they are replaced", "[audiotrack]")
{
    StandaloneAudioTrack track;
    track.setAudioRunning(true);
    track.setMapping(mappingOf());
    std::atomic<bool> stop{false};
    std::atomic<bool> bad{false};
    std::thread audio(
        [&]
        {
            double t = 0.0;
            Output out(64);
            while (!stop.load())
            {
                std::fill(out.left.begin(), out.left.end(), 0.0f);
                track.process(playing(t, 64), out.pointers(), 2, 64, kRate);
                t = std::fmod(t + 64 / kRate, 0.9); // jumps back now and then: crossfades with tails
                for (float v : out.left)
                    if (!std::isfinite(v) || std::abs(v) > 2.0f)
                        bad.store(true);
            }
        });
    for (int i = 0; i < 400; ++i)
    {
        track.setBuffer(bufferOf(std::make_shared<const Pcm>(48000 + i)));
        track.collectRetired();
        std::this_thread::yield();
    }
    stop.store(true);
    audio.join();
    CHECK_FALSE(bad.load());
    track.setAudioRunning(false);
    track.collectRetired();
    CHECK(track.retiredCount() == 0);
}

TEST_CASE("StandaloneAudioTrack: a new run of the device forgets the positions of the last one", "[audiotrack]")
{
    // A buffer that is released while the device is stopped must never be read again (a fading tail of the last block).
    auto pcm = std::make_shared<Pcm>(48000);
    std::weak_ptr<Pcm> watch = pcm;
    StandaloneAudioTrack track;
    track.setAudioRunning(true);
    track.setBuffer(bufferOf(pcm));
    track.setMapping(mappingOf());
    pcm.reset();
    run(track, 0.0, 4); // playing: the last block leaves a read position on the buffer

    track.setAudioRunning(false); // the device stops
    track.setBuffer({});          // another score while it is stopped: released at once
    track.collectRetired();
    REQUIRE(watch.expired());

    track.setAudioRunning(true); // the device starts again
    Output out(512);
    track.process(playing(1024 / kRate, 512), out.pointers(), 2, 512, kRate);
    CHECK(std::all_of(out.left.begin(), out.left.end(), [](float v) { return v == 0.0f; }));
    CHECK_FALSE(track.isSounding());
}

TEST_CASE("StandaloneAudioTrack: a block without samples ends what was playing", "[audiotrack]")
{
    auto pcm = std::make_shared<const Pcm>(48000);
    StandaloneAudioTrack track;
    track.setBuffer(bufferOf(pcm));
    track.setMapping(mappingOf());
    run(track, 0.0, 4);
    track.process(playing(1024 / kRate, 0), nullptr, 2, 0, kRate);
    CHECK_FALSE(track.isSounding());
    // The next block starts afresh (a fade-in from silence, no tail of the old position).
    Output out(512);
    track.process(playing(1024 / kRate, 512), out.pointers(), 2, 512, kRate);
    CHECK(out.left[0] == 0.0f);
    CHECK(frameFromSample(out.left[kFade + 5]) == at(1024 + kFade + 5));
}

TEST_CASE("StandaloneAudioTrack: silent from the end of the free bars on", "[audiotrack]")
{
    auto pcm = std::make_shared<const Pcm>(48000);
    StandaloneAudioTrack track;
    track.setBuffer(bufferOf(pcm));
    auto mapping = mappingOf(0.25);
    mapping.endSeconds = 0.02; // score seconds: frame 960 of the score, 12960 of the audio
    track.setMapping(mapping);
    const auto left = run(track, 0.0, 8);
    CHECK(frameFromSample(left[500]) == at(12500));
    for (std::size_t i = 960; i < left.size(); ++i)
        REQUIRE(left[i] == 0.0f);
}

TEST_CASE("Audio track settings and gain", "[audiotrack]")
{
    AudioTrackSettings s;
    CHECK(s.enabled);
    CHECK(s.volume == kDefaultAudioTrackVolume);
    s.volume = std::numeric_limits<double>::quiet_NaN();
    CHECK(sanitizedAudioTrack(s).volume == kDefaultAudioTrackVolume);
    s.volume = 3.0;
    CHECK(sanitizedAudioTrack(s).volume == 1.0);
    CHECK(audioTrackGain(0.0) == 0.0f);
    CHECK(audioTrackGain(1.0) == Approx(1.0f));
}

TEST_CASE("audioBlocker and audioStatusLine", "[audiotrack]")
{
    AudioConditions c;
    c.aligned = true;
    CHECK(audioBlocker(c) == AudioBlocker::None);
    c.aligned = false;
    CHECK(audioBlocker(c) == AudioBlocker::NoSyncPoints);
    c.expandRepeats = false;
    CHECK(audioBlocker(c) == AudioBlocker::NeedsExpandRepeats);
    c.tempoFromScore = false;
    CHECK(audioBlocker(c) == AudioBlocker::NeedsTempoScore);
    c.enabled = false;
    CHECK(audioBlocker(c) == AudioBlocker::SwitchedOff);

    const AudioLoadStatus ready{AudioLoadState::Ready, "WAV \xC2\xB7 48 kHz \xC2\xB7 3:58"};
    CHECK(audioStatusLine(ready, AudioBlocker::None, 14) ==
          "WAV \xC2\xB7 48 kHz \xC2\xB7 3:58 \xC2\xB7 14 sync points");
    CHECK(audioStatusLine(ready, AudioBlocker::None, 1) == "WAV \xC2\xB7 48 kHz \xC2\xB7 3:58 \xC2\xB7 1 sync point");
    CHECK(audioStatusLine(ready, AudioBlocker::SwitchedOff, 2).ends_with(" \xC2\xB7 off"));
    CHECK(audioStatusLine(ready, AudioBlocker::None, 2, 0.7).ends_with(" \xC2\xB7 time-stretched to 70% (pitch kept)"));
    CHECK(audioStatusLine(ready, AudioBlocker::NeedsTempoScore, 2) == "Audio needs Tempo: Score");
    CHECK(audioStatusLine(ready, AudioBlocker::NeedsExpandRepeats, 2) == "Audio needs Expand repeats");
    CHECK(audioStatusLine({AudioLoadState::NoTrack, {}}, AudioBlocker::None, 0) == "This file has no audio track");
    CHECK(audioStatusLine({AudioLoadState::Failed, "This audio format (AAC / M4A) is not supported yet."},
                          AudioBlocker::None, 0) == "This audio format (AAC / M4A) is not supported yet.");

    CHECK(audioStatusLine({AudioLoadState::NeedsLicense, {}}, AudioBlocker::None, 0) ==
          "The audio track needs a license (the trial has ended)");
    const auto locked = audioPanelText({AudioLoadState::NeedsLicense, {}}, AudioBlocker::None, 0);
    CHECK_FALSE(locked.available);
    CHECK_FALSE(locked.playable);
    CHECK(locked.warning);

    CHECK(formatAudioDuration(238.4) == "3:58");
    CHECK(formatAudioDuration(3725.0) == "1:02:05");
    CHECK(formatAudioDuration(-1.0) == "0:00");
    CHECK(formatAudioDuration(std::numeric_limits<double>::infinity()) == "0:00");
}

TEST_CASE("audioPanelText: what the Audio track section shows", "[audiotrack]")
{
    const AudioLoadStatus ready{AudioLoadState::Ready, "WAV \xC2\xB7 48 kHz \xC2\xB7 3:58"};

    SECTION("loaded audio that plays: the format, no state")
    {
        const auto text = audioPanelText(ready, AudioBlocker::None, 14);
        CHECK(text.available);
        CHECK(text.playable);
        CHECK(text.format == "WAV \xC2\xB7 48 kHz \xC2\xB7 3:58 \xC2\xB7 14 sync points");
        CHECK(text.state.empty());
        CHECK_FALSE(text.warning);
    }
    SECTION("switched off: still playable (the icon is dimmed by the switch), no state")
    {
        const auto text = audioPanelText(ready, AudioBlocker::SwitchedOff, 1);
        CHECK(text.available);
        CHECK(text.playable);
        CHECK(text.format.ends_with("1 sync point"));
        CHECK(text.state.empty());
    }
    SECTION("a blocker: the format and a warning")
    {
        const auto text = audioPanelText(ready, AudioBlocker::NeedsTempoScore, 3);
        CHECK(text.available);
        CHECK_FALSE(text.playable);
        CHECK_FALSE(text.format.empty());
        CHECK(text.state == "Audio needs Tempo: Score");
        CHECK(text.warning);
        CHECK(audioPanelText(ready, AudioBlocker::NeedsTempoScore, 3, 0.7).state == "Audio needs Tempo: Score");
    }
    SECTION("another speed: time-stretched, not a warning; switched off says nothing")
    {
        const auto text = audioPanelText(ready, AudioBlocker::None, 3, 0.7);
        CHECK(text.playable);
        CHECK(text.state == "Time-stretched to 70% (pitch kept)");
        CHECK_FALSE(text.warning);
        CHECK(audioPanelText(ready, AudioBlocker::SwitchedOff, 3, 0.7).state.empty());
        CHECK(audioPanelText(ready, AudioBlocker::None, 3, 1.0).state.empty());
    }
    SECTION("loading: the switch and the volume can be set already")
    {
        const auto text = audioPanelText({AudioLoadState::Loading, {}}, AudioBlocker::None, 3);
        CHECK(text.available);
        CHECK(text.format.empty());
        CHECK(text.state == "Loading the audio track\xE2\x80\xA6");
        CHECK_FALSE(text.warning);
    }
    SECTION("no audio: a dimmed section with one line")
    {
        const auto text = audioPanelText({AudioLoadState::NoTrack, {}}, AudioBlocker::None, 0);
        CHECK_FALSE(text.available);
        CHECK_FALSE(text.playable);
        CHECK(text.format.empty());
        CHECK(text.state == "This file has no audio track");
        CHECK_FALSE(text.warning);
    }
    SECTION("audio that cannot be used: a dimmed section with a warning")
    {
        const auto failed = audioPanelText(
            {AudioLoadState::Failed, "This audio format (AAC / M4A) is not supported yet."}, AudioBlocker::None, 2);
        CHECK_FALSE(failed.available);
        CHECK(failed.state == "This audio format (AAC / M4A) is not supported yet.");
        CHECK(failed.warning);
        CHECK(audioPanelText({AudioLoadState::NotLocal, {}}, AudioBlocker::None, 0).warning);
        CHECK(audioPanelText({AudioLoadState::NotEmbedded, {}}, AudioBlocker::None, 0).warning);
    }
}

TEST_CASE("StandaloneAudioTrack: an unusable end of the free bars keeps the audio silent", "[audiotrack]")
{
    auto pcm = std::make_shared<const Pcm>(48000);
    for (const double end : {std::numeric_limits<double>::quiet_NaN(), -std::numeric_limits<double>::infinity()})
    {
        StandaloneAudioTrack track;
        track.setBuffer(bufferOf(pcm));
        auto mapping = mappingOf();
        mapping.endSeconds = end;
        track.setMapping(mapping);
        CHECK_FALSE(track.mapping().playable);
        const auto left = run(track, 0.0, 4);
        CHECK(std::all_of(left.begin(), left.end(), [](float v) { return v == 0.0f; }));
    }
}

// ------------------------------------------------------------------------------------------------
// Time-stretching (PR 7), with a stretcher that records what it is given
// ------------------------------------------------------------------------------------------------

namespace
{

/** A TimeStretcher that outputs a constant and records its input (the frame number is in each left sample, see Pcm). */
struct RecordingStretcher final : TimeStretcher
{
    int starts = 0;
    int lastStartCount = 0;
    int firstStartFrame = -1; // frame (mod 30000) of the first and the last sample given to start()
    int lastStartFrame = -1;
    int lastProcessFrame = -1;
    long long inputFed = 0;
    long long outputMade = 0;

    int inputLatency() const noexcept override
    {
        return 300;
    }
    int outputLatency() const noexcept override
    {
        return 200;
    }
    void start(const float* const* input, int count) noexcept override
    {
        ++starts;
        lastStartCount = count;
        firstStartFrame = count > 0 ? static_cast<int>(std::lround(input[0][0] * 32768.0f)) : -1;
        lastStartFrame = count > 0 ? static_cast<int>(std::lround(input[0][count - 1] * 32768.0f)) : -1;
    }
    void process(const float* const* input, int count, float* const* output, int outputSamples) noexcept override
    {
        if (count > 0)
            lastProcessFrame = static_cast<int>(std::lround(input[0][count - 1] * 32768.0f));
        inputFed += count;
        outputMade += outputSamples;
        for (int i = 0; i < outputSamples; ++i)
        {
            output[0][i] = 0.25f;
            output[1][i] = 0.25f;
        }
    }
};

struct StretchSetup
{
    std::shared_ptr<const Pcm> pcm = std::make_shared<const Pcm>(96000);
    std::shared_ptr<AudioStretchKit> kit = std::make_shared<AudioStretchKit>();
    RecordingStretcher* first = nullptr;
    RecordingStretcher* second = nullptr;

    StretchSetup()
    {
        auto a = std::make_unique<RecordingStretcher>();
        auto b = std::make_unique<RecordingStretcher>();
        first = a.get();
        second = b.get();
        kit->stretchers[0] = std::move(a);
        kit->stretchers[1] = std::move(b);
        REQUIRE(kit->prepare());
    }

    AudioTrackBuffer buffer() const
    {
        auto b = bufferOf(pcm);
        b.stretch = kit.get();
        return b;
    }
};

std::vector<float> runAt(StandaloneAudioTrack& track, double startSeconds, int blocks, double rate, int blockSize = 256)
{
    std::vector<float> all;
    double t = startSeconds;
    for (int b = 0; b < blocks; ++b)
    {
        Output out(blockSize);
        track.process(playing(t, blockSize, rate), out.pointers(), 2, blockSize, kRate);
        all.insert(all.end(), out.left.begin(), out.left.end());
        t += blockSize * rate / kRate;
    }
    return all;
}

} // namespace

TEST_CASE("StandaloneAudioTrack stretches at another rate, its latency taken out", "[audiotrack][stretch]")
{
    StretchSetup setup;
    StandaloneAudioTrack track;
    track.setBuffer(setup.buffer());
    track.setMapping(mappingOf(0.25)); // audio = score + 0.25 s

    // Start at score 0.0 (audio frame 12000) at 50 %: the stretcher starts on the audio from frame 12000, as much as
    // start() takes at 50 %: inputLatency + 0.5 * outputLatency = 300 + 100.
    const auto left = runAt(track, 0.0, 40, 0.5);
    CHECK(setup.first->starts == 1);
    CHECK(setup.first->lastStartCount == 400);
    CHECK(setup.first->firstStartFrame == at(12000));
    CHECK(setup.first->lastStartFrame == at(12399));
    // 40 blocks of 256 at 50 %: about 5120 frames of input after that, the last one 12400 + 5120 - 1.
    CHECK(setup.first->outputMade == 40 * 256);
    CHECK(std::abs(setup.first->inputFed - 5120) <= 1);
    CHECK(std::abs(setup.first->lastProcessFrame - at(12400 + 5120 - 1)) <= 1);
    // After the fade-in the stretcher's output plays at the gain.
    CHECK(left[1000] == Approx(0.25f));
    CHECK(left[0] == 0.0f);
    CHECK(setup.second->starts == 0);
}

TEST_CASE("StandaloneAudioTrack: another stretched rate starts the other stretcher", "[audiotrack][stretch]")
{
    StretchSetup setup;
    StandaloneAudioTrack track;
    track.setBuffer(setup.buffer());
    track.setMapping(mappingOf());
    runAt(track, 0.0, 20, 0.5); // position 2560 frames
    runAt(track, 2560 / kRate, 20, 0.75);
    CHECK(setup.first->starts == 1);
    CHECK(setup.second->starts == 1); // a jump at the same position, at the new rate
    CHECK(setup.second->firstStartFrame == at(2560));
    CHECK(setup.second->lastStartCount == 450); // 300 + 0.75 * 200
    // The position is 2560 + 3840 = 6400; the input runs ahead by outputLatency * 0.75 + inputLatency = 450.
    CHECK(std::abs(setup.second->lastProcessFrame - at(6400 + 450 - 1)) <= 1);
}

TEST_CASE("StandaloneAudioTrack: going from 100 % to another rate crossfades into the stretcher",
          "[audiotrack][stretch]")
{
    StretchSetup setup;
    StandaloneAudioTrack track;
    track.setBuffer(setup.buffer());
    track.setMapping(mappingOf());
    run(track, 0.0, 4); // direct, frame 1024

    Output out(512);
    track.process(playing(1024 / kRate, 512, 0.5), out.pointers(), 2, 512, kRate);
    CHECK(setup.first->starts == 1);
    CHECK(setup.first->firstStartFrame == at(1024));
    // The first sample is the direct audio fading out (frame 1024) plus nothing of the stretcher yet.
    CHECK(out.left[0] == Approx(1024.0f / 32768.0f).margin(1.0e-4));
    // After the fade only the stretcher plays.
    CHECK(out.left[400] == Approx(0.25f));

    // And back to 100 %: direct again (a direct frame after the fade).
    Output back(512);
    const double position = (1024 + 256) / kRate; // 512 samples at 50 %
    track.process(playing(position, 512, 1.0), back.pointers(), 2, 512, kRate);
    CHECK(frameFromSample(back.left[400]) == at(1024 + 256 + 400));
}

TEST_CASE("StandaloneAudioTrack: a jump while stretched uses the other stretcher for the new position",
          "[audiotrack][stretch]")
{
    StretchSetup setup;
    StandaloneAudioTrack track;
    track.setBuffer(setup.buffer());
    track.setMapping(mappingOf());
    runAt(track, 0.0, 8, 0.5);
    CHECK(setup.first->starts == 1);

    runAt(track, 1.0, 1, 0.5); // a seek to 1 s
    CHECK(setup.second->starts == 1);
    CHECK(setup.second->firstStartFrame == at(48000));
    const auto fedByOld = setup.first->inputFed;
    runAt(track, 1.0 + 256 * 0.5 / kRate, 4, 0.5);
    CHECK(setup.first->inputFed == fedByOld); // the old one faded out within the jump's block

    runAt(track, 0.3, 1, 0.5); // another jump: back to the first stretcher
    CHECK(setup.first->starts == 2);
}

TEST_CASE("StandaloneAudioTrack: a wrap of the speed trainer restretches at the segment's rate",
          "[audiotrack][stretch]")
{
    StretchSetup setup;
    StandaloneAudioTrack track;
    track.setBuffer(setup.buffer());
    track.setMapping(mappingOf());
    runAt(track, 1.0 - 8 * 256 * 0.8 / kRate, 8, 0.8); // up to 1.0 s at 80 %
    CHECK(setup.first->starts == 1);

    // The range wraps after 100 samples back to 0.5 s and the trainer raises the speed to 85 % there: the other
    // stretcher starts at the range start, at the new rate (inputLatency + 0.85 * outputLatency = 470).
    MetronomeBlock block = playing(1.0, 512, 0.8);
    block.segmentCount = 2;
    block.segments[0] = TransportSegment{1.0, 1.0 + 100 * 0.8 / kRate, 0.0, 0.8};
    block.segments[1] = TransportSegment{0.5, 0.5 + 412 * 0.85 / kRate, 100.0, 0.85};
    Output out(512);
    track.process(block, out.pointers(), 2, 512, kRate);
    CHECK(setup.first->starts == 1);
    CHECK(setup.second->starts == 1);
    CHECK(setup.second->firstStartFrame == at(24000));
    CHECK(setup.second->lastStartCount == 470);
    CHECK(out.left[450] == Approx(0.25f));

    // Up to 100 % at the next wrap: direct reading of the range start after the crossfade.
    MetronomeBlock up = playing(0.5 + 412 * 0.85 / kRate, 512, 0.85);
    up.segmentCount = 2;
    up.segments[0] = TransportSegment{0.5 + 412 * 0.85 / kRate, 0.5 + 512 * 0.85 / kRate, 0.0, 0.85};
    up.segments[1] = TransportSegment{0.5, 0.5 + 412 / kRate, 100.0, 1.0};
    Output next(512);
    track.process(up, next.pointers(), 2, 512, kRate);
    CHECK(frameFromSample(next.left[100 + kFade + 10]) == at(24000 + kFade + 10));
}

TEST_CASE("StandaloneAudioTrack: a count-in while stretched fades the stretcher out", "[audiotrack][stretch]")
{
    StretchSetup setup;
    StandaloneAudioTrack track;
    track.setBuffer(setup.buffer());
    track.setMapping(mappingOf());
    runAt(track, 1.0 - 8 * 256 * 0.5 / kRate, 8, 0.5); // up to 1.0 s at 50 %

    // "Before every pass" at a wrap after 100 samples: the play head waits at the range start for the count-in.
    MetronomeBlock block = playing(1.0, 512, 0.5);
    block.segmentCount = 2;
    block.segments[0] = TransportSegment{1.0, 1.0 + 100 * 0.5 / kRate, 0.0, 0.5};
    block.segments[1] = TransportSegment{0.5, 0.5, 100.0};
    block.segments[1].countIn = true;
    block.segments[1].countInEndBeat = 412.0 / 1024.0;
    block.segments[1].samplesPerBeat = 1024.0;
    block.segments[1].countInBeats = 4;
    Output out(512);
    track.process(block, out.pointers(), 2, 512, kRate);
    CHECK(out.left[50] == Approx(0.25f));
    for (int i = 100 + kFade + 1; i < 512; ++i)
        REQUIRE(out.left[static_cast<std::size_t>(i)] == 0.0f);
    CHECK(setup.second->starts == 0); // nothing new starts during the count-in
    CHECK_FALSE(track.isSounding());
}

TEST_CASE("StandaloneAudioTrack: stretched audio is silent after the end of the free bars", "[audiotrack][stretch]")
{
    StretchSetup setup;
    StandaloneAudioTrack track;
    track.setBuffer(setup.buffer());
    auto mapping = mappingOf();
    mapping.endSeconds = 0.05; // frame 2400
    track.setMapping(mapping);
    runAt(track, 0.0, 40, 0.5);
    // The input it is fed stops at frame 2400 (silence after it).
    CHECK(setup.first->lastProcessFrame == 0);
}
