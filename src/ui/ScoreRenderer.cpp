// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "ui/ScoreRenderer.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>

namespace tss::ui
{

namespace
{

constexpr float kMaxScale = 8.0f;
constexpr int kMaxImageDimension = 16384;

/** Bounds of an image in pixels: bigger ones are not drawn (a system image of a sane page is far below). */
constexpr std::int64_t kMaxImageBytes = 48LL * 1024 * 1024;

/** Where a primitive can put ink, generously (text width is estimated as size x characters). */
juce::Rectangle<float> inkBounds(const core::Primitive& primitive)
{
    if (const auto* line = std::get_if<core::Line>(&primitive))
    {
        const float half = line->thickness * 0.5f + 1.0f;
        return {std::min(line->x1, line->x2) - half, std::min(line->y1, line->y2) - half,
                std::abs(line->x2 - line->x1) + 2.0f * half, std::abs(line->y2 - line->y1) + 2.0f * half};
    }
    if (const auto* rect = std::get_if<core::Rect>(&primitive))
        return {rect->rect.x - 1.0f, rect->rect.y - 1.0f, rect->rect.w + 2.0f, rect->rect.h + 2.0f};
    if (const auto* ellipse = std::get_if<core::Ellipse>(&primitive))
    {
        const float pad = ellipse->thickness * 0.5f + 1.0f;
        return {ellipse->rect.x - pad, ellipse->rect.y - pad, ellipse->rect.w + 2.0f * pad, ellipse->rect.h + 2.0f * pad};
    }
    if (const auto* glyph = std::get_if<core::Glyph>(&primitive))
        return {glyph->x - glyph->size, glyph->y - glyph->size * 1.5f,
                glyph->size * 3.0f + glyph->step * static_cast<float>(glyph->repeat), glyph->size * 3.0f};
    if (const auto* path = std::get_if<core::Path>(&primitive))
    {
        // The control points enclose the curve: a conservative box.
        float minX = 1.0e30f;
        float minY = 1.0e30f;
        float maxX = -1.0e30f;
        float maxY = -1.0e30f;
        const auto grow = [&](float x, float y)
        {
            minX = std::min(minX, x);
            maxX = std::max(maxX, x);
            minY = std::min(minY, y);
            maxY = std::max(maxY, y);
        };
        for (const auto& s : path->segments)
        {
            if (s.kind == core::PathSegmentKind::Close)
                continue;
            grow(s.x1, s.y1);
            if (s.kind == core::PathSegmentKind::QuadTo || s.kind == core::PathSegmentKind::CubicTo)
                grow(s.x2, s.y2);
            if (s.kind == core::PathSegmentKind::CubicTo)
                grow(s.x3, s.y3);
        }
        if (minX > maxX)
            return {};
        const float pad = path->thickness * 0.5f + 1.0f;
        return {minX - pad, minY - pad, maxX - minX + 2.0f * pad, maxY - minY + 2.0f * pad};
    }

    const auto& text = std::get<core::Text>(primitive);
    const float width = text.size * static_cast<float>(text.utf8.size() + 1);
    float left = text.x;
    if (text.align == core::TextAlign::Centre)
        left -= width * 0.5f;
    else if (text.align == core::TextAlign::Right)
        left -= width;
    return {left, text.y - text.size * 1.5f, width, text.size * 2.5f};
}

/** The juce::Path of a primitive path. */
juce::Path toJucePath(const core::Path& path)
{
    juce::Path out;
    for (const auto& s : path.segments)
    {
        switch (s.kind)
        {
        case core::PathSegmentKind::MoveTo:
            out.startNewSubPath(s.x1, s.y1);
            break;
        case core::PathSegmentKind::LineTo:
            out.lineTo(s.x1, s.y1);
            break;
        case core::PathSegmentKind::QuadTo:
            out.quadraticTo(s.x1, s.y1, s.x2, s.y2);
            break;
        case core::PathSegmentKind::CubicTo:
            out.cubicTo(s.x1, s.y1, s.x2, s.y2, s.x3, s.y3);
            break;
        case core::PathSegmentKind::Close:
            out.closeSubPath();
            break;
        }
    }
    return out;
}

/** The most dashes of one dashed line that are made; a longer line is drawn solid (it is only a crafted score). */
constexpr float kMaxDashesPerLine = 4096.0f;

/**
 * Strokes a dashed path. A straight dashed line (palm mute, let ring) is clipped to the visible area before
 * it is dashed, keeping the phase of the dashes, so a line that is thousands of dashes long costs only the
 * dashes that can be seen. A path that still has more than kMaxDashesPerLine dashes is stroked solid.
 */
void strokeDashed(juce::Graphics& g, const core::Path& path, const juce::Rectangle<float>& visible)
{
    const float period = path.dashOn + path.dashOff;
    const juce::PathStrokeType stroke(path.thickness, juce::PathStrokeType::mitered, juce::PathStrokeType::butt);
    juce::Path shape = toJucePath(path);

    if (path.segments.size() == 2 && path.segments[0].kind == core::PathSegmentKind::MoveTo &&
        path.segments[1].kind == core::PathSegmentKind::LineTo)
    {
        // Liang-Barsky: the part of the segment inside the visible area (grown by the line thickness).
        const juce::Point<float> a(path.segments[0].x1, path.segments[0].y1);
        const juce::Point<float> b(path.segments[1].x1, path.segments[1].y1);
        const auto area = visible.expanded(path.thickness + 1.0f);
        const juce::Point<float> d = b - a;
        float t0 = 0.0f;
        float t1 = 1.0f;
        const float p[4] = {-d.x, d.x, -d.y, d.y};
        const float q[4] = {a.x - area.getX(), area.getRight() - a.x, a.y - area.getY(), area.getBottom() - a.y};
        for (int i = 0; i < 4; ++i)
        {
            if (p[i] == 0.0f)
            {
                if (q[i] < 0.0f)
                    return; // parallel to the edge and outside
                continue;
            }
            const float r = q[i] / p[i];
            if (p[i] < 0.0f)
                t0 = std::max(t0, r);
            else
                t1 = std::min(t1, r);
        }
        if (t0 >= t1)
            return;

        const float length = d.getDistanceFromOrigin();
        if (!(length > 0.0f) || !(period > 0.0f))
            return;
        // Start at a whole number of dash periods from the start of the line: the dashes keep their places.
        const float startDistance = std::floor(t0 * length / period) * period;
        const float endDistance = t1 * length;
        shape.clear();
        shape.startNewSubPath(a + d * (startDistance / length));
        shape.lineTo(a + d * (endDistance / length));
        if ((endDistance - startDistance) / period > kMaxDashesPerLine)
        {
            g.strokePath(shape, stroke);
            return;
        }
    }
    else if (!(period > 0.0f) || shape.getLength() / period > kMaxDashesPerLine)
    {
        g.strokePath(shape, stroke);
        return;
    }

    const float dashes[2] = {path.dashOn, path.dashOff};
    juce::Path dashed;
    stroke.createDashedStroke(dashed, shape, dashes, 2);
    g.fillPath(dashed);
}

enum class FaceKind
{
    Bravura,
    Regular,
    Bold
};

/**
 * At most this many characters outside the embedded fonts in one text, and in all texts of one render pass.
 * A character that the embedded face lacks is drawn with a system fallback font: JUCE builds a new typeface
 * for every run of such characters (see the measurements in docs/design.md 7.6). The sanitized score texts
 * (core isAllowedLabelCodePoint) only contain CJK, enclosed numbers and the like beside the embedded
 * characters, but a bound is kept here as well, so that a text that bypassed the sanitizer cannot cost more.
 */
constexpr int kMaxForeignPerText = 128;
constexpr int kMaxForeignPerPass = 384;
/**
 * The cost of a system grows with the number of device pixels (the text is rasterised at the physical
 * resolution), so the budget of non-embedded characters shrinks with the pixel area: 384 at scale 1, 96 at
 * scale 2, 48 from scale 2.8 on (a line of Japanese text still fits).
 */
constexpr int kMinForeignPerPass = 48;

int foreignBudgetFor(float physicalScale) noexcept
{
    const float scale = std::isfinite(physicalScale) && physicalScale >= 1.0f ? physicalScale : 1.0f;
    return std::clamp(static_cast<int>(static_cast<float>(kMaxForeignPerPass) / (scale * scale)), kMinForeignPerPass,
                      kMaxForeignPerPass);
}

/**
 * Counts the characters of one face that it has no glyph for; the answer for every character is asked from
 * the typeface once (the lookup is in the font's cmap) and remembered.
 */
class CoverageCache
{
public:
    explicit CoverageCache(const ScoreFonts& fontsToUse)
        : fonts(fontsToUse)
    {
    }

