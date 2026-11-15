// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/HostName.h"

namespace tss::core
{

juce::String describeHost(const juce::String& juceDescription, const juce::String& hostExecutablePath)
{
    const auto description = juceDescription.trim();
    if (description.isNotEmpty() && description != "Unknown")
        return description;

    // Take the last path component by hand so that both separators work on every platform.
    const auto path = hostExecutablePath.trim();
    const auto name = path.substring(path.lastIndexOfAnyOf("/\\") + 1);
    if (name.isEmpty())
        return "Unknown";
    return "Unknown (" + name + ")";
}

} // namespace tss::core
