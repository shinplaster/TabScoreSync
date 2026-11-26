// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace tss::core::license
{

inline constexpr std::size_t kEd25519PublicKeySize = 32;
inline constexpr std::size_t kEd25519SignatureSize = 64;
inline constexpr std::size_t kEd25519SeedSize = 32;

using Ed25519PublicKey = std::array<std::uint8_t, kEd25519PublicKeySize>;
using Ed25519Signature = std::array<std::uint8_t, kEd25519SignatureSize>;

/**
 * Checks an Ed25519 signature (RFC 8032, pure Ed25519 with SHA-512; Monocypher's crypto_ed25519_check). Returns true
 * only for a valid signature of exactly `message` by `publicKey`. Never throws.
 */
bool verifyEd25519(const Ed25519PublicKey& publicKey, std::span<const std::uint8_t> message,
                   const Ed25519Signature& signature) noexcept;

/**
 * False for a public key that must never be trusted: one of the 8 small-order points of the curve (in any of their
 * encodings, including all zero bytes), with which a signature check without the cofactor would accept forged
 * signatures. Used for the keys built into the app.
 */
bool isUsablePublicKey(const Ed25519PublicKey& publicKey) noexcept;

/**
 * Test and tooling helpers: derive the key pair of a 32-byte seed and sign with it. The app never signs anything (the
 * private keys live only on the license server); the unit tests use these to make tokens with throw-away test keys.
 */
Ed25519PublicKey ed25519PublicKeyFromSeed(const std::array<std::uint8_t, kEd25519SeedSize>& seed) noexcept;
Ed25519Signature signEd25519(const std::array<std::uint8_t, kEd25519SeedSize>& seed,
                             std::span<const std::uint8_t> message) noexcept;

} // namespace tss::core::license
