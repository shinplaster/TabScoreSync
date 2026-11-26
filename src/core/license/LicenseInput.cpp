// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/license/LicenseInput.h"

#include <algorithm>
#include <cctype>

namespace tss::core::license
{

namespace
{

constexpr std::size_t kIssuedKeyChars = 20;

bool isSpace(char c) noexcept
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

char upper(char c) noexcept
{
    return (c >= 'a' && c <= 'z') ? static_cast<char>(c - 'a' + 'A') : c;
}

bool isHex(char c) noexcept
{
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F');
}

/** Crockford base32 digit in canonical form, or 0 when the character is not one. */
char crockford(char c) noexcept
{
    c = upper(c);
    if (c == 'O')
        return '0';
    if (c == 'I' || c == 'L')
        return '1';
    if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z' && c != 'U'))
        return c;
    return 0;
}

std::string trimmed(std::string_view text)
{
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end && isSpace(text[begin]))
        ++begin;
    while (end > begin && isSpace(text[end - 1]))
        --end;
    return std::string(text.substr(begin, end - begin));
}

LicenseInput polarKey(const std::string& text)
{
    // TSS-XXXXXXXX-XXXX-XXXX-XXXX-XXXXXXXXXXXX
    static constexpr std::size_t kGroups[] = {8, 4, 4, 4, 12};
    if (text.size() != 4 + 36)
        return {};
    std::string out = "TSS-";
    std::size_t pos = 4;
    for (std::size_t g = 0; g < std::size(kGroups); ++g)
    {
        if (g > 0)
        {
            if (text[pos] != '-')
                return {};
            out += '-';
            ++pos;
        }
        for (std::size_t i = 0; i < kGroups[g]; ++i, ++pos)
        {
            const char c = upper(text[pos]);
            if (!isHex(c))
                return {};
            out += c;
        }
    }
    return {LicenseInputKind::PolarKey, out};
}

LicenseInput issuedKey(const std::string& text)
{
    std::string digits;
    for (std::size_t i = 4; i < text.size(); ++i)
    {
        const char c = text[i];
        if (c == '-' || c == ' ')
            continue;
        const char d = crockford(c);
        if (d == 0)
            return {};
        digits += d;
    }
    if (digits.size() != kIssuedKeyChars)
        return {};
    std::string out = "TSSK";
    for (std::size_t i = 0; i < digits.size(); i += 5)
        out += "-" + digits.substr(i, 5);
    return {LicenseInputKind::IssuedKey, out};
}

LicenseInput boothOrder(const std::string& text)
{
    const std::string digits = (!text.empty() && text.front() == '#') ? text.substr(1) : text;
    if (digits.size() < 5 || digits.size() > 15 ||
        !std::all_of(digits.begin(), digits.end(), [](char c) { return c >= '0' && c <= '9'; }))
        return {};
    // Leading zeros are kept: the number is an identifier, not a quantity.
    return {LicenseInputKind::BoothOrder, digits};
}

/**
 * Folds the full-width forms that a Japanese input method produces into ASCII: U+FF01..U+FF5E (full-width letters,
 * digits, '#', '-'), the ideographic space U+3000, and the dashes U+2010..U+2015, U+2212 and U+30FC. Other bytes are
 * kept as they are (and then make the input invalid if they matter).
 */
std::string foldFullWidth(std::string_view text)
{
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size();)
    {
        const auto b0 = static_cast<unsigned char>(text[i]);
        if (b0 >= 0xE0 && b0 < 0xF0 && i + 2 < text.size())
        {
            const auto b1 = static_cast<unsigned char>(text[i + 1]);
            const auto b2 = static_cast<unsigned char>(text[i + 2]);
            const unsigned code = ((b0 & 0x0Fu) << 12) | ((b1 & 0x3Fu) << 6) | (b2 & 0x3Fu);
            char folded = 0;
            if (code >= 0xFF01 && code <= 0xFF5E)
                folded = static_cast<char>(code - 0xFF01 + 0x21);
            else if (code == 0x3000)
                folded = ' ';
            else if ((code >= 0x2010 && code <= 0x2015) || code == 0x2212 || code == 0x30FC)
                folded = '-';
            if (folded != 0)
            {
                out += folded;
                i += 3;
                continue;
            }
        }
        out += text[i];
        ++i;
    }
    return out;
}

} // namespace

LicenseInput classifyLicenseInput(std::string_view input)
{
    if (input.size() > 256)
        return {};
    const auto folded = foldFullWidth(input);
    const auto value = trimmed(folded);
    if (value.empty())
        return {};

    std::string head;
    for (std::size_t i = 0; i < std::min<std::size_t>(5, value.size()); ++i)
        head += upper(value[i]);

    // "TSSK" first: a Polar key starts with "TSS-".
    if (head.rfind("TSSK", 0) == 0)
        return issuedKey(value);
    if (head.rfind("TSS-", 0) == 0)
        return polarKey(value);
    return boothOrder(value);
}

} // namespace tss::core::license
