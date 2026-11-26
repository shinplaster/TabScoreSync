// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/license/Ed25519.h"

#include <monocypher-ed25519.h>
#include <monocypher.h>

namespace tss::core::license
{

bool verifyEd25519(const Ed25519PublicKey& publicKey, std::span<const std::uint8_t> message,
                   const Ed25519Signature& signature) noexcept
{
    return crypto_ed25519_check(signature.data(), publicKey.data(), message.data(), message.size()) == 0;
}

Ed25519PublicKey ed25519PublicKeyFromSeed(const std::array<std::uint8_t, kEd25519SeedSize>& seed) noexcept
{
    // crypto_ed25519_key_pair wipes the seed it is given, so it gets a copy.
    auto seedCopy = seed;
    std::uint8_t secretKey[64];
    Ed25519PublicKey publicKey{};
    crypto_ed25519_key_pair(secretKey, publicKey.data(), seedCopy.data());
    crypto_wipe(secretKey, sizeof(secretKey));
    return publicKey;
}

Ed25519Signature signEd25519(const std::array<std::uint8_t, kEd25519SeedSize>& seed,
                             std::span<const std::uint8_t> message) noexcept
{
    auto seedCopy = seed;
    std::uint8_t secretKey[64];
    std::uint8_t publicKey[32];
    crypto_ed25519_key_pair(secretKey, publicKey, seedCopy.data());
    Ed25519Signature signature{};
    crypto_ed25519_sign(signature.data(), secretKey, message.data(), message.size());
    crypto_wipe(secretKey, sizeof(secretKey));
    return signature;
}

} // namespace tss::core::license
