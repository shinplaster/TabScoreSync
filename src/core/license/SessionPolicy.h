// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <cstdint>

namespace tss::core::license
{

/**
 * Decisions of the license service of an open process, kept free of threads and clocks so that they can be tested.
 */

/** The records must have been read this long after start(), or the state becomes "records unavailable" (10 s). */
inline constexpr std::int64_t kEvaluationWatchdogMs = 10'000;

/**
 * True when the watchdog must publish "records unavailable": the records have not been read (`published` false: no
 * state of any kind was published yet) and `elapsedMs` have passed since start(). The limit is generous: the
 * inter-process lock alone may be waited for 3 s, and DPAPI or a roaming profile can be slow, and a licensed user
 * should not see the limited state on such a computer.
 */
constexpr bool evaluationWatchdogDue(bool published, std::int64_t elapsedMs) noexcept
{
    return !published && elapsedMs >= kEvaluationWatchdogMs;
}

/**
 * True when the license panel may start an activation. The state "records unavailable" that the watchdog publishes
 * does not count: the start-up job that reads the records is still stuck, and a job queued behind it would wait
 * forever. `recordsRead` is true once the start-up job published its own result.
 */
constexpr bool activationAllowed(bool recordsRead, bool busy) noexcept
{
    return recordsRead && !busy;
}

/**
 * The time that a trial that is already running is measured against in an open process: the latest of the clock now
 * and the clock at start() plus the time that has passed by a monotonic clock since then. Setting the clock back after
 * the start therefore does not freeze or lengthen the trial. `elapsedMs` below 0 counts as 0.
 */
constexpr std::int64_t sessionClockNow(std::int64_t clockNow, std::int64_t clockAtStart, std::int64_t elapsedMs) noexcept
{
    const std::int64_t elapsed = elapsedMs < 0 ? 0 : elapsedMs / 1000;
    const std::int64_t monotonic = clockAtStart + elapsed;
    return clockNow > monotonic ? clockNow : monotonic;
}

} // namespace tss::core::license
