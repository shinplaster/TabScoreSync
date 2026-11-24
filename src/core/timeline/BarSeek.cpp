// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/timeline/BarSeek.h"

namespace tss::core
{

std::optional<std::size_t> firstEntryOfMasterBar(const PlaybackTimeline& timeline, int masterBarIndex) noexcept
{
    const auto& entries = timeline.entries();
    for (std::size_t i = 0; i < entries.size(); ++i)
        if (entries[i].masterBarIndex == masterBarIndex)
            return i;
    return std::nullopt;
}

std::optional<double> firstOccurrenceStartPpq(const PlaybackTimeline& timeline, int masterBarIndex) noexcept
{
    if (const auto index = firstEntryOfMasterBar(timeline, masterBarIndex))
        return *index == 0 ? 0.0 : timeline.entries()[*index].startPpq;
    return std::nullopt;
}

} // namespace tss::core
