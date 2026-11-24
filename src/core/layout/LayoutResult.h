// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/layout/LayoutSettings.h"

#include <cstddef>
#include <cstdint>
#include <optional>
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
    /**
     * The glyph is drawn "repeat" times, the k-th copy at x + k * step. Used for the vibrato wiggle, which
     * repeats along a line: one primitive instead of dozens. 1 = a single glyph (step unused).
     */
    std::uint16_t repeat = 1;
    float step = 0.0f;
};

enum class TextRole : std::uint8_t
{
    FretNumber,    // regular weight
    BarNumber,     // regular weight, small
    TuningName,    // bold
    RepeatCount,   // bold ("3x": the count, then the x)
    GraceFret,     // small fret number of a grace note
    TechniqueLabel, // "P.M.", "H", "P", "A.H.", bend amounts (the regular face)
    FreeText,      // text of a beat
    SectionLetter, // bold, inside the section box
    SectionText,   // regular, inside the section box
    TempoValue,    // "= 120" (after a quarter note glyph)
    EndingLabel,   // "1.", "1., 2." of an alternate ending bracket
    Capo,          // "Capo 2" (regular weight), once at the start of the first system and in the pinned header of a row
    TechniqueItalic, // "rasg.", "sl." and "let ring" (the regular face, slanted; the advance widths are those of the regular face)
    TrackName,      // the name of a track at the start of a system (the regular face, horizontal)
    Direction,      // a jump instruction or "fine" at the end of a bar (the regular face; Phase 7a)
    TripletFeel     // "(", "=" and ")" of the mark of a triplet feel (the regular face; Phase 7a)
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

enum class PathSegmentKind : std::uint8_t
{
    MoveTo,  // (x1, y1)
    LineTo,  // (x1, y1)
    QuadTo,  // control (x1, y1), end (x2, y2)
    CubicTo, // controls (x1, y1) and (x2, y2), end (x3, y3)
    Close
};

struct PathSegment
{
    PathSegmentKind kind = PathSegmentKind::MoveTo;
    float x1 = 0.0f;
    float y1 = 0.0f;
    float x2 = 0.0f;
    float y2 = 0.0f;
    float x3 = 0.0f;
    float y3 = 0.0f;
};

/**
 * A path of straight and curved segments, stroked or filled. Used for the arcs of hammer-ons, pull-offs,
 * ties and legato slides, bend arrows, brackets, slide lines and dashed lines.
 *
 * Stroked (fill == false): the outline is drawn with "thickness" (butt caps), solid or dashed. Filled
 * (fill == true): the area inside the (implicitly closed) path is filled and "thickness" and the dash
 * are ignored.
 */
struct Path
{
    std::vector<PathSegment> segments;
    float thickness = 1.0f;
    bool fill = false;
    /** Dash pattern of a stroked path: "dashOn" drawn, "dashOff" skipped, repeated. dashOn <= 0 = solid. */
    float dashOn = 0.0f;
    float dashOff = 0.0f;
};

/**
 * The outline of an ellipse (the circle around the fret number of a half or longer note). `rect` is the
 * bounding box of the centre line of the stroke; the stroke of `thickness` extends half of it to each side
 * of that. Never filled: what is inside is not touched.
 */
struct Ellipse
{
    RectF rect;
    float thickness = 1.0f;
};

/** Drawing order is the order in the vector. */
using Primitive = std::variant<Line, Rect, Glyph, Text, Path, Ellipse>;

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
     * The bar from its left edge to its right edge (the right bar line). Vertically it spans the staff
     * plus the band right above it (bar numbers, bend and hammer-on/pull-off marks) and the rhythm band
     * below it (stems, beams, tuplets), which is the area to highlight. The rows further above (section,
     * tempo, alternate endings, free text, P.M., let ring, harmonics, vibrato) are NOT part of it. The
     * left edge is the bar line (or repeat start sign); the TAB clef and the tuning names of a system
     * start are NOT part of the first bar. Every bar of a system has the same top and bottom.
     */
    RectF rect;
    /** Length of the bar in quarter notes (always > 0). */
    double lengthPpq = 4.0;
    /** Sorted by offset, offsets strictly increasing, xs strictly increasing; never empty. */
    std::vector<BeatPosition> beats;
    /** x of the right bar line (= rect.right()). */
    float endX = 0.0f;
};

/** What a staff of a system shows. */
enum class StaffKind : std::uint8_t
{
    Tab,
    Standard,
    /** The five-line staff of a drum kit (Phase 6c): the percussion clef, the heads of the articulations of the kit. */
    Percussion
};

