// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/sync/PracticeSettings.h"

#include <optional>

namespace tss::core
{

/**
 * The speed trainer (design 3.4) as plain rules over the practice settings (sanitized first). Passes count from 1: the
 * first pass of the trainer plays at From; every `trainerEvery` passes the speed rises by `trainerStep` up to To, never
 * past it (60 -> 100 by 7: 60, 67, 74, 81, 88, 95, 100).
 */

/** The number of different speeds the trainer goes through (from From to To, both included): 1 when From == To. */
int trainerStepCount(const PracticeSettings& settings) noexcept;

/** The step (0-based, capped at the last) that pass `pass` (1-based; less counts as 1) plays at. */
int trainerStepOfPass(const PracticeSettings& settings, int pass) noexcept;

/** The speed of pass `pass` as a rate (1.0 = 100 %). */
double trainerRateOfPass(const PracticeSettings& settings, int pass) noexcept;

/**
 * With "Stop" at the end: the pass after which playing stops, the first pass at To (it is played once). std::nullopt
 * with "Keep" (the trainer goes on repeating at To).
 */
std::optional<int> trainerFinalPass(const PracticeSettings& settings) noexcept;

/**
 * The end that a click on the "Keep" or the "Stop" button of the practice panel chooses: true for Stop. The two are a
 * radio pair, and turning one on also sends a click for the other one as it is turned off (before the clicked one is
 * on): only a button that is on chooses. std::nullopt for the click of the button that was turned off.
 */
std::optional<bool> trainerStopAtEndOfClick(bool clickedStop, bool clickedIsOn) noexcept;

} // namespace tss::core
