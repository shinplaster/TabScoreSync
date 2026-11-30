// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/license/LicenseStatus.h"
#include "core/license/LicenseToken.h"
#include "core/license/StoredRecords.h"

#include <cstdint>

namespace tss::core::license
{

/** A license token is re-checked with the server when it was issued this long ago or longer (30 days). */
inline constexpr std::int64_t kRefreshIntervalSeconds = 30 * 24 * 60 * 60;

/**
 * Which stored licenses count, and which of them are re-checked with the server. The decision follows what the server
 * signed (the `source` and the `issuedAt` of the token), never the unsigned fields of the stored record: a record can
 * be rebuilt by the user (with a fresh `lastRefresh`, say), a token cannot.
 *
 *  - An Offline token (made by the maker for a computer without internet access) is verified locally for good and is
 *    never re-checked.
 *  - Any other token (Polar, BOOTH, issued key) belongs to a server-side license that can be refunded or deactivated,
 *    so it must be re-checked every kRefreshIntervalSeconds, counted from the signed issue time (the server issues a
 *    new token with every successful re-check). That needs the credential that obtained it; a stored token without a
 *    usable credential cannot be re-checked and is not accepted as a license.
 */

/**
 * True when the record holds what the server needs to re-check a license: a credential that is in the normalised form
 * of the kind the record names (what classifyLicenseInput makes of it). The server rejects anything else with
 * invalid_request, so a made-up credential would turn every re-check into an error that keeps the license alive.
 */
bool hasRefreshCredential(const ActivationRecord& record) noexcept;

/** True for the kind of credential that the server issues a token of this source for (never for Offline). */
bool credentialMatchesSource(LicenseInputKind kind, LicenseSource source) noexcept;

/**
 * True when the record can re-check a token of this source: the token is not an Offline one, the record has a usable
 * credential (hasRefreshCredential), and the kind of that credential is the one that the signed source names (a Polar
 * key for Polar, an order number for BoothOrder, an issued key for IssuedKey). A credential of another kind could not
 * be the one that obtained the token; the full binding (by the license id) needs the server to check it.
 */
bool canRefresh(const LicenseClaims& claims, const ActivationRecord& record) noexcept;

/** True when a verified license token may be used as a license given the record it is stored in (see above). */
bool licenseAccepted(const LicenseClaims& claims, const ActivationRecord& record) noexcept;

/**
 * True when the license must be re-checked with the server now: the token is not an Offline one, the record has a
 * usable credential, and the token was issued 30 days ago or more (kRefreshIntervalSeconds). An issue time outside
 * (0, kMaxTimestamp], or more than a day in the future of `now` (a clock set back), counts as due. Never overflows,
 * whatever the token and the clock hold.
 */
bool refreshDue(const LicenseClaims& claims, const ActivationRecord& record, std::int64_t now) noexcept;

/**
 * True when the app asks the server for a trial token at this start: during the trial, and also while the trial is
 * limited only because the clock is earlier than a time already seen (ClockSetBack). In the second case the server's
 * time may show that the local clock is right and the recorded times were wrong (see evaluateTrial). Never with a
 * license, never after the trial has ended, never when the records are unavailable, and not when the clock is before
 * kMinPlausibleTimestamp (TrialOutcome::clockImplausible: the server could not confirm it, and the request would pin
 * the server's first day while the user is limited).
 */
bool shouldCheckTrialOnline(const LicenseStatus& status) noexcept;

} // namespace tss::core::license
