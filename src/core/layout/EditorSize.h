// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <array>
#include <cstddef>
#include <optional>

namespace tss::core
{

/** The fixed parts of the editor that add up to its minimum height (logical pixels). */
struct EditorChrome
{
    int toolbarHeight = 0;
    int statusBarHeight = 0;
    /** Height of the diagnostics panel; counted only while `infoVisible`. */
    int infoHeight = 0;
    bool infoVisible = false;
    /** The score area's minimum when there is no layout (nothing to measure yet). */
    int fallbackScoreHeight = 160;
    /** Room added around one system (the page's top margin and the scroll margin). */
    int scoreMargin = 24;
    /** A layout never asks for less or more than this much score area. */
    int minScoreHeight = 96;
    int maxScoreHeight = 640;
};

/**
 * The least height of the score area: one whole system of the current layout plus the margin, or the
 * fallback when there is no layout (`systemHeight` empty, not finite or not positive). Within
 * [minScoreHeight, maxScoreHeight].
 */
int minimumScoreAreaHeight(const EditorChrome& chrome, std::optional<double> systemHeight) noexcept;

/** The least height of the editor: toolbar + status bar + score area (+ the info panel while shown). */
int minimumEditorHeight(const EditorChrome& chrome, std::optional<double> systemHeight) noexcept;

/**
 * The heights that the editor was given other than by the user (the score-dependent minimum, a host replaying a size),
 * since the user last saved a height. A height in this set is never saved. Small and fixed-size: when it is full, the
 * oldest entry is dropped. A plain value, so that it is easy to test and to keep across a closed editor.
 */
class ForcedHeights
{
public:
    static constexpr int kCapacity = 16;

    /** Adds a height (not positive or already there: nothing); drops the oldest when the set is full. */
    void add(int height) noexcept
    {
        if (height <= 0 || contains(height))
            return;
        if (count == kCapacity)
        {
            for (int i = 1; i < kCapacity; ++i)
                items[static_cast<std::size_t>(i - 1)] = items[static_cast<std::size_t>(i)];
            --count;
        }
        items[static_cast<std::size_t>(count++)] = height;
    }

    bool contains(int height) const noexcept
    {
        for (int i = 0; i < count; ++i)
            if (items[static_cast<std::size_t>(i)] == height)
                return true;
        return false;
    }

    void clear() noexcept
    {
        items.fill(0);
        count = 0;
    }

    int size() const noexcept
    {
        return count;
    }

    bool operator==(const ForcedHeights& other) const = default;

private:
    std::array<int, kCapacity> items{};
    int count = 0;
};

/** What to save after the editor was resized from outside (the user or the host). */
struct EditorSizeSave
{
    /** True when the width is to be written (it differs from the previous width). */
    bool saveWidth = false;
    int width = 0;
    /** The height to store (the saved one, unchanged, unless the user dragged). */
    int height = 0;
    /** The forced heights to remember from now on. */
    ForcedHeights forced;

    bool operator==(const EditorSizeSave& other) const = default;
};

/**
 * Rule A (a saved state must not reveal anything about a score that was loaded from a restored path): the editor grows
 * to a minimum height that depends on the score (its tallest system) and on the info panel. That height must never be
 * saved by itself. `forced` holds every height that the editor was given other than by the user since the user last saved
 * a height (our own setSize / setResizeLimits, a host replaying a size). `minimumHeight` is the least height now allowed.
 * After a resize from outside, with the editor now `width` x `height` (it was `previousWidth` wide before):
 *  - the width is written only when it differs from `previousWidth` (a resize from outside must not rewrite an
 *    out-of-range or missing width that came from the state);
 *  - the height is saved only while the user is really dragging (`userDragging`: a mouse button is down; this covers the
 *    corner resizer and the host's window frame), and only when it is neither in `forced` nor the minimum; the forced set
 *    is emptied then;
 *  - in every other case `savedHeight` stays as it is and `height` joins the forced set (so that it is not saved later
 *    either, e.g. by a drag of the frame's side edge while the minimum moves up and down, or by a host that replays the
 *    size of the previous session while the mouse button is still down from the click that opened the window).
 */
EditorSizeSave decideEditorSizeSave(int width, int previousWidth, int height, int savedHeight,
                                    const ForcedHeights& forced, int minimumHeight, bool userDragging) noexcept;

} // namespace tss::core
