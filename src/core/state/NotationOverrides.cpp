// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/state/NotationOverrides.h"

#include "core/layout/NotationDefaults.h"
#include "core/layout/StaffSlots.h"
#include "core/layout/TrackSelection.h"
#include "core/state/StateLimits.h"

namespace tss::core
{

namespace
{

bool matchesByIndex(const ScoreModel& score, const NotationOverride& entry, int trackIndex)
{
    return entry.trackIndex == trackIndex &&
           (entry.trackName.isEmpty() || entry.trackName == trackNameForState(score, trackIndex));
}

/** The entry applies to the track by name (the number no longer fits), and does not belong to another track. */
bool matchesByName(const ScoreModel& score, const NotationOverride& entry, int trackIndex, const juce::String& name)
{
    if (name.isEmpty() || entry.trackName != name)
        return false;
    // An entry that still names another track by number and name belongs to that track.
    const bool belongsElsewhere = entry.trackIndex >= 0 && entry.trackIndex < static_cast<int>(score.tracks.size()) &&
                                  entry.trackIndex != trackIndex && matchesByIndex(score, entry, entry.trackIndex);
    return !belongsElsewhere;
}

/** Index of the entry that applies to the track (by number first, then by name), or -1. */
int findEntry(const ScoreModel& score, const std::vector<NotationOverride>& overrides, int trackIndex)
{
    if (trackIndex < 0 || trackIndex >= static_cast<int>(score.tracks.size()))
        return -1;
    for (std::size_t i = 0; i < overrides.size(); ++i)
        if (matchesByIndex(score, overrides[i], trackIndex))
            return static_cast<int>(i);

    const juce::String name = trackNameForState(score, trackIndex);
    for (std::size_t i = 0; i < overrides.size(); ++i)
        if (matchesByName(score, overrides[i], trackIndex, name))
            return static_cast<int>(i);
    return -1;
}

/** Whether the entry applies to the track under either rule of the lookup (a hand-edited list may hold several). */
bool appliesToTrack(const ScoreModel& score, const NotationOverride& entry, int trackIndex, const juce::String& name)
{
    return matchesByIndex(score, entry, trackIndex) || matchesByName(score, entry, trackIndex, name);
}

} // namespace

std::optional<NotationMode> findNotationOverride(const ScoreModel& score,
                                                 const std::vector<NotationOverride>& overrides, int trackIndex)
{
    try
    {
        const int found = findEntry(score, overrides, trackIndex);
        if (found < 0)
            return std::nullopt;
        return overrides[static_cast<std::size_t>(found)].mode;
    }
    catch (...)
    {
        return std::nullopt;
    }
}

std::vector<NotationOverride> withNotationOverride(const ScoreModel& score, std::vector<NotationOverride> overrides,
                                                   int trackIndex, NotationMode mode, NotationMode fileDefault)
{
    try
    {
        if (trackIndex < 0 || trackIndex >= static_cast<int>(score.tracks.size()))
            return overrides;
        // Every entry that applies to the track goes (a hand-edited state may hold duplicates), so that the choice
        // made last is the one in effect.
        const juce::String name = trackNameForState(score, trackIndex);
        std::erase_if(overrides, [&](const NotationOverride& entry)
                      { return appliesToTrack(score, entry, trackIndex, name); });
        if (mode == fileDefault)
            return overrides;
        NotationOverride entry{trackIndex, name, mode};
        if (entry.trackName.length() > kMaxStateTrackNameLength)
            entry.trackName = juce::String();
        if (overrides.size() >= kMaxNotationOverrides)
            overrides.erase(overrides.begin());
        overrides.push_back(std::move(entry));
    }
    catch (...)
    {
    }
    return overrides;
}

NotationMode effectiveNotation(const ScoreModel& score, const std::vector<NotationOverride>& overrides,
                               int trackIndex)
{
    // A track that is not drawn at all (one without staves) is only ever drawn as before.
    if (!isDrawableTrackIndex(score, trackIndex))
        return NotationMode::Tab;
    // A track without strings (a piano) or with several staves (a grand staff) is standard notation only: no override applies.
    if (!canShowTabIndex(score, trackIndex))
        return NotationMode::Standard;
    if (const auto chosen = findNotationOverride(score, overrides, trackIndex))
        return *chosen;
    return defaultNotationFor(score.tracks[static_cast<std::size_t>(trackIndex)]);
}

TrackViewList trackViewsFor(const ScoreModel& score, const std::vector<int>& shown,
                            const std::vector<NotationOverride>& overrides)
{
    TrackViewList views;
    for (const int index : shown)
    {
        if (views.size() >= kMaxShownTracks)
            break;
        views.push({index, effectiveNotation(score, overrides, index)});
    }
    return views;
}

ShownNotation shownNotation(const ScoreModel& score, const std::vector<NotationOverride>& overrides,
                            const std::vector<int>& shown)
{
    ShownNotation out;
    try
    {
        std::optional<NotationMode> common;
        for (const int index : shown)
        {
            if (!canShowTabIndex(score, index))
                continue;
            const NotationMode mode = effectiveNotation(score, overrides, index);
            out.available = true;
            if (!common)
                common = mode;
            else if (*common != mode)
                out.mixed = true;
        }
        if (!out.available)
            out.mode = shown.empty() ? NotationMode::Tab : effectiveNotation(score, overrides, shown.front());
        else
            out.mode = out.mixed ? NotationMode::Both : *common;
    }
    catch (...)
    {
    }
    return out;
}

std::vector<NotationOverride> withNotationForTracks(const ScoreModel& score, std::vector<NotationOverride> overrides,
                                                    const std::vector<int>& shown, NotationMode mode)
{
    for (const int index : shown)
        if (canShowTabIndex(score, index))
            overrides = withNotationOverride(score, std::move(overrides), index, mode,
                                             defaultNotationFor(score.tracks[static_cast<std::size_t>(index)]));
    return overrides;
}

} // namespace tss::core
