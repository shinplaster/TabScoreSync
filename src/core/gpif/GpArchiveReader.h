// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/CancellationToken.h"
#include "core/gpif/LoadResult.h"

#include <cstddef>
#include <cstdint>
#include <string>

#include <juce_core/juce_core.h>

namespace tss::core
{

/** Result of extracting the score XML from a .gp container. */
struct ArchiveResult
{
    std::string scoreXml; // UTF-8 text of Content/score.gpif (empty on failure)
    /** Raw bytes of Content/PartConfiguration; empty when the entry is absent, too large or unreadable. */
    std::string partConfiguration;
    /** Why partConfiguration is empty although the entry exists (too large or unreadable); empty otherwise. */
    std::string partConfigurationProblem;
    LoadError error = LoadError::None;
    std::string message;

    bool ok() const noexcept
    {
        return error == LoadError::None;
    }
};

/**
 * Opens a Guitar Pro 7/8 container (a ZIP archive) and extracts Content/score.gpif.
 * Never throws; all failures (including out-of-memory) are reported in the result. `cancel` (may be
 * null) is polled before the file is touched and between the chunks of the decompression loop; a
 * cancelled call returns LoadError::Cancelled.
 */
class GpArchiveReader
{
public:
    /** Upper bound for the size of the extracted score entry (see kMaxScoreXmlBytes). */
    static constexpr std::int64_t kMaxScoreBytes = kMaxScoreXmlBytes;

    /** Upper bound for the size of the archive itself (see kMaxArchiveBytes). */
    static constexpr std::int64_t kMaxArchiveSize = kMaxArchiveBytes;

    static ArchiveResult readScoreXml(const juce::File& file, const CancellationToken* cancel = nullptr);

    /** Same, for an archive held in memory. The data is only read during the call. */
    static ArchiveResult readScoreXml(const void* data, std::size_t size, const CancellationToken* cancel = nullptr);

private:
    static ArchiveResult readScoreXml(juce::ZipFile& zip, const CancellationToken* cancel);
};

} // namespace tss::core
