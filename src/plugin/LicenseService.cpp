// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "plugin/LicenseService.h"

#include "core/license/LicenseStatus.h"
#include "core/license/MachineHash.h"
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

// How long a thread that is blocked in a record read may delay the end of the process (as in the other services).
constexpr int kShutdownWaitMs = 4000;
// The records must have been read this long after start(), or the state becomes "records unavailable".
constexpr juce::uint32 kEvaluationWatchdogMs = 5000;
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
        startedAtMs = juce::Time::getMillisecondCounter();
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

core::license::LicenseStatus LicenseService::clockAdjustedLocked(const core::license::LicenseStatus& status) const
{
    // The later of the clock now and the clock at start: setting the clock back does not lengthen the trial.
    const auto next = core::license::advanceLicenseStatus(status, std::max(unixNow(), startedAtSeconds));
    return next.value_or(status);
}

void LicenseService::publish(const core::license::LicenseStatus& status)
{
    {
        std::lock_guard guard(stateMutex);
        state.evaluated = true;
        state.status = clockAdjustedLocked(status);
    }
    sendChangeMessage(); // delivered on the message thread
}

void LicenseService::timerCallback()
{
    bool changed = false;
    {
        std::lock_guard guard(stateMutex);
        if (!state.evaluated)
        {
            // The watchdog: another program may hold a record file open, which stalls the read for good. Show the
            // usual "records unavailable" state; a real result still replaces it.
            if (juce::Time::getMillisecondCounter() - startedAtMs >= kEvaluationWatchdogMs)
            {
                state.evaluated = true;
                state.status = core::license::storageUnavailableStatus();
                changed = true;
            }
        }
        else
        {
            // Evaluated: from now on only the trial clock (no I/O). A trial that ends while the app is open ends here.
            if (const auto next = core::license::advanceLicenseStatus(
                    state.status, std::max(unixNow(), startedAtSeconds)))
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