    bool has(bool bold, juce::juce_wchar c)
    {
        if (c < 0x80)
            return true; // ASCII is in both faces: not worth a lookup
        auto& map = bold ? boldCoverage : regularCoverage;
        const auto it = map.find(c);
        if (it != map.end())
            return it->second;
        const bool covered = bold ? fonts.boldHasGlyph(c) : fonts.regularHasGlyph(c);
        map.emplace(c, covered);
        return covered;
    }

private:
    const ScoreFonts& fonts;
    std::unordered_map<juce::juce_wchar, bool> regularCoverage;
    std::unordered_map<juce::juce_wchar, bool> boldCoverage;
};

/**
 * The text as it is shaped: characters that need a fallback font are replaced by "?" once the budget of the
 * text or of the whole pass is used up, so a crafted score cannot make a render take longer than a bounded time.
 */
juce::String limitForeignCharacters(const juce::String& text, bool bold, CoverageCache& coverage, int& passBudget)
{
    bool anyForeign = false;
    for (auto c : text)
        if (!coverage.has(bold, c))
        {
            anyForeign = true;
            break;
        }
    if (!anyForeign)
        return text;

    juce::String out;
    int inText = 0;
    for (auto c : text)
    {
        if (coverage.has(bold, c))
        {
            out << c;
            continue;
        }
        if (inText < kMaxForeignPerText && passBudget > 0)
        {
            ++inText;
            --passBudget;
            out << c;
        }
        else
        {
            out << juce::String::charToString('?');
        }
    }
    return out;
}

/**
 * Fonts and shaped text for one render pass. A juce::Font is made once per (face, size), and every
 * distinct string is shaped once per font (a bar of a crafted score can hold tens of thousands of fret
 * numbers, but only a handful of different ones): drawing a cached text only moves its glyphs.
 */
class TextCache
{
public:
    TextCache(const ScoreFonts& fontsToUse, int foreignBudgetToUse)
        : fonts(fontsToUse)
        , coverage(fontsToUse)
        , foreignBudget(foreignBudgetToUse)
    {
    }

