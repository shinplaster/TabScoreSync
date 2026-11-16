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
    if (const auto* glyph = std::get_if<core::Glyph>(&primitive))
        return {glyph->x - glyph->size, glyph->y - glyph->size * 1.5f, glyph->size * 3.0f, glyph->size * 3.0f};

    const auto& text = std::get<core::Text>(primitive);
    const float width = text.size * static_cast<float>(text.utf8.size() + 1);
    float left = text.x;
    if (text.align == core::TextAlign::Centre)
        left -= width * 0.5f;
    else if (text.align == core::TextAlign::Right)
        left -= width;
    return {left, text.y - text.size * 1.5f, width, text.size * 2.5f};
}

enum class FaceKind
{
    Bravura,
    Regular,
    Bold
};

/**
 * Fonts and shaped text for one render pass. A juce::Font is made once per (face, size), and every
 * distinct string is shaped once per font (a bar of a crafted score can hold tens of thousands of fret
 * numbers, but only a handful of different ones): drawing a cached text only moves its glyphs.
 */
class TextCache
{
public:
    explicit TextCache(const ScoreFonts& fontsToUse)
        : fonts(fontsToUse)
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
            const auto text = juce::String::fromUTF8(utf8.c_str(), static_cast<int>(utf8.size()));
            entry.shaped.addLineOfText(slot->font, text, 0.0f, 0.0f);
            const auto bounds = entry.shaped.getBoundingBox(0, -1, true);
            entry.width = bounds.getWidth();
            it = slot->texts.emplace(utf8, std::move(entry)).first;
        }
        return it->second;
    }

    const ScoreFonts& fonts;
    std::vector<std::unique_ptr<FontSlot>> slots;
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
    drawPrimitives(g, system);
    return out;
}

void ScoreRenderer::drawPrimitives(juce::Graphics& g, const core::SystemLayout& system) const
{
    // Only what can reach the visible area (the clip of the image): a crafted score can put hundreds
    // of thousands of primitives far outside of it.
    const auto visible = g.getClipBounds().toFloat();

    TextCache texts(fonts);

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
        else if (const auto* glyph = std::get_if<core::Glyph>(&primitive))
        {
            use(colours.ink);
            const auto text = juce::String::charToString(static_cast<juce::juce_wchar>(glyph->codepoint));
            texts.draw(g, FaceKind::Bravura, glyph->size, std::string(text.toRawUTF8()), glyph->x, glyph->y,
                       core::TextAlign::Left);
        }
        else if (const auto* text = std::get_if<core::Text>(&primitive))
        {
            use(text->role == core::TextRole::BarNumber ? colours.barNumber : colours.ink);
            texts.draw(g, text->role == core::TextRole::TuningName ? FaceKind::Bold : FaceKind::Regular, text->size,
                       text->utf8, text->x, text->y, text->align);
        }
    }
}

} // namespace tss::ui
