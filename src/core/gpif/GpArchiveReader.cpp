// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/gpif/GpArchiveReader.h"

#include "core/gpif/PartConfiguration.h"

#include <algorithm>
#include <memory>
#include <new>
#include <utility>

namespace tss::core
{

namespace
{

constexpr const char* kScoreEntryName = "Content/score.gpif";
constexpr const char* kPartConfigurationEntryName = "Content/PartConfiguration";
constexpr const char* kCancelledMessage = "The load was cancelled.";

ArchiveResult makeError(LoadError error, std::string message)
{
    ArchiveResult result;
    result.error = error;
    result.message = std::move(message);
    return result;
}

/** Runs `body`, turning every exception into an error result (the public API never throws). */
template<typename Body> ArchiveResult guarded(Body&& body)
{
    try
    {
        return body();
    }
    catch (const std::bad_alloc&)
    {
        return makeError(LoadError::OutOfMemory, "Not enough memory to open the file.");
    }
    catch (...)
    {
        return makeError(LoadError::InternalError, "Unexpected error while opening the file.");
    }
}

/** Reads the optional Content/PartConfiguration entry; any problem leaves `out` empty (old files lack it). */
void readPartConfiguration(juce::ZipFile& zip, std::string& out, std::string& problem)
{
    out.clear();
    problem.clear();
    const int index = zip.getIndexOfFileName(kPartConfigurationEntryName);
    const auto* entry = zip.getEntry(index);
    if (index < 0 || entry == nullptr)
        return;
    if (entry->uncompressedSize > static_cast<juce::int64>(kMaxPartConfigurationBytes))
    {
        problem = "PartConfiguration is too large.";
        return;
    }
    std::unique_ptr<juce::InputStream> in(zip.createStreamForEntry(index));
    if (in == nullptr)
    {
        problem = "PartConfiguration cannot be read.";
        return;
    }
    std::string buffer(kMaxPartConfigurationBytes + 1, '\0');
    std::size_t total = 0;
    while (total < buffer.size())
    {
        const int got = in->read(buffer.data() + total, static_cast<int>(buffer.size() - total));
        if (got <= 0)
            break;
        total += static_cast<std::size_t>(got);
    }
    if (total == 0 || total > kMaxPartConfigurationBytes)
    {
        problem = total == 0 ? "PartConfiguration cannot be read." : "PartConfiguration is too large.";
        return;
    }
    buffer.resize(total);
    out = std::move(buffer);
}

EntryResult entryError(LoadError error, std::string message)
{
    EntryResult result;
    result.error = error;
    result.message = std::move(message);
    return result;
}

/** Runs `body`, turning every exception into an error result. */
template<typename Body> EntryResult guardedEntry(Body&& body)
{
    try
    {
        return body();
    }
    catch (const std::bad_alloc&)
    {
        return entryError(LoadError::OutOfMemory, "Not enough memory to read the archive.");
    }
    catch (...)
    {
        return entryError(LoadError::InternalError, "Unexpected error while reading the archive.");
    }
}

} // namespace

ArchiveResult GpArchiveReader::readScoreXml(const juce::File& file, const CancellationToken* cancel)
{
    return guarded(
        [&]() -> ArchiveResult
        {
            if (isCancelled(cancel))
                return makeError(LoadError::Cancelled, kCancelledMessage);

            // Note: the stat below may block on a slow volume; it cannot be interrupted.
            if (!file.existsAsFile())
                return makeError(LoadError::FileNotFound, "File not found: " + file.getFullPathName().toStdString());

            // juce::ZipFile may read everything between the central directory offset and the end of
            // the file into memory, and the offset comes from the file itself.
            if (file.getSize() > kMaxArchiveSize)
                return makeError(LoadError::TooLarge, "The file is larger than the supported maximum.");

            // Read through a stream so that the whole archive never has to be held in memory.
            auto stream = file.createInputStream();
            if (stream == nullptr)
                return makeError(LoadError::FileNotFound, "Cannot open file: " + file.getFullPathName().toStdString());

            juce::ZipFile zip(std::move(stream));
            return readScoreXml(zip, cancel);
        });
}

ArchiveResult GpArchiveReader::readScoreXml(const void* data, std::size_t size, const CancellationToken* cancel)
{
    return guarded(
        [&]() -> ArchiveResult
        {
            if (data == nullptr || size == 0)
                return makeError(LoadError::NotAZip, "The file is empty.");
            if (static_cast<std::uint64_t>(size) > static_cast<std::uint64_t>(kMaxArchiveSize))
                return makeError(LoadError::TooLarge, "The file is larger than the supported maximum.");

            juce::MemoryInputStream stream(data, size, false);
            juce::ZipFile zip(stream);
            return readScoreXml(zip, cancel);
        });
}

ArchiveResult GpArchiveReader::readScoreXml(juce::ZipFile& zip, const CancellationToken* cancel)
{
    if (isCancelled(cancel))
        return makeError(LoadError::Cancelled, kCancelledMessage);

    if (zip.getNumEntries() <= 0)
        return makeError(LoadError::NotAZip, "Not a Guitar Pro 7/8 file (.gp): the file is not a ZIP archive. "
                                             "Older formats such as .gpx and .gp5 are not supported.");

    const int index = zip.getIndexOfFileName(kScoreEntryName);
    const auto* entry = zip.getEntry(index);
    if (index < 0 || entry == nullptr)
        return makeError(LoadError::MissingScoreEntry,
                         std::string("The archive does not contain ") + kScoreEntryName + ".");

    if (entry->uncompressedSize > kMaxScoreBytes)
        return makeError(LoadError::TooLarge, "The score data is larger than the supported maximum.");

    std::unique_ptr<juce::InputStream> in(zip.createStreamForEntry(index));
    if (in == nullptr)
        return makeError(LoadError::NotAZip, "The score entry of the archive cannot be read.");

    // The size in the header is not trusted: enforce the limit while reading.
    constexpr int kChunk = 64 * 1024;
    std::string buffer;
    // Reserve once so that the loop below rarely reallocates. The declared size is only a hint (it is not trusted for
    // correctness: the loop enforces the limit on what is really read), and the hint is capped well below the limit, so
    // that a tiny file declaring a huge entry cannot make every load reserve (and keep) the full limit; a bigger real
    // entry simply grows the buffer as before.
    constexpr std::int64_t kMaxReserveBytes = 4 * 1024 * 1024;
    if (entry->uncompressedSize > 0)
        buffer.reserve(static_cast<std::size_t>(std::min<std::int64_t>(entry->uncompressedSize, kMaxReserveBytes)) + kChunk);
    std::int64_t total = 0;
    for (;;)
    {
        if (isCancelled(cancel))
            return makeError(LoadError::Cancelled, kCancelledMessage);
        buffer.resize(static_cast<std::size_t>(total) + kChunk);
        const int got = in->read(buffer.data() + total, kChunk);
        if (got <= 0)
            break;
        total += got;
        if (total > kMaxScoreBytes)
            return makeError(LoadError::TooLarge, "The score data is larger than the supported maximum.");
    }
    buffer.resize(static_cast<std::size_t>(total));

    if (buffer.empty())
        return makeError(LoadError::MalformedXml, "The score entry is empty or cannot be decompressed.");

    ArchiveResult result;
    result.scoreXml = std::move(buffer);
    readPartConfiguration(zip, result.partConfiguration, result.partConfigurationProblem);
    return result;
}

EntryResult GpArchiveReader::readEntry(const juce::File& file, const std::string& entryName, std::int64_t maxBytes,
                                       const CancellationToken* cancel)
{
    return guardedEntry(
        [&]() -> EntryResult
        {
            if (isCancelled(cancel))
                return entryError(LoadError::Cancelled, kCancelledMessage);
            if (!file.existsAsFile())
                return entryError(LoadError::FileNotFound, "File not found: " + file.getFullPathName().toStdString());
            if (file.getSize() > kMaxArchiveSize)
                return entryError(LoadError::TooLarge, "The file is larger than the supported maximum.");
            auto stream = file.createInputStream();
            if (stream == nullptr)
                return entryError(LoadError::FileNotFound, "Cannot open file: " + file.getFullPathName().toStdString());
            juce::ZipFile zip(std::move(stream));
            return readEntry(zip, entryName, maxBytes, cancel);
        });
}

EntryResult GpArchiveReader::readEntry(const void* data, std::size_t size, const std::string& entryName,
                                       std::int64_t maxBytes, const CancellationToken* cancel)
{
    return guardedEntry(
        [&]() -> EntryResult
        {
            if (data == nullptr || size == 0)
                return entryError(LoadError::NotAZip, "The file is empty.");
            if (static_cast<std::uint64_t>(size) > static_cast<std::uint64_t>(kMaxArchiveSize))
                return entryError(LoadError::TooLarge, "The file is larger than the supported maximum.");
            juce::MemoryInputStream stream(data, size, false);
            juce::ZipFile zip(stream);
            return readEntry(zip, entryName, maxBytes, cancel);
        });
}

EntryResult GpArchiveReader::readEntry(juce::ZipFile& zip, const std::string& entryName, std::int64_t maxBytes,
                                       const CancellationToken* cancel)
{
    if (isCancelled(cancel))
        return entryError(LoadError::Cancelled, kCancelledMessage);
    if (zip.getNumEntries() <= 0)
        return entryError(LoadError::NotAZip, "The file is not a ZIP archive.");
    if (entryName.empty())
        return entryError(LoadError::MissingScoreEntry, "The archive entry has no name.");

    const int index = zip.getIndexOfFileName(juce::String::fromUTF8(entryName.data(), static_cast<int>(entryName.size())));
    const auto* entry = zip.getEntry(index);
    if (index < 0 || entry == nullptr)
        return entryError(LoadError::MissingScoreEntry, "The archive does not contain " + entryName + ".");
    if (maxBytes <= 0 || entry->uncompressedSize > maxBytes)
        return entryError(LoadError::TooLarge, "The archive entry is larger than the supported maximum.");

    std::unique_ptr<juce::InputStream> in(zip.createStreamForEntry(index));
    if (in == nullptr)
        return entryError(LoadError::NotAZip, "The archive entry cannot be read.");

    // As for the score: the declared size is only a hint for one reservation (capped), the limit is enforced on what is
    // really read.
    constexpr int kChunk = 1024 * 1024;
    constexpr std::int64_t kMaxReserveBytes = 64LL * 1024 * 1024;
    auto block = std::make_shared<juce::MemoryBlock>();
    if (entry->uncompressedSize > 0)
        block->ensureSize(static_cast<std::size_t>(std::min(entry->uncompressedSize, kMaxReserveBytes)) + kChunk);
    std::int64_t total = 0;
    for (;;)
    {
        if (isCancelled(cancel))
            return entryError(LoadError::Cancelled, kCancelledMessage);
        if (block->getSize() < static_cast<std::size_t>(total) + kChunk)
            block->setSize(std::min(std::max(block->getSize() * 2, static_cast<std::size_t>(total) + kChunk),
                                    static_cast<std::size_t>(maxBytes) + 2 * kChunk),
                           false);
        const int got = in->read(static_cast<char*>(block->getData()) + total, kChunk);
        if (got <= 0)
            break;
        total += got;
        if (total > maxBytes)
            return entryError(LoadError::TooLarge, "The archive entry is larger than the supported maximum.");
    }
    if (total == 0)
        return entryError(LoadError::MalformedXml, "The archive entry is empty or cannot be decompressed.");
    block->setSize(static_cast<std::size_t>(total), false);

    EntryResult result;
    result.bytes = std::move(block);
    return result;
}

} // namespace tss::core
