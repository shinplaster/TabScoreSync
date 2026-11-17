// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/CancellationToken.h"
#include "core/gpif/LoadResult.h"
#include "core/model/ScoreModel.h"
#include "core/timeline/PlaybackTimeline.h"
#include "core/timeline/TempoMap.h"

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

#include <juce_core/juce_core.h>

namespace tss::core
{

/**
 * A fully loaded score together with everything derived from it. Immutable: it is shared as
 * std::shared_ptr<const LoadedScore> and replaced as a whole, so readers on the message thread
 * never see a half-built score.
 *
 * Both playback timelines are built up front so that switching "expand repeats" on and off needs no
 * reload. The tempo maps (only the standalone app uses them) are built at load time too, but only when
 * asked for (buildLoadedScore's `withTempoMaps`): a plugin never pays their memory (up to 32 MB each for a
 * hostile file). Without them they are constant 120 BPM maps.
 */
struct LoadedScore
{
    juce::File file;
    ScoreModel model;
    /** Repeats, alternate endings and jumps expanded. */
    PlaybackTimeline expandedTimeline;
    /** Every bar once, in score order. */
    PlaybackTimeline flatTimeline;
    /** The tempo changes of the score placed on expandedTimeline / flatTimeline (see TempoMap). */
    TempoMap expandedTempoMap;
    TempoMap flatTempoMap;
    std::vector<std::string> parserWarnings;
    std::vector<std::string> expansionWarnings;
    /** True when the repeat expansion hit one of its safety limits. */
    bool expansionTruncated = false;

    const PlaybackTimeline& timeline(bool expandRepeats) const noexcept
    {
        return expandRepeats ? expandedTimeline : flatTimeline;
    }

    const TempoMap& tempoMap(bool expandRepeats) const noexcept
    {
        return expandRepeats ? expandedTempoMap : flatTempoMap;
    }

    std::size_t warningCount() const noexcept
    {
        return parserWarnings.size() + expansionWarnings.size();
    }
};

/**
 * Builds a LoadedScore from a successful load result (expands repeats and builds both timelines;
 * may take a while for big scores, so call it on a background thread). Returns nullptr when the
 * result holds no score, memory runs out or `cancel` (may be null) was triggered (poll the token to
 * tell the last case apart). `withTempoMaps` false leaves the tempo maps as constant 120 BPM maps (the plugin
 * build does not use them). Never throws.
 */
std::shared_ptr<const LoadedScore> buildLoadedScore(const juce::File& file, LoadResult&& result,
                                                    const CancellationToken* cancel = nullptr,
                                                    bool withTempoMaps = true);

} // namespace tss::core
