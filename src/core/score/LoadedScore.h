// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/CancellationToken.h"
#include "core/gpif/LoadResult.h"
#include "core/model/ScoreModel.h"
#include "core/state/EmbedPolicy.h"
#include "core/sync/ClickSchedule.h"
#include "core/timeline/AudioSyncMap.h"
#include "core/timeline/PlaybackTimeline.h"
#include "core/timeline/TempoMap.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <juce_core/juce_core.h>

namespace tss::core
{

/** Where a loaded score came from. */
enum class ScoreOrigin
{
    /** Read from the file named by `LoadedScore::file`. */
    File,
    /** Read from the copy saved in the plugin state; `file` is always empty (see LoadedScore::displayName). */
    Embedded
};

/** The bytes a score was parsed from (Phase 3e), for buildLoadedScore(). */
struct ScoreSource
{
    ScoreOrigin origin = ScoreOrigin::File;
    /** How the score was requested; travels with the request so that it is adopted with the kind it was asked for. */
    ScoreRequestKind requestKind = ScoreRequestKind::Restore; // the safe default: only an explicit request says UserOpen
    /** The .gp bytes; null when the file was too large to keep or was streamed. */
    std::shared_ptr<const juce::MemoryBlock> bytes;
    /** SHA-256 of `bytes` (64 lowercase hex); empty when `bytes` is null. */
    juce::String sha256;
    /** Embedded origin only: the name to show for the score (a file name from the saved path, or empty). */
    juce::String displayName;
};

/**
 * A fully loaded score together with everything derived from it. Immutable: it is shared as
 * std::shared_ptr<const LoadedScore> and replaced as a whole, so readers on the message thread
 * never see a half-built score.
 *
 * Both playback timelines are built up front so that switching "expand repeats" on and off needs no
 * reload. The tempo maps and the metronome click schedules (only the standalone app uses them) are built at load
 * time too, but only when asked for (buildLoadedScore's `withTempoMaps`): a plugin never pays their memory (up to
 * 32 MB each for a hostile file; up to 24 MB per click schedule). Without them they are constant 120 BPM maps and
 * empty schedules.
 *
 * A score with an audio track whose sync points can be placed on a timeline takes the tempo of that timeline from the sync
 * points (AudioSyncMap) instead of the tempo changes of the score: the tempo map and the clicks of that timeline follow the
 * audio, whether the audio plays or not (decision Q4 of the practice design). This, too, is built only with `withTempoMaps`,
 * so the plugin build is unchanged.
 */
struct LoadedScore
{
    /** Invariant: a score of Embedded origin never carries a path that should be touched, so `file` is empty for it;
        nothing can stat or open it by mistake (a network path stays out). */
    juce::File file;
    ScoreOrigin origin = ScoreOrigin::File;
    /** How it was requested (immutable, set when it is built); see core/state/EmbedPolicy.h. */
    ScoreRequestKind requestKind = ScoreRequestKind::Restore; // the safe default: only an explicit request says UserOpen
    /** Embedded origin: a file name to show for it (from the saved path; may be empty). */
    juce::String displayName;
    /** The .gp bytes the score was parsed from and their SHA-256, when known (see ScoreSource). Shared, immutable. */
    std::shared_ptr<const juce::MemoryBlock> fileBytes;
    juce::String fileSha256;
    ScoreModel model;
    /** Repeats, alternate endings and jumps expanded. */
    PlaybackTimeline expandedTimeline;
    /** Every bar once, in score order. */
    PlaybackTimeline flatTimeline;
    /** The sync points of the audio track placed on expandedTimeline / flatTimeline (standalone app only; else empty). */
    AudioSyncMap expandedSyncMap;
    AudioSyncMap flatSyncMap;
    /**
     * The tempo of expandedTimeline / flatTimeline: the sync points' tempo when the AudioSyncMap of that timeline is not
     * empty, otherwise the tempo changes of the score (see TempoMap).
     */
    TempoMap expandedTempoMap;
    TempoMap flatTempoMap;
    /** The metronome clicks of expandedTimeline / flatTimeline (standalone app only; empty otherwise, see below). */
    ClickSchedule expandedClicks;
    ClickSchedule flatClicks;
    std::vector<std::string> parserWarnings;
    std::vector<std::string> expansionWarnings;
    /** True when the repeat expansion hit one of its safety limits. */
    bool expansionTruncated = false;
    /**
     * A number that no other LoadedScore of this process has (counts up from 1 per build). Ties the audio of a score to
     * the score where an address could be reused (core::AudioTrackBuffer::scoreToken).
     */
    std::uint64_t loadId = 0;

    const PlaybackTimeline& timeline(bool expandRepeats) const noexcept
    {
        return expandRepeats ? expandedTimeline : flatTimeline;
    }

    const TempoMap& tempoMap(bool expandRepeats) const noexcept
    {
        return expandRepeats ? expandedTempoMap : flatTempoMap;
    }

    const AudioSyncMap& audioSyncMap(bool expandRepeats) const noexcept
    {
        return expandRepeats ? expandedSyncMap : flatSyncMap;
    }

    /** True when tempoMap(expandRepeats) is the tempo of the audio track's sync points. */
    bool tempoFromSyncPoints(bool expandRepeats) const noexcept
    {
        return !audioSyncMap(expandRepeats).empty();
    }

    const ClickSchedule& clickSchedule(bool expandRepeats) const noexcept
    {
        return expandRepeats ? expandedClicks : flatClicks;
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
 * tell the last case apart). `withTempoMaps` false leaves the tempo maps as constant 120 BPM maps and the click
 * schedules empty (the plugin build does not use them). `source` records where the bytes came from (see
 * LoadedScore::origin). Never throws.
 */
std::shared_ptr<const LoadedScore> buildLoadedScore(const juce::File& file, LoadResult&& result,
                                                    const CancellationToken* cancel = nullptr,
                                                    bool withTempoMaps = true, ScoreSource source = {});

} // namespace tss::core
