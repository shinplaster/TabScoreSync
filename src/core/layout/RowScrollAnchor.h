// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/layout/LayoutResult.h"

#include <optional>
#include <vector>

namespace tss::core
{

/**
 * The "scroll anchor" of a horizontal row: a continuous, time-linear x that the smooth auto-scroll follows instead of
 * the drawn cursor.
 *
 * The cursor is drawn at the real note positions, and those are not proportional to time (a bar line, the padding
 * after it and the room of wide numbers make the cursor jump ahead, crawl or stand), so a view that follows the cursor
 * speeds up and slows down around every bar. The raw anchor of a position is
 *     bar.rect.x + (inBarPpq / bar.lengthPpq) * bar.rect.w
 * which is linear in time inside a bar and continuous over the bar lines (the bars are side by side), but its speed
 * (px per quarter note) still changes at every bar line. The smoothed anchor is the average of the raw one over a window
 * of one bar (the median bar length of the row) centred on the position: continuous with a continuous speed, so the
 * speed changes gradually between bars of different width and duration. It is computed analytically (the raw anchor is
 * piecewise linear, so its integral is piecewise quadratic and kept as prefix sums): O(log bars) per query.
 *
 * Time here is the order of the bars in the score (the sum of the lengths of the bars before), not playback time: a jump
 * of the playback (a repeat) is a jump of the anchor, which the scroll follows like a jump of the cursor. Beyond the
 * ends of the row the raw anchor is the x of the first left edge and of the last right edge.
 */
class RowScrollAnchor
{
public:
    RowScrollAnchor() = default;
    /** Empty (valid() is false) unless the layout is an Ok horizontal one with bars. Copies what it needs. */
    explicit RowScrollAnchor(const LayoutResult& layout);

    bool valid() const noexcept
    {
        return !startPpq.empty();
    }
    /** The length of the averaging window, in quarter notes. */
    double windowPpq() const noexcept
    {
        return window;
    }

    /** The raw anchor of a place in a master bar (std::nullopt: no such bar). `inBarPpq` is clamped into the bar; NaN is 0. */
    std::optional<double> rawX(int masterBarIndex, double inBarPpq) const noexcept;
    /** The smoothed anchor of the place. */
    std::optional<double> smoothedX(int masterBarIndex, double inBarPpq) const noexcept;

    /** The same two as functions of the time (quarter notes from the start of the first bar); for tests and analysis. */
    double rawAtTime(double t) const noexcept;
    double smoothedAtTime(double t) const noexcept;
    /** The time of a place (std::nullopt: no such bar). */
    std::optional<double> timeOf(int masterBarIndex, double inBarPpq) const noexcept;

private:
    /** The integral of the raw anchor from 0 to t (t may be outside of [0, total]). */
    double integralTo(double t) const noexcept;

    std::vector<int> masterIndex;
    std::vector<double> startPpq;
    std::vector<double> lengthPpq;
    std::vector<double> left;
    std::vector<double> width;
    std::vector<double> prefix; // the integral up to the start of each bar, and (last) up to the end
    double totalPpq = 0.0;
    double window = 4.0; // quarter notes
};

} // namespace tss::core
