// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <variant>
#include <vector>

namespace tss::core
{

/** Axis aligned rectangle; x/y is the top-left corner, y points DOWN. */
struct RectF
{
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;

    float right() const noexcept
    {
        return x + w;
    }
    float bottom() const noexcept
    {
        return y + h;
    }
    bool operator==(const RectF& other) const noexcept = default;
};

// ---------------------------------------------------------------------------------------------
// Drawing primitives. They do not depend on any rendering API: the UI turns them into juce::Graphics
// calls. All coordinates are PAGE coordinates (origin = top-left of the score area, y down) in
// layout units at the layout's zoom, i.e. logical pixels.
// ---------------------------------------------------------------------------------------------

/** A straight line of the given thickness (butt caps). */
struct Line
{
    float x1 = 0.0f;
    float y1 = 0.0f;
    float x2 = 0.0f;
    float y2 = 0.0f;
    float thickness = 1.0f;
};

enum class RectRole : std::uint8_t
{
    /** Filled with the ink colour. */
    Fill,
    /** Filled with the paper colour; hides the staff lines behind a fret number. */
    Knockout
};

struct Rect
{
    RectRole role = RectRole::Fill;
    RectF rect;
};

/**
 * A SMuFL glyph of the Bravura font. (x, y) is the glyph origin: the left end of the baseline.
 * `size` is the em size of the font (4 staff spaces of the glyph's own scale).
 */
struct Glyph
{
    std::uint32_t codepoint = 0;
    float x = 0.0f;
    float y = 0.0f;
    float size = 0.0f;
};

enum class TextRole : std::uint8_t
{
    FretNumber, // regular weight
    BarNumber,  // regular weight, small
    TuningName, // bold
    RepeatCount // regular weight ("x3")
};

enum class TextAlign : std::uint8_t
{
    Left,
    Centre,
    Right
};

/**
 * A single line of text. (x, y) is the anchor on the BASELINE: the left end, the centre or the right
 * end of the text depending on `align`. `size` is the em size of the font.
 */
struct Text
{
    std::string utf8;
    float x = 0.0f;
    float y = 0.0f;
    float size = 0.0f;
    TextRole role = TextRole::FretNumber;
    TextAlign align = TextAlign::Left;
};

/** Drawing order is the order in the vector. */
using Primitive = std::variant<Line, Rect, Glyph, Text>;

// ---------------------------------------------------------------------------------------------
// Structure
// ---------------------------------------------------------------------------------------------

/** One distinct onset inside a bar: where on the page the position `offsetPpqInBar` is drawn. */
struct BeatPosition
{
    /** Quarter notes since the start of the bar. The first beat of a bar is always at 0. */
    double offsetPpqInBar = 0.0;
    /** Page x of the centre of the notes at this onset. Strictly increasing within a bar. */
    float x = 0.0f;
};

struct BarLayout
{
    int masterBarIndex = 0;
    /**
     * The bar from its left edge to its right edge (the right bar line). Vertically it spans the
     * staff plus the room above (bar number) and below (rhythm stems of a later phase), which is the
     * area to highlight. The left edge is the bar line (or repeat start sign); the TAB clef and the
     * tuning names of a system start are NOT part of the first bar.
     */
    RectF rect;
    /** Length of the bar in quarter notes (always > 0). */
    double lengthPpq = 4.0;
    /** Sorted by offset, offsets strictly increasing, xs strictly increasing; never empty. */
    std::vector<BeatPosition> beats;
    /** x of the right bar line (= rect.right()). */
    float endX = 0.0f;
};

struct SystemLayout
{
    /** The band of the page that belongs to this system (full page width). */
    RectF bounds;
    /** y of the first (top, highest-pitched string) and last tab line. */
    float staffTop = 0.0f;
    float staffBottom = 0.0f;
    std::vector<BarLayout> bars;
    std::vector<Primitive> primitives;
};

enum class LayoutStatus : std::uint8_t
{
    Ok,
    /** The score has no bars (or no tracks). */
    EmptyScore,
    /** settings.trackIndex does not name a track. */
    InvalidTrack,
    /** A drum track or a track without a tuning: nothing is drawn (yet). */
    UnsupportedTrack
};

struct LayoutResult
{
    LayoutStatus status = LayoutStatus::Ok;
    /** The settings after clamping; what the result was actually computed for. */
    int trackIndex = 0;
    double zoom = 1.0;
    double pageWidth = 0.0;
    int stringCount = 0;
    /** Height of the whole page. 0 unless status == Ok. */
    float totalHeight = 0.0f;
    /** True when a size limit cut the layout short; the systems then cover only a prefix of the score. */
    bool truncated = false;
    std::vector<SystemLayout> systems;

    bool ok() const noexcept
    {
        return status == LayoutStatus::Ok;
    }
};

} // namespace tss::core
