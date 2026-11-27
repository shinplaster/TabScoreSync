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
    /** Number of the last count-in request (startWithCountIn); every request increments it. */
    std::uint64_t countInGeneration = 0;
    /** The count-in of the last request. */
    CountIn countIn;
    /** Number of the last setRate(); a new one ends a rate that a wrap switched to (see "Speed at a wrap"). */
    std::uint64_t rateGeneration = 0;
    /** What happens at the wrap that ends the pass with wrap count `afterWrapAt` (see "Speed at a wrap"). */
    double rateAfterWrap = 0.0; // 0: the rate stays
    bool stopAtWrap = false;
    std::uint64_t afterWrapAt = 0;
    bool afterWrapArmed = false;
};

/**
 * A stretch of a block, in the order the block plays them. Two kinds:
 *
 * Playing (countIn false): the play head moves through the score seconds [startSeconds, endSeconds) (half-open),
 * beginning `startSample` samples (fractional) after the start of the block. Within it the seconds advance by
 * `rate / sampleRate` per sample, so the sample of a time t is startSample + (t - startSeconds) / rate * sampleRate.
 *
 * Count-in (countIn true, see "Count-in" in StandaloneTransport): the play head WAITS at startSeconds (== endSeconds)
 * while the count-in runs from beat `countInStartBeat` to beat `countInEndBeat` (beats of this count-in elapsed,
 * from 0; half-open), beginning at `startSample`, `samplesPerBeat` samples per beat. A click belongs to every whole
 * beat k with countInStartBeat <= k < countInEndBeat and k < countInBeats, at sample startSample + (k -
 * countInStartBeat) * samplesPerBeat; it is an accent when k % beatsPerBar == 0. Nothing else sounds there: an audio
 * track stays silent (it starts with the play head, design decision Q6).
 */
struct TransportSegment
{
    /**
     * True when the play head moves in this segment (a playing segment that is not empty). An audio consumer reads the
     * score only in such segments and is silent in the others: the segments, not TransportState (which describes the
     * start of the block only), say what each sample of a block is.
     */
    bool moves() const noexcept
    {
        return !countIn && endSeconds > startSeconds;
    }

    double startSeconds = 0.0;
    double endSeconds = 0.0;
    double startSample = 0.0;
    /**
     * The rate of a playing segment (score seconds per second of audio). A wrap may switch it inside a block (the speed
     * trainer), so a consumer converts the seconds of a segment with its own rate, not with the rate of the block.
     * 0 in a segment that does not move.
     */
    double rate = 0.0;
    bool countIn = false;
    double countInStartBeat = 0.0;
    double countInEndBeat = 0.0;
    double samplesPerBeat = 0.0;
    int countInBeats = 0;
    int beatsPerBar = 4;
};

/**
 * Most segments of one block: a block holds one segment, plus one more for every wrap of the repeat range and every
 * count-in that starts or ends inside it. A block that would need more (a hostile score with a tiny range at a large
 * block size) goes on without further segments (see StandaloneTransport, "Repeat").
 */
inline constexpr int kMaxBlockSegments = 6;

