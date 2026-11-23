// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/layout/LayoutResult.h"
#include "core/layout/LayoutSettings.h"
#include "core/model/ScoreModel.h"

#include <cstddef>
#include <vector>

namespace tss::core
{

/**
 * One staff of a layout, from top to bottom: which staff of which track it draws and in what notation. The layout engine
 * derives its vertical structure from the list, so a new arrangement of staves is a new list, not a new mode.
 */
struct StaffSlot
{
    int trackIndex = 0;
    /** Index into Track::staves. */
    int staffIndex = 0;
    StaffKind kind = StaffKind::Tab;

    bool operator==(const StaffSlot& other) const noexcept = default;
};

/** What normalizedTrackViews() left out of a request, by reason. */
struct TrackDropReport
{
    /** Entries that name no track (an index outside ScoreModel::tracks). */
    int invalid = 0;
    /** Entries that name a track the layout cannot draw (a track without staves; see isDrawableTrack). */
    int unsupported = 0;

    bool operator==(const TrackDropReport& other) const noexcept = default;
};

/**
 * The tracks a layout of `settings` draws, top to bottom: the list of `settings.tracks`, or the one track `trackIndex` in `notation`
 * when that is empty. Entries that name no track or a track that cannot be drawn are dropped (counted in `report`, when given); the
 * notation is normalized (a track that cannot show tablature is Standard, so that equal requests compare equal); of two entries
 * for one track the first wins; the rest are put in score order and cut at kMaxShownTracks. Pure; never throws (an allocation
 * failure aside).
 */
std::vector<TrackView> normalizedTrackViews(const ScoreModel& score, const LayoutSettings& settings,
                                            TrackDropReport* report = nullptr);

/** The staves of one track of a layout, top to bottom (see staffSlotsFor for the rules); empty for a track that is not drawable. */
std::vector<StaffSlot> staffSlotsForTrack(const ScoreModel& score, const TrackView& view);

/**
 * The staves a layout of `settings` draws, top to bottom: those of each track of normalizedTrackViews(), one after the other
 * (staffSlotsForTrack). Pure; never throws (an allocation failure aside). For one track:
 *  - A track that can show tablature (canShowTab: a fretted instrument with a tuning and one staff): Tab -> [Tab];
 *    Standard -> [Standard]; Both -> [Standard, Tab] (the notation mode of the settings decides).
 *  - A drum kit: one Percussion slot (its first staff), whatever the notation mode.
 *  - Any other track (an instrument without strings such as a piano, or more than one staff, even with strings): one
 *    Standard slot per staff, whatever the notation mode, at most kMaxLayoutStaves of them. Several staves are a grand staff.
 *  - Empty for a track without staves and an index that is not a track.
 */
std::vector<StaffSlot> staffSlotsFor(const ScoreModel& score, const LayoutSettings& settings);

/** True when the layout can draw the track in some notation: it has at least one staff (a drum kit is drawn on a percussion staff). */
bool isDrawableTrack(const Track& track) noexcept;

/** isDrawableTrack() of track `index`; false for an index that is not a track. */
bool isDrawableTrackIndex(const ScoreModel& score, int index) noexcept;

/** canShowTab() of track `index`; false for an index that is not a track. */
bool canShowTabIndex(const ScoreModel& score, int index) noexcept;

/**
 * True when the track can be drawn as tablature: a track with strings (isTabTrack: a fretted instrument that has a tuning) that
 * has exactly one staff. A grand staff is always standard notation.
 */
bool canShowTab(const Track& track) noexcept;

} // namespace tss::core
