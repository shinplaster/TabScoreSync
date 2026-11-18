// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/CancellationToken.h"
#include "core/gpif/LoadResult.h"

#include <memory>

#include <juce_core/juce_core.h>

namespace tss::core
{

/** A loaded .gp file together with the bytes it was read from (Phase 3e: they can be embedded in the plugin state). */
struct FileLoadResult
{
    LoadResult load;
    /** The bytes of the file; set only when it was read into memory (at most kMaxEmbeddedFileBytes) and `keepBytes` was asked for. */
    std::shared_ptr<const juce::MemoryBlock> bytes;
    /** SHA-256 of `bytes` (64 lowercase hex); empty when `bytes` is null. */
    juce::String sha256;
    /** True when the file is larger than kMaxEmbeddedFileBytes (so it has no `bytes` and cannot be embedded). */
    bool tooLargeToEmbed = false;
};

/**
 * Loads a .gp file like loadScore(file), but reads it into memory first (in chunks, polling `cancel`) when it is at
 * most kMaxEmbeddedFileBytes and `keepBytes` is true, so that the caller gets the bytes and their SHA-256 and the
 * parse works on the same bytes that were hashed. A larger file (up to kMaxArchiveBytes) is streamed as before and
 * has no bytes. The errors and their texts are those of loadScore(). Never throws.
 */
FileLoadResult loadScoreFile(const juce::File& file, bool keepBytes, const CancellationToken* cancel = nullptr);

} // namespace tss::core
