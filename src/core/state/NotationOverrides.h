// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/layout/LayoutSettings.h"
#include "core/model/ScoreModel.h"

#include <cstddef>
#include <optional>
#include <vector>

#include <juce_core/juce_core.h>

namespace tss::core
{

/** At most this many overrides are kept or read. */
inline constexpr std::size_t kMaxNotationOverrides = 256;

/** The notation the user chose for one track, instead of the default of the file (Phase 4c). */
struct NotationOverride
{
    /** Track number when it was chosen; the name is used to find the track again when the numbers change. */
    int trackIndex = 0;
    juce::String trackName;
    NotationMode mode = NotationMode::Both;

    bool operator==(const NotationOverride& other) const = default;
};

/**
 * The override that applies to track `trackIndex` of `score`, or nullopt. An override matches by its number (when
 * its name is empty or equals the name of that track); failing that, by its name, unless it matches another track
 * by number and name. Never throws.
 */
std::optional<NotationMode> findNotationOverride(const ScoreModel& score,
                                                 const std::vector<NotationOverride>& overrides, int trackIndex);

/**
 * Records the choice for track `trackIndex`: the list after the change. A choice equal to `fileDefault` removes the
 * override (only changed tracks are stored). The list never exceeds kMaxNotationOverrides (the oldest entry is
 * dropped). An index that is not a track leaves the list as it is.
 */
std::vector<NotationOverride> withNotationOverride(const ScoreModel& score, std::vector<NotationOverride> overrides,
                                                   int trackIndex, NotationMode mode, NotationMode fileDefault);

/** The notation to draw track `trackIndex` in: the override if there is one, else the default of the file. */
NotationMode effectiveNotation(const ScoreModel& score, const std::vector<NotationOverride>& overrides,
                               int trackIndex);

} // namespace tss::core
