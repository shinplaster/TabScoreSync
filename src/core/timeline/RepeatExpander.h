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
 * Walk semantics (the orders of the repeats, alternate_endings, ds_al_coda and dc_al_fine fixtures
 * were verified by playing them in Guitar Pro 8):
 *
 *  - State: bar index i, pass (1-based), sectionStart (index of the last repeat start, initially 0).
 *  - A bar with repeatStart that is reached sequentially or by a jump sets sectionStart = i and
 *    pass = 1. Reaching it by a repeat-back does not reset the pass.
 *  - A bar with a non-zero alternateEndingsMask is skipped entirely (no output; its repeat end and
 *    jumps are not processed) when bit (pass - 1) of the mask is clear. Passes beyond 32 count as
 *    "not set".
 *  - The bar is emitted as (i, pass). The pass number is kept until the next repeat start (the
 *    endings after a repeat end need it), so bars after a repeat carry its last pass number.
 *  - Fine: a bar with the target Fine ends the walk (after it was emitted) once a jump "al Fine"
 *    has been taken.
 *  - Repeat end: when repeatEndCount > 0, no D.C./D.S. jump has been taken yet and pass <
 *    repeatEndCount, the walk goes back to sectionStart with pass + 1. A repeat end without a
 *    repeat start goes back to the start of the score (or to the last repeat start).
 *  - Jumps are evaluated when the repeat end does not repeat. "To Coda" / "To Double Coda" are only
 *    active after a jump "al Coda" / "al Double Coda" was taken and jump to the first bar with the
 *    target Coda / DoubleCoda. D.C. variants jump to bar 0, D.S. variants to the first Segno, D.S.S.
 *    variants to the first SegnoSegno. Every jump (bar + kind) fires at most once. When a bar has
 *    several jumps an active To Coda / To Double Coda wins, otherwise the first one not taken yet.
 *    A jump without a target is ignored with a warning.
 *  - UNVERIFIED in Guitar Pro (common notation convention): after a D.C./D.S. jump repeat ends are
 *    not repeated, and each alternate ending bar is played only if its mask contains the final
 *    pass of its repeat section (the larger of the repeat end counts and the highest mask bit of
 *    the bars from the section's repeat start up to the next repeat start). Such bars carry that
 *    final pass number; all other bars played after a jump carry pass 1.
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
