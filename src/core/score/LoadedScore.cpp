// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/score/LoadedScore.h"

#include "core/timeline/RepeatExpander.h"

#include <new>
#include <string>
#include <utility>

namespace tss::core
{

std::shared_ptr<const LoadedScore> buildLoadedScore(const juce::File& file, LoadResult&& result,
                                                    const CancellationToken* cancel, bool withTempoMaps, ScoreSource source)
{
    if (!result.score.has_value())
        return nullptr;

    try
    {
        auto loaded = std::make_shared<LoadedScore>();
        // An embedded score never carries a path: nothing may stat or open it later (it may be a network path).
        loaded->file = source.origin == ScoreOrigin::Embedded ? juce::File() : file;
        loaded->origin = source.origin;
        loaded->requestKind = source.requestKind;
        loaded->displayName = std::move(source.displayName);
        loaded->fileBytes = std::move(source.bytes);
        loaded->fileSha256 = std::move(source.sha256);
        loaded->model = std::move(*result.score);
        loaded->parserWarnings = std::move(result.warnings);

        const ExpansionResult expanded = expandRepeats(loaded->model, cancel);
        if (expanded.cancelled || isCancelled(cancel))
            return nullptr;
        loaded->expandedTimeline = PlaybackTimeline(loaded->model, expanded.bars);
        if (withTempoMaps)
        {
            loaded->expandedTempoMap = TempoMap(loaded->model, loaded->expandedTimeline);
            loaded->expandedClicks =
                buildClickSchedule(loaded->model, loaded->expandedTimeline, loaded->expandedTempoMap, cancel);
        }
        if (isCancelled(cancel))
            return nullptr;
        loaded->expansionWarnings = expanded.warnings;
        loaded->expansionTruncated = expanded.truncated;

        const ExpansionResult flat = identityExpansion(loaded->model);
        loaded->flatTimeline = PlaybackTimeline(loaded->model, flat.bars);
        if (withTempoMaps)
        {
            loaded->flatTempoMap = TempoMap(loaded->model, loaded->flatTimeline);
            loaded->flatClicks = buildClickSchedule(loaded->model, loaded->flatTimeline, loaded->flatTempoMap, cancel);
        }
        if (isCancelled(cancel))
            return nullptr;
        loaded->expansionWarnings.insert(loaded->expansionWarnings.end(), flat.warnings.begin(), flat.warnings.end());
        if (loaded->expandedClicks.truncated || loaded->flatClicks.truncated)
            loaded->expansionWarnings.push_back("The metronome has more than " +
                                                std::to_string(ClickSchedule::kMaxClicks) +
                                                " clicks; the rest of the score is silent.");
        return loaded;
    }
    catch (const std::bad_alloc&)
    {
        return nullptr;
    }
}

} // namespace tss::core
