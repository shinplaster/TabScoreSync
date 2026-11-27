// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/timeline/AudioSyncMap.h"

#include <algorithm>
#include <cmath>
#include <new>
#include <optional>
#include <utility>

namespace tss::core
{

namespace
{

/** Positions closer than this (quarter notes) count as the same position. */
constexpr double kMinPpqGap = 1.0e-9;
/** Audio times closer than this (seconds; far below one frame) count as the same time. */
constexpr double kMinSecondsGap = 1.0e-9;

bool usable(const std::optional<double>& bpm) noexcept
{
    return bpm && std::isfinite(*bpm) && *bpm >= TempoMap::kMinBpm && *bpm <= TempoMap::kMaxBpm;
}

/** The tempo that continues a kept point outward: its ModifiedTempo, else the neighbouring gap, else OriginalTempo,
 * else 120. */
double outwardTempo(const SyncPoint& point, std::optional<double> gapBpm) noexcept
{
    if (usable(point.modifiedTempo))
        return *point.modifiedTempo;
    if (gapBpm)
        return *gapBpm;
    if (usable(point.originalTempo))
        return *point.originalTempo;
    return TempoMap::kDefaultBpm;
}

} // namespace

AudioSyncMap::AudioSyncMap(const ScoreModel& score, const PlaybackTimeline& timeline)
{
    if (!score.backingTrack || score.syncPoints.empty() || timeline.empty())
        return;

    try
    {
        const auto barCount = score.masterBars.size();
        const double padding = score.backingTrack->framePadding;

        // The sync points ordered by (bar, occurrence, position, file order), for a lookup per bar instance.
        std::vector<std::size_t> order;
        order.reserve(score.syncPoints.size());
        std::vector<char> barHasPoint(barCount, 0);
        for (std::size_t i = 0; i < score.syncPoints.size(); ++i)
        {
            const auto& sp = score.syncPoints[i];
            if (sp.barIndex < 0 || static_cast<std::size_t>(sp.barIndex) >= barCount)
            {
                ++unplaced;
                continue;
            }
            order.push_back(i);
            barHasPoint[static_cast<std::size_t>(sp.barIndex)] = 1;
        }
        std::stable_sort(order.begin(), order.end(),
                         [&](std::size_t a, std::size_t b)
                         {
                             const auto& x = score.syncPoints[a];
                             const auto& y = score.syncPoints[b];
                             if (x.barIndex != y.barIndex)
                                 return x.barIndex < y.barIndex;
                             if (x.barOccurrence != y.barOccurrence)
                                 return x.barOccurrence < y.barOccurrence;
                             return x.positionRatio < y.positionRatio;
                         });

        std::vector<AudioSyncPoint> candidates;
        candidates.reserve(order.size());

        // Walk the timeline once, counting the passes of every bar; the candidates come out in playback order (entries
        // in order, and within an entry by position).
        std::vector<int> passes(barCount, 0);
        const auto& entries = timeline.entries();
        for (std::size_t e = 0; e < entries.size() && candidates.size() < order.size(); ++e)
        {
            const auto& entry = entries[e];
            if (entry.masterBarIndex < 0 || static_cast<std::size_t>(entry.masterBarIndex) >= barCount)
                continue;
            const auto bar = static_cast<std::size_t>(entry.masterBarIndex);
            const int occurrence = passes[bar]++;
            if (!barHasPoint[bar])
                continue;
            auto it = std::lower_bound(order.begin(), order.end(), std::make_pair(entry.masterBarIndex, occurrence),
                                       [&](std::size_t index, const std::pair<int, int>& key)
                                       {
                                           const auto& sp = score.syncPoints[index];
                                           return sp.barIndex != key.first ? sp.barIndex < key.first
                                                                           : sp.barOccurrence < key.second;
                                       });
            for (; it != order.end(); ++it)
            {
                const auto& sp = score.syncPoints[*it];
                if (sp.barIndex != entry.masterBarIndex || sp.barOccurrence != occurrence)
                    break;
                const double ratio = std::isfinite(sp.positionRatio) ? std::clamp(sp.positionRatio, 0.0, 1.0) : 0.0;
                AudioSyncPoint c;
                c.ppq = entry.startPpq + ratio * entry.lengthPpq;
                c.audioSeconds = (sp.frameOffset - padding) / kGpifAudioFrameRate;
                c.entryIndex = e;
                c.masterBarIndex = sp.barIndex;
                c.barOccurrence = sp.barOccurrence;
                c.syncPointIndex = *it;
                candidates.push_back(c);
            }
        }
        unplaced += order.size() - candidates.size();

        // Keep the points that move forward on both axes at a valid tempo.
        std::vector<AudioSyncPoint> kept;
        kept.reserve(candidates.size());
        std::vector<double> gapBpm; // gapBpm[i]: tempo from kept[i] to kept[i + 1]
        gapBpm.reserve(candidates.size());
        for (const auto& c : candidates)
        {
            if (!std::isfinite(c.ppq) || !std::isfinite(c.audioSeconds))
            {
                ++rejected;
                continue;
            }
            if (!kept.empty())
            {
                const auto& last = kept.back();
                const double dPpq = c.ppq - last.ppq;
                const double dSeconds = c.audioSeconds - last.audioSeconds;
                const double bpm = dPpq * 60.0 / dSeconds;
                if (!(dPpq > kMinPpqGap) || !(dSeconds > kMinSecondsGap) || !std::isfinite(bpm) ||
                    bpm < TempoMap::kMinBpm || bpm > TempoMap::kMaxBpm)
                {
                    ++rejected;
                    continue;
                }
                gapBpm.push_back(bpm);
            }
            kept.push_back(c);
        }
        if (kept.empty())
            return;

        // The tempo steps: the first point's tempo before it, each gap's tempo, the last point's tempo after it.
        std::vector<TempoPoint> steps;
        steps.reserve(kept.size() + 1);
        const auto& first = score.syncPoints[kept.front().syncPointIndex];
        const double before =
            outwardTempo(first, gapBpm.empty() ? std::nullopt : std::optional<double>(gapBpm.front()));
        if (kept.front().ppq > 0.0)
            steps.push_back(TempoPoint{0.0, before, false, 0.0});
        for (std::size_t i = 0; i + 1 < kept.size(); ++i)
            steps.push_back(TempoPoint{kept[i].ppq, gapBpm[i], false, 0.0});
        const auto& last = score.syncPoints[kept.back().syncPointIndex];
        const double after = outwardTempo(last, gapBpm.empty() ? std::nullopt : std::optional<double>(gapBpm.back()));
        steps.push_back(TempoPoint{kept.back().ppq, after, false, 0.0});

        TempoMap map = TempoMap::fromSteps(steps);
        offset = kept.front().audioSeconds - map.ppqToSeconds(kept.front().ppq);
        tempo = std::move(map);
        kept.shrink_to_fit();
        pointList = std::move(kept);
    }
    catch (const std::bad_alloc&)
    {
        pointList.clear();
        tempo = TempoMap();
        offset = 0.0;
    }
}

double AudioSyncMap::audioSecondsAtPpq(double ppq) const noexcept
{
    return tempo.ppqToSeconds(ppq) + offset;
}

} // namespace tss::core
