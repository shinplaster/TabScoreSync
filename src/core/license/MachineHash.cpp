// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/license/MachineHash.h"

#include "core/license/ByteCodec.h"

#include <juce_cryptography/juce_cryptography.h>

#include <algorithm>

namespace tss::core::license
{

MachineHash hashMachineId(MachineIdSource source, std::string_view rawId)
{
    std::string text = "TabScoreSync machine v1\n";
    text += source == MachineIdSource::DeviceId ? "device" : "machineguid";
    text += '\n';
    text.append(rawId.data(), rawId.size());

    const juce::SHA256 sha(text.data(), text.size());
    const auto digest = sha.getRawData();
    MachineHash hash{};
    std::copy_n(static_cast<const std::uint8_t*>(digest.getData()), hash.size(), hash.begin());
    return hash;
}

namespace
{

/**
 * UUIDs that firmware reports instead of a real one (the same on many boards), as 32 lowercase hex digits in both the
 * byte order of the SMBIOS table and the display order. The AMI default is the common one.
 */
constexpr std::string_view kPlaceholderUuids[] = {
    "03000200040005000006000700080009", // AMI default, display order
    "00020003000400050006000700080009", // AMI default, raw SMBIOS byte order
    "123456781234567890abcddeefaabbcc", // a filler seen on some boards, display order
    "785634123412785690abcddeefaabbcc", // the same, raw SMBIOS byte order
};

bool isPlaceholderUuid(const char (&digits)[32]) noexcept
{
    // Fewer than 6 different hex digits: all zeros, all 0xFF, repeated bytes and similar fillers.
    bool seen[16] = {};
    int distinct = 0;
    char lower[32];
    for (std::size_t i = 0; i < 32; ++i)
    {
        char c = digits[i];
        if (c >= 'A' && c <= 'F')
            c = static_cast<char>(c - 'A' + 'a');
        lower[i] = c;
        const int value = (c <= '9') ? c - '0' : c - 'a' + 10;
        if (!seen[value])
        {
            seen[value] = true;
            ++distinct;
        }
    }
    if (distinct < 6)
        return true;
    const std::string_view text(lower, 32);
    return std::find(std::begin(kPlaceholderUuids), std::end(kPlaceholderUuids), text) != std::end(kPlaceholderUuids);
}

} // namespace

bool isUsableDeviceId(std::string_view rawId) noexcept
{
    // Lines are checked one by one, so that a UUID inside a longer text (one value per line) is found as well.
    std::size_t lineStart = 0;
    while (lineStart <= rawId.size())
    {
        auto lineEnd = rawId.find('\n', lineStart);
        if (lineEnd == std::string_view::npos)
            lineEnd = rawId.size();
        char digits[32];
        std::size_t count = 0;
        bool candidate = true;
        for (const char c : rawId.substr(lineStart, lineEnd - lineStart))
        {
            if (c == '-' || c == '\r')
                continue;
            const bool hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
            if (!hex || count == 32)
            {
                candidate = false;
                break;
            }
            digits[count++] = c;
        }
        if (candidate && count == 32 && !isPlaceholderUuid(digits))
            return true;
        lineStart = lineEnd + 1;
    }
    return false;
}

std::string machineHashDisplayText(const MachineHash& hash)
{
    const auto hex = toHex(hash);
    std::string out;
    for (std::size_t i = 0; i < hex.size(); ++i)
    {
        if (i > 0 && i % 4 == 0)
            out += '-';
        out += hex[i];
    }
    return out;
}

} // namespace tss::core::license
