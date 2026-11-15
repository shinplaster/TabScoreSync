// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <atomic>
#include <cstdint>

namespace tss::core
{

/**
 * Cooperative cancellation flag for long-running core work (loading and expanding a score).
 *
 * The owner calls cancel() from any thread; the worker polls isCancelled() at points that are
 * cheap to abandon and returns LoadError::Cancelled (or a result flagged `cancelled`). Work that is
 * blocked inside the operating system (a file stat or read on a slow volume) cannot be interrupted
 * this way; it ends when the system call returns. A token can only go from "not cancelled" to
 * "cancelled"; use a new token for a new request.
 *
 * All core functions that accept a token treat a null pointer as "never cancelled".
 */
class CancellationToken
{
public:
    void cancel() noexcept
    {
        flag.store(true, std::memory_order_relaxed);
    }

    bool isCancelled() const noexcept
    {
        if (flag.load(std::memory_order_relaxed))
            return true;

        // Deterministic hook for tests: cancel on the n-th poll (see cancelAfterPolls()).
        const std::uint64_t limit = pollLimit.load(std::memory_order_relaxed);
        if (limit != 0 && pollCount.fetch_add(1, std::memory_order_relaxed) + 1 >= limit)
        {
            flag.store(true, std::memory_order_relaxed);
            return true;
        }
        return false;
    }

    /**
     * Test hook: the token cancels itself when it is polled for the `polls`-th time (1 = at the first
     * poll). It lets a test stop a load in the middle of a loop without racing a second thread.
     * Production code never calls it; 0 (the default) disables it.
     */
    void cancelAfterPolls(std::uint64_t polls) noexcept
    {
        pollLimit.store(polls, std::memory_order_relaxed);
    }

private:
    mutable std::atomic<bool> flag{false};
    std::atomic<std::uint64_t> pollLimit{0};
    mutable std::atomic<std::uint64_t> pollCount{0};
};

/** Null-safe poll. */
inline bool isCancelled(const CancellationToken* token) noexcept
{
    return token != nullptr && token->isCancelled();
}

} // namespace tss::core
