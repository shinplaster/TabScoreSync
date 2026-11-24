// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/FontMetrics.h"

#include "core/layout/LabelCharset.h"

#include <cmath>
#include <cstddef>

namespace tss::core
{

namespace
{

constexpr float kMinAdvance = 0.05f;
constexpr float kMaxAdvance = 2.0f;

float sane(float value, float fallback, float lo, float hi) noexcept
{
    if (!std::isfinite(value))
        return fallback;
    return value < lo ? lo : (value > hi ? hi : value);
}

/** Decodes one UTF-8 sequence at `i`; invalid or truncated input yields U+FFFD and consumes one byte. */
char32_t decodeOne(std::string_view s, std::size_t& i) noexcept
{
    const auto b0 = static_cast<unsigned char>(s[i]);
    if (b0 < 0x80)
    {
        ++i;
        return b0;
    }

    std::size_t extra = 0;
    char32_t cp = 0;
    if ((b0 & 0xE0) == 0xC0)
    {
        extra = 1;
        cp = b0 & 0x1Fu;
    }
    else if ((b0 & 0xF0) == 0xE0)
    {
        extra = 2;
        cp = b0 & 0x0Fu;
    }
    else if ((b0 & 0xF8) == 0xF0)
    {
        extra = 3;
        cp = b0 & 0x07u;
    }
    else
    {
        ++i;
        return 0xFFFD;
    }

    if (extra >= s.size() - i)
    {
        ++i;
        return 0xFFFD;
    }
    for (std::size_t k = 1; k <= extra; ++k)
    {
        const auto b = static_cast<unsigned char>(s[i + k]);
        if ((b & 0xC0) != 0x80)
        {
            ++i;
            return 0xFFFD;
        }
        cp = (cp << 6) | (b & 0x3Fu);
    }
    i += extra + 1;
    return cp;
}

} // namespace

float FontMetrics::advanceOf(char32_t codePoint) const noexcept
{
    if (codePoint >= static_cast<char32_t>(kFirstAscii) && codePoint <= static_cast<char32_t>(kLastAscii))
        return asciiAdvance[static_cast<std::size_t>(codePoint) - static_cast<std::size_t>(kFirstAscii)];
    if (isWideCodePoint(codePoint))
        return 1.0f;
    // The real advance in the embedded font, or 1 em for the allowed ranges that it lacks (tables, not a font).
    const float known = labelAdvanceOf(codePoint);
    if (known >= 0.0f)
        return known;
    return fallbackAdvance;
}

float FontMetrics::textAdvance(std::string_view utf8) const noexcept
{
    float total = 0.0f;
    std::size_t i = 0;
    while (i < utf8.size())
        total += advanceOf(decodeOne(utf8, i));
    return total;
}

float FontMetrics::serifItalicTextAdvance(std::string_view utf8) const noexcept
{
    float total = 0.0f;
    std::size_t i = 0;
    while (i < utf8.size())
    {
        const char32_t cp = decodeOne(utf8, i);
        if (cp >= static_cast<char32_t>(kFirstAscii) && cp <= static_cast<char32_t>(kLastAscii))
            total += serifItalicAdvance[static_cast<std::size_t>(cp) - static_cast<std::size_t>(kFirstAscii)];
        else
            total += advanceOf(cp);
    }
    return total;
}

FontMetrics FontMetrics::sanitized() const noexcept
{
    FontMetrics out;
    for (std::size_t i = 0; i < digitAdvance.size(); ++i)
        out.digitAdvance[i] = sane(digitAdvance[i], 0.55f, kMinAdvance, kMaxAdvance);
    for (std::size_t i = 0; i < asciiAdvance.size(); ++i)
        out.asciiAdvance[i] = sane(asciiAdvance[i], 0.55f, 0.0f, kMaxAdvance);
    for (std::size_t i = 0; i < serifItalicAdvance.size(); ++i)
        out.serifItalicAdvance[i] = sane(serifItalicAdvance[i], 0.5f, 0.0f, kMaxAdvance);
    out.fallbackAdvance = sane(fallbackAdvance, 0.6f, kMinAdvance, kMaxAdvance);
    out.digitHeight = sane(digitHeight, 0.714f, 0.2f, 1.5f);
    // The digits are also part of the ASCII table; keep the two in step.
    for (std::size_t i = 0; i < out.digitAdvance.size(); ++i)
        out.asciiAdvance[static_cast<std::size_t>('0' - kFirstAscii) + i] = out.digitAdvance[i];
    return out;
}

FontMetrics FontMetrics::nominal() noexcept
{
    FontMetrics m;
    m.digitAdvance.fill(0.5f);
    m.asciiAdvance.fill(0.5f);
    m.asciiAdvance[static_cast<std::size_t>(' ' - kFirstAscii)] = 0.25f;
    m.serifItalicAdvance = m.asciiAdvance;
    m.fallbackAdvance = 0.5f;
    m.digitHeight = 0.75f;
    return m;
}

} // namespace tss::core
