// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/timeline/PlaybackTimeline.h"

#include <cstddef>
#include <optional>

namespace tss::core
{

/**
 * Index of the first entry of the timeline that plays the master bar `masterBarIndex`, or std::nullopt when the
 * timeline never plays it (a bar that was skipped, an index out of range). A bar that playback repeats appears
 * in several entries; the first one is the first time it is played. O(1): the timeline keeps a table of the first
 * entry of every bar (PlaybackTimeline::firstEntryOfBar). Never throws.
 */
std::optional<std::size_t> firstEntryOfMasterBar(const PlaybackTimeline& timeline, int masterBarIndex) noexcept;

/**
 * The start of that entry in quarter notes (timeline PPQ), or std::nullopt. For the first entry it is 0: a pickup at the start
 * is reached through its missing beats (PlaybackTimeline::leadInPpq), as when playing from the start.
 */
std::optional<double> firstOccurrenceStartPpq(const PlaybackTimeline& timeline, int masterBarIndex) noexcept;

} // namespace tss::core
