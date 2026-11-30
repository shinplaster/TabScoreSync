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
 * thread never touches it. Destruction cancels a request in flight and waits for the thread (a bounded wait: a read
 * that another program blocks does not hold the host up at exit).
 *
 * Two safety nets run on a message-thread timer, without any I/O:
 *  - a watchdog: when the records have not been read a few seconds after start() (another program holds them), the
 *    state becomes "records unavailable" (limited, with the usual explanation) instead of staying unknown for the
 *    whole session; a real result that arrives later replaces it;
 *  - the trial clock: a process that stays open past the end of the trial becomes limited at that moment (measured
 *    with max(the clock now, the clock at start()), so setting the clock back does not lengthen the trial).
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
    juce::uint32 startedAtMs = 0; // the millisecond counter at start()
    juce::WeakReference<LicenseService> selfReference;

    // Declared after everything its jobs use, so that it is destroyed (and its thread joined) before them.
    juce::ThreadPool pool{juce::ThreadPoolOptions{}.withThreadName("TabScoreSync license").withNumberOfThreads(1)};

    JUCE_DECLARE_WEAK_REFERENCEABLE(LicenseService)
    JUCE_DECLARE_NON_COPYABLE(LicenseService)
};

} // namespace tss::plugin
