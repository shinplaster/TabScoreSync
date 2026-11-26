// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/CancellationToken.h"
#include "core/model/ScoreModel.h"

#include <cstddef>
#include <string>
#include <vector>

namespace tss::core
{

/** One played bar of the expanded playback order. */
struct ExpandedBar
{
    int masterBarIndex = 0; // 0-based index into ScoreModel::masterBars
    int pass = 1;           // repeat pass the bar is played in (1-based), for display

    bool operator==(const ExpandedBar& other) const noexcept = default;
};

struct ExpansionResult
{
    std::vector<ExpandedBar> bars;
    std::vector<std::string> warnings;
    /** True when the expansion was cut off by one of the safety limits (see below). */
    bool truncated = false;
    /** True when the caller cancelled the expansion; `bars` is then incomplete and must not be used. */
    bool cancelled = false;
};

/** The expansion stops at masterBars.size() * kMaxExpansionFactor played bars ... */
inline constexpr std::size_t kMaxExpansionFactor = 16;
/** ... or at this many played bars, whichever is smaller (bounds the work for huge scores). */
inline constexpr std::size_t kMaxExpandedBars = 2'000'000;
/** Hard bound on the number of bars the walk looks at (played or skipped); bounds the CPU time. */
inline constexpr std::size_t kMaxExpansionSteps = 4'000'000;
/** At most this many warnings are collected. */
inline constexpr std::size_t kMaxExpansionWarnings = 50;
/** The walk checks its cancellation token every this many steps. */
inline constexpr std::size_t kCancelPollSteps = 1024;

/**
 * Expands repeats, alternate endings and the jump instructions (D.C., D.S., D.S.S., To Coda, Fine)
 * into the order in which the bars are played. Never throws; problems are reported as warnings.
 *
 * Walk semantics (the orders of the repeats, alternate_endings, ds_al_coda and dc_al_fine fixtures were verified by
 * playing them in Guitar Pro 8; anacrusis, conv_repeat_after_jump, conv_ending_after_jump and conv_nested_repeats by
 * the MIDI files Guitar Pro 8 exported, 2026-11-24; repeat_endings by its MIDI export, 2026-11-26):
 *
 *  - State: bar index i and a stack of open repeat sections (start bar, pass), innermost last. Repeats NEST: a repeat
 *    start opens a section inside the open ones and a repeat end belongs to the innermost one (conv_nested_repeats:
 *    1 2 3 2 3 4 1 2 3 2 3 4 5 for starts on bars 1 and 2 and ends on bars 3 and 4).
 *  - A bar with repeatStart that is reached sequentially or by a jump opens its section with pass 1 (a start that is
 *    open already is reopened). Reaching it by its own repeat-back does not reset the pass. A start that no repeat end
 *    closes (starts and ends matched like brackets in score order) opens nothing; it only becomes the place a stray
 *    repeat end goes back to.
 *  - The pass of a bar is the pass of the innermost open section; outside every section it is the last pass of the
 *    section that closed last (the bars after a repeat carry it, so that the endings after it see the final pass).
 *  - Endings of a bar: its alternateEndingsMask. The bars without endings between an ending that has no repeat end and
 *    the next ending bar belong to the first ending, up to the repeat end that closes it (repeat_endings: bar 15 after
 *    "7." on bar 14 is played only on pass 7). The bars after the last ending have no endings, as before.
 *  - Ending group: consecutive bars with endings (a repeat start begins a new group). A repeat end on a bar with
 *    endings plays max(repeatEndCount, highest ending number of its group) passes: Guitar Pro 8 plays every ending even
 *    when the repeat count is lower (repeat_endings: endings 1-8 after repeat ends that say 2x).
 *  - A bar with endings is skipped entirely (no output; its jumps are not processed) when bit (pass - 1) of its endings
 *    is clear. Passes beyond 32 count as "not set". When the skipped bar has a repeat end, the innermost section is
 *    closed (its last pass goes on through the endings after it), unless it has passes left and a later ending of the
 *    group is this pass's; such a section closes (its last pass going on, as above) when the walk goes past the last
 *    bar of the group.
 *  - The bar is emitted as (i, pass).
 *  - Fine: a bar with the target Fine ends the walk (after it was emitted) once a jump "al Fine" has been taken.
 *  - Repeat end: while the pass of the innermost section is below repeatEndCount (or the endings' count, see above) the
 *    walk goes back to its start with pass + 1; then the section closes. A repeat end without an open section goes
 *    back to the last repeat start reached (after a jump: the nearest repeat start at or before the target; the start
 *    of the score when there is none) with the pass the walk has.
 *  - Jumps are evaluated when the repeat end does not repeat. "To Coda" / "To Double Coda" are only active after a jump
 *    "al Coda" / "al Double Coda" was taken and jump to the first bar with the target Coda / DoubleCoda. D.C. variants
 *    jump to the first bar, or to bar 2 when bar 1 is a pickup (Guitar Pro 8 does not play the pickup again: anacrusis),
 *    D.S. variants to the first Segno, D.S.S. variants to the first SegnoSegno. Every jump (bar + kind) fires at most
 *    once. When a bar has several jumps an active To Coda / To Double Coda wins, otherwise the first one not taken yet.
 *    A jump without a target is ignored with a warning.
 *  - After a jump the repeats are played again as written: the open sections are forgotten and the walk goes on from
 *    the target as from the start (conv_repeat_after_jump: 1 2 3 2 3 4 5 1 2 3 2 3 4 5; conv_ending_after_jump: the
 *    endings are played again, 1 2 3 2 4 5 6 2 3 2 4 5 6).
 *  - Known limit: an alternate ending of an inner section that comes after the bar that closed it sees the pass of the
 *    outer section (nested repeats with endings are not verified in Guitar Pro 8).
 *  - Safety: the walk stops (with a warning, ExpansionResult::truncated) when the output reaches
 *    min(masterBars.size() * kMaxExpansionFactor, kMaxExpandedBars) bars or kMaxExpansionSteps
 *    steps. Hostile values (huge counts, self-referencing jumps) therefore terminate quickly.
 *  - Cancellation: `cancel` (may be null) is polled every kCancelPollSteps steps; a cancelled walk
 *    returns at once with ExpansionResult::cancelled set (and `bars` incomplete). Never throws.
 */
ExpansionResult expandRepeats(const ScoreModel& score, const CancellationToken* cancel = nullptr);

/** The "do not expand" mode: every bar once, in score order, as pass 1. */
ExpansionResult identityExpansion(const ScoreModel& score);

} // namespace tss::core
