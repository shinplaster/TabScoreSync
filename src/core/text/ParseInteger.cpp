// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/text/ParseInteger.h"

namespace tss::core
{

namespace
{

bool isTrimmable(char c) noexcept
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

} // namespace

std::optional<std::int64_t> parseDecimalInteger(std::string_view text, std::size_t maxChars) noexcept
{
    while (!text.empty() && isTrimmable(text.front()))
        text.remove_prefix(1);
    while (!text.empty() && isTrimmable(text.back()))
        text.remove_suffix(1);
    if (text.size() > maxChars)
        return std::nullopt;

    std::size_t i = 0;
    bool negative = false;
    if (i < text.size() && (text[i] == '-' || text[i] == '+'))
    {
        negative = text[i] == '-';
        ++i;
    }
    if (i >= text.size())
        return std::nullopt;

    constexpr std::int64_t kMax = std::numeric_limits<std::int64_t>::max();
    std::int64_t value = 0;
    for (; i < text.size(); ++i)
    {
        if (text[i] < '0' || text[i] > '9')
            return std::nullopt;
        const int digit = text[i] - '0';
        if (value > (kMax - digit) / 10)
            value = kMax;
        else
            value = value * 10 + digit;
    }
    return negative ? -value : value;
}

} // namespace tss::core
