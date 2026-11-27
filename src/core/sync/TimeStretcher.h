// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <memory>
#include <vector>

namespace tss::core
{

/**
 * Changes the speed of stereo audio without changing its pitch (embedded audio PR 7). The core only knows this
 * interface; the implementation (Signalsmith Stretch) lives in src/audio, so the core keeps its dependencies.
 *
 * Time. The stretcher has a "processing time" in input samples. Audio given to process() is `inputLatency()` input
 * samples ahead of it, and the output that process() returns is `outputLatency()` output samples behind it. After
 * seek() with input that ends at input position E, the processing time is E - inputLatency().
 *
 * Real time. seek() and process() are called on the audio thread: they must not allocate, lock or do I/O (an
 * implementation reserves everything when it is made, on the message thread). Everything is single-threaded: an
 * instance is used by one thread at a time (handed over by StandaloneAudioTrack's SeqLock record).
 */
class TimeStretcher
{
public:
    virtual ~TimeStretcher() = default;

    virtual int inputLatency() const noexcept = 0;
    virtual int outputLatency() const noexcept = 0;
    /** How much input seek() wants: the stretcher's block plus one interval. */
    virtual int seekLength() const noexcept = 0;

    /**
     * Restarts the stretcher on the given input (seekLength() samples are best): afterwards its processing time is the
     * end of the input minus inputLatency(). `rate` is the playback rate that follows (a hint).
     */
    virtual void seek(const float* const* input, int inputSamples, double rate) noexcept = 0;

    /** Consumes `inputSamples` of input and produces `outputSamples` of output (their ratio is the speed). */
    virtual void process(const float* const* input, int inputSamples, float* const* output,
                         int outputSamples) noexcept = 0;
};

/**
 * What the audio thread needs to stretch the audio of one buffer: two stretchers (the current read position and the one
 * that fades out after a jump) and room for their input and output. Made on the message thread together with the
 * decoded audio (for its sample rate) and owned by the same owner (see AudioTrackBuffer).
 */
struct AudioStretchKit
{
    /** Output samples per call of TimeStretcher::process (StandaloneAudioTrack works in chunks of this size). */
    static constexpr int kChunkSamples = 256;
    /** The fastest speed that is stretched (input samples per output sample); faster speeds use their excess as
     * catch-up. */
    static constexpr double kMaxRate = 2.0;

    std::array<std::unique_ptr<TimeStretcher>, 2> stretchers;
    /** Input room per channel: enough for seek() and for one chunk at kMaxRate with catch-up. */
    int inputCapacity = 0;
    std::array<std::vector<float>, 2> input;
    std::array<std::vector<float>, 2> output;

    /** Allocates the room for the two stretchers (both must be set). False when they are missing. Throws bad_alloc. */
    bool prepare()
    {
        if (stretchers[0] == nullptr || stretchers[1] == nullptr)
            return false;
        int need = static_cast<int>(kChunkSamples * kMaxRate) * 4;
        for (const auto& s : stretchers)
            need = std::max(need, s->seekLength() + 64);
        inputCapacity = need;
        for (auto& channel : input)
            channel.assign(static_cast<std::size_t>(inputCapacity), 0.0f);
        for (auto& channel : output)
            channel.assign(static_cast<std::size_t>(kChunkSamples), 0.0f);
        return true;
    }
};

} // namespace tss::core
