// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/sync/CursorEstimator.h"

#include <algorithm>
#include <cmath>

namespace tss::core
{

double CursorEstimator::update(const TransportState& state, std::int64_t nowNs, double displayOffsetMs) noexcept
{
    if (!state.hasPosition || !std::isfinite(state.ppq))
        return previousOutput;

    const bool bpmValid = std::isfinite(state.bpm) && state.bpm > 0.0 && state.bpm <= kMaxBpm;
    const double bpm = bpmValid ? state.bpm : 0.0;

    // Subtract in double so that no pair of int64 values can overflow.
    const double rawElapsed = static_cast<double>(nowNs) - static_cast<double>(state.wallTimeNs);
    // No block for a long time: the host stopped calling us, so do not run ahead of a stale snapshot.
    const bool playing = state.isPlaying && !(rawElapsed > static_cast<double>(kStaleAfterNs));

    double estimate = state.ppq;
    if (playing)
    {
        const double elapsedNs = std::clamp(rawElapsed, 0.0, static_cast<double>(kMaxExtrapolationNs));
        estimate += elapsedNs * bpm / 60.0e9;
        if (std::isfinite(displayOffsetMs))
            estimate += displayOffsetMs * bpm / 60000.0;
    }
    if (!std::isfinite(estimate))
        return previousOutput;

    double output = estimate;
    const bool continuousPlayback =
        havePrevious && previousPlaying && playing && state.blockCounter >= previousBlockCounter;
    if (continuousPlayback && bpmValid)
    {
        const double behind = previousOutput - estimate;
        const double tolerance = kJitterToleranceMs * bpm / 60000.0;
        if (behind > 0.0 && behind <= tolerance)
            output = previousOutput; // jitter: hold, never move backwards
    }

    havePrevious = true;
    previousOutput = output;
    previousPlaying = playing;
    previousBlockCounter = state.blockCounter;
    return output;
}

void CursorEstimator::reset() noexcept
{
    havePrevious = false;
    previousOutput = 0.0;
    previousPlaying = false;
    previousBlockCounter = 0;
}

} // namespace tss::core
