// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <cstddef>

// Counts the heap allocations of the calling thread while a ScopedAllocationCount lives (global operator new is
// replaced in AllocationCounter.cpp for this test binary only). Used to check that the audio-thread code never
// allocates.
namespace tss::test
{

class ScopedAllocationCount
{
public:
    ScopedAllocationCount();
    ~ScopedAllocationCount();
    ScopedAllocationCount(const ScopedAllocationCount&) = delete;
    ScopedAllocationCount& operator=(const ScopedAllocationCount&) = delete;

    /** Allocations of this thread since construction. */
    std::size_t count() const;
};

} // namespace tss::test
