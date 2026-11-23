// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/TrackSelection.h"

#include "core/layout/LayoutEngine.h"
#include "core/layout/LayoutSettings.h"
#include "core/layout/StaffSlots.h"

#include <algorithm>

namespace tss::core
{

namespace
{

/** The name as the state stores it. The parser only keeps valid UTF-8, so the conversion is safe. */
juce::String nameOf(const Track& track)
{
    return juce::String::fromUTF8(track.name.c_str());
}

} // namespace

bool isTabTrack(const Track& track) noexcept
{
    return track.instrument != InstrumentKind::Drums && track.tabCapable && !track.tuningMidi.empty();
}

bool isTabTrackIndex(const ScoreModel& score, int index) noexcept
{
    return index >= 0 && static_cast<std::size_t>(index) < score.tracks.size() &&
           isTabTrack(score.tracks[static_cast<std::size_t>(index)]);
}

juce::String trackNameForState(const ScoreModel& score, int index)
{
    try
    {
        if (index < 0 || static_cast<std::size_t>(index) >= score.tracks.size())
            return {};
        return nameOf(score.tracks[static_cast<std::size_t>(index)]);
    }
    catch (...)
    {
        return {};
    }
}

int resolveTrackIndex(const ScoreModel& score, int savedIndex, const juce::String& savedName)
{
    try
    {
        if (isDrawableTrackIndex(score, savedIndex) &&
            (savedName.isEmpty() || nameOf(score.tracks[static_cast<std::size_t>(savedIndex)]) == savedName))
            return savedIndex;

        if (savedName.isNotEmpty())
            for (std::size_t i = 0; i < score.tracks.size(); ++i)
                if (isDrawableTrack(score.tracks[i]) && nameOf(score.tracks[i]) == savedName)
                    return static_cast<int>(i);
    }
    catch (...)
    {
        // Out of memory while copying a name: fall through to the default.
    }
    return firstTabTrackIndex(score);
}

std::vector<int> resolveShownTracks(const ScoreModel& score, const std::vector<ShownTrack>& shown, int savedIndex,
                                    const juce::String& savedName)
{
    std::vector<int> resolved;
    try
    {
        for (const ShownTrack& entry : shown)
        {
            int found = -1;
            if (isDrawableTrackIndex(score, entry.trackIndex) &&
                (entry.trackName.isEmpty() || nameOf(score.tracks[static_cast<std::size_t>(entry.trackIndex)]) == entry.trackName))
                found = entry.trackIndex;
            else if (entry.trackName.isNotEmpty())
                for (std::size_t i = 0; i < score.tracks.size() && found < 0; ++i)
                    if (isDrawableTrack(score.tracks[i]) && nameOf(score.tracks[i]) == entry.trackName)
                        found = static_cast<int>(i);
            if (found >= 0 && std::find(resolved.begin(), resolved.end(), found) == resolved.end())
                resolved.push_back(found);
        }
        std::sort(resolved.begin(), resolved.end());
        if (resolved.size() > kMaxShownTracks)
            resolved.resize(kMaxShownTracks);
    }
    catch (...)
    {
        resolved.clear(); // out of memory: the single default track below
    }
    if (resolved.empty())
        resolved.push_back(resolveTrackIndex(score, savedIndex, savedName));
    return resolved;
}

std::vector<int> toggleShownTrack(const ScoreModel& score, std::vector<int> shown, int index, bool on)
{
    try
    {
        std::sort(shown.begin(), shown.end());
        shown.erase(std::unique(shown.begin(), shown.end()), shown.end());
        if (!isDrawableTrackIndex(score, index))
            return shown;
        const auto at = std::find(shown.begin(), shown.end(), index);
        if (on)
        {
            if (at == shown.end() && shown.size() < kMaxShownTracks)
                shown.insert(std::lower_bound(shown.begin(), shown.end(), index), index);
        }
        else if (at != shown.end() && shown.size() > 1)
        {
            shown.erase(at);
        }
    }
    catch (...)
    {
    }
    return shown;
}

juce::String trackCountSuffix(std::size_t shownCount)
{
    if (shownCount <= 1)
        return {};
    return " +" + juce::String(static_cast<int>(shownCount - 1));
}

} // namespace tss::core
