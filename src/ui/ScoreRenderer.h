// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/layout/LayoutResult.h"
#include "core/state/PluginState.h"
#include "ui/DisplayModel.h"
#include "ui/ScoreFonts.h"

#include <cstddef>

#include <juce_graphics/juce_graphics.h>

namespace tss::ui
{

/**
 * Colours of the score page: what the renderer draws into the system images, and what the canvas and the view draw over
 * them (the cursor, the repeat range, the text of an empty page). The default is the light paper; dark() is the dark
 * score (only the paper part of the window: the toolbar and the panels are dark either way).
 */
struct ScorePalette
{
    juce::Colour paper{0xfffbfaf4};
    juce::Colour ink{0xff1c1c20};
    juce::Colour barNumber{0xff7a7a82};
    /** Cursor line and bar highlight. */
    juce::Colour cursor{0xffe8590c};
    juce::Colour highlight{0x30e8590c};
    /** The repeat range: the band over its bars and the line along their top, while repeat is on and while it is off. */
    juce::Colour rangeFill{0x1f3d6fb5};
    juce::Colour rangeLine{0xff3d6fb5};
    juce::Colour rangeFillOff{0x103d6fb5};
    juce::Colour rangeLineOff{0x663d6fb5};
    /** The range markers: the body as it rests, under the pointer and while dragged. */
    juce::Colour marker{0xff3d6fb5};
    juce::Colour markerHover{0xff4d82cc};
    juce::Colour markerDrag{0xff2b5ca3};
    /** The guide line of a marker along the bar line: at rest (faint), under the pointer and while dragged. */
    juce::Colour guide{0x8c3d6fb5};
    juce::Colour guideHover{0xcc4d82cc};
    juce::Colour guideDrag{0xff2b5ca3};
    /** The halo stroked around a marker under the pointer and while dragged. */
    juce::Colour haloHover{0x574d82cc};
    juce::Colour haloDrag{0x853d6fb5};
    /** The text of an empty page (no score, loading, an error), by tone. */
    juce::Colour textGood{0xff1b7a43};
    juce::Colour textWarning{0xff9a5f00};
    juce::Colour textError{0xffb3261e};
    juce::Colour textNeutral{0xff4a4a55};

    /** The light paper (the default). */
    static ScorePalette light()
    {
        return {};
    }
    /** The dark score (colours checked by the designer for contrast on the dark paper, 2026-11-28). */
    static ScorePalette dark();
    static ScorePalette forPaper(core::PaperMode paper)
    {
        return paper == core::PaperMode::Dark ? dark() : light();
    }

    /** The text colour of an empty page for `tone`. */
    juce::Colour text(Tone tone) const noexcept;

    bool operator==(const ScorePalette& other) const = default;
};

/**
 * Turns the primitives of a LayoutResult into pixels. This is the only place besides the overlay of
 * ScoreView that uses juce::Graphics for the score.
 *
 * A system is drawn into its own image at PHYSICAL pixel resolution: `scale` is the number of device
 * pixels per layout unit (the display scale of the screen), so text and lines stay sharp on HiDPI
 * displays (FR-VIEW-6). The caller draws the image into a rectangle of imageWidth / scale by
 * imageHeight / scale logical units at (firstColumn / scale, firstRow / scale).
 *
 * Message thread only (it uses the fonts of ScoreFonts).
 */
class ScoreRenderer
{
public:
    /**
     * The most pixels (device pixels, width x height) the image of ONE system may have. A system cannot be
     * drawn in parts, so its drawing time is the time one paint of the page cannot be shorter than, and it
     * grows with the pixels (the display scale AND the zoom multiply them). Above the cap the system is drawn at a
     * lower scale and the canvas stretches the image back to its logical size (a little softer).
     *
     * Measured in Release on the development machine at a page width of 3840, with the synthetic pages of
     * tools/scorerender (synth:normal, dense32, combo32, combo1024): the time of one system is about 5.8 ms per
     * million pixels plus 2 ms (an ordinary page) to 8 ms (the worst bar: 12 strings, 1024 onsets, every
     * technique). The worst system without a cap took 75.8 ms (zoom 3, scale 2: 12 million pixels) and 61.9 ms
     * (zoom 1, scale 3); with the cap 40.7 ms and 45.5 ms. 6 million pixels is therefore at most about 45 ms.
     * It leaves ordinary use alone: a page 1920 wide at a scale of 2 and a zoom of 2 has about 2 million
     * pixels per system, a page 3840 wide at a scale of 3 and a zoom of 1 has 5 million.
     */
    static constexpr std::int64_t kMaxSystemImagePixels = 6'000'000;

    explicit ScoreRenderer(const ScoreFonts& fontsToUse, ScorePalette paletteToUse = {});

    struct SystemImage
    {
        juce::Image image;
        /** Device pixel row of the top of the image on the page (page y * scale, rounded down). */
        int firstRow = 0;
        /** Device pixel column of the left edge of the image on the page (page x * scale, rounded down). */
        int firstColumn = 0;
        /** Device pixels per layout unit the image was drawn with. */
        float scale = 1.0f;
    };

    /**
     * Draws system `index` of `layout`; an invalid index or an empty system gives an empty image. The image covers
     * the bounds of the system (a segment of a horizontal row: its x range). `maxWidth` > 0 draws only that much of
     * the left side (the pinned header).
     */
    SystemImage renderSystem(const core::LayoutResult& layout, std::size_t index, float scale,
                             float maxWidth = 0.0f) const;

    /** The same for one SystemLayout that is not in a LayoutResult::systems (a strip of the pinned header). */
    SystemImage renderStrip(const core::SystemLayout& system, float scale, float maxWidth = 0.0f) const;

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
    /**
     * Draws with other colours from now on. The images already drawn keep the old ones: the canvas compares the palette
     * with the one its cached images were drawn with and drops them (no new layout is needed).
     */
    void setPalette(const ScorePalette& newPalette)
    {
        colours = newPalette;
    }

private:
    const ScoreFonts& fonts;
    ScorePalette colours;
};

} // namespace tss::ui
