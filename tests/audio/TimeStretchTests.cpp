// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// Time-stretching the audio track with Signalsmith Stretch (embedded audio PR 7): no allocation on the audio thread,
// the latency taken out (stretched audio lines up with the transport), the pitch kept, and the CPU cost.

#include "AllocationCounter.h"

#include "audio/SignalsmithTimeStretcher.h"
#include "core/sync/StandaloneAudioTrack.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <juce_core/juce_core.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <memory>
#include <numbers>
#include <random>
#include <vector>

using namespace tss;
using Catch::Approx;

namespace
{

constexpr double kRate = 48000.0;

/** Mono content in stereo int16, as AudioTrackService hands it over. */
struct Pcm
{
    std::vector<std::int16_t> samples;
};

std::shared_ptr<Pcm> makePcm(std::size_t frames, const std::function<float(std::size_t)>& value)
{
    auto pcm = std::make_shared<Pcm>();
    pcm->samples.resize(frames * 2);
    for (std::size_t n = 0; n < frames; ++n)
    {
        const auto v = static_cast<std::int16_t>(std::lrint(std::clamp(value(n), -1.0f, 1.0f) * 32767.0f));
        pcm->samples[2 * n] = v;
        pcm->samples[2 * n + 1] = v;
    }
    return pcm;
}

struct Track
{
    std::shared_ptr<Pcm> pcm;
    std::shared_ptr<core::AudioStretchKit> kit = audio::makeStretchKit(kRate);
    core::StandaloneAudioTrack track;

    explicit Track(std::shared_ptr<Pcm> content, double offsetSeconds = 0.0)
        : pcm(std::move(content))
    {
        REQUIRE(kit != nullptr);
        core::AudioTrackBuffer buffer;
        buffer.owner = pcm;
        buffer.samples = pcm->samples.data();
        buffer.frames = pcm->samples.size() / 2;
        buffer.sampleRate = kRate;
        buffer.scoreToken = 1;
        buffer.stretch = kit.get();
        track.setBuffer(buffer);
        core::AudioTrackMapping mapping;
        mapping.playable = true;
        mapping.gain = 1.0f;
        mapping.scoreToken = 1;
        mapping.offsetSeconds = offsetSeconds;
        track.setMapping(mapping);
    }

    /** Plays `blocks` blocks of `blockSize` at `rate` from score second `start` into `left` / `right` (big enough). */
    void playInto(std::vector<float>& left, std::vector<float>& right, double start, int blocks, double rate,
                  int blockSize = 256)
    {
        std::fill(left.begin(), left.end(), 0.0f);
        std::fill(right.begin(), right.end(), 0.0f);
        double t = start;
        for (int b = 0; b < blocks; ++b)
        {
            float* channels[2] = {left.data() + b * blockSize, right.data() + b * blockSize};
            const auto block = core::MetronomeBlock::continuous(t, t + blockSize * rate / kRate, rate, true, 0);
            track.process(block, channels, 2, blockSize, kRate);
            t += blockSize * rate / kRate;
        }
    }

    /** The same into new arrays; returns the left channel. */
    std::vector<float> play(double start, int blocks, double rate, int blockSize = 256)
    {
        std::vector<float> left(static_cast<std::size_t>(blocks * blockSize), 0.0f);
        std::vector<float> right(left.size(), 0.0f);
        playInto(left, right, start, blocks, rate, blockSize);
        return left;
    }
};

/** Short bursts every `interval` seconds (a click track). */
std::shared_ptr<Pcm> clickTrack(double seconds, double interval)
{
    const auto frames = static_cast<std::size_t>(seconds * kRate);
    return makePcm(frames,
                   [&](std::size_t n)
                   {
                       const double t = static_cast<double>(n) / kRate;
                       const double phase = std::fmod(t, interval);
                       return phase < 0.004 ? static_cast<float>(0.8 * std::sin(2.0 * std::numbers::pi * 2000.0 * t))
                                            : 0.0f;
                   });
}

/** Sample indices where the envelope of `x` rises over `threshold` (at least `gap` apart). */
std::vector<std::size_t> onsets(const std::vector<float>& x, float threshold, std::size_t gap)
{
    std::vector<std::size_t> found;
    for (std::size_t i = 0; i < x.size(); ++i)
        if (std::abs(x[i]) > threshold && (found.empty() || i - found.back() > gap))
            found.push_back(i);
    return found;
}

} // namespace

