// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/sync/TransportState.h"

#include <atomic>
#include <bit>
#include <cstdint>
#include <optional>

namespace tss::core
{

/**
 * Single-writer / multi-reader SeqLock for a TransportState.
 *
 * The writer is the audio thread: write() is wait-free (a fixed number of atomic stores), never
 * allocates and never takes a lock. Readers (the message thread) call tryRead(), which retries a
 * bounded number of times while a write is in progress and then gives up instead of blocking.
 *
 * Protocol. The sequence counter is odd while a write is in progress and even otherwise. The
 * writer stores the odd value (relaxed), issues a release fence, stores the fields (relaxed) and
 * publishes the even value with release. A reader loads the counter (acquire), loads the fields
 * (relaxed), issues an acquire fence and re-reads the counter; the copy is valid only if both reads
 * saw the same even value. All fields are individual std::atomic values, so there is no data race
 * in the C++ sense even for a torn attempt (which is simply discarded).
 *
 * Only ONE thread may call write(). Any number of threads may call tryRead().
 */
class TransportSnapshot
{
public:
    /** Reader attempts before tryRead() gives up. A write takes a few dozen nanoseconds. */
    static constexpr int kMaxReadAttempts = 16;

    /** Publishes a new state. Audio thread only; wait-free. */
    void write(const TransportState& state) noexcept
    {
        const std::uint64_t seq = sequence.load(std::memory_order_relaxed);
        sequence.store(seq + 1, std::memory_order_relaxed); // odd: write in progress
        std::atomic_thread_fence(std::memory_order_release);

        ppqBits.store(std::bit_cast<std::uint64_t>(state.ppq), std::memory_order_relaxed);
        lastBarStartBits.store(std::bit_cast<std::uint64_t>(state.ppqLastBarStart), std::memory_order_relaxed);
        bpmBits.store(std::bit_cast<std::uint64_t>(state.bpm), std::memory_order_relaxed);
        timeSig.store(packTimeSig(state.timeSigNum, state.timeSigDen), std::memory_order_relaxed);
        flags.store(packFlags(state), std::memory_order_relaxed);
        hostTime.store(std::bit_cast<std::uint64_t>(state.hostTimeNs), std::memory_order_relaxed);
        wallTime.store(std::bit_cast<std::uint64_t>(state.wallTimeNs), std::memory_order_relaxed);
        blockCounter.store(state.blockCounter, std::memory_order_relaxed);
        secondsBits.store(std::bit_cast<std::uint64_t>(state.seconds), std::memory_order_relaxed);
        rateBits.store(std::bit_cast<std::uint64_t>(state.rate), std::memory_order_relaxed);
        seekGen.store(state.seekGeneration, std::memory_order_relaxed);
        wraps.store(state.wrapCount, std::memory_order_relaxed);
        countInBeatBits.store(std::bit_cast<std::uint64_t>(state.countInBeat), std::memory_order_relaxed);
        countInShape.store(packTimeSig(state.countInBeats, state.countInBeatsPerBar), std::memory_order_relaxed);
        countInSecondsBits.store(std::bit_cast<std::uint64_t>(state.countInSecondsPerBeat), std::memory_order_relaxed);

        sequence.store(seq + 2, std::memory_order_release); // even: consistent
    }

