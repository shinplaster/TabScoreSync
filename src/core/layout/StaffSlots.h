// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/layout/LayoutResult.h"
#include "core/layout/LayoutSettings.h"
#include "core/model/ScoreModel.h"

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

/**
 * The staves a layout of `settings` draws, top to bottom. Pure; never throws (an allocation failure aside).
 *  - A track that can show tablature (canShowTab: a fretted instrument with a tuning and one staff): Tab -> [Tab];
 *    Standard -> [Standard]; Both -> [Standard, Tab] (the notation mode of the settings decides).
 *  - Any other track (an instrument without strings such as a piano, or more than one staff, even with strings): one
 *    Standard slot per staff, whatever the notation mode, at most kMaxLayoutStaves of them. Several staves are a grand staff.
 *  - Empty for a drum kit, a track without staves and an index that is not a track.
 */
std::vector<StaffSlot> staffSlotsFor(const ScoreModel& score, const LayoutSettings& settings);

/** True when the layout can draw the track in some notation: it is not a drum kit and has at least one staff. */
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
