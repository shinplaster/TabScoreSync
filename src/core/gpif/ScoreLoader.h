// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/CancellationToken.h"
#include "core/gpif/LoadResult.h"

#include <cstddef>

#include <juce_core/juce_core.h>

namespace tss::core
{

/**
 * Opens a .gp file and parses its score (GpArchiveReader followed by GpifParser). Never throws.
 * `cancel` (may be null) is polled while reading and parsing; a cancelled load returns
 * LoadError::Cancelled promptly (a blocking file system call is not interrupted).
 */
LoadResult loadScore(const juce::File& file, const CancellationToken* cancel = nullptr);

/** Same for a .gp archive held in memory. */
LoadResult loadScore(const void* data, std::size_t size, const CancellationToken* cancel = nullptr);

} // namespace tss::core
