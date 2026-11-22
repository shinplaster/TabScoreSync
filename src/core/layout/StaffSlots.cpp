// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/StaffSlots.h"

#include "core/layout/TrackSelection.h"

#include <cstddef>

namespace tss::core
{

bool isDrawableTrack(const Track& track) noexcept
{
    return track.instrument != InstrumentKind::Drums && !track.staves.empty();
}

bool canShowTab(const Track& track) noexcept
{
    return isTabTrack(track) && track.staves.size() == 1;
}

std::vector<StaffSlot> singleStaffSlots(int trackIndex, NotationMode notation)
{
    std::vector<StaffSlot> slots;
    slots.reserve(2);
    if (notation != NotationMode::Tab)
        slots.push_back({trackIndex, 0, StaffKind::Standard});
    if (notation != NotationMode::Standard)
        slots.push_back({trackIndex, 0, StaffKind::Tab});
    return slots;
}

std::vector<StaffSlot> staffSlotsFor(const ScoreModel& score, const LayoutSettings& settings)
{
    const int index = settings.trackIndex;
    if (index < 0 || static_cast<std::size_t>(index) >= score.tracks.size())
        return {};
    const Track& track = score.tracks[static_cast<std::size_t>(index)];
    if (!isDrawableTrack(track))
        return {};
    if (canShowTab(track))
        return singleStaffSlots(index, settings.notation);

    // No tab staff: the staves of the track as five-line staves, top to bottom.
    std::vector<StaffSlot> slots;
    slots.reserve(track.staves.size());
    for (std::size_t s = 0; s < track.staves.size(); ++s)
        slots.push_back({index, static_cast<int>(s), StaffKind::Standard});
    return slots;
}

} // namespace tss::core
