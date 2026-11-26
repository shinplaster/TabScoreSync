// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "license/MachineIdentity.h"

#include <juce_core/juce_core.h>

#if JUCE_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include <algorithm>
#include <cstring>
#include <vector>

namespace tss::license
{

namespace
{

using namespace core::license;

#if JUCE_WINDOWS

/**
 * The system UUID of the SMBIOS "System Information" structure (type 1), as 32 hex digits of the raw bytes, or an
 * empty string. Read with GetSystemFirmwareTable('RSMB').
 *
 * Why not juce::SystemStats::getUniqueDeviceID(): on Windows it returns a 64-bit String::hashCode64() of several
 * SMBIOS strings, which hides whether the UUID is a placeholder (boards that report all zeros, whose generic strings
 * are then the same on every board of a model), and its algorithm belongs to JUCE: a JUCE update that changed it would
 * unbind every license. The UUID is defined by the SMBIOS standard and survives reinstalling Windows and changing
 * disks.
 */
std::string smbiosSystemUuid()
{
    constexpr DWORD kRsmb = 0x52534D42; // 'RSMB'
    const UINT size = GetSystemFirmwareTable(kRsmb, 0, nullptr, 0);
    if (size < 8 || size > (1u << 24))
        return {};
    std::vector<std::uint8_t> buffer(size);
    if (GetSystemFirmwareTable(kRsmb, 0, buffer.data(), size) != size)
        return {};

    // RawSMBIOSData: 4 bytes of version information, a DWORD length, then the structure table.
    std::uint32_t tableLength = 0;
    std::memcpy(&tableLength, buffer.data() + 4, sizeof(tableLength));
    const std::size_t end = std::min<std::size_t>(buffer.size(), 8 + static_cast<std::size_t>(tableLength));

    std::size_t pos = 8;
    while (pos + 4 <= end)
    {
        const std::uint8_t type = buffer[pos];
        const std::uint8_t length = buffer[pos + 1];
        if (length < 4 || pos + length > end)
            break;
        if (type == 1 && length >= 0x18)
        {
            static constexpr char kHex[] = "0123456789abcdef";
            std::string uuid;
            for (std::size_t i = 0; i < 16; ++i)
            {
                const auto b = buffer[pos + 8 + i];
                uuid += kHex[b >> 4];
                uuid += kHex[b & 15];
            }
            return uuid;
        }
        if (type == 127) // end of table
            break;
        // Skip the formatted area and the string set, which ends with two zero bytes.
        std::size_t next = pos + length;
        while (next + 1 < end && !(buffer[next] == 0 && buffer[next + 1] == 0))
            ++next;
        pos = next + 2;
    }
    return {};
}

std::optional<MachineIdentity> computeIdentity()
{
    // A second attempt: a failed firmware call would otherwise switch this process to the fallback identity.
    auto uuid = smbiosSystemUuid();
    if (uuid.empty())
        uuid = smbiosSystemUuid();
    if (isUsableDeviceId(uuid))
        return MachineIdentity{hashMachineId(MachineIdSource::DeviceId, uuid), MachineIdSource::DeviceId};

    // No usable hardware UUID: Windows' installation GUID (unique per installation, but new after a reinstall).
    // The 64-bit view: the 32-bit view of this key has no MachineGuid.
    const auto guid =
        juce::WindowsRegistry::getValue("HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Cryptography\\MachineGuid", {},
                                        juce::WindowsRegistry::WoW64_64bit)
            .trim()
            .toLowerCase();
    if (guid.length() >= 32)
        return MachineIdentity{hashMachineId(MachineIdSource::MachineGuid, guid.toStdString()),
                               MachineIdSource::MachineGuid};
    return std::nullopt;
}

#else

std::optional<MachineIdentity> computeIdentity()
{
    // macOS: JUCE returns the IOPlatformUUID (without dashes), the hardware UUID that Apple defines.
    // TODO(5c): read IOPlatformUUID directly, so that a JUCE change cannot alter it, and check it from the AU host.
    const auto deviceId = juce::SystemStats::getUniqueDeviceID().toLowerCase().toStdString();
    if (isUsableDeviceId(deviceId))
        return MachineIdentity{hashMachineId(MachineIdSource::DeviceId, deviceId), MachineIdSource::DeviceId};
    return std::nullopt;
}

#endif

} // namespace

std::optional<MachineIdentity> currentMachineIdentity()
{
    static const std::optional<MachineIdentity> identity = computeIdentity();
    return identity;
}

} // namespace tss::license
