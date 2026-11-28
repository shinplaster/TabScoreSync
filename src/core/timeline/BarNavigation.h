// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/model/ScoreModel.h"
#include "core/timeline/PlaybackTimeline.h"

#include <cstddef>
#include <optional>
#include <vector>

namespace tss::core
{

/**
 * Where the keys of the standalone app move the play head (standalone polish 2.7, owner's decisions D4 and D5). Every
 * move goes in PRINTED order (the order of the bar numbers), and lands where a click on the bar lands: the start of the
 * FIRST time the bar is played (firstOccurrenceStartPpq). A bar that the playback order never plays is skipped. The
 * second pass of a repeat is never a target of its own: from bar 8 of a repeat 5-8, Right goes to bar 9.
 *
 * Positions are timeline PPQ (the transport's position mapped to the score). All functions are for a user action
 * (linear scans over the entries), never throw, and return std::nullopt when the key does nothing.
 */

/**
 * How far into a bar (or a section) the play head may be and still count as "at its head", so that Left (Up) goes on to
 * the previous bar (section) instead of back to the head: while playing, the first beat of the bar (the cursor is past
 * the head almost at once); while paused, a tiny tolerance (the position is exactly where a seek put it).
 */
double headTolerancePpq(const ScoreModel& score, const PlaybackTimeline& timeline, double currentPpq,
                        bool playing) noexcept;

/** Right: the head of the next bar in printed order (its first play), or empty after the last bar. */
std::optional<double> nextBarTarget(const PlaybackTimeline& timeline, double currentPpq) noexcept;

/**
 * Left, in two steps: past the head of the bar being played (beyond `headTolerance`), back to that head (of THIS play:
 * on the second pass of a repeat, the head of the second pass); at the head, to the previous bar in printed order (its
 * first play). From the first bar (a pickup included) only back to position 0; empty when already there.
 */
std::optional<double> previousBarTarget(const PlaybackTimeline& timeline, double currentPpq,
                                        double headTolerance) noexcept;

/** The master bars that start a section (GPIF section marks, MasterBar::section), in printed order. */
std::vector<int> sectionStarts(const ScoreModel& score);

/** What Up and Down do. */
struct SectionTarget
{
    /** The score has no section marks: the keys do nothing and the app says so. */
    bool noSections = false;
    /** Where to go; empty when the key does nothing (after the last section with Down). */
    std::optional<double> ppq;
};

/** Down: the head of the next section in printed order (the first play of its first bar). */
SectionTarget nextSectionTarget(const ScoreModel& score, const PlaybackTimeline& timeline, double currentPpq);

/**
 * Up, in two steps like Left: past the head of the section being played, back to where this play last passed the head
 * of that section (on the second pass of a repeat, its second pass); at the head (within `headTolerance`), to the head
 * of the previous section (its first play). Before the first section mark (or from its head), to position 0.
 */
SectionTarget previousSectionTarget(const ScoreModel& score, const PlaybackTimeline& timeline, double currentPpq,
                                    double headTolerance);

/**
 * The head of the last bar in printed order (the highest bar number that is played; its first play), not the very end
 * of the song (the play head would wrap to the start there). Empty for an empty timeline.
 */
std::optional<double> lastBarTarget(const PlaybackTimeline& timeline) noexcept;

/**
 * End (decision D5, the counterpart of Home): with a bar range, the head of its last bar within the range (the start of
 * `rangeEndEntry`); from there (at most `tolerance` past it: headTolerancePpq, so that a second press while playing
 * works), the last bar (lastBarTarget). Without a range, the last bar.
 */
std::optional<double> endTarget(const PlaybackTimeline& timeline, std::optional<std::size_t> rangeEndEntry,
                                double currentPpq, double tolerance) noexcept;

/**
 * The trial's End: a target at or after the start of `limitEntry` (the first entry the limited mode does not play)
 * goes to the start of the last free entry instead. Returns the target unchanged when there is no limit or it is before
 * it.
 */
double endTargetWithinLimit(const PlaybackTimeline& timeline, double target,
                            std::optional<std::size_t> limitEntry) noexcept;

/**
 * PageUp / PageDown: how far one page scrolls, in pixels of the view. Page view: the visible height less 40 px; row
 * view: the visible width less the pinned header and 40 px (the part that scrolls). At least 1.
 */
int pageScrollStep(bool row, int viewWidth, int viewHeight, double pinnedHeaderWidth) noexcept;

} // namespace tss::core
