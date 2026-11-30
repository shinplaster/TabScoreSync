// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/timeline/BarSeek.h"

namespace tss::core
{

std::optional<std::size_t> firstEntryOfMasterBar(const PlaybackTimeline& timeline, int masterBarIndex) noexcept
{
    return timeline.firstEntryOfBar(masterBarIndex);
}

std::optional<double> firstOccurrenceStartPpq(const PlaybackTimeline& timeline, int masterBarIndex) noexcept
{
    if (const auto index = firstEntryOfMasterBar(timeline, masterBarIndex))
        return *index == 0 ? 0.0 : timeline.entries()[*index].startPpq;
    return std::nullopt;
}

} // namespace tss::core
