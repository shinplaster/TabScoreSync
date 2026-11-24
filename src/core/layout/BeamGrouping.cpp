// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/BeamGrouping.h"

#include <algorithm>
#include <limits>

namespace tss::core
{

namespace
{

constexpr std::size_t kMaxExplicitGroups = 256;
constexpr int kMaxBeamGroupUnit = 1024;
constexpr int kMaxOddEighthMeter = 63; // larger numerators use the plain period

} // namespace

StemKind stemKindOf(const Rational& noteValue) noexcept
{
    static const Rational kWhole(1, 1);
    static const Rational kHalf(1, 2);
    if (noteValue >= kWhole)
        return StemKind::None;
    if (noteValue >= kHalf)
        return StemKind::Short;
    return StemKind::Full;
}

int beamLevelOf(const Rational& noteValue) noexcept
{
    // quarter and longer: 0; [1/8, 1/4): 1; [1/16, 1/8): 2; ...
    // (thresholds 1/4, 1/8 ... made once: a Rational division normalizes with a gcd)
    static const Rational kThresholds[] = {Rational(1, 4), Rational(1, 8), Rational(1, 16), Rational(1, 32), Rational(1, 64)};
    static_assert(sizeof(kThresholds) / sizeof(kThresholds[0]) == static_cast<std::size_t>(kMaxBeamLevel),
                  "one threshold for every beam level");
    int level = 0;
    while (level < kMaxBeamLevel && noteValue < kThresholds[level])
        ++level;
    return level;
}

Rational BeamBoundaries::defaultSegmentLength(int numerator, int denominator) noexcept
{
    if (numerator < 1 || denominator < 1)
        return Rational(1, 4);
    const bool compound = numerator > 3 && numerator % 3 == 0 && denominator >= 8;
    return compound ? Rational(3, denominator) : Rational(1, denominator);
}

BeamBoundaries BeamBoundaries::periodic(const Rational& length)
{
    BeamBoundaries out;
    out.isPeriodic = true;
    out.segmentLength = length;
    return out;
}

BeamBoundaries BeamBoundaries::explicitEnds(std::vector<Rational> ends)
{
    BeamBoundaries out;
    out.isPeriodic = false;
    out.ends = std::move(ends);
    return out;
}

BeamBoundaries BeamBoundaries::forMasterBar(const MasterBar& bar)
{
    BeamBoundaries out = forFullBar(bar);
    out.origin = bar.pickupLeadIn(); // a pickup stands at the end of its full bar
    return out;
}

BeamBoundaries BeamBoundaries::forFullBar(const MasterBar& bar)
{
    const Rational barLength = bar.fullDuration();

    // The override is used only when it describes the whole bar exactly.
    if (!bar.beamGroups.empty() && bar.beamGroups.size() <= kMaxExplicitGroups && bar.beamGroupUnit >= 1 &&
        bar.beamGroupUnit <= kMaxBeamGroupUnit && barLength > Rational(0, 1))
    {
        std::vector<Rational> ends;
        ends.reserve(bar.beamGroups.size());
        Rational sum;
        bool usable = true;
        for (const int size : bar.beamGroups)
        {
            if (size < 1)
            {
                usable = false;
                break;
            }
            const auto next = Rational::tryAdd(sum, Rational(size, bar.beamGroupUnit));
            if (!next)
            {
                usable = false;
                break;
            }
            sum = *next;
            ends.push_back(sum);
        }
        if (usable && sum == barLength)
        {
            BeamBoundaries out = explicitEnds(std::move(ends));
            out.overridden = true;
            return out;
        }
    }

    // The default of an odd meter over eighths: 3/8 is one group of three, 5/8 is 3+2, and the others are
    // 2+2+...+3 (7/8 = 2+2+3, 11/8 = 2+2+2+2+3). Compound meters (6/8, 9/8, 12/8) and simple meters are
    // beamed by a period of the time signature (defaultSegmentLength).
    const int numerator = bar.timeSig.numerator;
    if (bar.timeSig.denominator == 8 && numerator >= 3 && numerator <= kMaxOddEighthMeter && numerator % 2 == 1 &&
        !(numerator > 3 && numerator % 3 == 0))
    {
        std::vector<int> sizes;
        if (numerator == 3)
            sizes = {3};
        else if (numerator == 5)
            sizes = {3, 2};
        else
        {
            sizes.assign(static_cast<std::size_t>((numerator - 3) / 2), 2);
            sizes.push_back(3);
        }
        std::vector<Rational> ends;
        int total = 0;
        for (const int size : sizes)
        {
            total += size;
            ends.push_back(Rational(total, 8));
        }
        return explicitEnds(std::move(ends));
    }

    return periodic(defaultSegmentLength(numerator, bar.timeSig.denominator));
}

std::int64_t BeamBoundaries::segmentOf(const Rational& position) const noexcept
{
    Rational start = position;
    if (!origin.isZero())
    {
        const auto shifted = Rational::tryAdd(position, origin);
        if (!shifted)
            return 0;
        start = *shifted;
    }
    if (start.isNegative())
        return 0;

    if (!isPeriodic)
    {
        const auto it = std::upper_bound(ends.begin(), ends.end(), start);
        return static_cast<std::int64_t>(it - ends.begin());
    }

    if (!(segmentLength > Rational(0, 1)))
        return 0;
    const auto quotient = Rational::tryDiv(start, segmentLength);
    if (!quotient)
        return 0;
    return quotient->numerator() / quotient->denominator(); // floor: the quotient is not negative
}

std::vector<BeamGroup> groupBeams(std::span<const BeamBeat> beats, const BeamBoundaries& boundaries)
{
    std::vector<BeamGroup> groups;
    std::size_t runStart = 0;
    std::size_t runLength = 0;
    std::int64_t runSegment = 0;

    const auto flush = [&]()
    {
        if (runLength >= 2)
            groups.push_back({runStart, runLength});
        runLength = 0;
    };

    for (std::size_t i = 0; i < beats.size(); ++i)
    {
        if (!beats[i].beamable)
        {
            flush();
            continue;
        }
        const std::int64_t segment = boundaries.segmentOf(beats[i].start);
        if (runLength > 0 && segment == runSegment)
        {
            ++runLength;
            continue;
        }
        flush();
        runStart = i;
        runLength = 1;
        runSegment = segment;
    }
    flush();
    return groups;
}

} // namespace tss::core
