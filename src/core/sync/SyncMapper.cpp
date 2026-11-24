// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/sync/SyncMapper.h"

#include <algorithm>
#include <cmath>

namespace tss::core
{

ScorePosition SyncMapper::map(double dawPpq) const noexcept
{
    ScorePosition position;

    const double anchor = std::isfinite(settings.anchorDawPpq) ? settings.anchorDawPpq : 0.0;
    // The anchor is the DAW position of bar 1 (the first full bar after a pickup: timeline.barOnePpq()).
    const auto located = timeline.locate(dawPpq - anchor + timeline.barOnePpq());
    if (!located)
        return position; // NoScore

    switch (located->status)
    {
    case TimelineStatus::BeforeStart:
        position.status = SyncStatus::BeforeStart;
        break;
    case TimelineStatus::Inside:
        position.status = SyncStatus::Inside;
        break;
    case TimelineStatus::AfterEnd:
        position.status = SyncStatus::AfterEnd;
        break;
    }

    const TimelineEntry& entry = timeline.entries()[located->entryIndex];
    position.entryIndex = located->entryIndex;
    position.masterBarIndex = entry.masterBarIndex;
    position.barNumber = printedBarNumber(score, entry.masterBarIndex);
    position.pass = entry.pass;
    position.inBarPpq = located->inBarPpq + 0.0; // never -0.0

    // Entries are built from valid master bar indices, but stay defensive about a mismatching score.
    if (entry.masterBarIndex >= 0 && static_cast<std::size_t>(entry.masterBarIndex) < score.masterBars.size())
        position.timeSig = score.masterBars[static_cast<std::size_t>(entry.masterBarIndex)].timeSig;

    // Beat length follows the score bar's denominator. A bar with an unusable signature (cannot be in
    // a timeline, but be safe) is treated as a single beat.
    const int numerator = position.timeSig.numerator;
    const int denominator = position.timeSig.denominator;
    double beatLength = entry.lengthPpq;
    int beatCount = 1;
    if (numerator > 0 && denominator > 0)
    {
        beatLength = 4.0 / static_cast<double>(denominator);
        beatCount = numerator;
    }

    // A position a rounding error short of a beat boundary counts as the next beat. The beats of a pickup are counted from
    // the start of its full bar (a pickup of one beat in 4/4 is beat 4).
    const double leadIn = std::isfinite(entry.leadInPpq) && entry.leadInPpq > 0.0 ? entry.leadInPpq : 0.0;
    double beats = (position.inBarPpq + leadIn) / beatLength;
    const double nearestBoundary = std::round(beats);
    if (std::fabs(beats - nearestBoundary) <= kBoundaryEpsilonPpq / beatLength)
        beats = nearestBoundary;
    const int index = static_cast<int>(std::clamp(std::floor(beats), 0.0, static_cast<double>(beatCount - 1)));
    position.beatIndex = index;
    position.beatFraction = std::clamp(beats - static_cast<double>(index), 0.0, 1.0) + 0.0; // never -0.0
    return position;
}

} // namespace tss::core
