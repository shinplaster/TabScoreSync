// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>

#include <juce_core/juce_core.h>

namespace tss::core
{

/**
 * Lock-free single-slot hand-off of a byte block from a thread that must not allocate or block
 * (setStateInformation, which hosts may call on the audio thread) to a normal thread.
 *
 * The slot is allocated up front (the base capacity, 64 KiB in the plugin: a state without an embedded score is a few
 * hundred bytes). offer() normally only copies bytes into it; take() / peek() copy them out on the consumer side
 * (and may allocate there).
 *
 * Documented exception to "no allocation on the audio thread": a block larger than the base capacity (a state that
 * embeds a score, up to about 65 MiB) makes offer() allocate a bigger buffer and free the old one (the preallocated one, or an earlier
 * grown one) on the calling thread, while it owns the slot (Writing). Both the allocation and the free are exceptions
 * to the rule. That cannot be avoided if the host calls setStateInformation on the audio thread and the data must not be lost, and
 * it happens only when a project that embeds a score is loaded. When the block is consumed (take() or discard()) the
 * buffer shrinks back to the base capacity on the consumer side (allocating the small one and freeing the big one
 * there, while the consumer owns the slot), so the memory is not kept. If the
 * allocation fails, the new block is dropped and counted and a pending block stays as it was.
 *
 * Protocol. One atomic state: Empty, Writing, Ready, Reading.
 *  - offer(): CAS Empty -> Writing or Ready -> Writing, memcpy, store Ready (release). A pending,
 *    not yet consumed block is therefore replaced by the newer one (the newest state wins). If the
 *    slot is Writing or Reading, or the block does not fit, the block is dropped and counted.
 *  - take(): CAS Ready -> Reading, copy out, store Empty (release).
 *  - peek(): CAS Ready -> Reading, copy out, store Ready (release); the pending block stays. While
 *    the copy is made (a few microseconds) a concurrent offer() finds the slot Reading and drops
 *    its block; callers that need the newest block must not rely on peek() racing with offer().
 *  - discard(): CAS Ready -> Reading, shrink the buffer, store Empty, without copying; waits (yielding, bounded) while the slot is
 *    Writing or Reading.
 *  - A copy that fails (bad_alloc) in take() / peek() returns false and puts the slot back to Ready,
 *    so the slot can never stay Reading.
 *
 * Sequence numbers. Every accepted offer() stamps its block with the next value of a monotonically
 * increasing counter (one wait-free fetch_add); take() / peek() report it. Whoever applies states
 * records the sequence of the last state it applied (nextSequence() hands out a number for a state
 * that did not come through the slot) and ignores a block whose sequence is not newer. That keeps a
 * stale block from being applied over a newer state even when discard() could not remove it.
 *
 * Because every transition into Writing or Reading is a CAS from a specific state, the producer
 * and the consumers can never touch the buffer (or replace it) at the same time, and the acquire/release pair on
 * the state makes the buffer contents visible. offer() is wait-free (a bounded number of atomic
 * operations plus a memcpy of at most maxBlockSize() bytes) and never locks or logs; it allocates only for a block
 * above capacity() (see above). Any
 * number of threads may call any function; consumers exclude each other through the same CAS.
 */
class StateHandoff
{
public:
    /**
     * `baseCapacityBytes` is allocated up front and is what offer() can store without allocating. A block up to
     * `maxBlockSizeBytes` (default: the base capacity) is accepted too, at the price of one allocation in offer()
     * (see the class comment). Larger blocks are dropped.
     */
    explicit StateHandoff(std::size_t baseCapacityBytes, std::size_t maxBlockSizeBytes = 0);

    /** The preallocated capacity. */
    std::size_t capacity() const noexcept
    {
        return baseCapacity;
    }

    /** The largest block that offer() accepts. */
    std::size_t maxBlockSize() const noexcept
    {
        return maxBlockBytes;
    }

    /**
     * Size of the buffer right now (the base capacity, or larger while a big block is held or until the next take()
     * / discard() gives it back). Diagnostic only, for tests: under concurrency the value is stale as soon as it is
     * read.
     */
    std::size_t currentBufferCapacity() const noexcept
    {
        return bufferCapacity.load(std::memory_order_relaxed);
    }

    /** Copies the block into the slot. False (and counted in droppedCount()) if it was dropped. */
    bool offer(const void* data, std::size_t size) noexcept;

    /** Moves a pending block into `out` and empties the slot. False when nothing is pending, or when
        the copy ran out of memory (the block then stays pending). Never throws. */
    bool take(juce::MemoryBlock& out, std::uint64_t* sequence = nullptr) noexcept;

    /** Copies a pending block into `out` and leaves it pending. False when nothing is pending. Never throws. */
    bool peek(juce::MemoryBlock& out, std::uint64_t* sequence = nullptr) noexcept;

    /**
     * Returns the next sequence number (always greater than every number handed out or stamped
     * before; the first one is 1). For a state that is applied without going through the slot, so
     * that it is ordered against the blocks that do. Wait-free.
     */
    std::uint64_t nextSequence() noexcept
    {
        return sequenceCounter.fetch_add(1, std::memory_order_relaxed) + 1;
    }

    /**
     * Drops a pending block without copying it. Waits a bounded time (yielding) while the slot is
     * being written or read by another thread. Returns true when the slot is empty afterwards (a
     * producer may of course offer a new block right after). Never allocates or throws.
     */
    bool discard() noexcept;

    /** True when a block is waiting (or being read by another consumer right now). */
    bool hasPending() const noexcept;

    /** Number of blocks offer() dropped because the slot was busy or the block was too large. */
    std::uint64_t droppedCount() const noexcept
    {
        return dropped.load(std::memory_order_relaxed);
    }

private:
    enum class Slot : std::uint8_t
    {
        Empty,
        Writing,
        Ready,
        Reading
    };

    bool copyOut(juce::MemoryBlock& out, std::uint64_t* sequence, Slot stateAfter) noexcept;
    /** Replaces a grown buffer by one of the base capacity. Only while the slot is owned (Reading). */
    void shrinkToBase() noexcept;

    // `buffer` and `bufferCapacity` change hands with the slot: only the thread that owns it (Writing / Reading)
    // may touch them.
    std::unique_ptr<std::byte[]> buffer;
    const std::size_t baseCapacity;
    const std::size_t maxBlockBytes;
    std::atomic<std::size_t> bufferCapacity; // atomic only so that currentBufferCapacity() is race-free to read
    std::size_t storedSize = 0;       // protected by the Writing / Reading ownership of the slot
    std::uint64_t storedSequence = 0; // same
    std::atomic<Slot> state{Slot::Empty};
    std::atomic<std::uint64_t> dropped{0};
    std::atomic<std::uint64_t> sequenceCounter{0};

    static_assert(std::atomic<Slot>::is_always_lock_free, "the slot state must be lock-free");
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free, "the sequence counter must be lock-free");
};

} // namespace tss::core
