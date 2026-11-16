// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <cstddef>
#include <span>
#include <vector>

namespace tss::core
{

/**
 * The circles around the fret numbers of half and longer notes. The circled notes of one beat (the same
 * voice at the same onset) share ONE shape: a single note gets a circle, a chord an ellipse that encloses
 * all its numbers. Everything is in staff units (u; the distance of two neighbouring strings is 1 u) and
 * pure: the layout engine only feeds it numbers.
 */

/** One number at an onset as the grouping sees it. */
struct CircleInput
{
    int voice = 0;
    int string = 1; // 1 = top line; the strings are 1 u apart
    bool circled = false;
    /** The box of the text without any padding: half its width and half the height of its digits (or parentheses). */
    double textHalfWidth = 0.0;
    double textHalfHeight = 0.0;
    /** The circle this number would get alone (centre line of the stroke): half width and half height. */
    double singleHalfWidth = 0.0;
    double singleHalfHeight = 0.0;
};

/** The tuning of the shape of a chord. */
struct CircleGroupSettings
{
    /** The corners of the number boxes are enlarged by this much (the air of a single circle) before they must be inside. */
    double cornerPad = 0.05;
    /** The ellipse of a chord reaches this much further above the top and below the bottom number than a single circle. */
    double extraHalfHeight = 0.12;
};

/** The ellipse (or circle) of one group; the stroke runs along its centre line. */
struct CircleShape
{
    int voice = 0;
    int firstString = 1; // top number of the group
    int lastString = 1;  // bottom number of the group
    int count = 0;       // numbers in the group (1 = a single circle)
    /** Where the centre is, in strings: (firstString + lastString) / 2. */
    double centreString = 1.0;
    double halfWidth = 0.0;
    double halfHeight = 0.0;

    /** How far the ellipse reaches above the line of its top string (and below the line of its bottom string). */
    double reachBeyondEnds() const noexcept
    {
        return halfHeight - 0.5 * static_cast<double>(lastString - firstString);
    }
};

struct CircleGroups
{
    std::vector<CircleShape> shapes; // sorted by (firstString, voice)
    /** For each input: the index into `shapes`, or -1 for a number that is not circled. Same size as the input. */
    std::vector<int> shapeOfNote;
    /**
     * For each input: the shape that encloses it: its own shape for a circled number, and for a number that is
     * not circled (a tie destination) but lies between the first and the last circled number of its voice, the
     * shape of that chord; else -1. Same size as the input.
     */
    std::vector<int> enclosingShapeOfNote;
};

/**
 * Groups the circled numbers by voice. A group of one gets the circle of that number
 * (singleHalfWidth x singleHalfHeight, unchanged). A group of several gets a true ellipse centred between its
 * top and bottom number whose half height is the distance to the ends plus the tallest single circle plus
 * `extraHalfHeight`, and whose half width is the smallest that is not narrower than any single circle of the
 * group and keeps the (padded) corners of every number box inside. The boxes of the numbers of the same voice that
 * are not circled but lie between the first and the last circled number (tie destinations) count too. Other
 * non-circled inputs are ignored.
 */
CircleGroups groupCircles(std::span<const CircleInput> notes, const CircleGroupSettings& settings = {});

/**
 * Half width of the inside of the shape at the height `rowOffset` strings from its centre, for a row that is
 * 2 * rowHalfHeight high (the narrowest part of the row counts; 0 = exactly at that height, the inside edge at the
 * centre of a staff line): where the line of a string with a number is knocked out so that no stub runs between the
 * number and the edge. 0 when the row does not fit.
 */double chordRowHalfWidth(const CircleShape& shape, double rowOffset, double rowHalfHeight) noexcept;

} // namespace tss::core