/** One staff of a system: its lines run from `top` (the highest line) to `bottom` (the lowest), in page units. */
struct StaffExtent
{
    StaffKind kind = StaffKind::Tab;
    float top = 0.0f;
    float bottom = 0.0f;
    /** The staff of the score that this one draws: `Track::staves[staffIndex]` of track `trackIndex` (see StaffSlot). */
    int trackIndex = 0;
    int staffIndex = 0;

    bool operator==(const StaffExtent& other) const noexcept = default;
};

/** The block of one track in a system: from the top of its rows above the staff to the bottom of its rows below it. */
struct TrackExtent
{
    int trackIndex = 0;
    float top = 0.0f;
    float bottom = 0.0f;

    bool operator==(const TrackExtent& other) const noexcept = default;
};

struct SystemLayout
{
    /**
     * The band of the page that belongs to this system (full page width): from the top of its topmost
     * row to the bottom of its rhythm band. Systems have DIFFERENT heights: only the rows this system
     * uses take room.
     *
     * In a Horizontal layout the entries are SEGMENTS of the one row: all have the same y and height, and
     * `bounds` is the x range of the segment (the segments are contiguous from x = 0 to LayoutResult::totalWidth).
     * A segment starts and ends at a bar line; the primitives that reach over its edge are in both segments.
     */
    RectF bounds;
    /**
     * y of the first (top) and last line of the staves of the system: the union of `staves`, what the cursor, the highlight
     * and the hit test use. In the tab it is the first (highest-pitched string) and last tab line.
     */
    float staffTop = 0.0f;
    float staffBottom = 0.0f;
    /** The staves of the system from top to bottom (one in the notation modes of Phase 4b; 4c puts two on top of each other). */
    std::vector<StaffExtent> staves;
    /**
     * The tracks of the system from top to bottom (the blocks do not overlap; the staves of a track are the entries of `staves`
     * with its `trackIndex`). One entry for a layout of one track, which spans the whole band of the system.
     */
    std::vector<TrackExtent> tracks;
    std::vector<BarLayout> bars;
    std::vector<Primitive> primitives;
    /**
     * The upper bound of the number of primitives that the engine reserved for this system when it broke
     * the bars into systems. primitives.size() never exceeds it (a test checks this).
     */
    std::size_t primitiveEstimate = 0;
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
    LayoutMode mode = LayoutMode::Page;
    /** Page: the width of the page (the available width). Horizontal: the width of the row (= totalWidth). */
    double pageWidth = 0.0;
    /** The width of the whole content: pageWidth for a page, the width of the row for a horizontal layout. */
    double totalWidth = 0.0;
    /**
     * x of the left edge of the first bar: the clef and the tuning names of the first system are to its left
     * (what stays visible at the left edge while a horizontal layout is scrolled, see the pinned header).
     */
    float headerWidth = 0.0f;
    /**
     * Horizontal layouts of a track with a five-line or tab staff: the strip that the pinned header draws at the left edge while
     * the row is scrolled (`bounds.x` = 0, `bounds.w` = pinnedHeaderWidth, the y range of the row). It holds the staff lines, the
     * start line, the clef of each staff (the clef of the first bar; no key signature and no time signature), the bracket of Both,
     * the tuning names and, when the track has a capo, "Capo N" above the top staff. One strip, whatever the scroll position.
     * Empty for a page.
     */
    std::optional<SystemLayout> pinnedHeader;
    /** The width of the pinned header strip (page units; 0 when there is no strip, i.e. for a page). */
    float pinnedHeaderWidth = 0.0f;
    /**
     * The tracks that were drawn, top to bottom (indices into ScoreModel::tracks). `trackIndex` is always the first one and
     * `stringCount` is the value of that track.
     */
    std::vector<int> shownTracks;
    int stringCount = 0;
    /** Height of the whole page. 0 unless status == Ok. */
    float totalHeight = 0.0f;
    /** True when a size limit cut the layout short; the systems then cover only a prefix of the score. */
    bool truncated = false;
    /**
     * True when a bar asked for more decorations (arcs, slide and bend marks, labels, text, dashed lines)
     * than the budget of a bar and the surplus was left out. Everything else of the bars is drawn, so this
     * is NOT "truncated": all bars are there.
     */
    bool decorationsDropped = false;
    /** Diagnostic (horizontal layouts): how many bars the linking of spanning items walked; linear in the bars. */
    std::size_t laneWalkSteps = 0;
    std::vector<SystemLayout> systems;

    bool ok() const noexcept
    {
        return status == LayoutStatus::Ok;
    }

    /** Height of the tallest system (0 without systems). */
    float tallestSystemHeight() const noexcept
    {
        float tallest = 0.0f;
        for (const auto& system : systems)
            if (system.bounds.h > tallest)
                tallest = system.bounds.h;
        return tallest;
    }
};

} // namespace tss::core
