// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/license/LicenseStatus.h"
#include "license/LicenseSync.h"

#include <juce_events/juce_events.h>

#include <functional>
#include <memory>
#include <mutex>
#include <optional>

namespace tss::plugin
{

/**
 * The license state of this process, shared by every plugin instance and the standalone app's editor (hold it with
 * juce::SharedResourcePointer<LicenseService>). The processor holds one too, so that the state outlives a closed
 * editor. Construction reads only the computer's identity and starts the worker thread; the records are evaluated
 * when an editor calls start(), so a host that only scans the plugin starts no trial.
 *
 * All work (reading the records, which may wait for another process, and the server requests) runs on a thread of
 * its own. Listeners are told on the message thread (juce::ChangeBroadcaster) when the state changed. The audio
 * thread never touches it. Destruction cancels a request in flight and waits for the thread. The wait is bounded (up to
 * about 9.5 s, see kShutdownWaitMs in the .cpp): a read that another program blocks does not hold the host up for good.
 *
 * Two safety nets run on a message-thread timer, without any I/O:
 *  - a watchdog: when the records have not been read 10 s after start() (another program holds them; the decision is
 *    core::license::evaluationWatchdogDue), the state becomes "records unavailable" (limited, with the usual
 *    explanation) instead of staying unknown for the whole session; a real result that arrives later replaces it.
 *    Until then the start-up job is stuck, so Snapshot::recordsRead stays false and no activation is offered;
 *  - the trial clock: a process that stays open past the end of the trial becomes limited at that moment. The time it
 *    is measured against is core::license::sessionClockNow (the clock now, but never earlier than the clock at
 *    start() plus the monotonic time since), and the days left never increase, so setting the clock back after the
 *    start does not freeze or lengthen the trial.
 */
class LicenseService final
    : public juce::ChangeBroadcaster
    , private juce::Timer
{
public:
    LicenseService();
    ~LicenseService() override;

    /** The first call evaluates the records and does the automatic server traffic (LicenseSync::startup). */
    void start();

    struct Snapshot
    {
        /** False until the records were first read: the limits apply meanwhile (core::license::limitsApply), but
         * nothing is announced (no badge, no notice) so that a licensed user does not see a flash of "limited". */
        bool evaluated = false;
        /** False until the start-up job published its own result: the "records unavailable" state of the watchdog does
         * not count, because that job is still stuck and a job queued behind it would wait for good. */
        bool recordsRead = false;
        core::license::LicenseStatus status;
        bool busy = false;      // an activation or deactivation is running
        juce::String machineId; // this computer's machine hash for an offline activation request (empty without one)
    };
    Snapshot snapshot() const;
    /** The limited mode applies (true) or not (false); empty until the records were first read. Cheap (no copy). */
    std::optional<bool> limited() const;

    using ActionCallback = std::function<void(const license::LicenseSync::ActionResult&)>;
    /** Runs LicenseSync::activate in the background; `done` is called on the message thread. */
    void activate(const juce::String& input, ActionCallback done);
    /** Runs LicenseSync::deactivate in the background; `done` is called on the message thread. */
    void deactivate(ActionCallback done);

private:
    void run(std::function<license::LicenseSync::ActionResult()> work, ActionCallback done);
    void publish(const core::license::LicenseStatus& status);
    /** Milliseconds since start() by the monotonic clock (stateMutex held). */
    std::int64_t elapsedMsLocked() const;
    /** Moves the status on to the trial clock (stateMutex held). */
    core::license::LicenseStatus clockAdjustedLocked(const core::license::LicenseStatus& status) const;
    void timerCallback() override;

    std::unique_ptr<license::LicenseManager> manager;
    std::unique_ptr<license::LicenseTransport> transport;
    std::unique_ptr<license::LicenseSync> sync;

    mutable std::mutex stateMutex;
    Snapshot state;
    bool started = false;
    std::int64_t startedAtSeconds = 0; // the clock at start() (Unix seconds)
    double startedAtHiResMs = 0.0; // the high-resolution millisecond counter at start() (monotonic, 64 bit)
    juce::WeakReference<LicenseService> selfReference;

    // Declared after everything its jobs use, so that it is destroyed (and its thread joined) before them.
    juce::ThreadPool pool{juce::ThreadPoolOptions{}.withThreadName("TabScoreSync license").withNumberOfThreads(1)};

    JUCE_DECLARE_WEAK_REFERENCEABLE(LicenseService)
    JUCE_DECLARE_NON_COPYABLE(LicenseService)
};

} // namespace tss::plugin
