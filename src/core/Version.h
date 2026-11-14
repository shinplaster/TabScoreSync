// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <juce_core/juce_core.h>

namespace tss::core
{

/** Returns the product version as "major.minor.patch", taken from the CMake project version. */
juce::String versionString();

} // namespace tss::core
