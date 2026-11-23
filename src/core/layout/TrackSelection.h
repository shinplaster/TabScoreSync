// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/model/ScoreModel.h"

#include <cstddef>
#include <vector>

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
 *  3. else firstTabTrackIndex() (the first track with strings, else the first drawable track that is not a drum kit, else the first drum kit, or 0 when there is none: the
 *     layout then reports UnsupportedTrack).
 * A negative `savedIndex` means "no choice yet". Never throws.
 */
int resolveTrackIndex(const ScoreModel& score, int savedIndex, const juce::String& savedName);

/**
 * One track of a saved selection of several (Phase 6b): the number when it was chosen and its name (to find it again).
 */
struct ShownTrack
{
    int trackIndex = 0;
    juce::String trackName;

    bool operator==(const ShownTrack& other) const = default;
};

/**
 * The tracks to show for a saved selection `shown` (the saved list; it may be empty), in score order, at most
 * kMaxShownTracks:
 *  - each entry is resolved like resolveTrackIndex() does (its number when that track can be drawn and the name is
 *    empty or equal; else the first drawable track of that name), but an entry that names nothing is DROPPED, not
 *    replaced by the default track; tracks that cannot be drawn are dropped, a track named twice is kept once;
 *  - when nothing is left (an empty list, or a list for another score) the result is the one track that
 *    resolveTrackIndex(score, savedIndex, savedName) gives: the way a single track was always chosen.
 * Never empty. Never throws.
 */
std::vector<int> resolveShownTracks(const ScoreModel& score, const std::vector<ShownTrack>& shown, int savedIndex,
                                    const juce::String& savedName);

/**
 * The shown tracks after track `index` was ticked (`on`) or unticked in the list `shown` (indices in score
 * order): the list stays in score order without duplicates. Unticking the last shown track does nothing (at
 * least one stays), ticking a track beyond kMaxShownTracks does nothing, and an index that is not a drawable
 * track changes nothing. Never throws.
 */
std::vector<int> toggleShownTrack(const ScoreModel& score, std::vector<int> shown, int index, bool on);

/**
 * The suffix of the track button after the name of the first shown track: " +N" for N more tracks shown, "" for one
 * (or none).
 */
juce::String trackCountSuffix(std::size_t shownCount);

} // namespace tss::core
