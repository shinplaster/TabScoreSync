// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <array>
#include <cstdint>

namespace tss::core::smufl
{

/**
 * Constants for the few SMuFL glyphs of the Bravura font that the layout uses.
 *
 * The values are copied from Bravura.json (bravura-1.482, see resources/fonts/README.md). All sizes
 * are in STAFF SPACES: a glyph drawn at font size S (the em size) has one staff space = S / 4. The
 * bounding box is given relative to the glyph origin (left end of the baseline), y pointing UP as in
 * the SMuFL metadata. The layout converts between this and its y-down coordinates.
 */
struct GlyphBox
{
    float swX; // bounding box, south-west corner
    float swY;
    float neX; // bounding box, north-east corner
    float neY;
    float advance; // advance width

    constexpr float width() const noexcept
    {
        return neX - swX;
    }
    constexpr float height() const noexcept
    {
        return neY - swY;
    }
    /** Vertical centre of the bounding box (y up). */
    constexpr float centreY() const noexcept
    {
        return (swY + neY) * 0.5f;
    }
    /** Horizontal centre of the bounding box. */
    constexpr float centreX() const noexcept
    {
        return (swX + neX) * 0.5f;
    }
};

// ---- Code points (SMuFL / Bravura private use area) ----
inline constexpr std::uint32_t kTab6StringClef = 0xE06D;
inline constexpr std::uint32_t kTab4StringClef = 0xE06E;
inline constexpr std::uint32_t kTimeSig0 = 0xE080; // digits 0..9 are consecutive
inline constexpr std::uint32_t kRepeatDot = 0xE044;
inline constexpr std::uint32_t kRestWhole = 0xE4E3;
inline constexpr std::uint32_t kRestHalf = 0xE4E4;
inline constexpr std::uint32_t kRestQuarter = 0xE4E5;
inline constexpr std::uint32_t kRest8th = 0xE4E6;
inline constexpr std::uint32_t kRest16th = 0xE4E7;
inline constexpr std::uint32_t kRest32nd = 0xE4E8;
inline constexpr std::uint32_t kRest64th = 0xE4E9;
inline constexpr std::uint32_t kRest128th = 0xE4EA;

// ---- Glyph boxes ----
inline constexpr GlyphBox kTab6StringClefBox{-0.012f, -2.992f, 1.632f, 3.056f, 1.636f};
inline constexpr GlyphBox kTab4StringClefBox{-0.012f, -2.032f, 1.088f, 2.016f, 1.084f};
inline constexpr GlyphBox kRepeatDotBox{0.0f, -0.2f, 0.4f, 0.2f, 0.4f};

/** Time signature digits 0..9. */
inline constexpr std::array<GlyphBox, 10> kTimeSigBoxes{{
    {0.08f, -1.0f, 1.8f, 1.004f, 1.88f},      // 0
    {0.08f, -1.0f, 1.256f, 1.004f, 1.336f},   // 1
    {0.08f, -1.028f, 1.704f, 1.016f, 1.784f}, // 2
    {0.08f, -1.004f, 1.604f, 0.996f, 1.684f}, // 3
    {0.08f, -1.0f, 1.8f, 1.004f, 1.88f},      // 4
    {0.08f, -1.004f, 1.532f, 0.984f, 1.612f}, // 5
    {0.08f, -0.996f, 1.656f, 1.004f, 1.736f}, // 6
    {0.08f, -1.0f, 1.684f, 0.996f, 1.764f},   // 7
    {0.08f, -1.036f, 1.664f, 1.036f, 1.744f}, // 8
    {0.08f, -0.996f, 1.656f, 1.004f, 1.736f}, // 9
}};

/** Rest glyphs by length: index 0 = whole, 1 = half, 2 = quarter, 3 = 8th ... 7 = 128th. */
inline constexpr int kRestKindCount = 8;
inline constexpr std::array<std::uint32_t, kRestKindCount> kRestCodepoints{
    kRestWhole, kRestHalf, kRestQuarter, kRest8th, kRest16th, kRest32nd, kRest64th, kRest128th};
inline constexpr std::array<GlyphBox, kRestKindCount> kRestBoxes{{
    {0.0f, -0.54f, 1.128f, 0.036f, 1.132f},  // whole
    {0.0f, -0.008f, 1.128f, 0.568f, 1.132f}, // half
    {0.004f, -1.5f, 1.08f, 1.492f, 1.08f},   // quarter
    {0.0f, -1.004f, 0.988f, 0.696f, 1.0f},   // 8th
    {0.0f, -2.0f, 1.28f, 0.716f, 1.28f},     // 16th
    {0.0f, -2.0f, 1.452f, 1.704f, 1.452f},   // 32nd
    {0.0f, -3.012f, 1.692f, 1.72f, 1.696f},  // 64th
    {0.0f, -3.0f, 1.94f, 2.756f, 1.94f},     // 128th
}};

// ---- Engraving defaults (staff spaces) ----
inline constexpr float kStaffLineThickness = 0.13f;
inline constexpr float kThinBarlineThickness = 0.16f;
inline constexpr float kThickBarlineThickness = 0.5f;
inline constexpr float kThinThickBarlineSeparation = 0.4f;
inline constexpr float kBarlineSeparation = 0.4f;
inline constexpr float kRepeatBarlineDotSeparation = 0.16f;

} // namespace tss::core::smufl