/**
 * One block of the standalone transport as the audio thread sees it: the state at the start of the block, the
 * position at its end and the segments in between. Without a wrap or a count-in there is one segment,
 * [state.seconds, endSeconds) (half-open); every wrap of the repeat range ends a segment at the end of the range and
 * starts the next one at its start, in the same sample; a count-in is a segment of its own. The next block starts at
 * exactly `endSeconds` (the same double, the end of the last segment) unless a seek comes in between, so a consumer
 * that picks events by the segments neither misses nor repeats one at a block boundary or at a wrap. A stopped block
 * has one empty segment.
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
 * than one block that a block jumps over entirely is not entered). Switching the range off lets the play head run on;
 * the message thread stops it at the end of the score as before. A block that runs out of segments (only possible
 * with a range far shorter than any real bar) folds the rest of its movement into the range with fmod, counting those
 * wraps too, without segments (and without the count-ins before them).
 *
 * Count-in (design 3.3). startWithCountIn() seeks, starts playing and asks for a count-in in one step: the play head
 * then WAITS at the seek target while the count-in runs (a count-in segment), and starts to move in the sample where
 * it ends. A loop with a usable `passCountIn` ("Before every pass") starts that count-in at every wrap, the play head
 * waiting at the start of the range. The beat of a count-in is in score seconds and is divided by the rate as it runs.
 * Stopping, or any seek, ends a count-in at once (Space during a count-in cancels it). The state reports it
 * (TransportState::countingIn, countInBeat, countInBeats, countInBeatsPerBar, countInSecondsPerBeat), so that the
 * editor can draw the countdown and hold the cursor; an audio consumer (the audio track of stream B) plays nothing
 * in a count-in segment and starts at the play head after it.
 *
 * Speed at a wrap (design 3.4, the speed trainer). setAtWrap() arms a change for ONE wrap: the one that happens while
 * the wrap count is `atWrapCount` (the pass that ends there is pass atWrapCount - base + 1 of the trainer). In that
 * sample the rate becomes `rateAfterWrap` (the rest of the block, and a count-in before the pass, run at it), or with
 * `stop` the play head stops at the start of the range (state.isPlaying false) and stays stopped until the message
 * thread stops (setPlaying(false)), seeks, starts a count-in or disarms the change (clearAtWrap(): playing then goes
 * on). Each playing segment carries its rate (TransportSegment::rate), which may differ from the rate of the block. A rate switched to by a wrap holds until the next
 * setRate(), which the message thread calls when it sees the wrap (with the same value), so the speed never falls back
 * to the old one in between.
 *
 * The commands travel from the message thread to the audio thread as one small record in a SeqLock (the same
 * protocol as TransportSnapshot, in the other direction), so the play state, the rate, a seek, the range and a
 * count-in always arrive together: a "seek and play" can never be seen half done, and a seek (or a count-in) is never
 * lost because every one has its own generation number. The audio thread reads the record with a bounded number of
 * attempts and keeps the last command it saw when none succeeds (the writer is busy for a few nanoseconds only).
 *
 * Threads. The command methods (setPlaying, setRate, seek, seekAndSetPlaying, startWithCountIn, setLoop, command) are
 * for the MESSAGE thread only (a single writer); advance() is for the AUDIO thread only. Both may run at the same time.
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
        pending.rateGeneration += 1;
        publish();
    }

    /**
     * Arms the change of one wrap (see "Speed at a wrap"): at the wrap that happens while the wrap count is
     * `atWrapCount`, switch to `rateAfterWrap` (forced into range; 0 or less keeps the rate), or stop with `stop`.
     */
    void setAtWrap(std::uint64_t atWrapCount, double rateAfterWrap, bool stop) noexcept
    {
        pending.afterWrapArmed = true;
        pending.afterWrapAt = atWrapCount;
        pending.rateAfterWrap =
            rateAfterWrap > 0.0 ? sanitizedStandalone(StandaloneSettings{TempoMode::Score, kDefaultManualBpm, rateAfterWrap}).rate
                                : 0.0;
        pending.stopAtWrap = stop;
        publish();
    }

    /** Disarms a change of setAtWrap(). */
    void clearAtWrap() noexcept
    {
        pending.afterWrapArmed = false;
        pending.rateAfterWrap = 0.0;
        pending.stopAtWrap = false;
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
     * Seeks to `seconds`, starts playing and plays `countIn` first (see "Count-in" above), all in one step. A count-in
     * that is not usable (isUsableCountIn) is skipped: playing starts at once. Returns the generation of the seek.
     */
    std::uint64_t startWithCountIn(double seconds, const CountIn& countIn) noexcept
    {
        pending.seekSeconds = clampSeconds(seconds);
        pending.seekGeneration += 1;
        pending.playing = true;
        pending.countIn = countIn;
        pending.countInGeneration += 1;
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
     * The returned state has hasPosition, hasSeconds, seconds, rate, isPlaying (false while a wrap holds it stopped),
     * seekGeneration, wrapCount and the count-in fields set; wallTimeNs and blockCounter are for the caller to fill in. A block with a non-positive count
     * or an unusable sample rate does not advance.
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
            preRoll.active = false; // a seek ends a count-in (a new one comes with its own request, below)
            heldStop = false;
        }
        if (applied.countInGeneration != appliedCountInGeneration)
        {
            appliedCountInGeneration = applied.countInGeneration;
            heldStop = false;
            if (applied.playing && isUsableCountIn(applied.countIn))
                preRoll = PreRoll{true, 0.0, applied.countIn};
        }
        if (applied.rateGeneration != appliedRateGeneration)
        {
            appliedRateGeneration = applied.rateGeneration;
            rateOverride = 0.0; // the message thread has set the rate again
        }
        if (!applied.playing || !applied.afterWrapArmed)
        {
            // Stopping acknowledges a stop at a wrap, and so does disarming it (the trainer was switched off just as
            // it stopped: playing goes on).
            heldStop = false;
        }
        if (!applied.playing)
            preRoll.active = false; // stopping cancels a count-in

        double rate = rateOverride > 0.0
                          ? rateOverride
                          : sanitizedStandalone(StandaloneSettings{TempoMode::Score, kDefaultManualBpm, applied.rate}).rate;
        const bool playing = applied.playing && !heldStop;

        StandaloneBlock block;
        block.state.hasPosition = true;
        block.state.hasSeconds = true;
        block.state.seconds = position;
        block.state.rate = rate;
        block.state.isPlaying = playing;
        block.state.seekGeneration = appliedSeekGeneration;
        block.state.wrapCount = wrapCount;
        if (preRoll.active)
        {
            block.state.countingIn = true;
            block.state.countInBeat = preRoll.elapsedBeats;
            block.state.countInBeats = preRoll.countIn.beats;
            block.state.countInBeatsPerBar = preRoll.countIn.beatsPerBar;
            block.state.countInSecondsPerBeat = preRoll.countIn.beatSeconds / rate;
        }
        block.segments[0] = TransportSegment{position, position, 0.0};

        if (playing && numSamples > 0 && sampleRate > 0.0 && sampleRate < 1.0e7)
            run(block, static_cast<double>(numSamples), rate, sampleRate);
        block.endSeconds = position;
        return block;
    }

