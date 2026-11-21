// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/model/ScoreModel.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace tss::core
{

/**
 * Pure helpers of the marks of Phase 4d-2 (whammy bar, trills, pick scrapes, hairpins): which onsets form one run, and the shape
 * of the whammy bar line. Nothing here depends on the page; the layout maps the positions to x.
 */

/** A run of consecutive onsets of a bar (indices into the onsets of the bar). */
struct OnsetRun
{
    std::size_t first = 0;
    std::size_t last = 0;
    std::uint8_t kind = 0;

    bool operator==(const OnsetRun&) const noexcept = default;
};

/** The maximal runs of equal non-zero entries of `kinds` (one entry per onset of a bar), in order. */
std::vector<OnsetRun> findKindRuns(std::span<const std::uint8_t> kinds);

/** The whammy bar values that are drawn are limited to this range (hundredths of a whole tone); the labels show the real value. */
inline constexpr double kWhammyDrawMin = -200.0;
inline constexpr double kWhammyDrawMax = 100.0;

/** A point of the line of the whammy bar. */
struct WhammyPoint
{
    /**
     * Where it is, in beats counted from the first beat of the run: 0 = the x of its first onset, 1 = that of the next onset
     * of the run, fractions in between. The end of the run is at the count of beats.
     */
    double pos = 0.0;
    double value = 0.0;   // as written in the file
    double drawn = 0.0;   // limited to kWhammyDrawMin..kWhammyDrawMax
};

/** The line of a run of whammy beats and the range of what it draws. */
struct WhammyCurve
{
    std::vector<WhammyPoint> points; // by increasing pos; at least two for a non-empty run
    double minDrawn = 0.0;           // of the points, and 0
    double maxDrawn = 0.0;
};

/**
 * The line that Guitar Pro 8 draws over the tab for consecutive beats with a whammy bar, as it was read from its screens:
 *  - one continuous line: the origin of a beat is not a point of its own, the line comes from the end of the beat before
 *    (only the first beat contributes its origin);
 *  - the offsets of the points inside a beat are scaled so that its destination lies at the end of the beat;
 *  - points that follow each other with the same value make one point: the destination of a beat if the stretch has one
 *    (two of them, the first and the last, when it has more, which draws the flat part), the origin of the line if it starts
 *    there, else the middle of the stretch.
 * Never throws; an empty input gives an empty curve.
 */
WhammyCurve buildWhammyCurve(std::span<const WhammyBar> beats);

/** The amount of a whammy point as Guitar Pro writes it in whole tones: "-1", "-1/2", "-1 1/2", "1/4"; "" for (almost) zero. */
std::string whammyLabel(double value);

} // namespace tss::core
