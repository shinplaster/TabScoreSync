// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "ui/ScoreFonts.h"

#include <TabScoreSyncFonts.h>

namespace tss::ui
{

namespace
{

/** Font size at which the glyphs are measured: large enough that hinting and rounding do not matter. */
constexpr float kMeasureSize = 200.0f;

juce::Typeface::Ptr load(const char* data, int size)
{
    return juce::Typeface::createSystemTypefaceFor(data, static_cast<size_t>(size));
}

} // namespace

ScoreFonts::ScoreFonts()
    : bravuraFace(load(tss_fonts::Bravura_otf, tss_fonts::Bravura_otfSize))
    , regularFace(load(tss_fonts::NotoSansRegular_ttf, tss_fonts::NotoSansRegular_ttfSize))
    , boldFace(load(tss_fonts::NotoSansBold_ttf, tss_fonts::NotoSansBold_ttfSize))
    , serifItalicFace(load(tss_fonts::NotoSerifItalic_ttf, tss_fonts::NotoSerifItalic_ttfSize))
{
    const auto font = regular(kMeasureSize);

    // Advances of the printable ASCII characters, in em units.
    float letterSum = 0.0f;
    int letterCount = 0;
    for (int c = core::FontMetrics::kFirstAscii; c <= core::FontMetrics::kLastAscii; ++c)
    {
        const float advance =
            juce::GlyphArrangement::getStringWidth(font, juce::String::charToString(static_cast<juce::juce_wchar>(c))) /
            kMeasureSize;
        fontMetrics.asciiAdvance[static_cast<size_t>(c - core::FontMetrics::kFirstAscii)] = advance;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))
        {
            letterSum += advance;
            ++letterCount;
        }
        if (c >= '0' && c <= '9')
            fontMetrics.digitAdvance[static_cast<size_t>(c - '0')] = advance;
    }
    fontMetrics.fallbackAdvance = letterCount > 0 ? letterSum / static_cast<float>(letterCount) : 0.6f;

    // The serif italic face of the jump instructions: printable ASCII only.
    const auto serif = serifItalic(kMeasureSize);
    for (int c = core::FontMetrics::kFirstAscii; c <= core::FontMetrics::kLastAscii; ++c)
        fontMetrics.serifItalicAdvance[static_cast<size_t>(c - core::FontMetrics::kFirstAscii)] =
            juce::GlyphArrangement::getStringWidth(serif, juce::String::charToString(static_cast<juce::juce_wchar>(c))) /
            kMeasureSize;

    // Height of a figure: the ink of a '1' (flat top and bottom, no overshoot).
    juce::GlyphArrangement arrangement;
    arrangement.addLineOfText(font, "1", 0.0f, 0.0f);
    juce::Path path;
    arrangement.createPath(path);
    const float height = path.getBounds().getHeight() / kMeasureSize;
    if (height > 0.2f && height < 1.5f)
        fontMetrics.digitHeight = height;
    else
        fontMetrics.digitHeight = 0.714f; // Noto Sans

    fontMetrics = fontMetrics.sanitized();
}

juce::Font ScoreFonts::make(const juce::Typeface::Ptr& typeface, float emSize)
{
    auto options = typeface != nullptr ? juce::FontOptions(typeface) : juce::FontOptions();
    return juce::Font(options.withPointHeight(juce::jmax(0.5f, emSize)));
}

bool ScoreFonts::regularHasGlyph(juce::juce_wchar character) const
{
    return regularFace != nullptr && regularFace->getNominalGlyphForCodepoint(character).has_value();
}

bool ScoreFonts::boldHasGlyph(juce::juce_wchar character) const
{
    return boldFace != nullptr && boldFace->getNominalGlyphForCodepoint(character).has_value();
}

juce::Font ScoreFonts::bravura(float emSize) const
{
    return make(bravuraFace, emSize);
}

juce::Font ScoreFonts::regular(float emSize) const
{
    return make(regularFace, emSize);
}

juce::Font ScoreFonts::serifItalic(float emSize) const
{
    return make(serifItalicFace != nullptr ? serifItalicFace : regularFace, emSize);
}

juce::Font ScoreFonts::bold(float emSize) const
{
    return make(boldFace, emSize);
}

} // namespace tss::ui
