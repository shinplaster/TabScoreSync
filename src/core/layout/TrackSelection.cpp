// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/TrackSelection.h"

#include "core/layout/LayoutEngine.h"
#include "core/layout/StaffSlots.h"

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

} // namespace tss::core
