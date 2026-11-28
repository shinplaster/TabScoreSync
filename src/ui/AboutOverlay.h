// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "ui/DisplayModel.h"
#include "ui/ScoreFonts.h"

#include <functional>

namespace tss::ui
{

/**
 * The "About" box: version, copyright, the no-warranty notice, the source location and the third-party credits, with
 * the app icon at the top left (beside the title) and the VST Compatible logo at the top right.
 * A child of the editor that covers all of it (not a window of its own: plugins avoid top-level windows). Closed by
 * the Close button, by Escape and by a click outside the card.
 *
 * Keyboard (NFR-8): while it is closed it is hidden and wants no keyboard focus, so it never sees a key. In the
 * standalone app it takes the focus while it is open (Escape needs it) and gives it up on close; the plugin never takes it.
 */
class AboutOverlay final : public juce::Component
{
public:
    explicit AboutOverlay(const ScoreFonts& fonts);
    ~AboutOverlay() override;

    /** Version and build line shown in the box (e.g. "0.1.0" and "a1b2c3d · 2026-12-01 · CI"). */
    void setProductInfo(const juce::String& version, const juce::String& buildLine);
    /**
     * A line of licence or trial status below the credits; empty (the default) shows nothing. Reserved for the day
     * the product has such a status.
     */
    void setStatusLine(const juce::String& text);

    /**
     * Shows the box. `takeKeyboardFocus` is for the standalone app only, where Escape closes it and every other key
     * is swallowed (so Space does not play behind the box); the plugin never takes the focus (NFR-8), and its box is
     * closed by the button or a click outside.
     */
    void open(bool takeKeyboardFocus);
    void close();
    bool isOpen() const noexcept
    {
        return isVisible();
    }

    void resized() override;
    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& event) override;
    bool keyPressed(const juce::KeyPress& key) override;

    /** The card within the overlay (for tests and the render tool). */
    juce::Rectangle<int> cardBounds() const noexcept
    {
        return card;
    }

private:
    class Content;

    struct Block
    {
        juce::TextLayout layout;
        juce::Rectangle<float> bounds;
    };

    /** Lays all the text out for the card width; sets `card`, the viewport and the size of the content. */
    void layoutBlocks();
    /** Draws the text, the icon and the logo into the content (the view of the viewport). */
    void paintContent(juce::Graphics& g) const;

    const ScoreFonts& fonts;
    juce::String version;
    juce::String buildLine;
    juce::String statusLine;
    juce::TextButton closeButton{"Close"};
    std::unique_ptr<juce::Drawable> vstLogo;
    juce::Image appIcon;
    std::vector<Block> blocks;
    juce::Rectangle<int> card;
    /** Where the logo is drawn, relative to the card; empty when it is left out. */
    juce::Rectangle<float> logoBounds;
    /** Where the app icon is drawn, relative to the card; empty when it is left out (with the logo). */
    juce::Rectangle<float> iconBounds;
    /** Where the card's origin is in the content's coordinates (the blocks and the images are in card coordinates). */
    juce::Point<float> contentOrigin;
    std::unique_ptr<Content> content;
    juce::Viewport viewport;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AboutOverlay)
};

} // namespace tss::ui
