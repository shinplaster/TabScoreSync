// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/sync/StandaloneLoop.h"
#include "core/sync/StandaloneSettings.h"
#include "core/sync/TransportState.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace tss::core
{

/** Furthest position in score seconds that the standalone transport keeps (about 31 years). */
inline constexpr double kMaxStandaloneSeconds = 1.0e9;

/** What the message thread asks the standalone transport to do. */
struct StandaloneCommand
{
    bool playing = false;
    /** Score seconds that pass per second of audio. */
    double rate = 1.0;
    /** Where the last seek went (meaningful when seekGeneration > 0). */
    double seekSeconds = 0.0;
    /** Number of the last seek; every seek increments it, so the audio thread can tell a new one. */
    std::uint64_t seekGeneration = 0;
    /** The repeat range (see "Repeat" in StandaloneTransport). */
    StandaloneLoop loop;
};

/**
 * A stretch of a block that the play head moves through without a jump: the score seconds [startSeconds, endSeconds)
 * (half-open), beginning `startSample` samples (fractional) after the start of the block. Within a segment the
 * seconds advance by `rate / sampleRate` per sample, so the sample of a time t in the segment is
 * startSample + (t - startSeconds) / rate * sampleRate.
 */
struct TransportSegment
{
    double startSeconds = 0.0;
    double endSeconds = 0.0;
    double startSample = 0.0;
};

/**
 * Most segments of one block: a block holds one segment, plus one more for every wrap of the repeat range inside it.
 * A block that would wrap more often (a hostile score with a tiny range at a large block size) folds the rest of its
 * movement into the range without further segments (see StandaloneTransport, "Repeat").
 */
inline constexpr int kMaxBlockSegments = 4;

/**
 * One block of the standalone transport as the audio thread sees it: the state at the start of the block, the
 * position at its end and the segments in between. Without a wrap there is one segment, [state.seconds, endSeconds)
 * (half-open); every wrap of the repeat range ends a segment at the end of the range and starts the next one at its
 * start, in the same sample. The next block starts at exactly `endSeconds` (the same double, the end of the last
 * segment) unless a seek comes in between, so a consumer that picks events by the segments neither misses nor repeats
 * one at a block boundary or at a wrap. A stopped block has one empty segment.
 */
struct StandaloneBlock
{
    TransportState state;
    double endSeconds = 0.0;
    /** 1..kMaxBlockSegments, in the order they are played. */
    int segmentCount = 1;
    std::array<TransportSegment, kMaxBlockSegments> segments{};
};

/**
 * The internal transport of the standalone app: a play head that the audio thread moves along "score
 * seconds" and the message thread controls.
 *
 * What the audio thread does (advance()): apply the latest command, report the position at the start of the
 * block, and move it on by `samples / sampleRate * rate` while playing. It knows nothing about the score, the
 * tempo or PPQ: the message thread turns the seconds into PPQ with a TempoMap (TempoMode::Score) or the manual
 * tempo. The rate is applied while advancing, so the position stays continuous when it changes. advance() never
 * allocates, locks, logs or does I/O.
 *
 * Repeat. The message thread may set a repeat range (setLoop(); a StandaloneLoop in score seconds). While it is
 * usable (isUsableLoop) and valid (its seek generation has been applied), a block that moves the play head from a
 * position inside the range [start, end) to or past `end` wraps: the play head continues at `start` with the rest of
 * the block's movement, in the same sample (sample-accurate, independent of the GUI). Every wrap ends a segment of the
 * block (StandaloneBlock::segments) and increments a counter that the state reports (TransportState::wrapCount: the
 * number of wraps since the transport was created, never reset; a consumer compares it with the value it saw last).
 * A play head that is at or after `end` (the user started after the range) plays on and never wraps; one before
 * `start` plays into the range and wraps at its end (in the block after the one that entered it: a range shorter
 * than one block that a block jumps over entirely is not entered). A block that would wrap more than kMaxBlockSegments - 1 times
 * folds the rest of its movement into the range with fmod and counts those wraps too, but adds no segment for them
 * (only possible with a range far shorter than any real bar). Switching the range off lets the play head run on; the
 * message thread stops it at the end of the score as before.
 *
 * The commands travel from the message thread to the audio thread as one small record in a SeqLock (the same
 * protocol as TransportSnapshot, in the other direction), so the play state, the rate, a seek and the range always
 * arrive together: a "seek and play" can never be seen half done, and a seek is never lost because every seek has its
 * own generation number. The audio thread reads the record with a bounded number of attempts and keeps the last
 * command it saw when none succeeds (the writer is busy for a few nanoseconds only).
 *
 * Threads. The command methods (setPlaying, setRate, seek, seekAndSetPlaying, setLoop, command) are for the MESSAGE
 * thread only (a single writer); advance() is for the AUDIO thread only. Both may run at the same time.
 */
class StandaloneTransport
{
public:
    /** Reader attempts of the audio thread before it keeps the last command. */
    static constexpr int kMaxReadAttempts = 16;

    // ---- Message thread ----

    void setPlaying(bool playing) noexcept
    {
        pending.playing = playing;
        publish();
    }

    /** Values outside [kMinPlaybackRate, kMaxPlaybackRate] (and NaN) are forced into range. */
    void setRate(double rate) noexcept
    {
        pending.rate = sanitizedStandalone(StandaloneSettings{TempoMode::Score, kDefaultManualBpm, rate}).rate;
        publish();
    }

    /** Moves the play head (negative, NaN and huge values are forced into [0, kMaxStandaloneSeconds]); returns the generation. */
    std::uint64_t seek(double seconds) noexcept
    {
        return seekAndSetPlaying(seconds, pending.playing);
    }

    /** A seek and a play state change in one step. Returns the generation of the seek. */
    std::uint64_t seekAndSetPlaying(double seconds, bool playing) noexcept
    {
        pending.seekSeconds = clampSeconds(seconds);
        pending.seekGeneration += 1;
        pending.playing = playing;
        publish();
        return pending.seekGeneration;
    }

    /**
     * Sets the repeat range (see "Repeat" above). The values are sent as they are; the audio thread ignores a loop that
     * is not usable (isUsableLoop with kMaxStandaloneSeconds) or whose validFromSeekGeneration it has not reached.
     */
    void setLoop(const StandaloneLoop& loop) noexcept
    {
        pending.loop = loop;
        publish();
    }

    /**
     * The generation that the next seek will get. A consumer that must be silent until the transport has applied a
     * seek (the metronome after a change of the tempo base) tags what it publishes with this number BEFORE it
     * issues the seek, then waits for TransportState::seekGeneration to reach it.
     */
    std::uint64_t nextSeekGeneration() const noexcept
    {
        return pending.seekGeneration + 1;
    }

    /** What the message thread has asked for so far (its own copy). */
    const StandaloneCommand& command() const noexcept
    {
        return pending;
    }

    // ---- Audio thread ----

    /**
     * Reports the position at the start of a block of `numSamples` samples at `sampleRate` and advances it.
     * The returned state has hasPosition, hasSeconds, seconds, rate, isPlaying, seekGeneration and wrapCount set;
     * wallTimeNs and blockCounter are for the caller to fill in. A block with a non-positive count or an
     * unusable sample rate does not advance.
     */
    TransportState advance(int numSamples, double sampleRate) noexcept
    {
        return advanceBlock(numSamples, sampleRate).state;
    }

    /**
     * Like advance(), and also reports where the block ends (the position after the move: the very value that
     * the next block starts from) and the segments it moved through (see StandaloneBlock). Audio thread only.
     */
    StandaloneBlock advanceBlock(int numSamples, double sampleRate) noexcept
    {
        StandaloneCommand fresh;
        if (readCommand(fresh))
            applied = fresh;

        if (applied.seekGeneration != appliedSeekGeneration)
        {
            appliedSeekGeneration = applied.seekGeneration;
            position = clampSeconds(applied.seekSeconds);
        }

        const double rate = sanitizedStandalone(StandaloneSettings{TempoMode::Score, kDefaultManualBpm, applied.rate}).rate;

        StandaloneBlock block;
        block.state.hasPosition = true;
        block.state.hasSeconds = true;
        block.state.seconds = position;
        block.state.rate = rate;
        block.state.isPlaying = applied.playing;
        block.state.seekGeneration = appliedSeekGeneration;
        block.state.wrapCount = wrapCount;
        block.segments[0] = TransportSegment{position, position, 0.0};

        if (applied.playing && numSamples > 0 && sampleRate > 0.0 && sampleRate < 1.0e7)
            move(block, static_cast<double>(numSamples) / sampleRate * rate, rate, sampleRate);
        block.endSeconds = position;
        return block;
    }

private:
    friend struct StandaloneTransportTestAccess; // lets a test hold the SeqLock in the "write in progress" state

    static_assert(std::atomic<std::uint64_t>::is_always_lock_free, "64-bit atomics must be lock-free");

    static double clampSeconds(double seconds) noexcept
    {
        if (!(seconds > 0.0))
            return 0.0; // negative, NaN
        return seconds < kMaxStandaloneSeconds ? seconds : kMaxStandaloneSeconds;
    }

    /** Moves the play head by `distance` score seconds, wrapping at the end of the repeat range. Audio thread. */
    void move(StandaloneBlock& block, double distance, double rate, double sampleRate) noexcept
    {
        const StandaloneLoop& loop = applied.loop;
        const bool looping =
            isUsableLoop(loop, kMaxStandaloneSeconds) && appliedSeekGeneration >= loop.validFromSeekGeneration;
        double remaining = distance;
        double sample = 0.0;
        while (looping && position >= loop.startSeconds && position < loop.endSeconds &&
               position + remaining >= loop.endSeconds)
        {
            const double step = loop.endSeconds - position;
            segmentAt(block, block.segmentCount - 1).endSeconds = loop.endSeconds;
            remaining = std::max(remaining - step, 0.0); // rounding must not leave a segment that ends before it starts
            sample += step / rate * sampleRate;
            position = loop.startSeconds;
            ++wrapCount;
            if (block.segmentCount == kMaxBlockSegments)
            {
                // No room for another segment: fold the rest into the range without one (see "Repeat").
                const double length = loop.endSeconds - loop.startSeconds;
                const double wraps = std::floor(remaining / length);
                if (wraps > 0.0)
                {
                    wrapCount += wraps < 1.0e9 ? static_cast<std::uint64_t>(wraps) : 1'000'000'000u;
                    remaining -= wraps * length;
                }
                position = loop.startSeconds + (remaining > 0.0 ? remaining : 0.0);
                if (!(position < loop.endSeconds))
                {
                    position = loop.startSeconds; // rounding put it on the end: that is one more wrap
                    ++wrapCount;
                }
                return; // the last segment ends at the end of the range; endSeconds tells where the next block starts
            }
            segmentAt(block, block.segmentCount) = TransportSegment{position, position, sample};
            ++block.segmentCount;
        }
        position = clampSeconds(position + remaining);
        segmentAt(block, block.segmentCount - 1).endSeconds = position;
    }

    static TransportSegment& segmentAt(StandaloneBlock& block, int index) noexcept
    {
        return block.segments[static_cast<std::size_t>(index)];
    }

    void publish() noexcept
    {
        const std::uint64_t seq = sequence.load(std::memory_order_relaxed);
        sequence.store(seq + 1, std::memory_order_relaxed); // odd: write in progress
        std::atomic_thread_fence(std::memory_order_release);

        playingFlag.store(pending.playing ? 1u : 0u, std::memory_order_relaxed);
        rateBits.store(std::bit_cast<std::uint64_t>(pending.rate), std::memory_order_relaxed);
        seekBits.store(std::bit_cast<std::uint64_t>(pending.seekSeconds), std::memory_order_relaxed);
        generation.store(pending.seekGeneration, std::memory_order_relaxed);
        loopFlag.store(pending.loop.enabled ? 1u : 0u, std::memory_order_relaxed);
        loopStartBits.store(std::bit_cast<std::uint64_t>(pending.loop.startSeconds), std::memory_order_relaxed);
        loopEndBits.store(std::bit_cast<std::uint64_t>(pending.loop.endSeconds), std::memory_order_relaxed);
        loopValidFrom.store(pending.loop.validFromSeekGeneration, std::memory_order_relaxed);

        sequence.store(seq + 2, std::memory_order_release); // even: consistent
    }

    bool readCommand(StandaloneCommand& out) const noexcept
    {
        for (int attempt = 0; attempt < kMaxReadAttempts; ++attempt)
        {
            const std::uint64_t before = sequence.load(std::memory_order_acquire);
            if (before == 0)
                return false; // nothing has been sent yet
            if ((before & 1u) != 0)
                continue;

            StandaloneCommand copy;
            copy.playing = playingFlag.load(std::memory_order_relaxed) != 0;
            copy.rate = std::bit_cast<double>(rateBits.load(std::memory_order_relaxed));
            copy.seekSeconds = std::bit_cast<double>(seekBits.load(std::memory_order_relaxed));
            copy.seekGeneration = generation.load(std::memory_order_relaxed);
            copy.loop.enabled = loopFlag.load(std::memory_order_relaxed) != 0;
            copy.loop.startSeconds = std::bit_cast<double>(loopStartBits.load(std::memory_order_relaxed));
            copy.loop.endSeconds = std::bit_cast<double>(loopEndBits.load(std::memory_order_relaxed));
            copy.loop.validFromSeekGeneration = loopValidFrom.load(std::memory_order_relaxed);

            std::atomic_thread_fence(std::memory_order_acquire);
            if (sequence.load(std::memory_order_relaxed) == before)
            {
                out = copy;
                return true;
            }
        }
        return false;
    }

    // Message thread only.
    StandaloneCommand pending;

    // The record in the SeqLock.
    std::atomic<std::uint64_t> sequence{0};
    std::atomic<std::uint64_t> playingFlag{0};
    std::atomic<std::uint64_t> rateBits{0};
    std::atomic<std::uint64_t> seekBits{0};
    std::atomic<std::uint64_t> generation{0};
    std::atomic<std::uint64_t> loopFlag{0};
    std::atomic<std::uint64_t> loopStartBits{0};
    std::atomic<std::uint64_t> loopEndBits{0};
    std::atomic<std::uint64_t> loopValidFrom{0};

    // Audio thread only.
    StandaloneCommand applied;
    std::uint64_t appliedSeekGeneration = 0;
    double position = 0.0;
    std::uint64_t wrapCount = 0;
};

/**
 * Prepares the state of the standalone transport for CursorEstimator, which smooths a position between blocks:
 * the seconds are used as "ppq" and the tempo is 60 * rate "beats" per minute, so that the extrapolation adds
 * `elapsed * rate` score seconds and the 20 ms jitter tolerance stays 20 ms of audio. The estimator's other rules
 * (200 ms extrapolation limit, a stale snapshot counting as stopped, jumps on a start, a stop or a seek) apply
 * unchanged. A state that is not a standalone state (hasSeconds false) comes back with hasPosition false.
 */
TransportState secondsEstimatorInput(const TransportState& state) noexcept;

} // namespace tss::core
