// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/CancellationToken.h"
#include "core/layout/FontMetrics.h"
#include "core/layout/LayoutResult.h"
#include "core/layout/LayoutSettings.h"
#include "core/model/ScoreModel.h"

#include <optional>

namespace tss::core
{

/** Hard limits of the layout; a bigger score is cut off and `LayoutResult::truncated` is set. */
inline constexpr std::size_t kMaxLayoutBars = 100000;
inline constexpr std::size_t kMaxLayoutSystems = 20000;
inline constexpr std::size_t kMaxLayoutPrimitives = 1500000;
/**
 * Height of the page in output units (logical pixels at the zoom of the layout). Layout coordinates are
 * floats: below 2^20 = 1,048,576 their step is at most 1/16 px, so a bar line or a cursor is still placed to a
 * fraction of a pixel, and the scroll position of the page is an int. At a zoom of 3 this is about 2,200 systems
 * (a printed score has well under 200). A system that would start below it is dropped and `truncated` is set.
 */
inline constexpr double kMaxLayoutPageHeight = 1000000.0;
/** The same limit for the width of a horizontal row (output units); the bars that would end beyond it are dropped. */
inline constexpr double kMaxLayoutRowWidth = 1000000.0;
/**
 * A horizontal row is cut into segments (SystemLayout entries side by side), the unit of the image cache of the UI.
 * A segment is closed before the bar that would make it wider than this (output units, at the zoom of the layout);
 * a bar is never split, so one that is wider is a segment of its own. 2000 keeps the image of a segment within
 * the largest image of the renderer (16384 px) at a display scale of 8.
 */
inline constexpr double kRowSegmentTargetWidth = 2000.0;
/** Distinct onsets drawn in one bar; later ones are dropped (and `truncated` is set). */
inline constexpr std::size_t kMaxLayoutOnsetsPerBar = 1024;
/**
 * Primitives in one system. A system that would get more is closed early; every bar fits into an empty
 * system because a bar never produces more than kMaxLayoutBarPrimitives (see below).
 */
inline constexpr std::size_t kMaxLayoutSystemPrimitives = 50000;
inline constexpr int kMaxLayoutStrings = 12;

/**
 * Worst case of the primitives of ONE bar, the sum of what the engine can emit at most:
 *  - the fixed part (bar number, time signature, bar lines, repeat signs): 40;
 *  - the fret numbers: per onset one rest glyph or a knockout and a text for each of 12 strings: 25;
 *  - the rhythm of voice 1: per onset 15 (stem, up to 5 beam segments or stubs, up to 3 dots, and its
 *    share of a tuplet: up to 2 digits and 4 bracket lines);
 *  - grace notes: at most 256 per bar, two primitives each;
 *  - decorations (hammer-on / pull-off, tie and legato slide arcs, slides, bends, labels, text, tempo, section,
 *    endings, dashed lines, vibrato, and the circles around the numbers of half and longer notes): at most
 *    4096 per bar, a decoration that would exceed that is dropped. (The circles are counted here, not in the
 *    fret numbers, which keeps the worst case below at 45,608: 12,288 more could not fit into a system of
 *    50,000.)
 */
inline constexpr std::size_t kMaxBarFixedPrimitives = 40;
inline constexpr std::size_t kMaxRhythmPrimitivesPerOnset = 15;
inline constexpr std::size_t kMaxBarGraceMarks = 256;
inline constexpr std::size_t kMaxBarDecorationPrimitives = 4096;
inline constexpr std::size_t kMaxLayoutBarPrimitives =
    kMaxBarFixedPrimitives + kMaxLayoutOnsetsPerBar * (1 + 2 * static_cast<std::size_t>(kMaxLayoutStrings)) +
    kMaxRhythmPrimitivesPerOnset * kMaxLayoutOnsetsPerBar + 2 * kMaxBarGraceMarks + kMaxBarDecorationPrimitives;
/** Staff lines, start line, clef and tuning names of a system. */
inline constexpr std::size_t kMaxSystemFixedPrimitives = 48;
static_assert(kMaxLayoutBarPrimitives + kMaxSystemFixedPrimitives <= kMaxLayoutSystemPrimitives,
              "a single bar must always fit into one system");

/** Staves of a track the layout draws at most (a grand staff of more is cut off). The GPIF parser keeps at most as many. */
inline constexpr int kMaxLayoutStaves = 8;
/**
 * Upper bound of the primitives that the staves of a system take besides its bars (staff lines, start line, clef, brace or
 * bracket, tuning names): kMaxSystemFixedPrimitives for the arrangements of one or two staves, and 14 per staff plus 4 beyond
 * that (a five-line staff: 5 lines, the start line, the clef and the accidentals of the key; the brace or bracket).
 */
constexpr std::size_t systemPrimitiveOverhead(std::size_t staffCount) noexcept
{
    return staffCount * 14 + 4 > kMaxSystemFixedPrimitives ? staffCount * 14 + 4 : kMaxSystemFixedPrimitives;
}
static_assert(kMaxLayoutBarPrimitives + systemPrimitiveOverhead(static_cast<std::size_t>(kMaxLayoutStaves)) <=
                  kMaxLayoutSystemPrimitives,
              "a single bar must always fit into one system, whatever the number of staves");

/**
 * Lays out one track of a score as a tablature page.
 *
 * Pipeline: per-bar measurement (the union of the onsets of all voices, a minimum width per onset
 * that fits the widest fret number, extra room for time signatures and repeat signs) -> greedy
 * breaking into systems with justification of the leftover width -> placement of the tab staff and
 * its content (see LayoutResult for the geometry).
 *
 * Every master bar appears exactly once, in score order (repeats are NOT expanded; the cursor
 * mapping uses masterBarIndex).
 *
 * LayoutMode::Horizontal lays the bars out as ONE row at their natural width (no wrapping, no justification) and then
 * cuts that row into segments of about kRowSegmentTargetWidth (SystemLayout entries side by side, see LayoutResult).
 *
 * Returns std::nullopt only when `cancel` was triggered or memory ran out. A score the engine cannot
 * draw (bad track index, no bars, drums) gives a result whose `status` is not Ok and that has no
 * systems. Never throws; polls `cancel` (may be null) regularly. Pure function of its arguments.
 */
std::optional<LayoutResult> layoutScore(const ScoreModel& score, const LayoutSettings& settings,
                                        const FontMetrics& fontMetrics, const CancellationToken* cancel = nullptr);

/** The layout engine as a type, for callers that prefer an object. */
struct LayoutEngine
{
    static std::optional<LayoutResult> layout(const ScoreModel& score, const LayoutSettings& settings,
                                              const FontMetrics& fontMetrics,
                                              const CancellationToken* cancel = nullptr)
    {
        return layoutScore(score, settings, fontMetrics, cancel);
    }
};

/**
 * The track to show by default: the first track that has strings (isTabTrack), else the first track that can be drawn at all
 * (isDrawableTrack: has a staff) that is not a drum kit (a piano, say), else the first drum kit that has a staff, or 0 when there is none (the layout then reports
 * UnsupportedTrack). Never throws.
 */
int firstTabTrackIndex(const ScoreModel& score) noexcept;

} // namespace tss::core
