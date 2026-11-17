// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/sync/StandaloneSettings.h"

#include <algorithm>
#include <charconv>
#include <cmath>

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

    double value = 0.0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    if (result.ec != std::errc() || result.ptr != text.data() + text.size() || !std::isfinite(value))
        return std::nullopt;
    return value;
}

} // namespace tss::core
