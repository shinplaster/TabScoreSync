// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/layout/LayoutResult.h"
#include "core/layout/LayoutSettings.h"

#include <cstddef>
#include <memory>
#include <vector>

namespace tss::core
{

/**
 * The layouts of one score that were shown before the current one, with the settings that they were laid out with,
 * most recent first. ui::LayoutService keeps them so that going back to a width that was shown a moment ago (the
 * practice panel closed again, the window restored from maximised) shows the page at once, without a new layout
 * (design of the practice panel, 6.3; of the standalone polish, 2.1).
 *
 * Together with the current layout four pages are kept: the practice panel open or closed, times the window maximised
 * or not. Older ones are dropped. A layout is never kept twice for the same settings.
 *
 * Not thread-safe (the message thread only, like its owner).
 */
class RecentLayouts
{
public:
    /** The number of layouts kept besides the current one. */
    static constexpr std::size_t kCapacity = 3;

    /** Keeps `layout` as the most recent one (it replaces one with the same settings). A null layout is ignored. */
    void remember(std::shared_ptr<const LayoutResult> layout, const LayoutSettings& settings);

    /** Removes and returns the layout kept for `settings`, or null when there is none. */
    std::shared_ptr<const LayoutResult> take(const LayoutSettings& settings);

    void clear() noexcept
    {
        entries.clear();
    }

    std::size_t size() const noexcept
    {
        return entries.size();
    }

private:
    struct Entry
    {
        std::shared_ptr<const LayoutResult> layout;
        LayoutSettings settings;
    };

    std::vector<Entry> entries; // most recent first
};

} // namespace tss::core
