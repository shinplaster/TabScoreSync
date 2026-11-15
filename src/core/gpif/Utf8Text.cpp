// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/gpif/Utf8Text.h"

#include <algorithm>
#include <cstdint>
#include <utility>

namespace tss::core
{

namespace
{

constexpr const char* kReplacement = "\xEF\xBF\xBD"; // U+FFFD

/** Length of the valid UTF-8 sequence that starts at text[i], or 0 if there is none. */
std::size_t validSequenceLength(std::string_view text, std::size_t i)
{
    const auto lead = static_cast<unsigned char>(text[i]);
    if (lead < 0x80)
        return lead == 0 ? 0 : 1;

    std::size_t length = 0;
    std::uint32_t cp = 0;
    if ((lead & 0xE0) == 0xC0)
    {
        length = 2;
        cp = lead & 0x1Fu;
    }
    else if ((lead & 0xF0) == 0xE0)
    {
        length = 3;
        cp = lead & 0x0Fu;
    }
    else if ((lead & 0xF8) == 0xF0)
    {
        length = 4;
        cp = lead & 0x07u;
    }
    if (length == 0 || i + length > text.size())
        return 0;

    for (std::size_t k = 1; k < length; ++k)
    {
        const auto continuation = static_cast<unsigned char>(text[i + k]);
        if ((continuation & 0xC0) != 0x80)
            return 0;
        cp = (cp << 6) | (continuation & 0x3Fu);
    }

    const std::uint32_t minimum = length == 2 ? 0x80u : (length == 3 ? 0x800u : 0x10000u);
    if (cp < minimum || cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu))
        return 0;
    return length;
}

} // namespace

bool isValidUtf8(std::string_view text)
{
    std::size_t i = 0;
    while (i < text.size())
    {
        const std::size_t length = validSequenceLength(text, i);
        if (length == 0)
            return false;
        i += length;
    }
    return true;
}

std::string sanitizeUtf8(std::string text)
{
    if (isValidUtf8(text))
        return text;

    std::string out;
    out.reserve(text.size() + 8);
    std::size_t i = 0;
    while (i < text.size())
    {
        const std::size_t length = validSequenceLength(text, i);
        if (length == 0)
        {
            out += kReplacement;
            ++i;
        }
        else
        {
            out.append(text, i, length);
            i += length;
        }
    }
    return out;
}

std::string truncateUtf8(std::string text, std::size_t maxBytes)
{
    if (text.size() <= maxBytes)
        return text;
    std::size_t end = maxBytes;
    // Step back over continuation bytes so that the cut falls on a character boundary.
    while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80)
        --end;
    text.resize(end);
    return text;
}

std::string previewForMessage(std::string_view text, std::size_t maxBytes)
{
    // Look at a little more than needed so that a cut sequence is detected, not just copied.
    const std::string head = sanitizeUtf8(std::string(text.substr(0, std::min(text.size(), maxBytes + 4))));
    if (text.size() <= maxBytes)
        return head;
    return truncateUtf8(head, maxBytes) + "...";
}

} // namespace tss::core
