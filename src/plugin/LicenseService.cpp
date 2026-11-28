// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "plugin/LicenseService.h"

#include "core/license/MachineHash.h"
#include "license/ServerConfig.h"

namespace tss::plugin
{

namespace
{

std::int64_t unixNow()
{
    return static_cast<std::int64_t>(juce::Time::currentTimeMillis() / 1000);
}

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
    // Ends a request in flight at once (it closes the connection), then waits for the job; nothing it uses is gone yet.
    transport->cancel();
    pool.removeAllJobs(true, -1);
}

void LicenseService::start()
{
    {
        std::lock_guard guard(stateMutex);
        if (started)
            return;
        started = true;
    }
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

void LicenseService::publish(const core::license::LicenseStatus& status)
{
    {
        std::lock_guard guard(stateMutex);
        state.evaluated = true;
        state.status = status;
    }
    sendChangeMessage(); // delivered on the message thread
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
                state.status = result.status;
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
