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

bool isUsablePublicKey(const Ed25519PublicKey& publicKey) noexcept
{
    // The small-order points of edwards25519 (the 8 torsion points) as they are usually listed, without the sign bit;
    // a key equal to one of them with either sign bit is refused.
    static constexpr const char* kSmallOrder[] = {
        "0100000000000000000000000000000000000000000000000000000000000000",
        "ecffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f",
        "0000000000000000000000000000000000000000000000000000000000000000",
        "0000000000000000000000000000000000000000000000000000000000000080",
        "c7176a703d4dd84fba3c0b760d10670f2a2053fa2c39ccc64ec7fd7792ac037a",
        "26e8958fc2b227b045c3f489f2ef98f0d5dfac05d3c63339b13802886d53fc05",
        "edffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f",
        "eeffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f",
    };
    for (const auto* hex : kSmallOrder)
    {
        Ed25519PublicKey point{};
        for (std::size_t i = 0; i < point.size(); ++i)
        {
            const auto nibble = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
            point[i] = static_cast<std::uint8_t>((nibble(hex[2 * i]) << 4) | nibble(hex[2 * i + 1]));
        }
        auto withoutSign = publicKey;
        withoutSign[31] &= 0x7F;
        auto pointWithoutSign = point;
        pointWithoutSign[31] &= 0x7F;
        if (withoutSign == pointWithoutSign)
            return false;
    }
    return true;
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