    /**
     * Copies the latest consistent state into `out`. Returns false, leaving `out` untouched (so the
     * caller keeps its previous value), when nothing has been written yet or when no consistent
     * copy was obtained within kMaxReadAttempts (the writer was busy every time).
     */
    bool tryRead(TransportState& out) const noexcept
    {
        for (int attempt = 0; attempt < kMaxReadAttempts; ++attempt)
        {
            const std::uint64_t before = sequence.load(std::memory_order_acquire);
            if (before == 0)
                return false; // never written
            if ((before & 1u) != 0)
                continue; // write in progress

            TransportState copy;
            copy.ppq = std::bit_cast<double>(ppqBits.load(std::memory_order_relaxed));
            copy.ppqLastBarStart = std::bit_cast<double>(lastBarStartBits.load(std::memory_order_relaxed));
            copy.bpm = std::bit_cast<double>(bpmBits.load(std::memory_order_relaxed));
            unpackTimeSig(timeSig.load(std::memory_order_relaxed), copy);
            unpackFlags(flags.load(std::memory_order_relaxed), copy);
            copy.hostTimeNs = std::bit_cast<std::int64_t>(hostTime.load(std::memory_order_relaxed));
            copy.wallTimeNs = std::bit_cast<std::int64_t>(wallTime.load(std::memory_order_relaxed));
            copy.blockCounter = blockCounter.load(std::memory_order_relaxed);
            copy.seconds = std::bit_cast<double>(secondsBits.load(std::memory_order_relaxed));
            copy.rate = std::bit_cast<double>(rateBits.load(std::memory_order_relaxed));
            copy.seekGeneration = seekGen.load(std::memory_order_relaxed);
            copy.wrapCount = wraps.load(std::memory_order_relaxed);
            copy.countInBeat = std::bit_cast<double>(countInBeatBits.load(std::memory_order_relaxed));
            const auto shape = countInShape.load(std::memory_order_relaxed);
            copy.countInBeats = static_cast<int>(static_cast<std::uint32_t>(shape >> 32));
            copy.countInBeatsPerBar = static_cast<int>(static_cast<std::uint32_t>(shape & 0xFFFFFFFFu));
            copy.countInSecondsPerBeat = std::bit_cast<double>(countInSecondsBits.load(std::memory_order_relaxed));

            std::atomic_thread_fence(std::memory_order_acquire);
            if (sequence.load(std::memory_order_relaxed) == before)
            {
                out = copy;
                return true;
            }
        }
        return false;
    }

    /** Convenience wrapper around tryRead(); std::nullopt when tryRead() fails. */
    std::optional<TransportState> read() const noexcept
    {
        TransportState state;
        if (tryRead(state))
            return state;
        return std::nullopt;
    }

private:
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free, "64-bit atomics must be lock-free");

    static constexpr std::uint64_t kPlayingBit = 1u << 0;
    static constexpr std::uint64_t kLoopingBit = 1u << 1;
    static constexpr std::uint64_t kHasPositionBit = 1u << 2;
    static constexpr std::uint64_t kHasLastBarStartBit = 1u << 3;
    static constexpr std::uint64_t kHasSecondsBit = 1u << 4;
    static constexpr std::uint64_t kCountingInBit = 1u << 5;

    static std::uint64_t packTimeSig(int num, int den) noexcept
    {
        return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(num)) << 32) |
               static_cast<std::uint64_t>(static_cast<std::uint32_t>(den));
    }

    static void unpackTimeSig(std::uint64_t packed, TransportState& state) noexcept
    {
        state.timeSigNum = static_cast<int>(static_cast<std::uint32_t>(packed >> 32));
        state.timeSigDen = static_cast<int>(static_cast<std::uint32_t>(packed & 0xFFFFFFFFu));
    }

    static std::uint64_t packFlags(const TransportState& state) noexcept
    {
        return (state.isPlaying ? kPlayingBit : 0u) | (state.isLooping ? kLoopingBit : 0u) |
               (state.hasPosition ? kHasPositionBit : 0u) | (state.hasLastBarStart ? kHasLastBarStartBit : 0u) |
               (state.hasSeconds ? kHasSecondsBit : 0u) | (state.countingIn ? kCountingInBit : 0u);
    }

    static void unpackFlags(std::uint64_t packed, TransportState& state) noexcept
    {
        state.isPlaying = (packed & kPlayingBit) != 0;
        state.isLooping = (packed & kLoopingBit) != 0;
        state.hasPosition = (packed & kHasPositionBit) != 0;
        state.hasLastBarStart = (packed & kHasLastBarStartBit) != 0;
        state.hasSeconds = (packed & kHasSecondsBit) != 0;
        state.countingIn = (packed & kCountingInBit) != 0;
    }

    std::atomic<std::uint64_t> sequence{0};
    std::atomic<std::uint64_t> ppqBits{0};
    std::atomic<std::uint64_t> lastBarStartBits{0};
    std::atomic<std::uint64_t> bpmBits{0};
    std::atomic<std::uint64_t> timeSig{0};
    std::atomic<std::uint64_t> flags{0};
    std::atomic<std::uint64_t> hostTime{0};
    std::atomic<std::uint64_t> wallTime{0};
    std::atomic<std::uint64_t> blockCounter{0};
    std::atomic<std::uint64_t> secondsBits{0};
    std::atomic<std::uint64_t> rateBits{0};
    std::atomic<std::uint64_t> seekGen{0};
    std::atomic<std::uint64_t> wraps{0};
    std::atomic<std::uint64_t> countInBeatBits{0};
    std::atomic<std::uint64_t> countInShape{0};
    std::atomic<std::uint64_t> countInSecondsBits{0};
};

} // namespace tss::core
