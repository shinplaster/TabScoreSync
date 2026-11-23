// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/sync/ClickSchedule.h"

#include <cmath>
#include <new>

namespace tss::core
{

ClickSchedule buildClickSchedule(const ScoreModel& score, const PlaybackTimeline& timeline, const TempoMap& tempoMap,
                                 const CancellationToken* cancel) noexcept
{
    ClickSchedule schedule;
    try
    {
        bool firstEntry = true;
        for (const auto& entry : timeline.entries())
        {
            if (isCancelled(cancel))
                break;
            const bool isFirst = firstEntry;
            firstEntry = false;
            if (entry.masterBarIndex < 0 || static_cast<std::size_t>(entry.masterBarIndex) >= score.masterBars.size())
                continue;
            const int denominator =
                score.masterBars[static_cast<std::size_t>(entry.masterBarIndex)].timeSig.denominator;
            if (denominator < 1)
                continue;
            const double beatPpq = 4.0 / static_cast<double>(denominator);
            // A pickup clicks on the beats of its full bar, which starts leadInPpq before the entry: at the start of the
            // timeline all of them (the missing beats are played as a count before the pickup), a pickup played again later
            // only those from its start on.
            const double leadIn = std::isfinite(entry.leadInPpq) && entry.leadInPpq > 0.0 ? entry.leadInPpq : 0.0;
            const double barStart = entry.startPpq - leadIn;
            const double from = isFirst ? 0.0 : leadIn - kBoundaryEpsilonPpq;
            const double limit = leadIn + entry.lengthPpq - kBoundaryEpsilonPpq;
            for (std::size_t k = 0;; ++k)
            {
                const double offset = static_cast<double>(k) * beatPpq;
                if (!(offset < limit))
                    break;
                if (offset < from)
                    continue;
                if (schedule.clicks.size() >= ClickSchedule::kMaxClicks)
                {
                    schedule.truncated = true;
                    break;
                }
                const double ppq = barStart + offset;
                schedule.clicks.push_back(ClickPoint{ppq, tempoMap.ppqToSeconds(ppq), k == 0});
            }
            if (schedule.truncated)
                break;
        }
        schedule.clicks.shrink_to_fit();
    }
    catch (const std::bad_alloc&)
    {
        schedule.clicks = {};
        schedule.truncated = true;
    }
    return schedule;
}

} // namespace tss::core
