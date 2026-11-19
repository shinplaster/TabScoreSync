// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/model/ScoreModel.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace tss::core
{

/** Largest Content/PartConfiguration entry that is read (real files have a few dozen bytes). */
inline constexpr std::size_t kMaxPartConfigurationBytes = 64 * 1024;

/** Bits of a PartConfiguration track flag. */
inline constexpr std::uint8_t kPartFlagStandard = 0x01;
inline constexpr std::uint8_t kPartFlagTab = 0x02;
inline constexpr std::uint8_t kPartFlagSlash = 0x04;
inline constexpr std::uint8_t kPartFlagNumbered = 0x08;

/** The flag bytes of every track entry of every score view, in file order. */
using PartConfigurationViews = std::vector<std::vector<std::uint8_t>>;

/**
 * Parses the binary Content/PartConfiguration entry (big-endian): int32 view count, then per view one byte
 * isMultiRail, an int32 track count and one flag byte per track. Counts are bounded and checked against the
 * remaining size; anything malformed or truncated gives std::nullopt and a message in `problem` (may be null).
 * Never throws.
 */
std::optional<PartConfigurationViews> parsePartConfiguration(const void* data, std::size_t size,
                                                             std::string* problem = nullptr) noexcept;

/**
 * The flags that apply to track `trackIndex`: entry 0 of view trackIndex + 1 when that view exists and has an
 * entry (the single-track view of the track), else entry `trackIndex` of view 0 (the whole score); nullopt when
 * neither exists.
 */
std::optional<std::uint8_t> partFlagsForTrack(const PartConfigurationViews& views, std::size_t trackIndex) noexcept;

/**
 * Parses `data` and stores the flags of every track in Track::partFlags. An unreadable entry is reported as one
 * line appended to `warnings` and leaves the flags unset. Never throws.
 */
void applyPartConfiguration(ScoreModel& score, const void* data, std::size_t size,
                            std::vector<std::string>& warnings) noexcept;

} // namespace tss::core