    void draw(juce::Graphics& g, FaceKind face, float size, const std::string& utf8, float x, float y,
              core::TextAlign align)
    {
        auto& entry = lookup(face, size, utf8);
        if (align == core::TextAlign::Centre)
            x -= entry.width * 0.5f;
        else if (align == core::TextAlign::Right)
            x -= entry.width;
        entry.shaped.draw(g, juce::AffineTransform::translation(x, y));
    }

private:
    struct Entry
    {
        juce::GlyphArrangement shaped; // laid out at the origin (left end of the baseline)
        float width = 0.0f;
    };

    struct FontSlot
    {
        FaceKind face;
        float size;
        juce::Font font;
        std::unordered_map<std::string, Entry> texts;
    };

    Entry& lookup(FaceKind face, float size, const std::string& utf8)
    {
        FontSlot* slot = nullptr;
        for (auto& candidate : slots)
            if (candidate->face == face && candidate->size == size)
            {
                slot = candidate.get();
                break;
            }
        if (slot == nullptr)
        {
            const auto font = face == FaceKind::Bravura  ? fonts.bravura(size)
                              : face == FaceKind::Bold   ? fonts.bold(size)
                                                         : fonts.regular(size);
            slots.push_back(std::make_unique<FontSlot>(FontSlot{face, size, font, {}}));
            slot = slots.back().get();
        }

        auto it = slot->texts.find(utf8);
        if (it == slot->texts.end())
        {
            Entry entry;
            auto text = juce::String::fromUTF8(utf8.c_str(), static_cast<int>(utf8.size()));
            if (face != FaceKind::Bravura) // the music font is addressed by code point and always complete
                text = limitForeignCharacters(text, face == FaceKind::Bold, coverage, foreignBudget);
            entry.shaped.addLineOfText(slot->font, text, 0.0f, 0.0f);
            const auto bounds = entry.shaped.getBoundingBox(0, -1, true);
            entry.width = bounds.getWidth();
            it = slot->texts.emplace(utf8, std::move(entry)).first;
        }
        return it->second;
    }