private:
    friend struct StandaloneTransportTestAccess; // lets a test hold the SeqLock in the "write in progress" state

    static_assert(std::atomic<std::uint64_t>::is_always_lock_free, "64-bit atomics must be lock-free");

    /** Samples below this count as none (rounding of the sample arithmetic). */
    static constexpr double kNoSamples = 1.0e-9;

    /** A count-in that is running (audio thread only). */
    struct PreRoll
    {
        bool active = false;
        double elapsedBeats = 0.0;
        CountIn countIn;
    };

    static double clampSeconds(double seconds) noexcept
    {
        if (!(seconds > 0.0))
            return 0.0; // negative, NaN
        return seconds < kMaxStandaloneSeconds ? seconds : kMaxStandaloneSeconds;
    }

    static std::uint64_t packCountIn(const CountIn& countIn) noexcept
    {
        return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(countIn.beats)) << 32) |
               static_cast<std::uint64_t>(static_cast<std::uint32_t>(countIn.beatsPerBar));
    }

    static CountIn unpackCountIn(std::uint64_t packed, std::uint64_t secondsBits) noexcept
    {
        CountIn countIn;
        countIn.beats = static_cast<int>(static_cast<std::uint32_t>(packed >> 32));
        countIn.beatsPerBar = static_cast<int>(static_cast<std::uint32_t>(packed & 0xFFFFFFFFu));
        countIn.beatSeconds = std::bit_cast<double>(secondsBits);
        return countIn;
    }

    /**
     * Plays `samples` samples: count-ins (the play head waits) and movement (wrapping at the end of the repeat range,
     * starting the count-in before every pass there). Audio thread.
     */
    void run(StandaloneBlock& block, double samples, double& rate, double sampleRate) noexcept
    {
        const StandaloneLoop& loop = applied.loop;
        const bool looping =
            isUsableLoop(loop, kMaxStandaloneSeconds) && appliedSeekGeneration >= loop.validFromSeekGeneration;
        double left = samples;
        double sample = 0.0;
        block.segmentCount = 0;
        const auto add = [&block](const TransportSegment& segment) noexcept
        { block.segments[static_cast<std::size_t>(block.segmentCount++)] = segment; };

        while (left > kNoSamples && block.segmentCount < kMaxBlockSegments)
        {
            if (preRoll.active)
            {
                const double samplesPerBeat = preRoll.countIn.beatSeconds / rate * sampleRate;
                const double needed = (static_cast<double>(preRoll.countIn.beats) - preRoll.elapsedBeats) * samplesPerBeat;
                const bool ends = left >= needed - kNoSamples; // a few ulps short still ends it here
                const double take = ends ? std::max(needed, 0.0) : left;
                TransportSegment segment{position, position, sample};
                segment.countIn = true;
                segment.countInStartBeat = preRoll.elapsedBeats;
                segment.countInEndBeat = ends ? static_cast<double>(preRoll.countIn.beats)
                                              : preRoll.elapsedBeats + take / samplesPerBeat;
                segment.samplesPerBeat = samplesPerBeat;
                segment.countInBeats = preRoll.countIn.beats;
                segment.beatsPerBar = preRoll.countIn.beatsPerBar;
                add(segment);
                preRoll.elapsedBeats = segment.countInEndBeat;
                if (ends)
                    preRoll.active = false;
                sample += take;
                left -= take;
                continue;
            }

            const double distance = left / sampleRate * rate;
            if (looping && position >= loop.startSeconds && position < loop.endSeconds &&
                position + distance >= loop.endSeconds)
            {
                const double stepSamples = std::min(left, (loop.endSeconds - position) / rate * sampleRate);
                add(TransportSegment{position, loop.endSeconds, sample, rate});
                sample += stepSamples;
                left = std::max(left - stepSamples, 0.0);
                position = loop.startSeconds;
                const bool armed = applied.afterWrapArmed && applied.afterWrapAt == wrapCount;
                ++wrapCount;
                if (armed && applied.stopAtWrap)
                {
                    // The last pass of the speed trainer ("Stop"): the play head stops at the start of the range.
                    heldStop = true;
                    preRoll.active = false;
                    if (block.segmentCount < kMaxBlockSegments)
                        add(TransportSegment{position, position, sample});
                    left = 0.0;
                    break;
                }
                if (armed && applied.rateAfterWrap > 0.0)
                {
                    rateOverride = applied.rateAfterWrap; // held until the next setRate()
                    rate = rateOverride;
                }
                if (isUsableCountIn(loop.passCountIn))
                    preRoll = PreRoll{true, 0.0, loop.passCountIn};
                else if (left <= kNoSamples && block.segmentCount < kMaxBlockSegments)
                    add(TransportSegment{position, position, sample}); // the next block starts at the start of the range
                continue;
            }

            const double end = clampSeconds(position + distance);
            add(TransportSegment{position, end, sample, rate});
            position = end;
            left = 0.0;
        }

        if (left > kNoSamples)
        {
            // Out of segments (a hostile range far shorter than a bar): the rest goes on without them (and without clicks).
            if (preRoll.active)
            {
                const double samplesPerBeat = preRoll.countIn.beatSeconds / rate * sampleRate;
                preRoll.elapsedBeats += left / samplesPerBeat;
                if (preRoll.elapsedBeats >= static_cast<double>(preRoll.countIn.beats))
                    preRoll.active = false;
            }
            else
            {
                const double target = position + left / sampleRate * rate;
                if (looping && position >= loop.startSeconds && position < loop.endSeconds && target >= loop.endSeconds)
                {
                    const double length = loop.endSeconds - loop.startSeconds;
                    const double over = target - loop.startSeconds;
                    const double wraps = std::floor(over / length);
                    wrapCount += wraps < 1.0e9 ? static_cast<std::uint64_t>(wraps) : 1'000'000'000u;
                    position = loop.startSeconds + std::max(over - wraps * length, 0.0);
                    if (!(position < loop.endSeconds))
                    {
                        position = loop.startSeconds; // rounding put it on the end: that is one more wrap
                        ++wrapCount;
                    }
                }
                else
                {
                    position = clampSeconds(target);
                }
            }
        }
        if (block.segmentCount == 0)
            add(TransportSegment{position, position, 0.0});
    }

    void publish() noexcept
    {
        const std::uint64_t seq = sequence.load(std::memory_order_relaxed);
        sequence.store(seq + 1, std::memory_order_relaxed); // odd: write in progress
        std::atomic_thread_fence(std::memory_order_release);

        playingFlag.store(pending.playing ? 1u : 0u, std::memory_order_relaxed);
        rateBits.store(std::bit_cast<std::uint64_t>(pending.rate), std::memory_order_relaxed);
        rateGenerationValue.store(pending.rateGeneration, std::memory_order_relaxed);
        afterWrapRateBits.store(std::bit_cast<std::uint64_t>(pending.rateAfterWrap), std::memory_order_relaxed);
        afterWrapAtValue.store(pending.afterWrapAt, std::memory_order_relaxed);
        afterWrapFlags.store((pending.afterWrapArmed ? 1u : 0u) | (pending.stopAtWrap ? 2u : 0u), std::memory_order_relaxed);
        seekBits.store(std::bit_cast<std::uint64_t>(pending.seekSeconds), std::memory_order_relaxed);
        generation.store(pending.seekGeneration, std::memory_order_relaxed);
        loopFlag.store(pending.loop.enabled ? 1u : 0u, std::memory_order_relaxed);
        loopStartBits.store(std::bit_cast<std::uint64_t>(pending.loop.startSeconds), std::memory_order_relaxed);
        loopEndBits.store(std::bit_cast<std::uint64_t>(pending.loop.endSeconds), std::memory_order_relaxed);
        loopValidFrom.store(pending.loop.validFromSeekGeneration, std::memory_order_relaxed);
        loopCountInBits.store(packCountIn(pending.loop.passCountIn), std::memory_order_relaxed);
        loopCountInSecondsBits.store(std::bit_cast<std::uint64_t>(pending.loop.passCountIn.beatSeconds),
                                     std::memory_order_relaxed);
        countInGenerationValue.store(pending.countInGeneration, std::memory_order_relaxed);
        countInBits.store(packCountIn(pending.countIn), std::memory_order_relaxed);
        countInSecondsBits.store(std::bit_cast<std::uint64_t>(pending.countIn.beatSeconds), std::memory_order_relaxed);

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
            copy.rateGeneration = rateGenerationValue.load(std::memory_order_relaxed);
            copy.rateAfterWrap = std::bit_cast<double>(afterWrapRateBits.load(std::memory_order_relaxed));
            copy.afterWrapAt = afterWrapAtValue.load(std::memory_order_relaxed);
            const auto afterWrapBits = afterWrapFlags.load(std::memory_order_relaxed);
            copy.afterWrapArmed = (afterWrapBits & 1u) != 0;
            copy.stopAtWrap = (afterWrapBits & 2u) != 0;
            copy.seekSeconds = std::bit_cast<double>(seekBits.load(std::memory_order_relaxed));
            copy.seekGeneration = generation.load(std::memory_order_relaxed);
            copy.loop.enabled = loopFlag.load(std::memory_order_relaxed) != 0;
            copy.loop.startSeconds = std::bit_cast<double>(loopStartBits.load(std::memory_order_relaxed));
            copy.loop.endSeconds = std::bit_cast<double>(loopEndBits.load(std::memory_order_relaxed));
            copy.loop.validFromSeekGeneration = loopValidFrom.load(std::memory_order_relaxed);
            copy.loop.passCountIn = unpackCountIn(loopCountInBits.load(std::memory_order_relaxed),
                                                  loopCountInSecondsBits.load(std::memory_order_relaxed));
            copy.countInGeneration = countInGenerationValue.load(std::memory_order_relaxed);
            copy.countIn = unpackCountIn(countInBits.load(std::memory_order_relaxed),
                                         countInSecondsBits.load(std::memory_order_relaxed));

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
    std::atomic<std::uint64_t> rateGenerationValue{0};
    std::atomic<std::uint64_t> afterWrapRateBits{0};
    std::atomic<std::uint64_t> afterWrapAtValue{0};
    std::atomic<std::uint64_t> afterWrapFlags{0};
    std::atomic<std::uint64_t> seekBits{0};
    std::atomic<std::uint64_t> generation{0};
    std::atomic<std::uint64_t> loopFlag{0};
    std::atomic<std::uint64_t> loopStartBits{0};
    std::atomic<std::uint64_t> loopEndBits{0};
    std::atomic<std::uint64_t> loopValidFrom{0};
    std::atomic<std::uint64_t> loopCountInBits{0};
    std::atomic<std::uint64_t> loopCountInSecondsBits{0};
    std::atomic<std::uint64_t> countInGenerationValue{0};
    std::atomic<std::uint64_t> countInBits{0};
    std::atomic<std::uint64_t> countInSecondsBits{0};

    // Audio thread only.
    StandaloneCommand applied;
    std::uint64_t appliedSeekGeneration = 0;
    std::uint64_t appliedCountInGeneration = 0;
    double position = 0.0;
    std::uint64_t wrapCount = 0;
    PreRoll preRoll;
    std::uint64_t appliedRateGeneration = 0;
    double rateOverride = 0.0; // a rate that a wrap switched to (0: none)
    bool heldStop = false;     // a wrap stopped the play head (see "Speed at a wrap")
};

/**
 * Prepares the state of the standalone transport for CursorEstimator, which smooths a position between blocks:
 * the seconds are used as "ppq" and the tempo is 60 * rate "beats" per minute, so that the extrapolation adds
 * `elapsed * rate` score seconds and the 20 ms jitter tolerance stays 20 ms of audio. The estimator's other rules
 * (200 ms extrapolation limit, a stale snapshot counting as stopped, jumps on a start, a stop or a seek) apply
 * unchanged. A count-in counts as stopped (the play head waits). A state that is not a standalone state (hasSeconds
 * false) comes back with hasPosition false.
 */
TransportState secondsEstimatorInput(const TransportState& state) noexcept;

} // namespace tss::core
