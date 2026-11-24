// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/layout/FontMetrics.h"

#include <juce_graphics/juce_graphics.h>

namespace tss::ui
{

/**
 * The embedded fonts (Bravura for music symbols, Noto Sans for numbers and labels) and the text
 * metrics of Noto Sans that are handed to the layout.
 *
 * Owned by whoever draws (the editor), not a global: a typeface held in a static would outlive the
 * JUCE leak detector. Construction parses the font files and measures 95 glyphs, which takes a few
 * milliseconds. Message thread only.
 */
class ScoreFonts
{
public:
    ScoreFonts();

    /** Music symbols (SMuFL): the font size is the em size, 4 staff spaces. */
    juce::Font bravura(float emSize) const;
    /** Fret numbers, bar numbers, repeat counts. */
    juce::Font regular(float emSize) const;
    /** Tuning names. */
    juce::Font bold(float emSize) const;
    /** The serif italic face of the jump instructions (Phase 7a). */
    juce::Font serifItalic(float emSize) const;

    /**
     * Whether the embedded face has a glyph for the character (a lookup in the font's own cmap). A character
     * it lacks is drawn with a system fallback font, which is slow, so the renderer counts them.
     */
    bool regularHasGlyph(juce::juce_wchar character) const;
    bool boldHasGlyph(juce::juce_wchar character) const;

    /** Metrics of the regular face in em units, to be injected into the layout. */
    const core::FontMetrics& metrics() const noexcept
    {
        return fontMetrics;
    }

private:
    static juce::Font make(const juce::Typeface::Ptr& typeface, float emSize);

    juce::Typeface::Ptr bravuraFace;
    juce::Typeface::Ptr regularFace;
    juce::Typeface::Ptr boldFace;
    juce::Typeface::Ptr serifItalicFace;
    core::FontMetrics fontMetrics;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ScoreFonts)
};

} // namespace tss::ui
