// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <juce_core/juce_core.h>

#include <optional>

namespace tss::core
{

/**
 * The key in the settings file of the standalone app (next to JUCE's "windowX" and "windowY") that says whether the
 * window was maximised when the app was closed. The next launch maximises the window again (owner's decision D7 of the
 * standalone polish, 2026-11-28).
 */
inline constexpr const char* kWindowMaximisedKey = "windowMaximized";

/** The bounds of a window on the desktop, in logical pixels. */
struct WindowBounds
{
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;

    bool operator==(const WindowBounds&) const = default;
};

/**
 * The bounds that a window returns to when it is no longer maximised, read from the text of
 * juce::ResizableWindow::getWindowStateAsString(): "x y w h", or "fs x y w h" while it is maximised (JUCE may add
 * more tokens after the four numbers, which are ignored). The four numbers are what JUCE kept as the last bounds that
 * were not maximised (its lastNonFullScreenPos).
 *
 * Empty when the text does not hold four whole numbers or when the width or the height is not positive. Never throws.
 */
std::optional<WindowBounds> restoredWindowBounds(const juce::String& windowState) noexcept;

/**
 * Whether the window counts as maximised when the app closes. A maximised window that was minimised reports neither
 * state as maximised (the platform says "minimised"), so the state that was seen last while the window was not
 * minimised decides then.
 */
constexpr bool windowWasMaximised(bool maximisedNow, bool minimisedNow, bool lastSeenMaximised) noexcept
{
    return minimisedNow ? lastSeenMaximised : maximisedNow;
}

} // namespace tss::core
