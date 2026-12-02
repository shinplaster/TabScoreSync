// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/CancellationToken.h"
#include "core/gpif/LoadResult.h"
#include "core/score/LoadedScore.h"

#include <atomic>
#include <memory>

#include <juce_events/juce_events.h>

namespace tss::plugin
{

/**
 * What a restored state asks the service to load (Phase 3e). The file at the saved path wins; the copy embedded in the
 * state is the fallback. The whole decision runs in ONE background job (no stat on the message thread), see
 * core::decideAfterFileLoad().
 */
struct RestoreRequest
{
    /** Try `file` first. Only for a path that passed core::checkRestorePath() as Local (or that the user asked for). */
    bool tryFile = false;
    juce::File file;
    /** When the file cannot be loaded, show the embedded copy instead. */
    bool fallbackToEmbedded = false;
    /** How this restore was requested (becomes LoadedScore::requestKind). Defaults to the safe kind: a forgotten field
        can never make a restored file count as one the user opened (requestLoad() says UserOpen explicitly). */
    core::ScoreRequestKind kind = core::ScoreRequestKind::Restore;
    /** The embedded copy (the raw .gp bytes) and its SHA-256, or null / empty. */
    std::shared_ptr<const juce::MemoryBlock> embeddedBytes;
    juce::String embeddedSha256;
    /** A file name to show for the embedded score (LoadedScore::displayName; may be empty). Only a name: the embedded
        score never carries a path (a network path must not be reachable through it). */
    juce::String embeddedDisplayName;
    /** Shown as the notice when the embedded copy is used without the file having been tried (tryFile false). */
    juce::String embeddedNotice;
};

/**
 * Loads .gp files on a background thread and publishes the result as an immutable
 * std::shared_ptr<const core::LoadedScore>.
 *
 * Threading: every public function except the destructor is for the message thread only. The
 * background job only reads its own copies of the arguments, runs core::loadScoreFile() / core::loadScore() and
 * buildLoadedScore(), and hands the outcome back with MessageManager::callAsync().
 *
 * Staleness: every requestLoad() / clear() bumps a generation counter that lives in a shared_ptr
 * captured by the job. A queued job whose generation is outdated returns without loading; an
 * outcome that arrives after a newer request is dropped on the message thread.
 *
 * Cancellation: every request owns a core::CancellationToken that the job polls (archive reading,
 * parsing, repeat expansion). requestLoad(), clear(), fail() and the destructor cancel the token of
 * the running load, so a superseded or abandoned load stops within milliseconds instead of running
 * to the end. Only a blocking file system call cannot be interrupted.
 *
 * Lifetime: the callback holds a juce::WeakReference to this object (created on the message
 * thread), so a result that arrives after destruction is ignored. The destructor also invalidates
 * the generation, cancels the running job and waits (bounded, a few seconds) for it.
 *
 * The service broadcasts a change message whenever the score, the loading flag or the status text
 * changes.
 */
class ScoreLoadService final : public juce::ChangeBroadcaster
{
public:
    /**
     * `buildTempoMaps`: build the TempoMap of each timeline when loading (only the standalone app needs them).
     * `keepFileBytes`: keep the bytes (and their SHA-256) of a loaded file, for embedding (only the plugin build).
     */
    ScoreLoadService(bool buildTempoMaps, bool keepFileBytes);
    ~ScoreLoadService() override;

    /** Starts loading `file` (the user's choice). A previous score stays visible until the new one is ready. */
    void requestLoad(const juce::File& file);

    /** Starts a restore (see RestoreRequest). Like requestLoad(), a previous score stays until the new one is ready. */
    void requestRestore(RestoreRequest request);

    /** Drops the current score, the error text and any pending load. */
    void clear();

    /** Drops the current score and any pending load, and shows `text` as the error. */
    void fail(const juce::String& text);

    std::shared_ptr<const core::LoadedScore> getScore() const noexcept
    {
        return score;
    }

    bool isLoading() const noexcept
    {
        return loading;
    }

    /** User-visible text of the last failed load; empty when the last load succeeded or none ran. */
    const juce::String& getErrorText() const noexcept
    {
        return errorText;
    }

    /**
     * How many loads have failed for good so far (counts up; message thread). With getErrorKind() it lets a listener (the
     * diagnostic log) report each failure exactly once, however many change messages the broadcaster folds into one.
     */
    std::uint64_t getFailureCount() const noexcept
    {
        return failureCount;
    }

    /** The kind of the last failure counted by getFailureCount() (LoadError::InternalError for one without a load result,
        such as a rejected path). Only the kind: it never carries a file name or the text of an error message. */
    core::LoadError getErrorKind() const noexcept
    {
        return errorKind;
    }

    /**
     * Informational text about the last restore ("The score file has changed since the project was saved.", "Score
     * file not found: ... Showing the copy saved in the project."); empty when there is none. Not an error: a score
     * is shown.
     */
    const juce::String& getNoticeText() const noexcept
    {
        return noticeText;
    }

private:
    struct Outcome
    {
        std::shared_ptr<const core::LoadedScore> score;
        juce::String errorText;
        core::LoadError errorKind = core::LoadError::None; // meaningful when score is null and errorText is set
        juce::String noticeText;
    };

    static Outcome runRestore(const RestoreRequest& request, const core::CancellationToken& cancel,
                              bool buildTempoMaps, bool keepFileBytes);
    void startJob(RestoreRequest request);
    /** Cancels the token of the load that is in flight (if any) and forgets it. Message thread. */
    void cancelRunningLoad();
    void finishLoad(std::uint64_t generation, Outcome outcome);

    std::shared_ptr<std::atomic<std::uint64_t>> latestGeneration;
    std::shared_ptr<core::CancellationToken> runningToken; // message thread; shared with the job
    std::shared_ptr<const core::LoadedScore> score;
    juce::String errorText;
    core::LoadError errorKind = core::LoadError::None;
    std::uint64_t failureCount = 0;
    juce::String noticeText;
    bool loading = false;
    const bool buildTempoMaps;
    const bool keepFileBytes;

    // Declared last so the pool is destroyed (and its jobs finished) before the members above.
    juce::ThreadPool pool;

    JUCE_DECLARE_WEAK_REFERENCEABLE(ScoreLoadService)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ScoreLoadService)
};

} // namespace tss::plugin
