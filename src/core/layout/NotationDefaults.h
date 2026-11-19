// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/layout/LayoutSettings.h"
#include "core/model/ScoreModel.h"

#include <cstdint>
#include <optional>

namespace tss::core
{

/**
 * The notation of the PartConfiguration flags (0x01 standard, 0x02 tablature): standard only, tablature only, or
 * both. Missing flags, or flags with neither bit set (slash, numbered), give Both.
 */
NotationMode notationFromPartFlags(std::optional<std::uint8_t> flags) noexcept;

/**
 * The notation shown by the two toggles of the control panel (tablature, standard notation): nullopt when both are
 * off, which is not a notation (the panel keeps the last toggle that is on).
 */
std::optional<NotationMode> notationFromToggles(bool tab, bool standard) noexcept;

/** The inverse: whether the tablature toggle is on for `mode`. */
bool tabToggleOn(NotationMode mode) noexcept;

/** The inverse: whether the standard notation toggle is on for `mode`. */
bool standardToggleOn(NotationMode mode) noexcept;

/** The notation the file asks for in `track` (Track::partFlags); Both when the file says nothing usable. */
NotationMode defaultNotationFor(const Track& track) noexcept;

} // namespace tss::core
