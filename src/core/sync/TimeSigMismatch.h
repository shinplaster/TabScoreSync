// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <cstdint>
#include <optional>

namespace tss::core
{

/**
 * True when the two time signatures give bars of different LENGTH (num_a * den_b != num_b * den_a), so that 6/8
 * against 3/4 or 2/2 against 4/4 do not differ but 4/4 against 3/4 does (FR-SYNC-7). False when either signature
 * is invalid (a numerator or denominator that is not positive): there is nothing to compare then.
 */
bool barLengthsDiffer(int numeratorA, int denominatorA, int numeratorB, int denominatorB) noexcept;

/** The time signature of the DAW and the one of the score bar that the cursor is in, as seen at one moment. */
struct TimeSigObservation
{
    int dawNumerator = 4;
    int dawDenominator = 4;
    int scoreNumerator = 4;
    int scoreDenominator = 4;

    bool operator==(const TimeSigObservation& other) const noexcept = default;
};

/**
 * Decides when the "time signature mismatch" warning is shown (FR-SYNC-7). Hosts report a new time signature a
 * block late, and the display offset can put the cursor into the next bar slightly before the host's report
 * changes, so a mismatch of bar lengths is shown only after it has lasted kShowAfterNs without a break, and it
 * is hidden again only after it has been absent for kHideAfterNs without a break (no flicker).
 *
 * There is no clock inside: the caller passes "now" in nanoseconds of one monotonic clock. Message thread only
 * (not thread-safe).
 */
class TimeSigMismatchDetector
{
public:
    static constexpr std::int64_t kShowAfterNs = 500'000'000;
    static constexpr std::int64_t kHideAfterNs = 250'000'000;

    /**
     * Feeds one observation. `observed` is empty when the comparison cannot be made now (no score, no valid DAW
     * time signature, a stale transport, a position that is not inside the score): the warning is then hidden at
     * once and the timers start over. Returns what to show: empty for no warning, else the pair to name in it.
     * While the warning is shown (or while it waits to be shown) a change of the pair does not restart a timer,
     * and the pair of the latest mismatching observation is the one returned.
     */
    std::optional<TimeSigObservation> update(const std::optional<TimeSigObservation>& observed,
                                             std::int64_t nowNs) noexcept;

    /** Hides the warning and forgets the timers. */
    void reset() noexcept;

    bool isShown() const noexcept
    {
        return shown;
    }

private:
    bool shown = false;
    std::optional<std::int64_t> mismatchSinceNs; // start of the current unbroken run of mismatching observations
    std::optional<std::int64_t> agreeSinceNs;    // start of the current unbroken run of agreeing observations
    TimeSigObservation latestMismatch;
};

} // namespace tss::core
