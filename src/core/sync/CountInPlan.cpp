// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/sync/CountInPlan.h"

#include <algorithm>
#include <cmath>

namespace tss::core
{

std::optional<CountInPlan> planCountIn(const PlaybackTimeline& timeline, const ScoreModel& score, const TempoMap& tempoMap,
                                       double positionPpq, int bars, bool includeLeadIn) noexcept
{
    if (timeline.empty())
        return std::nullopt;
    const auto located = timeline.locate(std::isfinite(positionPpq) ? positionPpq : 0.0);
    if (!located)
        return std::nullopt;
    const std::size_t entryIndex = located->entryIndex; // BeforeStart: the first entry, AfterEnd: the last
    const auto& entry = timeline.entries()[entryIndex];

    TimeSignature signature;
    if (entry.masterBarIndex >= 0 && static_cast<std::size_t>(entry.masterBarIndex) < score.masterBars.size())
        signature = score.masterBars[static_cast<std::size_t>(entry.masterBarIndex)].timeSig;
    const int numerator = std::clamp(signature.numerator, 1, kMaxCountInBeatsPerBar);
    const int denominator = signature.denominator > 0 ? signature.denominator : 4;
    const double beatPpq = 4.0 / static_cast<double>(denominator);

    CountInPlan plan;
    plan.masterBarIndex = entry.masterBarIndex;
    plan.startPpq = entry.startPpq;
    int beats = std::clamp(bars, kMinCountInBars, kMaxCountInBars) * numerator;

    if (entryIndex == 0 && entry.leadInPpq > 0.0)
    {
        // The pickup at the start: its missing beats lie before it, from 0.
        const double missingBeats = entry.leadInPpq / beatPpq;
        const double whole = std::round(missingBeats);
        if (includeLeadIn && std::abs(missingBeats - whole) < 1.0e-6 && whole >= 1.0)
            beats += static_cast<int>(whole); // counted in; the play head starts at the pickup
        else
            plan.startPpq = 0.0; // the missing part plays as rests
    }

    const double bpm = tempoMap.bpmAt(plan.startPpq);
    plan.countIn.beats = std::min(beats, kMaxCountInBeats);
    plan.countIn.beatsPerBar = numerator;
    plan.countIn.beatSeconds =
        std::clamp(beatPpq * 60.0 / (std::isfinite(bpm) && bpm > 0.0 ? bpm : TempoMap::kDefaultBpm),
                   kMinCountInBeatSeconds, kMaxCountInBeatSeconds);
    return plan;
}

} // namespace tss::core
