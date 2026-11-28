// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/CancellationToken.h"
#include "core/layout/FontMetrics.h"
#include "core/layout/LayoutEngine.h"
#include "core/layout/RecentLayouts.h"
#include "core/score/LoadedScore.h"

#include <atomic>
#include <cstdint>
#include <memory>

#include <juce_events/juce_events.h>

namespace tss::ui
{

/**
 * Computes the tab layout of a score on a background thread and publishes it as an immutable
 * std::shared_ptr<const core::LayoutResult>. Same pattern as plugin::ScoreLoadService.
 *
 * Threading: every public function except the destructor is for the message thread only. The job
 * reads only its own copies of the arguments (it keeps the score alive through a shared_ptr), runs
 * core::layoutScore() and hands the outcome back with MessageManager::callAsync().
 *
 * Requests: request() with `debounce` waits kDebounceMs for the last of a burst of requests (window
 * resizing) before it starts. Without it the layout starts at once (a new score). A new request
 * cancels the running layout through its CancellationToken and outdates the queued one through the
 * generation counter, so the result of an old request is never published.
 *
 * While a layout for the SAME score is being recomputed the previous result stays available (the
 * view keeps showing it); a different score clears it immediately, so a layout is never paired with
 * the wrong score.
 *
 * Lifetime: the callback holds a juce::WeakReference created on the message thread. The destructor
 * advances the generation, cancels the running job and waits for it (bounded).
 *
 * Failure: when a layout cannot be computed for a reason other than cancellation (out of memory), the
 * job reports it: busy ends, hasFailed() becomes true and the previous result (if any) is kept. The
 * next request with the same settings is NOT swallowed after a failure; it tries again.
 *
 * Recent widths (design of the practice panel, 6.3; of the standalone polish, 2.1): a result that a newer result of the
 * SAME score replaces is kept with its settings (core::RecentLayouts, three of them besides the current result: the
 * practice panel open or closed, times the window maximised or not). A request whose settings equal those of a kept
 * result (the panel was closed again, the window restored, so the width is one from before) swaps it in at once,
 * without a job; a request equal to the settings of the current result while another layout is running cancels that
 * layout. A different score or clear() drops them.
 *
 * The service is a ChangeBroadcaster: it sends a change message whenever the result or the busy
 * flag changes.
 */
class LayoutService final : public juce::ChangeBroadcaster, private juce::Timer
{
public:
    static constexpr int kDebounceMs = 100;

    LayoutService();
    ~LayoutService() override;

    /** Starts (or schedules) a layout of `score`. A null score clears everything. */
    void request(std::shared_ptr<const core::LoadedScore> score, const core::LayoutSettings& settings,
                 const core::FontMetrics& metrics, bool debounce);

    /** Drops the result and any pending or running layout. */
    void clear();

    /** The latest finished layout of the current score, or null. */
    std::shared_ptr<const core::LayoutResult> getResult() const noexcept
    {
        return result;
    }

    /** True from request() until its result (or its replacement) arrives. */
    bool isBusy() const noexcept
    {
        return busy;
    }

    /** True when the last layout failed (out of memory); cleared by the next request. */
    bool hasFailed() const noexcept
    {
        return failed;
    }

    /** The score the current result and the pending request belong to. */
    const std::shared_ptr<const core::LoadedScore>& getScore() const noexcept
    {
        return currentScore;
    }

    /** The settings of the latest request. */
    const core::LayoutSettings& getSettings() const noexcept
    {
        return requestedSettings;
    }

private:
    void timerCallback() override;
    void startJob();
    void cancelRunningJob();
    void finish(std::uint64_t generation, std::shared_ptr<const core::LayoutResult> outcome,
                const core::LayoutSettings& settings);
    /** Shows `layout` (laid out with `settings`) at once and ends whatever runs: the recent-widths cache. */
    void adoptCached(std::shared_ptr<const core::LayoutResult> layout, const core::LayoutSettings& settings);
    void finishFailed(std::uint64_t generation);

    std::shared_ptr<std::atomic<std::uint64_t>> latestGeneration;
    std::shared_ptr<core::CancellationToken> runningToken;

    std::shared_ptr<const core::LoadedScore> currentScore;
    core::LayoutSettings requestedSettings;
    core::FontMetrics requestedMetrics;
    std::shared_ptr<const core::LayoutResult> result;
    core::LayoutSettings resultSettings; // the settings `result` was laid out with
    // The results before the current one, of the same score (the recent-widths cache).
    core::RecentLayouts recent;
    bool busy = false;
    bool failed = false;

    // Declared last so the pool is destroyed (and its job finished) before the members above.
    juce::ThreadPool pool;

    JUCE_DECLARE_WEAK_REFERENCEABLE(LayoutService)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LayoutService)
};

} // namespace tss::ui
