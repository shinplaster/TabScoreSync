// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/LabelCharset.h"

#include <cstddef>

namespace tss::core
{

namespace
{

struct CodePointRange
{
    char32_t first;
    char32_t last;
};

struct AdvanceRange
{
    char32_t first;
    char32_t last;
    int milliEm;
};

/** Generated: the code points of Noto Sans Regular and Bold (see tools/labelcharset/generate.mjs). */
constexpr CodePointRange kEmbeddedRanges[] = {
#include "core/layout/LabelCharsetTable.inc"
};

/** Generated: the advance of each of them in Noto Sans Regular, in thousandths of an em. */
constexpr AdvanceRange kAdvanceRanges[] = {
#include "core/layout/LabelAdvanceTable.inc"
};

/** Generated: the combining marks (general category M, and U+3099-309A) among the characters that can be allowed. */
constexpr CodePointRange kCombiningRanges[] = {
#include "core/layout/LabelCombiningTable.inc"
};

/** Allowed although no embedded face has them: a system fallback font draws them (see isAllowedLabelCodePoint). */
constexpr CodePointRange kFallbackRanges[] = {
    {0x2460, 0x24FF}, {0x2669, 0x266F}, {0x3000, 0x303F}, {0x3040, 0x309F}, {0x30A0, 0x30FF}, {0x31F0, 0x31FF},
    {0x3400, 0x4DBF}, {0x4E00, 0x9FFF}, {0xF900, 0xFAFF}, {0xAC00, 0xD7A3}, {0xFF00, 0xFFEF},
};

/** Index of the range that holds `cp` in a sorted table, or -1. */
template<typename Range, std::size_t N> long findRange(const Range (&table)[N], char32_t cp) noexcept
{
    std::size_t lo = 0;
    std::size_t hi = N;
    while (lo < hi)
    {
        const std::size_t mid = (lo + hi) / 2;
        if (cp > table[mid].last)
            lo = mid + 1;
        else
            hi = mid;
    }
    return (lo < N && cp >= table[lo].first) ? static_cast<long>(lo) : -1;
}

} // namespace

bool isAllowedLabelCodePoint(char32_t cp) noexcept
{
    // Never, whatever the fonts have.
    if (cp == 0x200D || (cp >= 0xFE00 && cp <= 0xFE0F) || (cp >= 0x20D0 && cp <= 0x20FF) || cp == 0xFFFC ||
        cp == 0xFFFD)
        return false;
    if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
        return false;

    if (findRange(kEmbeddedRanges, cp) >= 0)
        return true;
    for (const CodePointRange& range : kFallbackRanges)
        if (cp >= range.first && cp <= range.last)
            return true;
    return false;
}

bool isBlockedLabelCodePoint(char32_t cp) noexcept
{
    return !isAllowedLabelCodePoint(cp);
}

float labelAdvanceOf(char32_t cp) noexcept
{
    if (!isAllowedLabelCodePoint(cp))
        return -1.0f;
    const long found = findRange(kAdvanceRanges, cp);
    if (found >= 0)
        return static_cast<float>(kAdvanceRanges[found].milliEm) / 1000.0f;
    return 1.0f; // an allowed range that the embedded font lacks
}

bool isCombiningMarkCodePoint(char32_t cp) noexcept
{
    return findRange(kCombiningRanges, cp) >= 0;
}

} // namespace tss::core
