// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/score/LoadedScore.h"

#include "core/timeline/RepeatExpander.h"

#include <atomic>
#include <new>
#include <string>
#include <utility>

namespace tss::core
{

namespace
{

/** The tempo of a timeline: from the sync points of the audio track when they can be placed, else from the score. */
TempoMap tempoMapFor(const ScoreModel& model, const PlaybackTimeline& timeline, const AudioSyncMap& syncMap)
{
    return syncMap.empty() ? TempoMap(model, timeline) : syncMap.tempoMap();
}

} // namespace

std::shared_ptr<const LoadedScore> buildLoadedScore(const juce::File& file, LoadResult&& result,
                                                    const CancellationToken* cancel, bool withTempoMaps, ScoreSource source)
{
    if (!result.score.has_value())
        return nullptr;

    try
    {
        auto loaded = std::make_shared<LoadedScore>();
        static std::atomic<std::uint64_t> nextLoadId{1};
        loaded->loadId = nextLoadId.fetch_add(1, std::memory_order_relaxed);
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
            loaded->expandedSyncMap = AudioSyncMap(loaded->model, loaded->expandedTimeline, SyncOrder::PlayOrder);
            loaded->expandedTempoMap = tempoMapFor(loaded->model, loaded->expandedTimeline, loaded->expandedSyncMap);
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
            loaded->flatSyncMap = AudioSyncMap(loaded->model, loaded->flatTimeline, SyncOrder::ScoreOrder);
            loaded->flatTempoMap = tempoMapFor(loaded->model, loaded->flatTimeline, loaded->flatSyncMap);
            loaded->flatClicks = buildClickSchedule(loaded->model, loaded->flatTimeline, loaded->flatTempoMap, cancel);
        }
        if (isCancelled(cancel))
            return nullptr;
        loaded->expansionWarnings.insert(loaded->expansionWarnings.end(), flat.warnings.begin(), flat.warnings.end());
        // Only the play order can hold every sync point (the audio is recorded in it); the score order drops later passes by
        // design, so only the expanded map reports what it left out.
        if (const auto& sync = loaded->expandedSyncMap; sync.unplacedCount() > 0 || sync.rejectedCount() > 0)
        {
            if (sync.unplacedCount() > 0)
                loaded->expansionWarnings.push_back(std::to_string(sync.unplacedCount()) +
                                                    " sync point(s) of the audio track are not in the play order; ignored.");
            if (sync.rejectedCount() > 0)
                loaded->expansionWarnings.push_back(
                    std::to_string(sync.rejectedCount()) +
                    " sync point(s) of the audio track go back in time or need a tempo outside 1-1000 BPM; ignored.");
        }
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
