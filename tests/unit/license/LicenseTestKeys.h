// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

// Throw-away keys and helpers for the license tests. These seeds are public test data: no build of the app trusts the
// keys made from them (the product trusts only the keys in src/license/ServerConfig.cpp).

#include "core/license/Ed25519.h"
#include "core/license/LicenseToken.h"

#include <array>
#include <cstdint>
#include <string>

namespace tss::test::license
{

using Seed = std::array<std::uint8_t, core::license::kEd25519SeedSize>;

/** Seed of the shared test vectors (tests/unit/license/token-vectors.json): bytes 0x01, 0x02, ..., 0x20. */
inline Seed vectorSeed()
{
    Seed seed{};
    for (std::size_t i = 0; i < seed.size(); ++i)
        seed[i] = static_cast<std::uint8_t>(i + 1);
    return seed;
}

/** A second, unrelated key: 0xA0, 0xA1, ... */
inline Seed otherSeed()
{
    Seed seed{};
    for (std::size_t i = 0; i < seed.size(); ++i)
        seed[i] = static_cast<std::uint8_t>(0xA0 + i);
    return seed;
}

inline constexpr std::uint8_t kVectorKeyId = 7;

inline core::license::TrustedKey trustedVectorKey()
{
    return {kVectorKeyId, core::license::ed25519PublicKeyFromSeed(vectorSeed())};
}

inline core::license::MachineHash machineA()
{
    core::license::MachineHash hash{};
    for (std::size_t i = 0; i < hash.size(); ++i)
        hash[i] = static_cast<std::uint8_t>(0x10 + i);
    return hash;
}

inline core::license::MachineHash machineB()
{
    core::license::MachineHash hash{};
    for (std::size_t i = 0; i < hash.size(); ++i)
        hash[i] = static_cast<std::uint8_t>(0xF0 - i);
    return hash;
}

inline std::string signLicense(const core::license::LicenseClaims& claims, const Seed& seed = vectorSeed(),
                               std::uint8_t keyId = kVectorKeyId)
{
    const auto body = core::license::encodeLicenseBody(keyId, claims);
    return core::license::encodeTokenText(body, core::license::signEd25519(seed, body));
}

inline std::string signTrial(const core::license::TrialClaims& claims, const Seed& seed = vectorSeed(),
                             std::uint8_t keyId = kVectorKeyId)
{
    const auto body = core::license::encodeTrialBody(keyId, claims);
    return core::license::encodeTokenText(body, core::license::signEd25519(seed, body));
}

inline core::license::LicenseClaims sampleLicense()
{
    core::license::LicenseClaims claims;
    claims.machine = machineA();
    claims.issuedAt = 1'795'000'000;
    claims.licenseId = 42;
    claims.activationId = 4242;
    claims.source = core::license::LicenseSource::Polar;
    claims.label = "Polar ****-E304DA";
    return claims;
}

/** A license of the server for a BOOTH order number (the credential that the tests use is "12345678"). */
inline core::license::LicenseClaims sampleBoothLicense()
{
    auto claims = sampleLicense();
    claims.source = core::license::LicenseSource::BoothOrder;
    claims.label = "BOOTH 1234****";
    return claims;
}

} // namespace tss::test::license
