// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <array>
#include <string_view>

namespace tss::core
{

/**
 * True for the code points that are drawn one em wide in any font (East Asian Wide and Fullwidth: Hangul
 * Jamo, CJK, Hangul syllables, compatibility ideographs, CJK compatibility and fullwidth forms, and the
 * supplementary ideographic planes). The layout measures them as 1.0 em without asking the font, so the
 * result does not depend on the installed fallback fonts.
 */
constexpr bool isWideCodePoint(char32_t cp) noexcept
{
    // The combining voiced sound marks U+3099-309A sit in the middle of the kana block but have no width of their own.
    if (cp == 0x3099 || cp == 0x309A)
        return false;
    return (cp >= 0x1100 && cp <= 0x115F) || (cp >= 0x2E80 && cp <= 0xA4CF) || (cp >= 0xAC00 && cp <= 0xD7A3) ||
           (cp >= 0xF900 && cp <= 0xFAFF) || (cp >= 0xFE30 && cp <= 0xFE6F) || (cp >= 0xFF00 && cp <= 0xFF60) ||
           (cp >= 0xFFE0 && cp <= 0xFFE6) || (cp >= 0x20000 && cp <= 0x3FFFD);
}

/**
 * Text metrics of the font used for fret numbers and short labels, measured by the UI (core cannot
 * depend on juce_graphics) and injected into the layout. All values are in EM units: a multiple of the
 * font size, so a string of `n` em wide drawn at font size `s` is `n * s` wide.
 *
 * Tests pass fixed values (see nominal()), which makes the layout independent of installed fonts.
 */
struct FontMetrics
{
    static constexpr int kFirstAscii = 32;
    static constexpr int kLastAscii = 126;
    static constexpr int kAsciiCount = kLastAscii - kFirstAscii + 1;

    /** Advance widths of '0'..'9' (tabular figures: usually all equal). */
    std::array<float, 10> digitAdvance{};
    /** Advance widths of the printable ASCII characters 32..126. */
    std::array<float, kAsciiCount> asciiAdvance{};
    /**
     * Advance widths of the printable ASCII characters 32..126 in the serif italic face (the texts of the jump instructions,
     * Phase 7a; they are plain ASCII). Anything else is measured with the regular face.
     */
    std::array<float, kAsciiCount> serifItalicAdvance{};
    /** Advance used for every character outside printable ASCII that is not wide (see isWideCodePoint: 1.0 em). */
    float fallbackAdvance = 0.6f;
    /** Height of a figure above the baseline. */
    float digitHeight = 0.714f;

    /** Advance of one printable ASCII character; the fallback for anything else. */
    float advanceOf(char32_t codePoint) const noexcept;

    /** Width of a UTF-8 string (invalid sequences count as one fallback character each). */
    float textAdvance(std::string_view utf8) const noexcept;
    /** The same in the serif italic face (printable ASCII; anything else as textAdvance measures it). */
    float serifItalicTextAdvance(std::string_view utf8) const noexcept;

    /** A copy with every value forced into a sane range (NaN, negative and absurd values are replaced). */
    FontMetrics sanitized() const noexcept;

    /** Fixed, font independent values (every glyph 0.5 em wide, digits 0.75 em high). */
    static FontMetrics nominal() noexcept;
};

} // namespace tss::core
