// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/gpif/PartConfiguration.h"

#include "core/gpif/ParseDiagnostics.h"

namespace tss::core
{

namespace
{

constexpr std::uint32_t kMaxViews = 4096;
constexpr std::uint32_t kMaxTracksPerView = 4096;

void setProblem(std::string* problem, const char* text)
{
    if (problem != nullptr)
    {
        try
        {
            *problem = text;
        }
        catch (...)
        {
        }
    }
}

} // namespace

std::optional<PartConfigurationViews> parsePartConfiguration(const void* data, std::size_t size,
                                                             std::string* problem) noexcept
{
    try
    {
        if (data == nullptr || size < 4 || size > kMaxPartConfigurationBytes)
        {
            setProblem(problem, "PartConfiguration is empty, too short or too large.");
            return std::nullopt;
        }
        const auto* bytes = static_cast<const std::uint8_t*>(data);
        std::size_t pos = 0;

        const auto readInt32 = [&]() -> std::optional<std::uint32_t>
        {
            if (size - pos < 4)
                return std::nullopt;
            const std::uint32_t value = (static_cast<std::uint32_t>(bytes[pos]) << 24) |
                                        (static_cast<std::uint32_t>(bytes[pos + 1]) << 16) |
                                        (static_cast<std::uint32_t>(bytes[pos + 2]) << 8) |
                                        static_cast<std::uint32_t>(bytes[pos + 3]);
            pos += 4;
            return value;
        };

        const auto viewCount = readInt32();
        // Every view takes at least 5 bytes, so a count that cannot fit is rejected before anything is reserved.
        if (!viewCount || *viewCount > kMaxViews || static_cast<std::size_t>(*viewCount) * 5 > size - pos)
        {
            setProblem(problem, "PartConfiguration has an invalid view count.");
            return std::nullopt;
        }

        PartConfigurationViews views;
        views.reserve(*viewCount);
        for (std::uint32_t v = 0; v < *viewCount; ++v)
        {
            if (size - pos < 1)
            {
                setProblem(problem, "PartConfiguration is truncated.");
                return std::nullopt;
            }
            ++pos; // isMultiRail: not used
            const auto trackCount = readInt32();
            if (!trackCount || *trackCount > kMaxTracksPerView || *trackCount > size - pos)
            {
                setProblem(problem, "PartConfiguration has an invalid track count or is truncated.");
                return std::nullopt;
            }
            views.emplace_back(bytes + pos, bytes + pos + *trackCount);
            pos += *trackCount;
        }
        return views;
    }
    catch (...)
    {
        setProblem(problem, "PartConfiguration could not be read.");
        return std::nullopt;
    }
}

std::optional<std::uint8_t> partFlagsForTrack(const PartConfigurationViews& views, std::size_t trackIndex) noexcept
{
    if (trackIndex + 1 < views.size() && !views[trackIndex + 1].empty())
        return views[trackIndex + 1].front();
    if (!views.empty() && trackIndex < views.front().size())
        return views.front()[trackIndex];
    return std::nullopt;
}

void applyPartConfiguration(ScoreModel& score, const void* data, std::size_t size,
                            std::vector<std::string>& warnings) noexcept
{
    try
    {
        std::string problem;
        const auto views = parsePartConfiguration(data, size, &problem);
        if (!views)
        {
            if (warnings.size() < ParseDiagnostics::kMaxWarnings)
                warnings.push_back(problem + " The default notation of the tracks is not available.");
            return;
        }
        for (std::size_t i = 0; i < score.tracks.size(); ++i)
            score.tracks[i].partFlags = partFlagsForTrack(*views, i);
    }
    catch (...)
    {
    }
}

} // namespace tss::core
