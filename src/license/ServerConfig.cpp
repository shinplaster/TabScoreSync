// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "license/ServerConfig.h"

#include "core/license/ByteCodec.h"

#include <algorithm>
#include <optional>

namespace tss::license
{

namespace
{

/**
 * A trusted key from its hex text, or nothing when the text is not 32 bytes of hex or is a degenerate key (all zero
 * bytes, a small-order point that would make signatures forgeable): a typo must never become a trusted key.
 */
[[maybe_unused]] std::optional<core::license::TrustedKey> keyFromHex(std::uint8_t id, std::string_view hex)
{
    const auto bytes = core::license::fromHex(hex);
    core::license::TrustedKey key;
    key.id = id;
    if (!bytes || bytes->size() != key.key.size())
        return std::nullopt;
    std::copy(bytes->begin(), bytes->end(), key.key.begin());
    if (!core::license::isUsablePublicKey(key.key))
        return std::nullopt;
    return key;
}

/** The keys that parsed (see keyFromHex). */
[[maybe_unused]] std::vector<core::license::TrustedKey>
keys(std::initializer_list<std::optional<core::license::TrustedKey>> list)
{
    std::vector<core::license::TrustedKey> out;
    for (const auto& key : list)
        if (key)
            out.push_back(*key);
    return out;
}

} // namespace

const char* licenseServerUrl() noexcept
{
#if TSS_LICENSE_STAGING_SERVER
    return "https://api-staging.tabscoresync.workers.dev";
#elif TSS_LICENSE_DEV_SERVER
    return "http://127.0.0.1:8787";
#else
    return kLicenseServerUrl;
#endif
}

std::vector<core::license::TrustedKey> productTrustedKeys()
{
#if TSS_LICENSE_DEV_SERVER
    // Development key (id 0) of the local license server; its private key is on the maker's computer only.
    return keys({keyFromHex(0, "afd5d199842a2adbca8342edbe75489abf31f2c876bcac673c2842a0d4656013")});
#else
    // Production key (id 1) of the license server (generated 2026-11-26; the private key is a Cloudflare secret and
    // in the maker's password manager only).
    return keys({keyFromHex(1, "1af997883c3789d8a61c5cd9ee436afe9884c2ebad2e1089bc8bb8e58925a362")});
#endif
}

} // namespace tss::license
