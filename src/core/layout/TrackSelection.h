// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/model/ScoreModel.h"

#include <juce_core/juce_core.h>

namespace tss::core
{

/**
 * Whether the layout can draw the track as tablature: it is not a drum kit and has a tuning (at least one
 * string). This is the criterion of LayoutStatus::UnsupportedTrack, firstTabTrackIndex() and the track menu;
 * a track for which it is false is shown but cannot be chosen.
 */
bool isTabTrack(const Track& track) noexcept;

/** isTabTrack() of track `index`; false for an index that is not a track. */
bool isTabTrackIndex(const ScoreModel& score, int index) noexcept;

/**
 * The name of track `index` as it is stored in the saved state (to find the track again when the track
 * numbers changed), or an empty string for an index that is not a track.
 */
juce::String trackNameForState(const ScoreModel& score, int index);

/**
 * The track to show for a saved choice:
 *  1. `savedIndex` if it names a tab track and `savedName` is empty or equals the name of that track;
 *  2. else the first tab track whose name equals `savedName` (when `savedName` is not empty);
 *  3. else firstTabTrackIndex() (the first tab track, or 0 when there is none: the layout then reports
 *     UnsupportedTrack).
 * A negative `savedIndex` means "no choice yet". Never throws.
 */
int resolveTrackIndex(const ScoreModel& score, int savedIndex, const juce::String& savedName);

} // namespace tss::core
