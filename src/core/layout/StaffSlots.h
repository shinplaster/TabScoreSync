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
 *  - A stringed track that has one staff: Tab -> [Tab]; Standard -> [Standard]; Both -> [Standard, Tab] (the notation
 *    mode of the settings decides).
 *  - A track without strings, or with more than one staff: one Standard slot per staff, whatever the notation mode.
 *  - Empty for a drum kit, a track without staves and an index that is not a track.
 */
std::vector<StaffSlot> staffSlotsFor(const ScoreModel& score, const LayoutSettings& settings);

/** The slots of a stringed track with one staff (the notation mode decides): [Tab], [Standard] or [Standard, Tab]. */
std::vector<StaffSlot> singleStaffSlots(int trackIndex, NotationMode notation);

/** True when the layout can draw the track in some notation: it is not a drum kit and has at least one staff. */
bool isDrawableTrack(const Track& track) noexcept;

/** True when the track can be drawn as tablature: a stringed track (isTabTrack) that has exactly one staff. */
bool canShowTab(const Track& track) noexcept;

} // namespace tss::core
