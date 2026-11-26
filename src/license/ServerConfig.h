// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/license/LicenseToken.h"

#include <vector>

namespace tss::license
{

/**
 * The license server. This URL is built into every release and old releases keep using it, so it must never change
 * (decided 2026-11-26). A custom domain added later is an extra address of the same server, not a replacement.
 */
inline constexpr const char* kLicenseServerUrl = "https://api.tabscoresync.workers.dev";

/**
 * The public keys whose signatures the app accepts, by key id. The private keys exist only on the license server
 * (and in the maker's offline backup). A new key is added here with a new id; a retired key is removed.
 *
 * TODO(license PR 2): add the production key (id 1) when the server's key pair is generated. Until then no license or
 * trial token verifies, and the app runs on the local trial records alone.
 */
std::vector<core::license::TrustedKey> productTrustedKeys();

} // namespace tss::license
