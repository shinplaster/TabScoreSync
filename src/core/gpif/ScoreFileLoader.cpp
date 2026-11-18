// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/gpif/ScoreFileLoader.h"

#include "core/gpif/GpArchiveReader.h"
#include "core/gpif/ScoreLoader.h"
#include "core/hash/Sha256.h"
#include "core/state/EmbedLimits.h"

#include <algorithm>
#include <cstdint>
#include <new>
#include <utility>

namespace tss::core
{

namespace
{

constexpr std::size_t kReadChunkBytes = 1024 * 1024;

FileLoadResult failure(LoadError error, std::string message)
{
    FileLoadResult result;
    result.load.error = error;
    result.load.message = std::move(message);
    return result;
}

FileLoadResult load(const juce::File& file, bool keepBytes, const CancellationToken* cancel)
{
    if (isCancelled(cancel))
        return failure(LoadError::Cancelled, "The load was cancelled.");

    // Same checks and texts as GpArchiveReader::readScoreXml(file). The stat may block on a slow volume.
    if (!file.existsAsFile())
        return failure(LoadError::FileNotFound, "File not found: " + file.getFullPathName().toStdString());

    const std::int64_t fileSize = file.getSize();
    if (fileSize > GpArchiveReader::kMaxArchiveSize)
        return failure(LoadError::TooLarge, "The file is larger than the supported maximum.");

    const bool readIntoMemory = keepBytes && fileSize <= static_cast<std::int64_t>(kMaxEmbeddedFileBytes);
    if (!readIntoMemory)
    {
        FileLoadResult result;
        result.load = loadScore(file, cancel);
        result.tooLargeToEmbed = fileSize > static_cast<std::int64_t>(kMaxEmbeddedFileBytes);
        return result;
    }

    auto in = file.createInputStream();
    if (in == nullptr)
        return failure(LoadError::FileNotFound, "Cannot open file: " + file.getFullPathName().toStdString());

    auto block = std::make_shared<juce::MemoryBlock>();
    // Reserve once: the stat size plus one byte (so that the read that returns 0 fits). The stat size is not
    // trusted: the buffer only grows (doubling, never beyond the limit plus one byte) if the file really is bigger.
    const std::size_t hardLimit = static_cast<std::size_t>(kMaxEmbeddedFileBytes) + 1;
    std::size_t capacity = std::min<std::size_t>(static_cast<std::size_t>(fileSize > 0 ? fileSize : 0) + 1, hardLimit);
    block->setSize(capacity, false);
    std::size_t total = 0;
    for (;;)
    {
        if (isCancelled(cancel))
            return failure(LoadError::Cancelled, "The load was cancelled.");
        if (total == capacity)
        {
            capacity = std::min<std::size_t>(capacity * 2, hardLimit);
            block->setSize(capacity, false);
        }
        const std::size_t want = std::min<std::size_t>(capacity - total, kReadChunkBytes);
        const int got = in->read(static_cast<char*>(block->getData()) + total, static_cast<int>(want));
        if (got <= 0)
            break;
        total += static_cast<std::size_t>(got);
        if (total > kMaxEmbeddedFileBytes)
        {
            // It grew past the limit while it was read: stream it instead (no bytes, not embeddable).
            FileLoadResult result;
            result.load = loadScore(file, cancel);
            result.tooLargeToEmbed = true;
            return result;
        }
    }
    block->setSize(total, false);

    FileLoadResult result;
    result.load = loadScore(block->getData(), block->getSize(), cancel);
    if (result.load.ok())
    {
        result.sha256 = sha256Hex(block->getData(), block->getSize());
        if (result.sha256.isEmpty())
            return failure(LoadError::OutOfMemory, "Not enough memory to open the file.");
        result.bytes = std::move(block);
    }
    return result;
}

} // namespace

FileLoadResult loadScoreFile(const juce::File& file, bool keepBytes, const CancellationToken* cancel)
{
    try
    {
        return load(file, keepBytes, cancel);
    }
    catch (const std::bad_alloc&)
    {
        return failure(LoadError::OutOfMemory, "Not enough memory to load the score.");
    }
    catch (...)
    {
        return failure(LoadError::InternalError, "Unexpected error while loading the score.");
    }
}

} // namespace tss::core
