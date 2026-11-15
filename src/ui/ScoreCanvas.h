// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/layout/CursorMapping.h"
#include "core/layout/LayoutResult.h"
#include "ui/ScoreRenderer.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>

#include <juce_gui_basics/juce_gui_basics.h>

namespace tss::ui
{

/**
 * The page inside the viewport: the cached system images (drawn by ScoreRenderer at the physical
 * pixel resolution of the display) with the bar highlight and the cursor line on top.
 *
 * Cache. Only the systems that are painted are rendered. The cache is bounded by a count and by a
 * byte budget; when it is over either, the systems farthest from the visible ones go first. The
 * systems of the VISIBLE AREA of the viewport (not just of the repainted clip) are never evicted, and
 * the budget grows to cover them (x1.5, up to kHardByteCeiling), so that a cursor-only repaint on a
 * big or HiDPI screen does not throw away what is on screen. A change of the display scale empties it.
 */
class ScoreCanvas final : public juce::Component
{
public:
    static constexpr std::size_t kMaxCachedSystems = 48;
    static constexpr std::int64_t kCacheByteBudget = 64LL * 1024 * 1024;
    static constexpr std::int64_t kHardByteCeiling = 256LL * 1024 * 1024;

    explicit ScoreCanvas(const ScoreRenderer& rendererToUse);

    void setLayout(std::shared_ptr<const core::LayoutResult> next);
    void setCursor(const std::optional<core::CursorPlacement>& placement);

    /** The part of the page (page y) that the viewport shows; its systems are protected from eviction. */
    void setVisibleArea(int top, int bottom) noexcept
    {
        visibleTop = top;
        visibleBottom = bottom;
    }

    /** Device pixels per logical pixel of the last paint; 1 before the first one. */
    float getPhysicalScale() const noexcept
    {
        return cacheScale > 0.0f ? cacheScale : 1.0f;
    }

    void mouseDown(const juce::MouseEvent& event) override;
    void paint(juce::Graphics& g) override;

private:
    void evict(std::size_t firstProtected, std::size_t lastProtected);

    const ScoreRenderer& renderer;
    std::shared_ptr<const core::LayoutResult> layout;
    std::optional<core::CursorPlacement> cursorPlace;
    std::map<std::size_t, ScoreRenderer::SystemImage> cache;
    std::int64_t cacheBytes = 0;
    float cacheScale = 0.0f;
    int visibleTop = 0;
    int visibleBottom = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ScoreCanvas)
};

} // namespace tss::ui
