// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/sync/TransportState.h"

#include <optional>

namespace tss::core
{

/** Largest |anchor| in quarter notes that is accepted anywhere (also used when loading a state). */
inline constexpr double kMaxAnchorPpq = 1.0e7;

/** Length in quarter notes of a bar of the given time signature, or std::nullopt if it is invalid. */
std::optional<double> barLengthPpq(int numerator, int denominator);

/**
 * "Make the bar at the current DAW position bar 1 of the score": returns the DAW PPQ at which the
 * bar that contains state.ppq starts. Uses ppqLastBarStart when the host provides a plausible one
 * (finite and -1e-6 <= ppq - lastBarStart < barLength - 1e-6, i.e. the tolerance lets a position
 * that is a hair before the bar start count as inside the bar, and keeps one that is a hair
 * before the next bar start in the next bar); otherwise floor((ppq + 1e-6) / barLength) *
 * barLength with the DAW time signature, falling back to 4/4 when it is invalid. std::nullopt when
 * the state has no usable position or the result would exceed kMaxAnchorPpq.
 */
std::optional<double> anchorFromCurrentBar(const TransportState& state);

/**
 * "DAW bar N is bar 1 of the score": (barNumber - 1) * barLength, assuming the DAW time signature
 * is constant from the start. Bar numbers below 1 are allowed (pre-roll bars). std::nullopt for an
 * invalid time signature or a result beyond kMaxAnchorPpq.
 */
std::optional<double> anchorFromDawBarNumber(int barNumber, int timeSigNum, int timeSigDen);

} // namespace tss::core
