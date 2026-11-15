// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/gpif/ScoreLoader.h"

#include "core/gpif/GpArchiveReader.h"
#include "core/gpif/GpifParser.h"

#include <new>
#include <utility>

namespace tss::core
{

namespace
{

LoadResult failure(LoadError error, std::string message)
{
    LoadResult result;
    result.error = error;
    result.message = std::move(message);
    return result;
}

LoadResult fromArchive(ArchiveResult archive)
{
    if (!archive.ok())
        return failure(archive.error, std::move(archive.message));
    return GpifParser::parse(archive.scoreXml);
}

} // namespace

LoadResult loadScore(const juce::File& file)
{
    try
    {
        return fromArchive(GpArchiveReader::readScoreXml(file));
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

LoadResult loadScore(const void* data, std::size_t size)
{
    try
    {
        return fromArchive(GpArchiveReader::readScoreXml(data, size));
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
