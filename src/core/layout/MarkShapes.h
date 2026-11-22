// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/layout/LayoutResult.h"

#include <vector>

namespace tss::core
{

/**
 * Small shapes of the marks of Phase 4d-1 that the five-line staff and the tab staff draw alike: a brush stroke or an
 * arpeggio (a vertical arrow), the slashes of a tremolo picking, and the parentheses of a ghost note. Pure functions that
 * append API-independent primitives. Distances are in the engine's "u"; `unit` converts them to page units (as everywhere
 * in the layout). Only the four basic operations are used, so the result is the same on every platform.
 */

/** The upper bound of the segments of the wavy line of an arpeggio (the wave gets longer, not denser, beyond it). */
inline constexpr int kMaxArpeggioWaves = 64;

struct StrokeStyle
{
    double thickness = 0.1;     // of the shaft and the wave
    double headLength = 0.7;    // of the arrowhead, from its base to the tip
    double headHalfWidth = 0.3; // half the width of its base
    double amplitude = 0.15;    // of the wave (arpeggio): how far it bulges to each side of the line
    double halfPeriod = 0.3;    // length of one bulge along the line
};

enum class StrokeKind
{
    Brush,   // a plain line
    Arpeggio // a wavy line
};

/**
 * An arrow along x from `yTop` to `yBottom` (page y grows downwards; yBottom > yTop). `pointsDown` puts the head at the
 * bottom (the stroke goes from the top note to the bottom note: GPIF "Up"). Appends the shaft (a Line for a brush, a stroked
 * Path for an arpeggio) and the filled head: 2 primitives. A span shorter than the head is lengthened downwards.
 */
void appendStrokeMark(std::vector<Primitive>& out, double unit, StrokeKind kind, double x, double yTop, double yBottom,
                      bool pointsDown, const StrokeStyle& style);

/**
 * `count` (1..3) slashes of a tremolo picking centred on (cx, cy): each a filled parallelogram `width` wide that rises by
 * `rise` from its left to its right end, `thickness` thick, `pitch` apart vertically. Appends `count` primitives.
 */
void appendTremoloSlashes(std::vector<Primitive>& out, double unit, int count, double cx, double cy, double width, double rise,
                          double thickness, double pitch);

/**
 * The parentheses around a ghost note or chord: two stroked arcs, the left one bulging to the left of `xLeft`, the right one
 * to the right of `xRight`, both spanning yTop..yBottom. Appends 2 primitives.
 */
void appendParentheses(std::vector<Primitive>& out, double unit, double xLeft, double xRight, double yTop, double yBottom,
                       double bulge, double thickness);

/**
 * The brace of a grand staff: one filled Path from `yTop` to `yBottom` (page y grows downwards), `width` wide, its right edge at
 * `xRight` (the thin ends touch it) and its cusp, pointing left, at `xRight - width` half way down. `thickness` is how thick the
 * stroke of the brace is at its fullest. Appends 1 primitive. (Drawn as a shape, not as the font's brace glyph: a glyph would have
 * to be stretched to the height of the staves and would get wider with it.)
 */
void appendBrace(std::vector<Primitive>& out, double unit, double xRight, double yTop, double yBottom, double width,
                 double thickness);

/** The upper bound of the teeth of a zigzag line, two segments each (the teeth get longer, not denser, beyond it). */
inline constexpr int kMaxZigzagTeeth = 64;

/**
 * A zigzag line from (x0, y0) to (x1, y1) (a pick scrape): a stroked polyline that alternates `amplitude` above and below the
 * straight line every `halfPeriod` along it, and starts and ends on the line. Appends 1 primitive. A line that is not longer
 * than a tooth gets a single tooth.
 */
void appendZigzag(std::vector<Primitive>& out, double unit, double x0, double y0, double x1, double y1, double amplitude,
                  double halfPeriod, double thickness);

} // namespace tss::core
