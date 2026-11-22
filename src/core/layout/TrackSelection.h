// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/model/ScoreModel.h"

#include <juce_core/juce_core.h>

namespace tss::core
{

/**
 * Whether the track has strings, so that tablature makes sense for it: it is not a drum kit, its instrument is not known to be
 * unfretted (Track::tabCapable: a piano is not, whatever tuning the file holds on it) and it has a tuning (at least one
 * string). A track for which it is false can still be drawn as standard notation (isDrawableTrack).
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
 *  1. `savedIndex` if it names a track that can be drawn (isDrawableTrack) and `savedName` is empty or equals the name of that
 *     track;
 *  2. else the first drawable track whose name equals `savedName` (when `savedName` is not empty);
 *  3. else firstTabTrackIndex() (the first track with strings, else the first drawable track, or 0 when there is none: the
 *     layout then reports UnsupportedTrack).
 * A negative `savedIndex` means "no choice yet". Never throws.
 */
int resolveTrackIndex(const ScoreModel& score, int savedIndex, const juce::String& savedName);

} // namespace tss::core
