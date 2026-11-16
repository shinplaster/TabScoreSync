// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/TupletGrouping.h"

#include <algorithm>

namespace tss::core
{

bool isTupletBeat(const TupletBeat& beat) noexcept
{
    return beat.numerator >= 2 && beat.numerator <= 99 && beat.denominator >= 1 && beat.denominator <= 99 &&
           beat.numerator != beat.denominator;
}

std::vector<TupletGroup> groupTuplets(std::span<const TupletBeat> beats)
{
    std::vector<TupletGroup> groups;

    TupletGroup current;
    Rational sum;     // length of the beats of the current group
    Rational target;  // denominator x noteValue of the first beat
    bool open = false;

    const auto close = [&]()
    {
        if (open && current.count > 0)
            groups.push_back(current);
        open = false;
        current.count = 0;
    };

    for (std::size_t i = 0; i < beats.size(); ++i)
    {
        const TupletBeat& beat = beats[i];
        if (!isTupletBeat(beat))
        {
            close();
            continue;
        }

        const bool sameRatio = open && current.numerator == beat.numerator && current.denominator == beat.denominator;
        if (open && sameRatio)
        {
            // A beat that would overshoot the length of the tuplet starts the next one.
            const Rational withBeat = sum + beat.duration;
            if (withBeat > target)
                close();
        }
        else
        {
            close();
        }

        if (!open)
        {
            open = true;
            current.first = i;
            current.count = 0;
            current.numerator = beat.numerator;
            current.denominator = beat.denominator;
            sum = Rational();
            target = beat.noteValue * Rational(beat.denominator, 1);
        }

        ++current.count;
        sum += beat.duration;
        if (current.count >= static_cast<std::size_t>(current.numerator) || sum >= target)
            close();
    }
    close();
    return groups;
}

bool tupletCoveredByBeam(const TupletGroup& group, std::span<const BeamGroup> beamGroups) noexcept
{
    const auto it = std::lower_bound(beamGroups.begin(), beamGroups.end(), group.first,
                                     [](const BeamGroup& beam, std::size_t first) { return beam.first < first; });
    return it != beamGroups.end() && it->first == group.first && it->count == group.count;
}

} // namespace tss::core
