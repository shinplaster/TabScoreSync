// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/EffectMarks.h"

#include <algorithm>
#include <cmath>

namespace tss::core
{

namespace
{

constexpr double kSame = 1.0e-6;

struct RawPoint
{
    double pos = 0.0;
    double value = 0.0;
    bool anchor = false; // a destination, or the origin of the line
};

} // namespace

std::vector<OnsetRun> findKindRuns(std::span<const std::uint8_t> kinds)
{
    std::vector<OnsetRun> runs;
    for (std::size_t i = 0; i < kinds.size();)
    {
        if (kinds[i] == 0)
        {
            ++i;
            continue;
        }
        std::size_t last = i;
        while (last + 1 < kinds.size() && kinds[last + 1] == kinds[i])
            ++last;
        runs.push_back({i, last, kinds[i]});
        i = last + 1;
    }
    return runs;
}

WhammyCurve buildWhammyCurve(std::span<const WhammyBar> beats)
{
    WhammyCurve curve;
    if (beats.empty())
        return curve;

    // The points of the beats, in order.
    std::vector<RawPoint> raw;
    raw.reserve(beats.size() * 3 + 1);
    const auto limit = [](double v) { return std::isfinite(v) ? v : 0.0; };
    for (std::size_t i = 0; i < beats.size(); ++i)
    {
        const WhammyBar& bar = beats[i];
        const double base = static_cast<double>(i);
        // The destination of the beat is at its end; the points before it keep their proportions.
        const double scale = bar.destinationOffset > 1.0e-9 ? 1.0 / bar.destinationOffset : 0.01;
        const auto at = [&](double offset) { return base + std::clamp(offset * scale, 0.0, 1.0); };
        if (i == 0)
            raw.push_back({at(bar.originOffset), limit(bar.originValue), true});
        const double middle = limit(bar.middleValue);
        const double first = std::min(bar.middleOffset1, bar.middleOffset2);
        const double second = std::max(bar.middleOffset1, bar.middleOffset2);
        raw.push_back({at(first), middle, false});
        if (second != first)
            raw.push_back({at(second), middle, false});
        raw.push_back({base + 1.0, limit(bar.destinationValue), true});
    }

    // Hostile offsets (an origin after the middle) must not make the line go backwards.
    for (std::size_t i = 1; i < raw.size(); ++i)
        raw[i].pos = std::max(raw[i].pos, raw[i - 1].pos);

    // Stretches of the same value become one point (or two, for a flat part between destinations).
    for (std::size_t i = 0; i < raw.size();)
    {
        std::size_t last = i;
        while (last + 1 < raw.size() && std::abs(raw[last + 1].value - raw[i].value) < kSame)
            ++last;
        std::size_t anchors = 0;
        std::size_t firstAnchor = i;
        std::size_t lastAnchor = i;
        double sum = 0.0;
        for (std::size_t k = i; k <= last; ++k)
        {
            sum += raw[k].pos;
            if (raw[k].anchor)
            {
                if (anchors == 0)
                    firstAnchor = k;
                lastAnchor = k;
                ++anchors;
            }
        }
        const auto add = [&](double pos, double value)
        {
            WhammyPoint p;
            p.pos = pos;
            p.value = value;
            p.drawn = std::clamp(value, kWhammyDrawMin, kWhammyDrawMax);
            curve.points.push_back(p);
        };
        if (anchors == 0)
            add(sum / static_cast<double>(last - i + 1), raw[i].value);
        else
        {
            add(raw[firstAnchor].pos, raw[firstAnchor].value);
            if (anchors > 1)
                add(raw[lastAnchor].pos, raw[lastAnchor].value);
        }
        i = last + 1;
    }

    // A point on the straight line between its neighbours is not a corner: it is left out (and gets no label).
    if (curve.points.size() > 2)
    {
        std::vector<WhammyPoint> corners;
        corners.reserve(curve.points.size());
        corners.push_back(curve.points.front());
        for (std::size_t i = 1; i + 1 < curve.points.size(); ++i)
        {
            const WhammyPoint& before = corners.back();
            const WhammyPoint& here = curve.points[i];
            const WhammyPoint& after = curve.points[i + 1];
            const double span = after.pos - before.pos;
            const double t = span > 0.0 ? (here.pos - before.pos) / span : 0.5;
            const double straight = before.value + (after.value - before.value) * t;
            if (std::abs(here.value - straight) > 1.0e-6)
                corners.push_back(here);
        }
        corners.push_back(curve.points.back());
        curve.points = std::move(corners);
    }

    // A line needs two points: a single point (the beats of a run have the same value all through) is held over the run.
    if (curve.points.size() == 1)
    {
        WhammyPoint end = curve.points.front();
        end.pos = static_cast<double>(beats.size());
        curve.points.push_back(end);
    }
    for (const WhammyPoint& p : curve.points)
    {
        curve.minDrawn = std::min(curve.minDrawn, p.drawn);
        curve.maxDrawn = std::max(curve.maxDrawn, p.drawn);
    }
    return curve;
}

std::string whammyLabel(double value)
{
    if (!std::isfinite(value))
        return {};
    const double quarters = std::round(std::abs(value) / 25.0); // quarters of a whole tone
    if (quarters < 1.0)
        return {};
    const long total = static_cast<long>(std::min(quarters, 400.0));
    const long whole = total / 4;
    const long part = total % 4;
    std::string text = value < 0.0 ? "-" : "";
    if (whole > 0)
        text += std::to_string(whole);
    if (part != 0)
    {
        if (whole > 0)
            text += ' ';
        text += part == 2 ? "1/2" : (part == 1 ? "1/4" : "3/4");
    }
    return text;
}

} // namespace tss::core
