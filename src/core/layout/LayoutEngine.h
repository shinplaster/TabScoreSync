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
/** Distinct onsets drawn in one bar; later ones are dropped (and `truncated` is set). */
inline constexpr std::size_t kMaxLayoutOnsetsPerBar = 1024;
/**
 * Primitives in one system. A system that would get more is closed early (a bar needs at most about
 * 1024 onsets x (2 x 12 notes + 1) + 30 = 25,700, so every bar fits into an empty system).
 */
inline constexpr std::size_t kMaxLayoutSystemPrimitives = 50000;
inline constexpr int kMaxLayoutStrings = 12;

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
 * The track to show by default: the first track that has a tuning and is not a drum kit, or 0 when
 * there is none (the layout then reports UnsupportedTrack). Never throws.
 */
int firstTabTrackIndex(const ScoreModel& score) noexcept;

} // namespace tss::core
