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
 * The server this build talks to: kLicenseServerUrl, or a local development server (`wrangler dev`) in a build
 * configured with -DTSS_LICENSE_SERVER=dev, or the staging server with -DTSS_LICENSE_SERVER=staging. The dev build
 * trusts only the development key, so neither build accepts the other's tokens. There is no switch at run time.
 */
const char* licenseServerUrl() noexcept;

/**
 * The public keys whose signatures the app accepts, by key id. The private keys exist only on the license server
 * (and in the maker's offline backup). A new key is added here with a new id; a retired key is removed.
 */
std::vector<core::license::TrustedKey> productTrustedKeys();

} // namespace tss::license
