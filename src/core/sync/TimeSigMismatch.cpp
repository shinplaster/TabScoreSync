// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/sync/TimeSigMismatch.h"

namespace tss::core
{

bool barLengthsDiffer(int numeratorA, int denominatorA, int numeratorB, int denominatorB) noexcept
{
    if (numeratorA <= 0 || denominatorA <= 0 || numeratorB <= 0 || denominatorB <= 0)
        return false;
    // 64-bit products: two ints cannot overflow them.
    return static_cast<std::int64_t>(numeratorA) * denominatorB != static_cast<std::int64_t>(numeratorB) * denominatorA;
}

void TimeSigMismatchDetector::reset() noexcept
{
    shown = false;
    mismatchSinceNs.reset();
    agreeSinceNs.reset();
}

std::optional<TimeSigObservation> TimeSigMismatchDetector::update(const std::optional<TimeSigObservation>& observed,
                                                                  std::int64_t nowNs) noexcept
{
    if (!observed)
    {
        reset();
        return std::nullopt;
    }

    if (barLengthsDiffer(observed->dawNumerator, observed->dawDenominator, observed->scoreNumerator,
                         observed->scoreDenominator))
    {
        latestMismatch = *observed;
        agreeSinceNs.reset();
        if (!mismatchSinceNs)
            mismatchSinceNs = nowNs;
        if (!shown && nowNs - *mismatchSinceNs >= kShowAfterNs)
            shown = true;
    }
    else
    {
        mismatchSinceNs.reset();
        if (!agreeSinceNs)
            agreeSinceNs = nowNs;
        if (shown && nowNs - *agreeSinceNs >= kHideAfterNs)
            shown = false;
    }

    if (shown)
        return latestMismatch;
    return std::nullopt;
}

} // namespace tss::core
