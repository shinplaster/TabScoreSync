// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/StaffSlots.h"

#include "core/layout/LayoutEngine.h"
#include "core/layout/TrackSelection.h"

#include <algorithm>
#include <cstddef>

namespace tss::core
{

namespace
{

/** The slots of a track that can show tablature (the notation mode decides): [Tab], [Standard] or [Standard, Tab]. */
std::vector<StaffSlot> tabTrackSlots(int trackIndex, NotationMode notation)
{
    std::vector<StaffSlot> slots;
    slots.reserve(2);
    if (notation != NotationMode::Tab)
        slots.push_back({trackIndex, 0, StaffKind::Standard});
    if (notation != NotationMode::Standard)
        slots.push_back({trackIndex, 0, StaffKind::Tab});
    return slots;
}

} // namespace

bool isDrawableTrack(const Track& track) noexcept
{
    return !track.staves.empty();
}

bool canShowTab(const Track& track) noexcept
{
    return isTabTrack(track) && track.staves.size() == 1;
}

bool isDrawableTrackIndex(const ScoreModel& score, int index) noexcept
{
    return index >= 0 && static_cast<std::size_t>(index) < score.tracks.size() &&
           isDrawableTrack(score.tracks[static_cast<std::size_t>(index)]);
}

bool canShowTabIndex(const ScoreModel& score, int index) noexcept
{
    return index >= 0 && static_cast<std::size_t>(index) < score.tracks.size() &&
           canShowTab(score.tracks[static_cast<std::size_t>(index)]);
}

std::vector<TrackView> normalizedTrackViews(const ScoreModel& score, const LayoutSettings& settings, TrackDropReport* report)
{
    std::vector<TrackView> views;
    const auto consider = [&](const TrackView& requested)
    {
        const int index = requested.trackIndex;
        if (index < 0 || static_cast<std::size_t>(index) >= score.tracks.size())
        {
            if (report != nullptr)
                ++report->invalid;
            return;
        }
        const Track& track = score.tracks[static_cast<std::size_t>(index)];
        if (!isDrawableTrack(track))
        {
            if (report != nullptr)
                ++report->unsupported;
            return;
        }
        for (const TrackView& kept : views)
            if (kept.trackIndex == index)
                return; // the first entry for a track wins
        views.push_back({index, canShowTab(track) ? requested.notation : NotationMode::Standard});
    };

    if (settings.tracks.empty())
        consider({settings.trackIndex, settings.notation});
    else
        for (const TrackView& requested : settings.tracks)
            consider(requested);

    std::stable_sort(views.begin(), views.end(),
                     [](const TrackView& a, const TrackView& b) { return a.trackIndex < b.trackIndex; });
    if (views.size() > kMaxShownTracks)
        views.resize(kMaxShownTracks);
    return views;
}

std::vector<StaffSlot> staffSlotsFor(const ScoreModel& score, const LayoutSettings& settings)
{
    std::vector<StaffSlot> slots;
    for (const TrackView& view : normalizedTrackViews(score, settings))
    {
        std::vector<StaffSlot> own = staffSlotsForTrack(score, view);
        slots.insert(slots.end(), own.begin(), own.end());
    }
    return slots;
}

std::vector<StaffSlot> staffSlotsForTrack(const ScoreModel& score, const TrackView& view)
{
    const int index = view.trackIndex;
    if (index < 0 || static_cast<std::size_t>(index) >= score.tracks.size())
        return {};
    const Track& track = score.tracks[static_cast<std::size_t>(index)];
    if (!isDrawableTrack(track))
        return {};
    // A drum kit has one staff of its own kind, whatever the notation mode says (there is no tablature of a drum kit).
    if (track.instrument == InstrumentKind::Drums)
        return {{index, 0, StaffKind::Percussion}};
    if (canShowTab(track))
        return tabTrackSlots(index, view.notation);

    // No tab staff: the staves of the track as five-line staves, top to bottom (a grand staff when there are several).
    const std::size_t staffCount = std::min(track.staves.size(), static_cast<std::size_t>(kMaxLayoutStaves));
    std::vector<StaffSlot> slots;
    slots.reserve(staffCount);
    for (std::size_t s = 0; s < staffCount; ++s)
        slots.push_back({index, static_cast<int>(s), StaffKind::Standard});
    return slots;
}

} // namespace tss::core
