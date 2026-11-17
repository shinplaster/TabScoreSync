// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/sync/StandaloneSettings.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace tss::core
{

StandaloneSettings sanitizedStandalone(StandaloneSettings settings) noexcept
{
    settings.manualBpm = std::isfinite(settings.manualBpm)
                             ? std::clamp(settings.manualBpm, kMinManualBpm, kMaxManualBpm)
                             : kDefaultManualBpm;
    settings.rate = std::isfinite(settings.rate) ? std::clamp(settings.rate, kMinPlaybackRate, kMaxPlaybackRate) : 1.0;
    return settings;
}

std::optional<double> parseTypedNumber(std::string_view text) noexcept
{
    constexpr std::size_t kMaxChars = 16;
    const auto isBlank = [](char c) { return c == ' ' || c == '\t'; };
    while (!text.empty() && isBlank(text.front()))
        text.remove_prefix(1);
    while (!text.empty() && isBlank(text.back()))
        text.remove_suffix(1);
    if (!text.empty() && text.back() == '%')
    {
        text.remove_suffix(1);
        while (!text.empty() && isBlank(text.back()))
            text.remove_suffix(1);
    }
    if (text.empty() || text.size() > kMaxChars)
        return std::nullopt;

    int digits = 0;
    int dots = 0;
    for (const char c : text)
    {
        if (c >= '0' && c <= '9')
            ++digits;
        else if (c == '.')
            ++dots;
        else
            return std::nullopt;
    }
    if (digits == 0 || dots > 1)
        return std::nullopt;

    // Hand-rolled conversion: std::from_chars(double) is unavailable before macOS 26. The input
    // is already limited to at most 16 digits with one optional dot, so every digit fits in a
    // 64-bit mantissa and the result is a single correctly rounded division by an exact power
    // of ten (a table avoids relying on std::pow rounding).
    constexpr double kPowersOfTen[] = {1e0, 1e1,  1e2,  1e3,  1e4,  1e5,  1e6,  1e7, 1e8,
                                       1e9, 1e10, 1e11, 1e12, 1e13, 1e14, 1e15, 1e16};
    std::uint64_t mantissa = 0;
    int fractionDigits = 0;
    bool afterDot = false;
    for (const char c : text)
    {
        if (c == '.')
        {
            afterDot = true;
            continue;
        }
        mantissa = mantissa * 10 + static_cast<std::uint64_t>(c - '0');
        if (afterDot)
            ++fractionDigits;
    }
    const double value = static_cast<double>(mantissa) / kPowersOfTen[fractionDigits];
    if (!std::isfinite(value))
        return std::nullopt;
    return value;
}

} // namespace tss::core
