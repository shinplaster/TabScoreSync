// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// The allowlist of characters of score text and their advance widths must agree with the embedded fonts: a
// character the fonts lack costs a system fallback lookup when it is drawn, and a wrong width makes boxes and
// texts overflow. This test reads the cmap and hmtx tables of the font files and compares every code point.

#include "core/layout/FontMetrics.h"
#include "core/layout/LabelCharset.h"
#include "core/layout/NotationText.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

using namespace tss::core;

namespace
{

using Bytes = std::vector<std::uint8_t>;

Bytes readFile(const std::string& name)
{
    std::ifstream in(std::string(TSS_FONTS_DIR) + "/" + name, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::uint32_t u16(const Bytes& b, std::size_t at)
{
    return at + 2 <= b.size() ? static_cast<std::uint32_t>((b[at] << 8) | b[at + 1]) : 0u;
}

std::uint32_t u32(const Bytes& b, std::size_t at)
{
    return (u16(b, at) << 16) | u16(b, at + 2);
}

std::size_t tableOffset(const Bytes& font, const std::string& tag)
{
    const auto tables = u16(font, 4);
    for (std::uint32_t i = 0; i < tables; ++i)
    {
        const std::size_t record = 12 + 16 * i;
        if (font.size() >= record + 16 &&
            std::string(font.begin() + static_cast<long>(record), font.begin() + static_cast<long>(record) + 4) == tag)
            return u32(font, record + 8);
    }
    return 0;
}

/** Code point -> glyph id (unicode cmap subtables of format 4 and 12). */
std::map<std::uint32_t, std::uint32_t> cmapOf(const Bytes& font)
{
    std::map<std::uint32_t, std::uint32_t> out;
    const std::size_t cmap = tableOffset(font, "cmap");
    if (cmap == 0)
        return out;
    const auto count = u16(font, cmap + 2);
    for (std::uint32_t i = 0; i < count; ++i)
    {
        const std::size_t record = cmap + 4 + 8 * i;
        const auto platform = u16(font, record);
        const auto encoding = u16(font, record + 2);
        const std::size_t sub = cmap + u32(font, record + 4);
        const auto format = u16(font, sub);
        if (!(platform == 0 || (platform == 3 && (encoding == 1 || encoding == 10))))
            continue;
        if (format == 4)
        {
            const auto segX2 = u16(font, sub + 6);
            const std::size_t endCodes = sub + 14;
            const std::size_t startCodes = endCodes + segX2 + 2;
            const std::size_t deltas = startCodes + segX2;
            const std::size_t rangeOffsets = deltas + segX2;
            for (std::uint32_t s = 0; s < segX2 / 2; ++s)
            {
                const auto end = u16(font, endCodes + 2 * s);
                const auto start = u16(font, startCodes + 2 * s);
                const auto delta = u16(font, deltas + 2 * s);
                const auto offset = u16(font, rangeOffsets + 2 * s);
                for (std::uint32_t c = start; c <= end && c != 0xFFFF; ++c)
                {
                    std::uint32_t glyph = 0;
                    if (offset == 0)
                        glyph = (c + delta) & 0xFFFF;
                    else
                    {
                        const auto g = u16(font, rangeOffsets + 2 * s + offset + 2 * (c - start));
                        glyph = g == 0 ? 0 : (g + delta) & 0xFFFF;
                    }
                    if (glyph != 0)
                        out[c] = glyph;
                }
            }
        }
        else if (format == 12)
        {
            const auto groups = u32(font, sub + 12);
            for (std::uint32_t g = 0; g < groups; ++g)
            {
                const auto start = u32(font, sub + 16 + 12 * g);
                const auto end = u32(font, sub + 20 + 12 * g);
                const auto glyph = u32(font, sub + 24 + 12 * g);
                if (glyph == 0)
                    continue;
                for (std::uint32_t c = start; c <= end && c <= 0x10FFFF; ++c)
                    out[c] = glyph + (c - start);
            }
        }
    }
    return out;
}

/** Advance of a glyph in thousandths of an em, rounded like tools/labelcharset/generate.mjs. */
int advanceMilliEm(const Bytes& font, std::uint32_t glyph)
{
    const auto unitsPerEm = u16(font, tableOffset(font, "head") + 18);
    const auto metrics = u16(font, tableOffset(font, "hhea") + 34);
    const std::size_t hmtx = tableOffset(font, "hmtx");
    const std::uint32_t index = glyph < metrics ? glyph : metrics - 1;
    return static_cast<int>(std::lround(static_cast<double>(u16(font, hmtx + 4 * index)) * 1000.0 / unitsPerEm));
}

bool inExtraRanges(std::uint32_t cp)
{
    struct Range
    {
        std::uint32_t first;
        std::uint32_t last;
    };
    for (const Range& r : {Range{0x2460, 0x24FF}, Range{0x2669, 0x266F}, Range{0x3000, 0x303F}, Range{0x3040, 0x309F},
                           Range{0x30A0, 0x30FF}, Range{0x31F0, 0x31FF}, Range{0x3400, 0x4DBF}, Range{0x4E00, 0x9FFF},
                           Range{0xF900, 0xFAFF}, Range{0xAC00, 0xD7A3}, Range{0xFF00, 0xFFEF}})
        if (cp >= r.first && cp <= r.last)
            return true;
    return false;
}

bool alwaysDenied(std::uint32_t cp)
{
    return cp == 0x200D || (cp >= 0xFE00 && cp <= 0xFE0F) || (cp >= 0x20D0 && cp <= 0x20FF) || cp == 0xFFFC || cp == 0xFFFD;
}

} // namespace

TEST_CASE("LabelCharset: the allowlist is the cmap of the embedded fonts plus the fixed ranges", "[layout][charset]")
{
    const auto regular = cmapOf(readFile("NotoSans-Regular.ttf"));
    const auto bold = cmapOf(readFile("NotoSans-Bold.ttf"));
    REQUIRE(regular.size() > 2000);
    REQUIRE(bold.size() > 2000);

    std::size_t mismatches = 0;
    std::uint32_t firstMismatch = 0;
    for (std::uint32_t cp = 0x20; cp <= 0x10FFFF; ++cp)
    {
        if (cp >= 0xD800 && cp <= 0xDFFF)
        {
            CHECK_FALSE(isAllowedLabelCodePoint(cp)); // surrogates are never characters
            continue;
        }
        bool expected = (regular.count(cp) != 0 && bold.count(cp) != 0 && !(cp >= 0x7F && cp <= 0x9F)) || inExtraRanges(cp);
        if (alwaysDenied(cp))
            expected = false;
        if (isAllowedLabelCodePoint(static_cast<char32_t>(cp)) != expected)
        {
            if (mismatches == 0)
                firstMismatch = cp;
            ++mismatches;
        }
    }
    INFO("first mismatch: U+" << firstMismatch << " (regenerate the tables with tools/labelcharset/generate.mjs)");
    CHECK(mismatches == 0);
}

TEST_CASE("LabelCharset: the advance widths are those of the Regular face, and 1 em for the ranges it lacks", "[layout][charset]")
{
    const auto bytes = readFile("NotoSans-Regular.ttf");
    const auto regular = cmapOf(bytes);
    const auto bold = cmapOf(readFile("NotoSans-Bold.ttf"));

    std::size_t mismatches = 0;
    std::uint32_t firstMismatch = 0;
    for (const auto& [cp, glyph] : regular)
    {
        if (bold.count(cp) == 0 || cp < 0x20 || (cp >= 0x7F && cp <= 0x9F) || alwaysDenied(cp) || cp > 0x10FFFF)
            continue;
        const float expected = static_cast<float>(advanceMilliEm(bytes, glyph)) / 1000.0f;
        if (labelAdvanceOf(static_cast<char32_t>(cp)) != expected)
        {
            if (mismatches == 0)
                firstMismatch = cp;
            ++mismatches;
        }
    }
    INFO("first mismatch: U+" << firstMismatch << " (regenerate the tables with tools/labelcharset/generate.mjs)");
    CHECK(mismatches == 0);

    // Characters of the allowed ranges that the font lacks are one em; characters that are not allowed have none.
    CHECK(labelAdvanceOf(char32_t{0x2460}) == 1.0f);
    CHECK(labelAdvanceOf(char32_t{0x24B6}) == 1.0f);
    CHECK(labelAdvanceOf(char32_t{0x266D}) == 1.0f);
    CHECK(labelAdvanceOf(char32_t{0x3042}) == 1.0f);
    CHECK(labelAdvanceOf(char32_t{0xFF71}) == 1.0f); // half width katakana: an over-estimate, never too narrow
    CHECK(labelAdvanceOf(char32_t{0x1F600}) < 0.0f);
    CHECK(labelAdvanceOf(char32_t{0x200D}) < 0.0f);
    // A wide character of the font itself: the long dash U+2E3B is three em.
    CHECK(labelAdvanceOf(char32_t{0x2E3B}) == Catch::Approx(2.0f).margin(1.2f));
    CHECK(labelAdvanceOf(char32_t{0x2E3B}) > 1.5f);
}

TEST_CASE("LabelCharset: FontMetrics uses the real advances for the characters the font has", "[layout][charset]")
{
    FontMetrics metrics = FontMetrics::nominal();
    metrics.fallbackAdvance = 0.6f;
    // A circled number is one em, not the 0.6 of the fallback, and the two-em dash is not 0.6 either.
    CHECK(metrics.advanceOf(char32_t{0x2460}) == 1.0f);
    CHECK(metrics.advanceOf(char32_t{0x2E3B}) > 1.5f);
    // A character that is not allowed has nothing better than the fallback.
    CHECK(metrics.advanceOf(char32_t{0x1F600}) == 0.6f);
    CHECK(metrics.advanceOf(char32_t{0x0378}) == 0.6f);
}

TEST_CASE("LabelCharset: characters the fonts lack are not allowed, even in a block that is mostly covered", "[layout][charset]")
{
    for (const char32_t lacking : {char32_t{0x0378}, char32_t{0x0379}, char32_t{0x0380}, char32_t{0x0383}, char32_t{0x038B},
                                   char32_t{0x038D}, char32_t{0x03A2}, char32_t{0x2065}, char32_t{0x2072}, char32_t{0x2073},
                                   char32_t{0x208F}, char32_t{0x209D}, char32_t{0x209F}, char32_t{0x20C1}, char32_t{0x20CF}})
    {
        INFO(static_cast<unsigned>(lacking));
        CHECK_FALSE(isAllowedLabelCodePoint(lacking));
    }
    for (const char32_t covered : {char32_t{0x0377}, char32_t{0x037A}, char32_t{0x0384}, char32_t{0x038A}, char32_t{0x03A1},
                                   char32_t{0x03A3}, char32_t{0x2064}, char32_t{0x2066}, char32_t{0x20C0}, char32_t{0x2212}})
    {
        INFO(static_cast<unsigned>(covered));
        CHECK(isAllowedLabelCodePoint(covered));
    }
}

TEST_CASE("LabelCharset: the combining marks", "[layout][charset]")
{
    for (const char32_t mark : {char32_t{0x0300}, char32_t{0x036F}, char32_t{0x0483}, char32_t{0x1AB0}, char32_t{0x1DC0},
                                char32_t{0x2DE0}, char32_t{0x3099}, char32_t{0xFE20}, char32_t{0x0489}, char32_t{0xA66F},
                                char32_t{0xA670}, char32_t{0xA67D}, char32_t{0x302A}, char32_t{0x302F}})
        CHECK(isCombiningMarkCodePoint(mark));
    for (const char32_t other : {char32_t{'a'}, char32_t{0x00E9}, char32_t{0x0370}, char32_t{0x3042}, char32_t{0x4E00}})
        CHECK_FALSE(isCombiningMarkCodePoint(other));
}

TEST_CASE("LabelCharset: the stacking of the newly covered combining marks is limited", "[layout][charset]")
{
    const std::string marks[] = {"\xD2\x89", "\xEA\x99\xB0", "\xE3\x80\xAA"}; // U+0489, U+A670, U+302A
    for (const auto& mark : marks)
    {
        std::string stacked = "a";
        for (int i = 0; i < 40; ++i)
            stacked += mark;
        const auto out = tss::core::sanitizeLabel(stacked);
        int length = 0;
        for (const char c : out)
            length += (static_cast<unsigned char>(c) & 0xC0) == 0x80 ? 0 : 1;
        INFO(out);
        CHECK(length <= 3);
    }
}