TEST_CASE("Signalsmith stretcher: start and process never allocate", "[stretch][realtime]")
{
    auto kit = audio::makeStretchKit(kRate);
    REQUIRE(kit != nullptr);
    std::mt19937 random(7);
    std::uniform_real_distribution<float> noise(-0.5f, 0.5f);
    std::vector<float> inL(static_cast<std::size_t>(kit->inputCapacity)), inR(inL.size());
    std::vector<float> outL(core::AudioStretchKit::kChunkSamples), outR(outL.size());
    for (std::size_t i = 0; i < inL.size(); ++i)
    {
        inL[i] = noise(random);
        inR[i] = noise(random);
    }
    const float* in[2] = {inL.data(), inR.data()};
    float* out[2] = {outL.data(), outR.data()};
    auto& stretcher = *kit->stretchers[0];

    tss::test::ScopedAllocationCount allocations;
    for (int round = 0; round < 3; ++round)
    {
        stretcher.start(in, std::min(kit->inputCapacity, stretcher.startLength(0.5 + round * 0.7)));
        for (int i = 0; i < 400; ++i)
        {
            const int n = 1 + (i * 37) % core::AudioStretchKit::kChunkSamples;
            const double rate = 0.1 + (i % 19) * 0.1;
            const int count = std::min(kit->inputCapacity, static_cast<int>(n * rate) + (i % 3));
            if (i % 50 == 0) // silence too (the stretcher has a separate path for it)
                std::fill(inL.begin(), inL.begin() + count, 0.0f);
            stretcher.process(in, count, out, n);
        }
    }
    CHECK(allocations.count() == 0);
}

TEST_CASE("StandaloneAudioTrack with Signalsmith: the audio thread path never allocates", "[stretch][realtime]")
{
    Track t(clickTrack(20.0, 0.25));
    t.play(0.0, 4, 1.0); // let the first records and positions settle

    std::vector<float> left(50 * 256), right(50 * 256); // the test's own buffers, before counting
    tss::test::ScopedAllocationCount allocations;
    t.playInto(left, right, 0.02, 50, 0.6); // into stretching (a crossfade from the direct reading)
    t.playInto(left, right, 5.0, 50, 0.6);  // a seek while stretched (the other stretcher)
    t.playInto(left, right, 5.0 + 50 * 256 * 0.6 / kRate, 50, 1.4); // another rate: a jump onto the first again
    t.playInto(left, right, 10.0, 50, 1.0);                         // back to direct
    t.playInto(left, right, 0.5, 50, 0.25, 64);                     // small blocks, slow
    CHECK(allocations.count() == 0);
}

namespace
{

/**
 * Every onset lies within 5 ms of a multiple of `period` output samples (the click times at the transport position).
 * The onset is where the level first crosses a threshold: the stretcher smears a click a few ms ahead of itself
 * (about 3.7 ms at 50 %), so this is a little early by nature.
 */
void checkOnGrid(const std::vector<std::size_t>& found, double period)
{
    REQUIRE(found.size() >= 5);
    for (const auto onset : found)
    {
        const double nearest = std::round(static_cast<double>(onset) / period) * period;
        CAPTURE(onset, nearest);
        CHECK(std::abs(static_cast<double>(onset) - nearest) < 0.005 * kRate); // within 5 ms
    }
}

} // namespace

TEST_CASE("Stretched audio lines up with the transport (latency taken out)", "[stretch]")
{
    // Clicks every 0.25 s of audio, from audio time 0. Played at 50 % from score 0 they come every 0.5 s of output, at
    // the samples where the transport is at their audio time.
    Track slow(clickTrack(20.0, 0.25));
    const auto left = slow.play(0.0, 600, 0.5); // 3.2 s of output
    checkOnGrid(onsets(left, 0.1f, static_cast<std::size_t>(0.1 * kRate)), 0.25 / 0.5 * kRate);

    // From audio 3.0 s (a click) at 150 %: every 0.25 / 1.5 s of output.
    Track fast(clickTrack(20.0, 0.25));
    const auto left2 = fast.play(3.0, 400, 1.5);
    checkOnGrid(onsets(left2, 0.1f, static_cast<std::size_t>(0.05 * kRate)), 0.25 / 1.5 * kRate);

    // With an offset (audio = score + 0.1 s): the click at audio 0.25 s is at score 0.15 s, i.e. output 0.3 s at 50 %.
    Track offset(clickTrack(20.0, 0.25), 0.1);
    const auto left3 = offset.play(0.0, 600, 0.5);
    std::vector<std::size_t> shifted;
    for (const auto onset : onsets(left3, 0.1f, static_cast<std::size_t>(0.1 * kRate)))
        if (onset + static_cast<std::size_t>(0.2 * kRate) < left3.size())
            shifted.push_back(onset + static_cast<std::size_t>(0.2 * kRate)); // 0.1 s of audio = 0.2 s of output
    checkOnGrid(shifted, 0.25 / 0.5 * kRate);
}

