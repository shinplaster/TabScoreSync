// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/state/StateHandoff.h"

#include <cstring>
#include <new>
#include <thread>

namespace tss::core
{

namespace
{

std::unique_ptr<std::byte[]> allocateBuffer(std::size_t size)
{
    // Not zero-filled: the contents are always written before they are read.
    return std::make_unique_for_overwrite<std::byte[]>(size > 0 ? size : 1);
}

} // namespace

StateHandoff::StateHandoff(std::size_t baseCapacityBytes, std::size_t maxBlockSizeBytes)
    : buffer(allocateBuffer(baseCapacityBytes))
    , baseCapacity(baseCapacityBytes)
    , maxBlockBytes(maxBlockSizeBytes > baseCapacityBytes ? maxBlockSizeBytes : baseCapacityBytes)
    , bufferCapacity(baseCapacityBytes)
{
}

bool StateHandoff::offer(const void* data, std::size_t size) noexcept
{
    if (data == nullptr || size == 0)
        return false; // nothing to hand over; not a drop

    if (size > maxBlockBytes)
    {
        dropped.fetch_add(1, std::memory_order_relaxed);
        return false;
    }

    Slot expected = state.load(std::memory_order_acquire);
    if ((expected != Slot::Empty && expected != Slot::Ready) ||
        !state.compare_exchange_strong(expected, Slot::Writing, std::memory_order_acq_rel, std::memory_order_acquire))
    {
        dropped.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    // `expected` still holds the state before Writing (Empty or Ready).

    if (size > bufferCapacity.load(std::memory_order_relaxed))
    {
        // The only allocation of the producer side: a block larger than the preallocated buffer (an embedded
        // score). The slot is ours (Writing), so nobody else touches the buffer. If memory runs out, the slot goes
        // back to what it was (a pending block, if any, stays intact) and the new block is dropped.
        try
        {
            buffer = allocateBuffer(size);
            bufferCapacity.store(size, std::memory_order_relaxed);
        }
        catch (...)
        {
            // The old buffer is still in place (the assignment happens only after a successful allocation).
            state.store(expected, std::memory_order_release);
            dropped.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
    }

    std::memcpy(buffer.get(), data, size);
    storedSize = size;
    storedSequence = sequenceCounter.fetch_add(1, std::memory_order_relaxed) + 1;
    state.store(Slot::Ready, std::memory_order_release);
    return true;
}

void StateHandoff::shrinkToBase() noexcept
{
    // Called while the slot is owned (Reading). Allocating the small buffer first keeps the big one if that fails.
    if (bufferCapacity.load(std::memory_order_relaxed) <= baseCapacity)
        return;
    try
    {
        buffer = allocateBuffer(baseCapacity);
        bufferCapacity.store(baseCapacity, std::memory_order_relaxed);
    }
    catch (...)
    {
    }
}

bool StateHandoff::copyOut(juce::MemoryBlock& out, std::uint64_t* sequence, Slot stateAfter) noexcept
{
    Slot expected = Slot::Ready;
    if (!state.compare_exchange_strong(expected, Slot::Reading, std::memory_order_acq_rel, std::memory_order_acquire))
        return false;

    // The slot is owned by this thread now; the copy may allocate (consumer side). The guard
    // releases the slot on every path: after a failed copy (bad_alloc) the block is still pending, so
    // the slot goes back to Ready instead of staying Reading forever.
    struct SlotRelease
    {
        std::atomic<Slot>& slot;
        Slot releaseTo = Slot::Ready;

        ~SlotRelease()
        {
            slot.store(releaseTo, std::memory_order_release);
        }
    } release{state};

    try
    {
        out.replaceAll(buffer.get(), storedSize);
    }
    catch (...)
    {
        return false;
    }
    if (sequence != nullptr)
        *sequence = storedSequence;
    if (stateAfter == Slot::Empty)
        shrinkToBase(); // the block has left: give a large buffer back
    release.releaseTo = stateAfter;
    return true;
}

bool StateHandoff::take(juce::MemoryBlock& out, std::uint64_t* sequence) noexcept
{
    return copyOut(out, sequence, Slot::Empty);
}

bool StateHandoff::peek(juce::MemoryBlock& out, std::uint64_t* sequence) noexcept
{
    return copyOut(out, sequence, Slot::Ready);
}

bool StateHandoff::discard() noexcept
{
    // A write or read lasts a few microseconds; yielding for this many rounds is far more than enough.
    constexpr int kMaxAttempts = 10000;
    for (int attempt = 0; attempt < kMaxAttempts; ++attempt)
    {
        Slot expected = state.load(std::memory_order_acquire);
        if (expected == Slot::Empty)
            return true;
        if (expected == Slot::Ready &&
            state.compare_exchange_strong(expected, Slot::Reading, std::memory_order_acq_rel, std::memory_order_acquire))
        {
            // Owned while "Reading": a large buffer can be given back before the slot is emptied.
            shrinkToBase();
            state.store(Slot::Empty, std::memory_order_release);
            return true;
        }
        std::this_thread::yield();
    }
    return false;
}

bool StateHandoff::hasPending() const noexcept
{
    const Slot current = state.load(std::memory_order_acquire);
    return current == Slot::Ready || current == Slot::Reading;
}

} // namespace tss::core
