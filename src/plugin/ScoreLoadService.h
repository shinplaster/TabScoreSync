// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/CancellationToken.h"
#include "core/score/LoadedScore.h"

#include <atomic>
#include <memory>

#include <juce_events/juce_events.h>

namespace tss::plugin
{

/**
 * Loads .gp files on a background thread and publishes the result as an immutable
 * std::shared_ptr<const core::LoadedScore>.
 *
 * Threading: every public function except the destructor is for the message thread only. The
 * background job only reads its own copies of the arguments, runs core::loadScore() and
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
    /** `buildTempoMaps`: build the TempoMap of each timeline when loading (only the standalone app needs them). */
    explicit ScoreLoadService(bool buildTempoMaps);
    ~ScoreLoadService() override;

    /** Starts loading `file`. A previous score stays visible until the new one is ready. */
    void requestLoad(const juce::File& file);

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

private:
    struct Outcome
    {
        std::shared_ptr<const core::LoadedScore> score;
        juce::String errorText;
    };

    static Outcome runLoad(const juce::File& file, const core::CancellationToken& cancel, bool buildTempoMaps);
    /** Cancels the token of the load that is in flight (if any) and forgets it. Message thread. */
    void cancelRunningLoad();
    void finishLoad(std::uint64_t generation, Outcome outcome);

    std::shared_ptr<std::atomic<std::uint64_t>> latestGeneration;
    std::shared_ptr<core::CancellationToken> runningToken; // message thread; shared with the job
    std::shared_ptr<const core::LoadedScore> score;
    juce::String errorText;
    bool loading = false;
    const bool buildTempoMaps;

    // Declared last so the pool is destroyed (and its jobs finished) before the members above.
    juce::ThreadPool pool;

    JUCE_DECLARE_WEAK_REFERENCEABLE(ScoreLoadService)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ScoreLoadService)
};

} // namespace tss::plugin
