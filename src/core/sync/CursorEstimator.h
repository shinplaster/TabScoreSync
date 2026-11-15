// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/sync/TransportState.h"

#include <cstdint>

namespace tss::core
{

/**
 * Turns the block-rate TransportState (one update per processBlock, e.g. every 11 ms) into a smooth
 * display position that can be sampled at the GUI frame rate.
 *
 * There is no clock inside: the caller passes "now" in nanoseconds of the same monotonic clock that
 * the audio thread used for TransportState::wallTimeNs. That keeps the class deterministic and
 * unit-testable. Message thread only (not thread-safe).
 *
 * Rules:
 *  - Playing: estimate = ppq + elapsed * bpm / 60e9 where elapsed = now - wallTimeNs, clamped to
 *    [0, kMaxExtrapolationNs] (stall guard: if the host stops delivering blocks, the cursor stops
 *    at most 200 ms ahead instead of running away).
 *  - Stopped: exactly the snapshot ppq (locator moves are followed without smoothing).
 *  - Monotonic while playing: if the new estimate is behind the previous output by at most
 *    kJitterToleranceMs worth of PPQ at the current tempo, the previous output is held. A larger
 *    step back (loop, seek), any step forward, a start of playback, a stop, and a reset of
 *    blockCounter are discontinuities / normal progress and are followed immediately.
 *  - displayOffsetMs * bpm / 60000 is added while playing (FR-SYNC-6); not while stopped, so a
 *    parked cursor shows the exact locator position.
 *  - Stale snapshot: when now - wallTimeNs exceeds kStaleAfterNs the host is no longer calling
 *    processBlock, so the transport is treated as stopped: no extrapolation and no offset, the
 *    cursor stays on the last reported position.
 *  - Invalid input (hasPosition false, non-finite ppq) leaves the state untouched and returns the
 *    previous output (0 when there is none). A non-finite or non-positive bpm disables
 *    extrapolation, the jitter hold and the offset.
 */
class CursorEstimator
{
public:
    /** Longest time the estimate runs ahead of the last snapshot. */
    static constexpr std::int64_t kMaxExtrapolationNs = 200'000'000;
    /** Backward steps up to this many milliseconds (at the current tempo) are treated as jitter. */
    static constexpr double kJitterToleranceMs = 20.0;
    /** Tempo above which the input is treated as invalid (guards against overflow). */
    static constexpr double kMaxBpm = 100'000.0;
    /** A snapshot older than this (no processBlock for that long) counts as a stopped transport. */
    static constexpr std::int64_t kStaleAfterNs = 1'000'000'000;

    /** Returns the display position in quarter notes. */
    double update(const TransportState& state, std::int64_t nowNs, double displayOffsetMs = 0.0) noexcept;

    /** Forgets the previous output (e.g. when a new score is loaded or the anchor changes). */
    void reset() noexcept;

    /** The value returned by the last successful update(), 0 after reset(). */
    double lastOutput() const noexcept
    {
        return previousOutput;
    }

    bool hasOutput() const noexcept
    {
        return havePrevious;
    }

private:
    bool havePrevious = false;
    double previousOutput = 0.0;
    bool previousPlaying = false;
    std::uint64_t previousBlockCounter = 0;
};

} // namespace tss::core
