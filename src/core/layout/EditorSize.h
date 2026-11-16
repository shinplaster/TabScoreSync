// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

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

} // namespace tss::core
