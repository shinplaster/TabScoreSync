// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <array>
#include <string_view>

namespace tss::core
{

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
    /** Advance used for every character outside printable ASCII. */
    float fallbackAdvance = 0.6f;
    /** Height of a figure above the baseline. */
    float digitHeight = 0.714f;

    /** Advance of one printable ASCII character; the fallback for anything else. */
    float advanceOf(char32_t codePoint) const noexcept;

    /** Width of a UTF-8 string (invalid sequences count as one fallback character each). */
    float textAdvance(std::string_view utf8) const noexcept;

    /** A copy with every value forced into a sane range (NaN, negative and absurd values are replaced). */
    FontMetrics sanitized() const noexcept;

    /** Fixed, font independent values (every glyph 0.5 em wide, digits 0.75 em high). */
    static FontMetrics nominal() noexcept;
};

} // namespace tss::core