    const ScoreFonts& fonts;
    std::vector<std::unique_ptr<FontSlot>> slots;
    CoverageCache coverage;
    int foreignBudget;
};

} // namespace

ScoreRenderer::ScoreRenderer(const ScoreFonts& fontsToUse, ScorePalette paletteToUse)
    : fonts(fontsToUse)
    , colours(paletteToUse)
{
}

ScoreRenderer::SystemImage ScoreRenderer::renderSystem(const core::LayoutResult& layout, std::size_t index,
                                                        float scale) const
{
    SystemImage out;
    if (index >= layout.systems.size() || !std::isfinite(scale) || !(scale > 0.0f))
        return out;

    const auto& system = layout.systems[index];
    scale = std::min(scale, kMaxScale);

    // Wider or bigger than an image may be: render at a lower resolution instead of not at all (the
    // caller draws the image stretched to its logical size, so it stays correct, just softer).
    const double pageWidth = layout.pageWidth;
    const double pageHeight = static_cast<double>(system.bounds.h) + 2.0;
    if (!(pageWidth > 0.0) || !(pageHeight > 0.0))
        return out;
    scale = std::min(scale, static_cast<float>((kMaxImageDimension - 2) / pageWidth));
    scale = std::min(scale, static_cast<float>((kMaxImageDimension - 2) / pageHeight));
    const double bytesAtScale = pageWidth * pageHeight * 4.0 * scale * scale;
    if (bytesAtScale > static_cast<double>(kMaxImageBytes))
        scale *= static_cast<float>(std::sqrt(static_cast<double>(kMaxImageBytes) / bytesAtScale));
    // The time to draw a system grows with its pixels (the measurement is in the header): above the cap it is
    // drawn at a lower resolution, which the canvas stretches back to the logical size.
    const double pixelsAtScale = pageWidth * pageHeight * static_cast<double>(scale) * static_cast<double>(scale);
    if (pixelsAtScale > static_cast<double>(kMaxSystemImagePixels))
        scale *= static_cast<float>(std::sqrt(static_cast<double>(kMaxSystemImagePixels) / pixelsAtScale));
    if (!(scale > 0.01f))
        return out;

    const int firstRow = static_cast<int>(std::floor(system.bounds.y * scale));
    const int lastRow = static_cast<int>(std::ceil(system.bounds.bottom() * scale));
    const int width = static_cast<int>(std::ceil(static_cast<float>(pageWidth) * scale));
    const int height = lastRow - firstRow;
    if (width <= 0 || height <= 0 || width > kMaxImageDimension || height > kMaxImageDimension ||
        static_cast<std::int64_t>(width) * height * 4 > kMaxImageBytes)
        return out; // still too big after the reduction (rounding): nothing sane to draw

    out.image = juce::Image(juce::Image::RGB, width, height, false);
    out.firstRow = firstRow;
    out.scale = scale;

    juce::Graphics g(out.image);
    g.fillAll(colours.paper);
    // Page coordinates -> image pixels: shift up by the first row, then scale.
    g.addTransform(juce::AffineTransform::translation(0.0f, -static_cast<float>(firstRow) / scale).scaled(scale));
    drawPrimitives(g, system, scale);
    return out;
}

void ScoreRenderer::drawPrimitives(juce::Graphics& g, const core::SystemLayout& system, float physicalScale) const
{
    // Only what can reach the visible area (the clip of the image): a crafted score can put hundreds
    // of thousands of primitives far outside of it.
    const auto visible = g.getClipBounds().toFloat();

    TextCache texts(fonts, foreignBudgetFor(physicalScale));

    // Colour changes are not free either: set one only when it differs from the current one.
    juce::Colour current = colours.ink;
    g.setColour(current);
    const auto use = [&g, &current](juce::Colour colour)
    {
        if (colour != current)
        {
            g.setColour(colour);
            current = colour;
        }
    };

    for (const auto& primitive : system.primitives)
    {
        if (!visible.intersects(inkBounds(primitive)))
            continue;

        if (const auto* line = std::get_if<core::Line>(&primitive))
        {
            // Horizontal and vertical lines are filled rectangles: exact thickness, no end caps.
            const float half = line->thickness * 0.5f;
            use(colours.ink);
            if (line->y1 == line->y2)
                g.fillRect(juce::Rectangle<float>(std::min(line->x1, line->x2), line->y1 - half,
                                                  std::abs(line->x2 - line->x1), line->thickness));
            else if (line->x1 == line->x2)
                g.fillRect(juce::Rectangle<float>(line->x1 - half, std::min(line->y1, line->y2), line->thickness,
                                                  std::abs(line->y2 - line->y1)));
            else
                g.drawLine(line->x1, line->y1, line->x2, line->y2, line->thickness);
        }
        else if (const auto* rect = std::get_if<core::Rect>(&primitive))
        {
            use(rect->role == core::RectRole::Knockout ? colours.paper : colours.ink);
            g.fillRect(juce::Rectangle<float>(rect->rect.x, rect->rect.y, rect->rect.w, rect->rect.h));
        }
        else if (const auto* ellipse = std::get_if<core::Ellipse>(&primitive))
        {
            use(colours.ink);
            g.drawEllipse(ellipse->rect.x, ellipse->rect.y, ellipse->rect.w, ellipse->rect.h, ellipse->thickness);
        }
        else if (const auto* glyph = std::get_if<core::Glyph>(&primitive))
        {
            use(colours.ink);
            const auto text = juce::String::charToString(static_cast<juce::juce_wchar>(glyph->codepoint));
            const std::string utf8(text.toRawUTF8());
            if (glyph->repeat <= 1)
            {
                texts.draw(g, FaceKind::Bravura, glyph->size, utf8, glyph->x, glyph->y, core::TextAlign::Left);
            }
            else
            {
                // A repeated glyph (a wiggle): draw only the copies that can be seen.
                const float copyWidth = std::max(glyph->step, 0.01f);
                const int firstCopy = std::max(0, static_cast<int>(std::floor((visible.getX() - glyph->size * 2.0f - glyph->x) / copyWidth)));
                const int lastCopy = std::min(static_cast<int>(glyph->repeat) - 1,
                                              static_cast<int>(std::ceil((visible.getRight() - glyph->x) / copyWidth)));
                for (int copy = firstCopy; copy <= lastCopy; ++copy)
                    texts.draw(g, FaceKind::Bravura, glyph->size, utf8, glyph->x + glyph->step * static_cast<float>(copy),
                               glyph->y, core::TextAlign::Left);
            }
        }
        else if (const auto* path = std::get_if<core::Path>(&primitive))
        {
            use(colours.ink);
            const juce::Path shape = toJucePath(*path);
            if (path->fill)
            {
                g.fillPath(shape);
            }
            else if (path->dashOn > 0.0f && path->dashOff > 0.0f)
            {
                strokeDashed(g, *path, visible);
            }
            else
            {
                g.strokePath(shape, juce::PathStrokeType(path->thickness, juce::PathStrokeType::mitered,
                                                         juce::PathStrokeType::butt));
            }
        }
        else if (const auto* text = std::get_if<core::Text>(&primitive))
        {
            use(text->role == core::TextRole::BarNumber ? colours.barNumber : colours.ink);
            const bool bold = text->role == core::TextRole::TuningName || text->role == core::TextRole::SectionLetter;
            texts.draw(g, bold ? FaceKind::Bold : FaceKind::Regular, text->size, text->utf8, text->x, text->y,
                       text->align);
        }
    }
}

} // namespace tss::ui
