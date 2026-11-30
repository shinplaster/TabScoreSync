// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/license/LicenseToken.h"
#include "core/license/StoredRecords.h"

#include <cstdint>

namespace tss::core::license
{

/** A license token is re-checked with the server when its last check is older than this (30 days). */
inline constexpr std::int64_t kRefreshIntervalSeconds = 30 * 24 * 60 * 60;

/**
 * Which stored licenses count, and which of them are re-checked with the server. The decision follows the signed
 * `source` of the token, never the unsigned fields of the stored record: a record can be rebuilt by the user, a token
 * cannot.
 *
 *  - An Offline token (made by the maker for a computer without internet access) is verified locally for good and is
 *    never re-checked.
 *  - Any other token (Polar, BOOTH, issued key) belongs to a server-side license that can be refunded or deactivated,
 *    so it must be re-checked every kRefreshIntervalSeconds. That needs the credential that obtained it; a stored
 *    token without a usable credential cannot be re-checked and is not accepted as a license.
 */

/** True when the record holds what the server needs to re-check a license (a credential and its kind). */
bool hasRefreshCredential(const ActivationRecord& record) noexcept;

/** True when a verified license token may be used as a license given the record it is stored in (see above). */
bool licenseAccepted(const LicenseClaims& claims, const ActivationRecord& record) noexcept;

/**
 * True when the license must be re-checked with the server now: the token is not an Offline one, the record has a
 * credential, and the last check is 30 days or more ago. A last check outside (0, kMaxTimestamp], or more than a day
 * in the future of `now`, counts as due. Never overflows, whatever the record holds.
 */
bool refreshDue(const LicenseClaims& claims, const ActivationRecord& record, std::int64_t now) noexcept;

} // namespace tss::core::license
