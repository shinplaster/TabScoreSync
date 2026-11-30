// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/license/RefreshPolicy.h"
#include "license/LicenseClient.h"
#include "license/LicenseManager.h"

#include <cstdint>
#include <functional>
#include <string>

namespace tss::license
{

using core::license::kRefreshIntervalSeconds;

/**
 * What the app does with the license server, on top of LicenseManager. Blocking calls: run them on a background
 * thread (see plugin/LicenseService).
 *
 * Automatic traffic (decided 2026-11-26): during the trial, one trial check per start (the server's signed first day
 * and its clock pin the trial; restoring old records and setting the clock back then shows up); the same check while the
 * trial is limited only because the clock looks set back (the server's time can show that the local clock is right, see
 * core::license::evaluateTrial); with a license of the server, one re-check every 30 days counted from the signed issue
 * time of its token. Nothing else: after the trial without a license nothing is sent, except in the ClockSetBack case
 * above (and not even then when the clock is before 2026, see shouldCheckTrialOnline). Every failure to reach the
 * server is ignored: nothing changes and the next start tries again.
 */
class LicenseSync
{
public:
    LicenseSync(LicenseManager& manager, LicenseTransport& transport, std::function<std::int64_t()> now);

    /**
     * Evaluates the local records, then does the automatic traffic described above. `evaluated` (optional) is called
     * with the local result before any request, so that the UI does not wait for the network.
     */
    core::license::LicenseStatus
    startup(const std::function<void(const core::license::LicenseStatus&)>& evaluated = {});

    enum class ActionError
    {
        None,
        InvalidInput, // not a key, an order number or a token
        NotFound,     // unknown key or order (a BOOTH order may not be registered yet)
        LimitReached, // already on the maximum number of computers
        Revoked,
        RateLimited,
        Unavailable, // the server could not be reached
        Rejected,    // the server's token did not verify for this computer (should not happen)
        NotOfflineToken, // a pasted token that the server issued: it must be activated with its key or order number
        StorageFailed,
        NoMachineIdentity
    };

    struct ActionResult
    {
        ActionError error = ActionError::None;
        core::license::LicenseInputKind kind = core::license::LicenseInputKind::Invalid;
        core::license::LicenseStatus status;
    };

    /**
     * Activates this computer with what the user entered: a Polar key, an issued key or a BOOTH order number (checked
     * with the server), or a license token that the maker made for a computer without internet access (verified here).
     * A pasted token is accepted only when it is such an offline one (its signed source says so); a token that the
     * server issued for a key would never be re-checked, so it is refused (NotOfflineToken).
     */
    ActionResult activate(const std::string& input);

    /** Removes the license of this computer, on the server first (frees one of the computers of the license). */
    ActionResult deactivate();

private:
    juce::var request(std::initializer_list<std::pair<const char*, juce::var>> fields) const;
    ActionError fromServerError(const juce::String& code) const;
    ActionError fromStoreResult(LicenseManager::StoreResult result) const;

    LicenseManager& manager;
    LicenseTransport& transport;
    std::function<std::int64_t()> now;
};

} // namespace tss::license
