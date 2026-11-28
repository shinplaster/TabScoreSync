// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/RecentLayouts.h"

#include <algorithm>
#include <utility>

namespace tss::core
{

void RecentLayouts::remember(std::shared_ptr<const LayoutResult> layout, const LayoutSettings& settings)
{
    if (layout == nullptr)
        return;

    std::erase_if(entries, [&settings](const Entry& entry) { return entry.settings == settings; });
    entries.insert(entries.begin(), Entry{std::move(layout), settings});
    if (entries.size() > kCapacity)
        entries.resize(kCapacity);
}

std::shared_ptr<const LayoutResult> RecentLayouts::take(const LayoutSettings& settings)
{
    const auto found = std::find_if(entries.begin(), entries.end(),
                                    [&settings](const Entry& entry) { return entry.settings == settings; });
    if (found == entries.end())
        return nullptr;

    auto layout = std::move(found->layout);
    entries.erase(found);
    return layout;
}

} // namespace tss::core
