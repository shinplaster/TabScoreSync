// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/NotationDefaults.h"

#include "core/gpif/PartConfiguration.h"

namespace tss::core
{

NotationMode notationFromPartFlags(std::optional<std::uint8_t> flags) noexcept
{
    if (!flags)
        return NotationMode::Both;
    const bool standard = (*flags & kPartFlagStandard) != 0;
    const bool tab = (*flags & kPartFlagTab) != 0;
    if (standard && !tab)
        return NotationMode::Standard;
    if (tab && !standard)
        return NotationMode::Tab;
    return NotationMode::Both;
}

std::optional<NotationMode> notationFromToggles(bool tab, bool standard) noexcept
{
    if (tab && standard)
        return NotationMode::Both;
    if (standard)
        return NotationMode::Standard;
    if (tab)
        return NotationMode::Tab;
    return std::nullopt;
}

bool tabToggleOn(NotationMode mode) noexcept
{
    return mode != NotationMode::Standard;
}

bool standardToggleOn(NotationMode mode) noexcept
{
    return mode != NotationMode::Tab;
}

NotationMode defaultNotationFor(const Track& track) noexcept
{
    return notationFromPartFlags(track.partFlags);
}

} // namespace tss::core
