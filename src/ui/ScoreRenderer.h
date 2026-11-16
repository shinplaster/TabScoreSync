// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/layout/LayoutResult.h"
#include "ui/ScoreFonts.h"

#include <cstddef>

#include <juce_graphics/juce_graphics.h>

namespace tss::ui
{

/** Colours of the score page. */
struct ScorePalette
{
    juce::Colour paper{0xfffbfaf4};
    juce::Colour ink{0xff1c1c20};
    juce::Colour barNumber{0xff7a7a82};
    /** Cursor line and bar highlight. */
    juce::Colour cursor{0xffe8590c};
    juce::Colour highlight{0x30e8590c};
};

/**
 * Turns the primitives of a LayoutResult into pixels. This is the only place besides the overlay of
 * ScoreView that uses juce::Graphics for the score.
 *
 * A system is drawn into its own image at PHYSICAL pixel resolution: `scale` is the number of device
 * pixels per layout unit (the display scale of the screen), so text and lines stay sharp on HiDPI
 * displays (FR-VIEW-6). The caller draws the image into a rectangle of imageWidth / scale by
 * imageHeight / scale logical units at y = firstRow / scale.
 *
 * Message thread only (it uses the fonts of ScoreFonts).
 */
class ScoreRenderer
{
public:
    explicit ScoreRenderer(const ScoreFonts& fontsToUse, ScorePalette paletteToUse = {});

    struct SystemImage
    {
        juce::Image image;
        /** Device pixel row of the top of the image on the page (page y * scale, rounded down). */
        int firstRow = 0;
        /** Device pixels per layout unit the image was drawn with. */
        float scale = 1.0f;
    };

    /** Draws system `index` of `layout`; an invalid index or an empty system gives an empty image. */
    SystemImage renderSystem(const core::LayoutResult& layout, std::size_t index, float scale) const;

    /** Draws primitives into a context whose origin is the page origin (used by renderSystem and tools). */
    void drawPrimitives(juce::Graphics& g, const core::SystemLayout& system, float physicalScale = 1.0f) const;

    /** The embedded fonts (the placeholder, the status bar and the diagnostics draw their text with them too). */
    const ScoreFonts& getFonts() const noexcept
    {
        return fonts;
    }

    const ScorePalette& palette() const noexcept
    {
        return colours;
    }

private:
    const ScoreFonts& fonts;
    ScorePalette colours;
};

} // namespace tss::ui
