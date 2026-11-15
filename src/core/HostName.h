// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <juce_core/juce_core.h>

namespace tss::core
{

/**
 * Human-readable host name for diagnostics. `juceDescription` is what juce::PluginHostType
 * reports; when it is "Unknown" (or empty), the file name of the host executable is appended,
 * e.g. "Unknown (LUNA.exe)", so that hosts JUCE does not know can still be told apart.
 */
juce::String describeHost(const juce::String& juceDescription, const juce::String& hostExecutablePath);

} // namespace tss::core
