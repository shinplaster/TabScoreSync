// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/sync/SyncAnchor.h"

#include "core/timeline/PlaybackTimeline.h"

#include <cmath>

namespace tss::core
{

namespace
{

// Tolerance for host rounding noise, shared with the timeline lookup.
constexpr double kBarStartEpsilon = kBoundaryEpsilonPpq;

} // namespace

std::optional<double> barLengthPpq(int numerator, int denominator)
{
    if (numerator <= 0 || denominator <= 0)
        return std::nullopt;
    const double length = static_cast<double>(numerator) * 4.0 / static_cast<double>(denominator);
    if (!std::isfinite(length) || !(length > 0.0))
        return std::nullopt;
    return length;
}

std::optional<double> anchorFromCurrentBar(const TransportState& state)
{
    if (!state.hasPosition || !std::isfinite(state.ppq))
        return std::nullopt;

    const double length = barLengthPpq(state.timeSigNum, state.timeSigDen).value_or(4.0);

    // The host's bar start is used only when it is plausible: not after ppq (within the rounding
    // tolerance) and less than one bar before it. A host that reports garbage here (a stale value, a
    // start from another meter) would otherwise put the anchor on the wrong bar. The upper bound is
    // length - epsilon, the same tolerance PlaybackTimeline::locate applies: a position a rounding
    // error short of the next bar belongs to that bar, so the floor fallback below must decide it.
    bool useHostBarStart = false;
    if (state.hasLastBarStart && std::isfinite(state.ppqLastBarStart))
    {
        const double sinceBarStart = state.ppq - state.ppqLastBarStart;
        useHostBarStart = sinceBarStart >= -kBarStartEpsilon && sinceBarStart < length - kBarStartEpsilon;
    }

    double anchor = 0.0;
    if (useHostBarStart)
    {
        anchor = state.ppqLastBarStart;
    }
    else
    {
        // The epsilon lets 15.999999999999998 count as the start of bar 5 (length 4).
        anchor = std::floor((state.ppq + kBarStartEpsilon) / length) * length;
    }

    if (!std::isfinite(anchor) || std::fabs(anchor) > kMaxAnchorPpq)
        return std::nullopt;
    return anchor + 0.0; // adding +0.0 turns a negative zero into +0.0
}

std::optional<double> anchorFromDawBarNumber(int barNumber, int timeSigNum, int timeSigDen)
{
    const auto length = barLengthPpq(timeSigNum, timeSigDen);
    if (!length)
        return std::nullopt;
    const double anchor = (static_cast<double>(barNumber) - 1.0) * *length;
    if (!std::isfinite(anchor) || std::fabs(anchor) > kMaxAnchorPpq)
        return std::nullopt;
    return anchor;
}

} // namespace tss::core
