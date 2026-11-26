// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace tss::core::license
{

inline constexpr std::size_t kMachineHashSize = 16;

/**
 * The privacy-preserving identity of a computer that the license tokens are bound to: the first 16 bytes of
 * SHA-256("TabScoreSync machine v1\n" + source + "\n" + raw ID). The raw ID (the hardware UUID, or a fallback; see
 * src/license/MachineIdentity.cpp) never leaves the computer; the app-specific prefix makes the hash useless for
 * matching against IDs of other software.
 */
using MachineHash = std::array<std::uint8_t, kMachineHashSize>;

/** Where a raw machine ID came from (it is part of the hashed text, so two sources never collide). */
enum class MachineIdSource
{
    DeviceId,   // the hardware UUID: SMBIOS system UUID on Windows, IOPlatformUUID on macOS (32 hex digits)
    MachineGuid // Windows fallback: HKLM\SOFTWARE\Microsoft\Cryptography\MachineGuid (new after a reinstall)
};

MachineHash hashMachineId(MachineIdSource source, std::string_view rawId);

/**
 * True when the text holds a hardware UUID that can identify a computer: a line of 32 hex digits (dashes ignored) that
 * is not a placeholder (fewer than 6 different digits, such as all zeros or all 0xFF, or a known firmware default
 * such as AMI's 03000200-0400-0500-0006-000700080009).
 */
bool isUsableDeviceId(std::string_view rawId) noexcept;

/** The hash as 32 lowercase hex characters in groups of 4 (for the offline activation request shown to the user). */
std::string machineHashDisplayText(const MachineHash& hash);

} // namespace tss::core::license
