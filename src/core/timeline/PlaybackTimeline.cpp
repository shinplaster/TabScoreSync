// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/timeline/PlaybackTimeline.h"

#include "core/model/Rational.h"

#include <algorithm>
#include <cmath>
#include <exception>

namespace tss::core
{

PlaybackTimeline::PlaybackTimeline(const ScoreModel& score, const std::vector<ExpandedBar>& order)
{
    try
    {
        entryList.reserve(order.size());

        Rational exactStart; // sum of the lengths in whole notes
        bool exactValid = true;
        double approxStart = 0.0; // used once the exact sum overflowed (in PPQ)

        for (const ExpandedBar& expanded : order)
        {
            if (expanded.masterBarIndex < 0 ||
                static_cast<std::size_t>(expanded.masterBarIndex) >= score.masterBars.size())
            {
                ++skipped;
                continue;
            }
            const MasterBar& master = score.masterBars[static_cast<std::size_t>(expanded.masterBarIndex)];
            const Rational duration = master.duration();
            // Multiplying by 4 is exact in floating point, so this is the nearest double of the exact value.
            const double length = duration.toDouble() * 4.0;
            if (duration.isZero() || duration.isNegative() || !std::isfinite(length) || !(length > 0.0))
            {
                ++skipped;
                continue;
            }

            const Rational leadIn = master.pickupLeadIn();
            const double leadInPpq = leadIn.toDouble() * 4.0;
            if (entryList.empty() && leadIn > Rational(0))
            {
                // A pickup at the start: the timeline starts with its missing beats (exactStart is still 0 here).
                exactStart = leadIn;
            }
            const double start = exactValid ? exactStart.toDouble() * 4.0 : approxStart;
            if (!std::isfinite(start) || !std::isfinite(leadInPpq))
            {
                ++skipped;
                continue;
            }
            entryList.push_back(TimelineEntry{expanded.masterBarIndex, start, length, expanded.pass, leadInPpq});

            if (exactValid)
            {
                if (const auto next = Rational::tryAdd(exactStart, duration))
                {
                    exactStart = *next;
                }
                else
                {
                    exactValid = false;
                    approxStart = start + length;
                }
            }
            else
            {
                approxStart += length;
            }
        }

        if (!entryList.empty())
        {
            const double end = exactValid ? exactStart.toDouble() * 4.0 : approxStart;
            total = std::max(end, entryList.back().startPpq + entryList.back().lengthPpq);
        }
    }
    catch (const std::exception&)
    {
        entryList.clear();
        total = 0.0;
    }
}

std::optional<TimelinePosition> PlaybackTimeline::locate(double scorePpq) const noexcept
{
    if (entryList.empty())
        return std::nullopt;

    TimelinePosition position;
    if (std::isnan(scorePpq) || scorePpq < entryList.front().startPpq - kBoundaryEpsilonPpq)
        return position; // BeforeStart (also the missing beats of a pickup at the start), entry 0, inBarPpq 0

    if (scorePpq >= total - kBoundaryEpsilonPpq)
    {
        position.status = TimelineStatus::AfterEnd;
        position.entryIndex = entryList.size() - 1;
        position.inBarPpq = entryList.back().lengthPpq;
        return position;
    }

    // Last entry whose start is <= scorePpq, where a start up to kBoundaryEpsilonPpq ahead still
    // counts (a position a rounding error short of a bar start belongs to that bar). Starts are
    // strictly increasing and entry 0 starts at leadInPpq() (0 without a pickup).
    const double probe = scorePpq + kBoundaryEpsilonPpq;
    const auto it = std::upper_bound(entryList.begin(), entryList.end(), probe,
                                     [](double value, const TimelineEntry& entry) { return value < entry.startPpq; });
    const std::size_t index = it == entryList.begin() ? 0 : static_cast<std::size_t>(it - entryList.begin()) - 1;
    const TimelineEntry& entry = entryList[index];

    position.status = TimelineStatus::Inside;
    position.entryIndex = index;
    // Adding +0.0 turns a negative zero (scorePpq = -0.0 at the start of bar 1) into +0.0.
    position.inBarPpq = std::clamp(scorePpq - entry.startPpq, 0.0, entry.lengthPpq) + 0.0;
    return position;
}

} // namespace tss::core
