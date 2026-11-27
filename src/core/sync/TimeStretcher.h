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
 * samples ahead of it, and the output that process() returns is `outputLatency()` output samples behind it.
 *
 * Starting. start() forgets everything (no audio of an earlier position can come out afterwards) and takes the input
 * from the new position on, startLength(rate) samples of it; it computes the stretcher's pre-roll at once, so the next
 * sample that process() returns is the audio at the start of that input. The input that follows continues after it.
 * This costs about outputLatency() samples of processing in one call (measured in the CPU test).
 *
 * Real time. start() and process() are called on the audio thread: they must not allocate, lock or do I/O (an
 * implementation reserves everything when it is made, on the message thread). Everything is single-threaded: an
 * instance is used by one thread at a time (handed over by StandaloneAudioTrack's SeqLock record).
 */
class TimeStretcher
{
public:
    virtual ~TimeStretcher() = default;

    virtual int inputLatency() const noexcept = 0;
    virtual int outputLatency() const noexcept = 0;

    /** The input start() takes at `rate`: inputLatency() + rate * outputLatency() (truncated). */
    int startLength(double rate) const noexcept
    {
        return inputLatency() + static_cast<int>(rate * outputLatency());
    }

    /** Restarts on `inputSamples` (= startLength(rate)) samples from the new position (see above). */
    virtual void start(const float* const* input, int inputSamples) noexcept = 0;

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
    /** The fastest speed that is stretched (input samples per output sample): the transport's own limit; faster speeds
        are silent. */
    static constexpr double kMaxRate = 2.0;

    std::array<std::unique_ptr<TimeStretcher>, 2> stretchers;
    /** Input room per channel: enough for start() at kMaxRate and for one chunk at kMaxRate with catch-up. */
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
            need = std::max(need, s->startLength(kMaxRate) + 64);
        inputCapacity = need;
        for (auto& channel : input)
            channel.assign(static_cast<std::size_t>(inputCapacity), 0.0f);
        for (auto& channel : output)
            channel.assign(static_cast<std::size_t>(kChunkSamples), 0.0f);
        return true;
    }
};

} // namespace tss::core
