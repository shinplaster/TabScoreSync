// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "plugin/LicenseService.h"

#include "core/license/LicenseStatus.h"
#include "core/license/MachineHash.h"
#include "core/license/SessionPolicy.h"
#include "license/ServerConfig.h"

#include <algorithm>

namespace tss::plugin
{

namespace
{

std::int64_t unixNow()
{
    return static_cast<std::int64_t>(juce::Time::currentTimeMillis() / 1000);
}

// The first wait of the destructor for a job that is blocked in a record read (as in the other services). JUCE's
// ThreadPool then waits longer: removeAllJobs() waits this long, the pool's own destructor calls removeAllJobs() again
// (up to 5 s) and stops the thread (up to 0.5 s) before it ends it. A host can therefore be held up by about 9.5 s at
// most when another program blocks a record read.
constexpr int kShutdownWaitMs = 4000;
// How often the timer looks at the watchdog until the records were read, and at the trial clock afterwards.
constexpr int kWatchdogTickMs = 1000;
constexpr int kClockTickMs = 30'000;

} // namespace

LicenseService::LicenseService()
{
    auto environment = license::productLicenseEnvironment();
    if (environment.machine)
        state.machineId = core::license::machineHashDisplayText(*environment.machine);
    manager = std::make_unique<license::LicenseManager>(std::move(environment));
    transport = license::makeHttpTransport(license::licenseServerUrl());
    sync = std::make_unique<license::LicenseSync>(*manager, *transport, unixNow);
    // Made here, on the message thread: creating the first weak reference is not thread-safe.
    selfReference = this;
}

LicenseService::~LicenseService()
{
    stopTimer();
    // Ends a request in flight at once (it closes the connection), then waits for the job; nothing it uses is gone yet.
    // The wait is bounded: a record read that another program blocks cannot be cancelled, and must not hold up the
    // host at exit (the thread pool ends such a job's thread when its own destructor runs).
    transport->cancel();
    pool.removeAllJobs(true, kShutdownWaitMs);
}

void LicenseService::start()
{
    {
        std::lock_guard guard(stateMutex);
        if (started)
            return;
        started = true;
        startedAtSeconds = unixNow();
        startedAtHiResMs = juce::Time::getMillisecondCounterHiRes();
    }
    startTimer(kWatchdogTickMs); // start() is called on the message thread (the editor's constructor)
    pool.addJob(
        [this]
        {
            // The local result first (the UI need not wait for the network), then the result after the server.
            const auto status = sync->startup([this](const auto& local) { publish(local); });
            publish(status);
        });
}

LicenseService::Snapshot LicenseService::snapshot() const
{
    std::lock_guard guard(stateMutex);
    return state;
}

std::optional<bool> LicenseService::limited() const
{
    std::lock_guard guard(stateMutex);
    if (!state.evaluated)
        return std::nullopt;
    return !state.status.unlimited();
}

std::int64_t LicenseService::elapsedMsLocked() const
{
    // A 64-bit monotonic clock (it does not wrap and does not follow the system clock being set back).
    return static_cast<std::int64_t>(juce::Time::getMillisecondCounterHiRes() - startedAtHiResMs);
}

core::license::LicenseStatus LicenseService::clockAdjustedLocked(const core::license::LicenseStatus& status) const
{
    // The clock now, but never earlier than the clock at start plus the time that has passed since: setting the clock
    // back after the start does not freeze or lengthen the trial (and the days left never increase).
    const auto next = core::license::advanceLicenseStatus(
        status, core::license::sessionClockNow(unixNow(), startedAtSeconds, elapsedMsLocked()));
    return next.value_or(status);
}

void LicenseService::publish(const core::license::LicenseStatus& status)
{
    {
        std::lock_guard guard(stateMutex);
        state.evaluated = true;
        state.recordsRead = true; // the start-up job published its own result (not the watchdog's)
        state.status = clockAdjustedLocked(status);
    }
    sendChangeMessage(); // delivered on the message thread
}

void LicenseService::timerCallback()
{
    bool changed = false;
    {
        std::lock_guard guard(stateMutex);
        if (core::license::evaluationWatchdogDue(state.evaluated, elapsedMsLocked()))
        {
            // The watchdog: another program may hold a record file open, which stalls the read for good. Show the
            // usual "records unavailable" state; a real result still replaces it. The start-up job is still stuck
            // then (recordsRead stays false), so an activation, which would queue behind it, is not offered.
            state.evaluated = true;
            state.status = core::license::storageUnavailableStatus();
            changed = true;
        }
        else if (state.evaluated)
        {
            // Evaluated: from now on only the trial clock (no I/O). A trial that ends while the app is open ends here.
            if (const auto next = core::license::advanceLicenseStatus(
                    state.status, core::license::sessionClockNow(unixNow(), startedAtSeconds, elapsedMsLocked())))
            {
                state.status = *next;
                changed = true;
            }
        }
        if (state.evaluated)
            startTimer(kClockTickMs);
    }
    if (changed)
        sendChangeMessage();
}

void LicenseService::run(std::function<license::LicenseSync::ActionResult()> work, ActionCallback done)
{
    {
        std::lock_guard guard(stateMutex);
        state.busy = true;
    }
    sendChangeMessage();
    pool.addJob(
        [this, work = std::move(work), done = std::move(done)]
        {
            const auto result = work();
            {
                std::lock_guard guard(stateMutex);
                state.busy = false;
                state.evaluated = true;
                state.recordsRead = true; // the job ran after the start-up job, which has finished
                state.status = clockAdjustedLocked(result.status);
            }
            juce::MessageManager::callAsync(
                [self = selfReference, done, result]
                {
                    if (self == nullptr)
                        return;
                    if (done)
                        done(result);
                    self->sendChangeMessage();
                });
        });
}

void LicenseService::activate(const juce::String& input, ActionCallback done)
{
    run([this, text = input.toStdString()] { return sync->activate(text); }, std::move(done));
}

void LicenseService::deactivate(ActionCallback done)
{
    run([this] { return sync->deactivate(); }, std::move(done));
}

} // namespace tss::plugin
