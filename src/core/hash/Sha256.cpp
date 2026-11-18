// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/hash/Sha256.h"

#include <juce_cryptography/juce_cryptography.h>

namespace tss::core
{

juce::String sha256Hex(const void* data, std::size_t size) noexcept
{
    try
    {
        if (data == nullptr && size != 0)
            return {};
        // juce::SHA256 of zero bytes is the digest of the empty message.
        static const char kEmpty = 0;
        return juce::SHA256(data != nullptr ? data : &kEmpty, size).toHexString();
    }
    catch (...)
    {
        return {};
    }
}

bool isValidSha256Hex(const juce::String& text) noexcept
{
    if (text.length() != kSha256HexLength)
        return false;
    for (auto it = text.begin(); it != text.end(); ++it)
    {
        const auto c = *it;
        const bool hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
        if (!hex)
            return false;
    }
    return true;
}

juce::String normalizedSha256Hex(const juce::String& text) noexcept
{
    try
    {
        return isValidSha256Hex(text) ? text.toLowerCase() : juce::String();
    }
    catch (...)
    {
        return {};
    }
}

} // namespace tss::core