TEST_CASE("Stretched audio: the first click after a jump is there, in time", "[stretch]")
{
    // A click at the very position the transport jumps to (the start of a repeat range, a resume): it must not be lost
    // or late (the stretcher computes its pre-roll when it starts).
    for (const double rate : {0.5, 0.75, 1.5})
    {
        CAPTURE(rate);
        Track t(clickTrack(20.0, 0.25));
        t.play(0.0, 20, rate);                   // playing somewhere
        const auto left = t.play(2.0, 40, rate); // a jump to audio 2.0 s, a click
        const auto found = onsets(left, 0.1f, static_cast<std::size_t>(0.05 * kRate));
        REQUIRE_FALSE(found.empty());
        CHECK(found.front() < static_cast<std::size_t>(0.003 * kRate)); // the click of the jump's position, at once
        if (found.size() >= 5)
            checkOnGrid(found, 0.25 / rate * kRate);
    }
}

TEST_CASE("Stretched audio: a stretcher that starts again keeps nothing of where it was", "[stretch]")
{
    // A tone, then two jumps into silence: the second jump starts the first stretcher again, which held the tone.
    const auto frames = static_cast<std::size_t>(20 * kRate);
    Track t(makePcm(
        frames, [&](std::size_t n)
        { return n < frames / 2 ? 0.5f * std::sin(2.0f * std::numbers::pi_v<float> * 440.0f * n / 48000.0f) : 0.0f; }));
    t.play(1.0, 40, 0.6);                    // the tone (first stretcher)
    t.play(15.0, 40, 0.6);                   // silence (second stretcher; the first fades out)
    const auto left = t.play(17.0, 40, 0.6); // silence again: the first stretcher, started again
    double energy = 0.0;
    for (std::size_t i = static_cast<std::size_t>(0.006 * kRate); i < left.size(); ++i)
        energy += left[i] * left[i];
    const double rms = std::sqrt(energy / static_cast<double>(left.size()));
    CHECK(rms < 1.0e-4);
}

TEST_CASE("Stretched audio keeps its pitch", "[stretch]")
{
    // A 440 Hz tone at 60 %: still about 440 crossings pairs per second of output.
    Track t(makePcm(static_cast<std::size_t>(10 * kRate), [](std::size_t n)
                    { return 0.5f * std::sin(2.0f * std::numbers::pi_v<float> * 440.0f * n / 48000.0f); }));
    const auto left = t.play(0.0, 400, 0.6);
    // Count the upward zero crossings in a steady second (after the start).
    const std::size_t from = static_cast<std::size_t>(0.5 * kRate), to = from + static_cast<std::size_t>(kRate);
    int crossings = 0;
    for (std::size_t i = from + 1; i < to; ++i)
        if (left[i - 1] < 0.0f && left[i] >= 0.0f)
            ++crossings;
    CHECK(crossings == Approx(440).margin(9)); // within 2 %
}

TEST_CASE("Signalsmith stretcher: CPU per block (prints a table)", "[.perf]")
{
    // Run in a Release build: the share of real time that the audio track takes while stretching (two channels), on
    // average and in the worst block (the stretcher computes a new spectrum every 30 ms, so some blocks cost more).
    Track t(clickTrack(60.0, 0.3));
    for (const int block : {128, 256, 512})
        for (const double rate : {0.4, 0.6, 1.4})
        {
            const int blocks = static_cast<int>(20.0 * kRate / block); // 20 s of output
            std::vector<float> left(static_cast<std::size_t>(block)), right(left.size());
            double total = 0.0, worst = 0.0;
            double position = 1.0;
            for (int b = 0; b < blocks; ++b)
            {
                const auto start = std::chrono::steady_clock::now();
                t.playInto(left, right, position, 1, rate, block);
                const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
                total += seconds;
                if (b > 0) // the first block starts the stretcher (a jump, measured below)
                    worst = std::max(worst, seconds);
                position += block * rate / kRate;
            }
            // A block with a jump (the stretcher starts again and computes its pre-roll, the old position fades out).
            double worstJump = 0.0;
            for (int j = 0; j < 20; ++j)
            {
                const auto start = std::chrono::steady_clock::now();
                t.playInto(left, right, 2.0 + j * 1.3, 1, rate, block);
                worstJump = std::max(worstJump,
                                     std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
            }
            const double blockSeconds = block / kRate;
            WARN("block " << block << ", rate " << rate << ": average " << total / 20.0 * 100.0 << "%, worst "
                          << worst / blockSeconds * 100.0 << "%, jump " << worstJump / blockSeconds * 100.0
                          << "% of real time");
        }
}
