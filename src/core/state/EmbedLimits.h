// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <cstddef>
#include <cstdint>

namespace tss::core
{

/** Largest .gp file that is embedded in the plugin state. A bigger file is saved by path only. */
inline constexpr std::uint64_t kMaxEmbeddedFileBytes = 64ULL * 1024 * 1024;

/**
 * The binary trailer that follows the XML text of a state that embeds a score:
 *   [0x00]["TSSEMBED" 8 bytes][format u32 little-endian = 1][length u64 little-endian][raw .gp bytes]
 * (see core/state/PluginStateBytes.h).
 */
inline constexpr char kEmbedMagic[8] = {'T', 'S', 'S', 'E', 'M', 'B', 'E', 'D'};
inline constexpr std::uint32_t kEmbedFormatVersion = 1;
/** Size of the trailer without the payload: NUL + magic + format + length. */
inline constexpr std::size_t kEmbedTrailerHeaderBytes = 1 + 8 + 4 + 8;

} // namespace tss::core
