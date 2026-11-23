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

/**
 * The request of a layout that shows the tracks `shown` (indices; the order of a list from resolveShownTracks), each in
 * its effectiveNotation() (so a track that has no tablature is already Standard: the list is canonical, see
 * normalizedTrackViews, and two equal choices give equal cache keys). At most kMaxShownTracks entries are taken. For
 * LayoutSettings::tracks; a caller that shows ONE track sets trackIndex and notation instead.
 */
TrackViewList trackViewsFor(const ScoreModel& score, const std::vector<int>& shown,
                            const std::vector<NotationOverride>& overrides);

/** What the notation toggles of the toolbar show for the shown tracks. */
struct ShownNotation
{
    /** The notation of the tracks that can show tablature when they agree; else (`mixed`) Both, to be ignored. */
    NotationMode mode = NotationMode::Tab;
    /** False when no shown track can show tablature (a piano, a grand staff, a drum kit: it is always drawn on a percussion staff): the toggles are disabled. */
    bool available = false;
    /** The tracks that can show tablature are not all in the same notation: the toggles show no single state. */
    bool mixed = false;

    bool operator==(const ShownNotation& other) const noexcept = default;
};

/**
 * The state of the toolbar toggles for the shown tracks: only tracks that can show tablature (canShowTab) count,
 * because the toggles act on those. With none of them the toggles are not available and show the notation of the first
 * shown track (what a single such track always showed). Never throws.
 */
ShownNotation shownNotation(const ScoreModel& score, const std::vector<NotationOverride>& overrides,
                            const std::vector<int>& shown);

/**
 * The overrides after every shown track that can show tablature was set to `mode` (a track whose notation
 * is already the default of the file loses its override: only changed tracks are stored). Tracks that
 * cannot show tablature are left alone.
 */
std::vector<NotationOverride> withNotationForTracks(const ScoreModel& score, std::vector<NotationOverride> overrides,
                                                    const std::vector<int>& shown, NotationMode mode);

} // namespace tss::core
