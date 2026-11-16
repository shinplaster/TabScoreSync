// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/layout/BeamGrouping.h"
#include "core/model/Rational.h"

#include <cstddef>
#include <span>
#include <vector>

namespace tss::core
{

/** A note or rest as far as tuplet grouping is concerned. */
struct TupletBeat
{
    /** Base note value without dots or tuplet. */
    Rational noteValue;
    /** Sounding length including dots and the tuplet. */
    Rational duration;
    int numerator = 1;   // "num" notes ...
    int denominator = 1; // ... in the time of "den"
};

/** The beats first .. first + count - 1 form one tuplet; the number shown is `numerator`. */
struct TupletGroup
{
    std::size_t first = 0;
    std::size_t count = 0;
    int numerator = 3;
    int denominator = 2;
};

/** True for a beat that is part of a tuplet (a sane ratio that is not 1:1; the number is at most 99). */
bool isTupletBeat(const TupletBeat& beat) noexcept;

/**
 * Groups consecutive beats that have the same tuplet ratio. A group is closed as soon as it holds
 * `numerator` beats or its beats last exactly `denominator x noteValue` of the first beat (3 eighth
 * triplets = 1/4; six sixteenth triplets of ratio 3:2 become two groups of three, six of ratio 6:4 one
 * group of six), and before a beat that would make it longer than that. A different ratio, a beat that
 * is not a tuplet beat, or the end of the list also ends a group. Beats are visited once: linear time.
 *
 * Groups are sorted by position and do not overlap.
 */
std::vector<TupletGroup> groupTuplets(std::span<const TupletBeat> beats);

/**
 * True when one beam covers exactly the beats of the tuplet group (the beam group has the same first
 * beat and the same count), so that the number needs no bracket. `beamGroups` must be sorted.
 */
bool tupletCoveredByBeam(const TupletGroup& group, std::span<const BeamGroup> beamGroups) noexcept;

} // namespace tss::core
