// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/sync/StandaloneLoop.h"

#include "core/sync/OutputLatency.h"

#include <algorithm>
#include <cmath>

namespace tss::core
{

bool isUsableCountIn(const CountIn& countIn) noexcept
{
    return countIn.beats >= 1 && countIn.beats <= kMaxCountInBeats && countIn.beatsPerBar >= 1 &&
           countIn.beatsPerBar <= kMaxCountInBeatsPerBar && std::isfinite(countIn.beatSeconds) &&
           countIn.beatSeconds >= kMinCountInBeatSeconds && countIn.beatSeconds <= kMaxCountInBeatSeconds;
}

bool isUsableLoop(const StandaloneLoop& loop, double maxSeconds) noexcept
{
    return loop.enabled && std::isfinite(loop.startSeconds) && std::isfinite(loop.endSeconds) &&
           loop.startSeconds >= 0.0 && loop.endSeconds - loop.startSeconds >= kMinLoopSeconds &&
           loop.endSeconds <= maxSeconds;
}

double foldIntoLoop(double estimateSeconds, double blockStartSeconds, const StandaloneLoop& loop) noexcept
{
    if (!std::isfinite(estimateSeconds) || !isUsableLoop(loop, loop.endSeconds))
        return estimateSeconds;
    if (!(blockStartSeconds >= loop.startSeconds && blockStartSeconds < loop.endSeconds))
        return estimateSeconds; // outside the range: the transport does not wrap
    if (estimateSeconds < loop.endSeconds)
        return estimateSeconds;
    const double length = loop.endSeconds - loop.startSeconds;
    // The estimator runs at most 200 ms ahead, so this is nearly always less than one length; fmod keeps it in range.
    const double folded = loop.startSeconds + std::fmod(estimateSeconds - loop.endSeconds, length);
    return std::clamp(folded, loop.startSeconds, loop.endSeconds - kMinLoopSeconds * 0.5);
}

double compensatedLoopSeconds(double liveSeconds, double latencySeconds, double rate, const StandaloneLoop& loop,
                              double maxSeconds) noexcept
{
    if (!std::isfinite(liveSeconds))
        return liveSeconds;
    const double usableRate = std::isfinite(rate) && rate > 0.0 ? rate : 1.0;
    const double shifted = liveSeconds - sanitizedOutputLatency(latencySeconds) * usableRate;
    const bool inside =
        isUsableLoop(loop, maxSeconds) && liveSeconds >= loop.startSeconds && liveSeconds < loop.endSeconds;
    if (!inside || shifted >= loop.startSeconds)
        return std::min(std::max(shifted, 0.0), liveSeconds);
    const double deficit = loop.startSeconds - shifted;
    return std::max(loop.endSeconds - deficit, loop.startSeconds);
}

} // namespace tss::core
