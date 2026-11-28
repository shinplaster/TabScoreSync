// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/timeline/TempoMap.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <new>

namespace tss::core
{

namespace
{

/** A tempo change reduced to what the map needs, with its position and tempo forced into range. */
struct Change
{
    int bar = 0;
    double ratio = 0.0;
    double bpm = TempoMap::kDefaultBpm;
    bool linear = false;
};

double clampBpm(double bpm) noexcept
{
    return std::clamp(bpm, TempoMap::kMinBpm, TempoMap::kMaxBpm);
}

/** Negative values, NaN and -infinity count as 0; large values (and +infinity) are cut at kMaxInput. */
double clampInput(double value) noexcept
{
    if (!(value > 0.0))
        return 0.0;
    return std::min(value, TempoMap::kMaxInput);
}

/** log(1 + w) / w, continuous at 0. */
double log1pOverX(double w) noexcept
{
    return std::abs(w) < 1.0e-8 ? 1.0 - 0.5 * w : std::log1p(w) / w;
}

/** (exp(z) - 1) / z, continuous at 0. */
double expm1OverX(double z) noexcept
{
    return std::abs(z) < 1.0e-8 ? 1.0 + 0.5 * z : std::expm1(z) / z;
}

} // namespace

TempoMap::TempoMap()
{
    pointList.push_back(TempoPoint{0.0, kDefaultBpm, false, 0.0});
}

TempoMap TempoMap::constant(double bpm)
{
    TempoMap map;
    map.pointList.front().bpm = std::isfinite(bpm) ? clampBpm(bpm) : kDefaultBpm;
    map.originIsImplicit = false;
    return map;
}

TempoMap TempoMap::fromSteps(std::span<const TempoPoint> steps)
{
    TempoMap map;
    try
    {
        std::vector<TempoPoint> points;
        points.reserve(std::min(kMaxPoints, steps.size() + 1));
        bool cut = false;
        for (const auto& step : steps)
        {
            if (!std::isfinite(step.ppq) || !std::isfinite(step.bpm))
                continue;
            if (points.size() >= kMaxPoints)
            {
                cut = true;
                break;
            }
            double ppq = std::clamp(step.ppq, 0.0, kMaxInput);
            if (!points.empty() && ppq < points.back().ppq)
                ppq = points.back().ppq;
            points.push_back(TempoPoint{ppq, clampBpm(step.bpm), false, 0.0});
        }
        if (points.empty())
            return map;
        // The first tempo also covers the start.
        points.front().ppq = 0.0;

        map.pointList = std::move(points);
        map.originIsImplicit = false;
        map.wasTruncated = cut;
        for (std::size_t i = 0; i + 1 < map.pointList.size(); ++i)
            map.pointList[i + 1].seconds = map.pointList[i].seconds + map.secondsIntoSegment(i, map.segmentLength(i));
    }
    catch (const std::bad_alloc&)
    {
        map = TempoMap();
    }
    return map;
}

TempoMap::TempoMap(const ScoreModel& score, const PlaybackTimeline& timeline)
    : TempoMap()
{
    try
    {
        // The changes with a usable tempo, ordered by (bar, position). The parser already delivers them in that
        // order; a model from elsewhere may not.
        std::vector<Change> changes;
        changes.reserve(score.tempos.size());
        for (const auto& tempo : score.tempos)
        {
            if (tempo.barIndex < 0 || !std::isfinite(tempo.bpmQuarter))
                continue;
            const double ratio = std::isnan(tempo.positionRatio) ? 0.0 : std::clamp(tempo.positionRatio, 0.0, 1.0);
            changes.push_back({tempo.barIndex, ratio, clampBpm(tempo.bpmQuarter), tempo.linear});
        }
        const auto byBarThenRatio = [](const Change& a, const Change& b)
        { return a.bar != b.bar ? a.bar < b.bar : a.ratio < b.ratio; };
        if (!std::is_sorted(changes.begin(), changes.end(), byBarThenRatio))
            std::stable_sort(changes.begin(), changes.end(), byBarThenRatio);

        std::vector<TempoPoint> points;
        bool cut = false;
        if (!changes.empty())
        {
            points.reserve(std::min(kMaxPoints, changes.size() + 1));
            const int highestBar = changes.back().bar;
            for (const auto& entry : timeline.entries())
            {
                if (entry.masterBarIndex > highestBar)
                    continue;
                auto it = std::lower_bound(changes.begin(), changes.end(), entry.masterBarIndex,
                                           [](const Change& c, int bar) { return c.bar < bar; });
                for (; it != changes.end() && it->bar == entry.masterBarIndex; ++it)
                {
                    if (points.size() >= kMaxPoints)
                    {
                        cut = true;
                        break;
                    }
                    double ppq = entry.startPpq + it->ratio * entry.lengthPpq;
                    if (!points.empty() && ppq < points.back().ppq)
                        ppq = points.back().ppq; // playback order never goes backwards
                    points.push_back(TempoPoint{ppq, it->bpm, it->linear, 0.0});
                }
                if (cut)
                    break;
            }
        }

        // The missing beats of a pickup at the start (timeline.leadInPpq()) are played at the tempo of the start of the score: a
        // change at the start of the first entry also covers them.
        const double leadIn = timeline.leadInPpq();
        if (leadIn > 0.0)
            for (auto& point : points)
            {
                if (point.ppq > leadIn)
                    break;
                point.ppq = 0.0;
            }

        // Before the first change the tempo is 120 BPM: an implicit point at the origin.
        const bool implicitOrigin = points.empty() || points.front().ppq > 0.0;
        if (implicitOrigin)
            points.insert(points.begin(), TempoPoint{0.0, kDefaultBpm, false, 0.0});

        points.shrink_to_fit(); // the vector grew by doubling: give the spare room back (up to 32 MB at the cap)
        pointList = std::move(points);
        originIsImplicit = implicitOrigin;
        wasTruncated = cut;

        for (std::size_t i = 0; i + 1 < pointList.size(); ++i)
            pointList[i + 1].seconds = pointList[i].seconds + secondsIntoSegment(i, segmentLength(i));
    }
    catch (const std::bad_alloc&)
    {
        // Out of memory: a constant 120 BPM map is better than none.
        pointList.assign(1, TempoPoint{0.0, kDefaultBpm, false, 0.0});
        originIsImplicit = true;
        wasTruncated = false;
    }
}

std::size_t TempoMap::segmentOfPpq(double ppq) const noexcept
{
    const auto it = std::upper_bound(pointList.begin(), pointList.end(), ppq,
                                     [](double value, const TempoPoint& point) { return value < point.ppq; });
    return it == pointList.begin() ? 0 : static_cast<std::size_t>(it - pointList.begin()) - 1;
}

std::size_t TempoMap::segmentOfSeconds(double seconds) const noexcept
{
    const auto it = std::upper_bound(pointList.begin(), pointList.end(), seconds,
                                     [](double value, const TempoPoint& point) { return value < point.seconds; });
    return it == pointList.begin() ? 0 : static_cast<std::size_t>(it - pointList.begin()) - 1;
}

bool TempoMap::isRamp(std::size_t index) const noexcept
{
    return pointList[index].linear && index + 1 < pointList.size() &&
           pointList[index + 1].ppq - pointList[index].ppq >= kMinRampLength;
}

double TempoMap::endBpm(std::size_t index) const noexcept
{
    if (isRamp(index))
        return pointList[index + 1].bpm;
    return pointList[index].bpm;
}

double TempoMap::segmentLength(std::size_t index) const noexcept
{
    if (index + 1 >= pointList.size())
        return std::numeric_limits<double>::infinity();
    return pointList[index + 1].ppq - pointList[index].ppq;
}

double TempoMap::secondsIntoSegment(std::size_t index, double u) const noexcept
{
    const auto& point = pointList[index];
    const double b0 = point.bpm;
    if (!isRamp(index))
        return 60.0 * u / b0;

    const double length = segmentLength(index);
    // bpm(x) = b0 + (b1 - b0) * x / length, so the integral of 60 / bpm from 0 to u is
    // 60 * length / (b1 - b0) * ln(bpm(u) / b0) = 60 * u / b0 * log1p(w) / w with w = (bpm(u) - b0) / b0.
    const double w = (endBpm(index) - b0) * u / (b0 * length);
    const double seconds = 60.0 * u / b0 * log1pOverX(w);
    return std::isfinite(seconds) ? seconds : 60.0 * u / b0;
}

double TempoMap::ppqToSeconds(double ppq) const noexcept
{
    const double x = clampInput(ppq);
    const auto index = segmentOfPpq(x);
    const auto& point = pointList[index];
    return point.seconds + secondsIntoSegment(index, x - point.ppq);
}

double TempoMap::secondsToPpq(double seconds) const noexcept
{
    const double s = clampInput(seconds);
    const auto index = segmentOfSeconds(s);
    const auto& point = pointList[index];
    const double dt = std::max(0.0, s - point.seconds);
    const double b0 = point.bpm;

    const double stepResult = point.ppq + dt * b0 / 60.0;
    if (!isRamp(index))
        return stepResult;
    const double length = segmentLength(index);

    // Inverse of secondsIntoSegment: bpm(u) = b0 * exp(k * dt) with k = (b1 - b0) / (60 * length), and
    // u = length * (bpm(u) - b0) / (b1 - b0) = b0 * dt / 60 * (exp(z) - 1) / z with z = k * dt.
    const double k = (endBpm(index) - b0) / (60.0 * length);
    const double z = k * dt;
    const double u = std::isfinite(z) ? b0 * dt / 60.0 * expm1OverX(z) : length;
    const double result = point.ppq + std::clamp(u, 0.0, length);
    return std::isfinite(result) ? result : stepResult;
}

double TempoMap::bpmAt(double ppq) const noexcept
{
    const double x = clampInput(ppq);
    const auto index = segmentOfPpq(x);
    const auto& point = pointList[index];
    if (!isRamp(index))
        return point.bpm;
    const double length = segmentLength(index);
    const double t = std::clamp((x - point.ppq) / length, 0.0, 1.0);
    return point.bpm + (endBpm(index) - point.bpm) * t;
}

} // namespace tss::core
