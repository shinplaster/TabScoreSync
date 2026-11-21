// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/notation/PitchCurves.h"

#include "core/notation/StaffPosition.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace tss::core
{

namespace
{

constexpr double kStraight = 1.0e-6;

/** The points a curve is made of: finite, in order, within the limits. */
std::vector<CurvePoint> sanitizedPoints(std::vector<CurvePoint> points)
{
    const double limit = static_cast<double>(kMaxCurveShift) + 0.5;
    double previous = 0.0;
    for (CurvePoint& p : points)
    {
        p.t = std::isfinite(p.t) ? std::clamp(p.t, 0.0, 1.0) : 0.0;
        p.t = std::max(p.t, previous);
        previous = p.t;
        p.semitones = std::isfinite(p.semitones) ? std::clamp(p.semitones, -limit, limit) : 0.0;
    }
    return points;
}

/**
 * The nodes after the main head from the points of a curve (the first point is the main head). `lineEndAtMain`: a final point
 * at the pitch of the main head, after other nodes, has no head (whammy bar: the line goes on to the next beat).
 */
PitchCurve curveFromPoints(std::vector<CurvePoint> points, bool lineEndAtMain, bool preBend)
{
    PitchCurve curve;
    if (points.size() < 2)
        return curve;
    points = sanitizedPoints(std::move(points));

    // A point on the straight line between its neighbours is not a corner.
    std::vector<CurvePoint> corners;
    corners.reserve(points.size());
    corners.push_back(points.front());
    for (std::size_t i = 1; i + 1 < points.size(); ++i)
    {
        const CurvePoint& before = corners.back();
        const CurvePoint& here = points[i];
        const CurvePoint& after = points[i + 1];
        const double span = after.t - before.t;
        const double u = span > 0.0 ? (here.t - before.t) / span : 0.5;
        const double straight = before.semitones + (after.semitones - before.semitones) * u;
        if (std::abs(here.semitones - straight) > kStraight)
            corners.push_back(here);
    }
    corners.push_back(points.back());

    curve.mainShift = roundSemitones(corners.front().semitones);
    curve.hasPre = preBend && curve.mainShift != 0;
    int previous = curve.mainShift;
    for (std::size_t i = 1; i + 1 < corners.size(); ++i)
    {
        const int shift = roundSemitones(corners[i].semitones);
        if (shift == previous)
            continue;
        curve.nodes.push_back({shift, true});
        previous = shift;
    }
    const int last = roundSemitones(corners.back().semitones);
    if (last != previous)
        curve.nodes.push_back({last, !(lineEndAtMain && last == curve.mainShift)});

    if (curve.nodes.size() > kMaxCurveNodes)
    {
        const CurveNode end = curve.nodes.back();
        curve.nodes.resize(kMaxCurveNodes - 1);
        curve.nodes.push_back(end);
    }
    return curve;
}

} // namespace

int roundSemitones(double semitones) noexcept
{
    if (!std::isfinite(semitones))
        return 0;
    const double clamped = std::clamp(semitones, -static_cast<double>(kMaxCurveShift), static_cast<double>(kMaxCurveShift));
    return static_cast<int>(clamped < 0.0 ? -std::floor(-clamped + 0.5) : std::floor(clamped + 0.5));
}

PitchCurve bendPitchCurve(const NoteEffects& effects)
{
    if (effects.bendKind == BendKind::None || effects.bendPoints.size() < 2)
        return {};
    std::vector<CurvePoint> points;
    points.reserve(effects.bendPoints.size());
    for (const BendPoint& p : effects.bendPoints)
        points.push_back({p.offset, semitonesOfQuarterTones(p.quarterTones)});
    return curveFromPoints(std::move(points), false, true);
}

PitchCurve whammyPitchCurve(const WhammyBar& whammy, std::optional<double> previousDestination)
{
    // The destination of the beat is at its end; the points before it keep their proportions (as the line over the tab does).
    const double destinationOffset = std::isfinite(whammy.destinationOffset) && whammy.destinationOffset > 1.0e-9
                                         ? whammy.destinationOffset
                                         : 100.0;
    const auto at = [&](double offset) { return std::isfinite(offset) ? offset / destinationOffset : 0.0; };
    const bool continues = previousDestination.has_value();
    std::vector<CurvePoint> points;
    points.push_back({0.0, semitonesOfWhammyValue(continues ? *previousDestination : whammy.originValue)});
    const double middle = semitonesOfWhammyValue(whammy.middleValue);
    const double first = std::min(whammy.middleOffset1, whammy.middleOffset2);
    const double second = std::max(whammy.middleOffset1, whammy.middleOffset2);
    points.push_back({at(first), middle});
    if (second != first)
        points.push_back({at(second), middle});
    points.push_back({1.0, semitonesOfWhammyValue(whammy.destinationValue)});
    return curveFromPoints(std::move(points), true, !continues);
}

int harmonicDiamondSemitones(const Track& track, const Note& note) noexcept
{
    switch (note.effects.harmonic)
    {
    case HarmonicType::Artificial:
    case HarmonicType::Pinch:
    case HarmonicType::Tap:
    case HarmonicType::Semi:
    case HarmonicType::Feedback:
        break;
    default:
        return 0;
    }
    // (a hand-built model may have any midiPitch: subtract in a wider type)
    const std::int64_t distance = static_cast<std::int64_t>(note.midiPitch) - static_cast<std::int64_t>(frettedMidi(track, note));
    return distance >= 1 && distance <= 60 ? static_cast<int>(distance) : 0;
}

} // namespace tss::core
