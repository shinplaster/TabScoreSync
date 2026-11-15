// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/gpif/LoadResult.h"

#include <cstddef>

#include <juce_core/juce_core.h>

namespace tss::core
{

/** Opens a .gp file and parses its score (GpArchiveReader followed by GpifParser). Never throws. */
LoadResult loadScore(const juce::File& file);

/** Same for a .gp archive held in memory. */
LoadResult loadScore(const void* data, std::size_t size);

} // namespace tss::core
