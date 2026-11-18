// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/EditorSize.h"

#include <algorithm>
#include <cmath>

namespace tss::core
{

int minimumScoreAreaHeight(const EditorChrome& chrome, std::optional<double> systemHeight) noexcept
{
    if (!systemHeight || !std::isfinite(*systemHeight) || !(*systemHeight > 0.0))
        return std::max(0, chrome.fallbackScoreHeight);

    const double wanted = *systemHeight + static_cast<double>(std::max(0, chrome.scoreMargin));
    const int lo = std::max(0, chrome.minScoreHeight);
    const int hi = std::max(lo, chrome.maxScoreHeight);
    return std::clamp(static_cast<int>(std::ceil(std::min(wanted, static_cast<double>(hi)))), lo, hi);
}

int minimumEditorHeight(const EditorChrome& chrome, std::optional<double> systemHeight) noexcept
{
    return std::max(0, chrome.toolbarHeight) + std::max(0, chrome.statusBarHeight) +
           (chrome.infoVisible ? std::max(0, chrome.infoHeight) : 0) + minimumScoreAreaHeight(chrome, systemHeight);
}

EditorSizeSave decideEditorSizeSave(int width, int previousWidth, int height, int savedHeight,
                                    const ForcedHeights& forced, int minimumHeight, bool userDragging) noexcept
{
    EditorSizeSave result;
    result.saveWidth = width != previousWidth;
    result.width = width;
    if (userDragging && height != minimumHeight && !forced.contains(height))
    {
        result.height = height;
        return result; // the user chose it: the forced set starts again empty
    }
    result.height = savedHeight;
    result.forced = forced;
    result.forced.add(height);
    return result;
}

} // namespace tss::core
