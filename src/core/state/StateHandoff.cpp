// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/state/StateHandoff.h"

#include <cstring>
#include <thread>

namespace tss::core
{

StateHandoff::StateHandoff(std::size_t capacityBytes)
    : buffer(std::make_unique<std::byte[]>(capacityBytes > 0 ? capacityBytes : 1))
    , bufferCapacity(capacityBytes)
{
}

bool StateHandoff::offer(const void* data, std::size_t size) noexcept
{
    if (data == nullptr || size == 0)
        return false; // nothing to hand over; not a drop

    if (size > bufferCapacity)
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

    std::memcpy(buffer.get(), data, size);
    storedSize = size;
    storedSequence = sequenceCounter.fetch_add(1, std::memory_order_relaxed) + 1;
    state.store(Slot::Ready, std::memory_order_release);
    return true;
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
            state.compare_exchange_strong(expected, Slot::Empty, std::memory_order_acq_rel, std::memory_order_acquire))
            return true;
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
