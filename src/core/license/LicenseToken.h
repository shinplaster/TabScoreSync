// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/license/Ed25519.h"
#include "core/license/MachineHash.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tss::core::license
{

/*
 * Signed tokens issued by the license server (format version 1).
 *
 * A token is the base64url text (no padding) of   body || Ed25519 signature (64 bytes)   where the signature covers
 * the whole body. Integers are little-endian. The server (a separate repository) builds the same bytes; the shared test
 * vectors are in tests/unit/license/token-vectors.json.
 *
 *   offset  size  field
 *   0       4     magic "TSST"
 *   4       1     format version (1)
 *   5       1     key id: which embedded public key verifies the signature
 *   6       1     kind: 1 = license, 2 = trial
 *   7       1     reserved, must be 0
 *   8       16    machine hash (MachineHash.h) of the computer the token is for
 *
 *   kind 1 (license)                         kind 2 (trial)
 *   24      8     issuedAt (Unix seconds)    24  8  trialStart (Unix seconds): the first day this computer was seen
 *   32      8     licenseId                  32  8  issuedAt (Unix seconds, server clock)
 *   40      8     activationId               40     end of body
 *   48      1     source (LicenseSource)
 *   49      1     product (1 = TabScoreSync)
 *   50      1     major version the license covers (1)
 *   51      1     flags (bit 0: not for resale)
 *   52      1     label length L (0..64)
 *   53      L     label: UTF-8 text for display, e.g. "Polar ****-E304DA"
 *
 * Tokens never expire: a license token stays valid offline for good (the app re-checks with the server now and then
 * and removes it only when the server says that the license was revoked or the activation removed).
 */

inline constexpr std::uint8_t kTokenFormatVersion = 1;
inline constexpr std::uint8_t kProductTabScoreSync = 1;
/** The major version of the app; a license token must cover at least this one. */
inline constexpr std::uint8_t kAppLicenseMajor = 1;
inline constexpr std::size_t kMaxTokenLabelBytes = 64;
/** Latest time (Unix seconds, 2100-01-01) that a token or a stored record may carry; keeps time arithmetic far from
 * overflow. */
inline constexpr std::int64_t kMaxTimestamp = 4'102'444'800;
/** Earliest plausible time (2026-01-01): a clock before it (a dead CMOS battery) counts as a clock set back. */
inline constexpr std::int64_t kMinPlausibleTimestamp = 1'767'225'600;
/** Upper bound of a token's text (a license token with the longest label is 181 bytes = 242 characters). */
inline constexpr std::size_t kMaxTokenTextLength = 512;

enum class TokenKind : std::uint8_t
{
    License = 1,
    Trial = 2
};

/** How the license was bought or given. */
enum class LicenseSource : std::uint8_t
{
    Polar = 1,      // a Polar license key
    BoothOrder = 2, // a BOOTH order number (the maker uploads the order list)
    IssuedKey = 3,  // a key that the maker issued by hand (BOOTH, reviewers, gifts)
    Offline = 4     // a token that the maker made for a computer without internet access
};

inline constexpr std::uint8_t kLicenseFlagNotForResale = 0x01;

struct LicenseClaims
{
    MachineHash machine{};
    std::int64_t issuedAt = 0;
    std::uint64_t licenseId = 0;
    std::uint64_t activationId = 0;
    LicenseSource source = LicenseSource::Polar;
    std::uint8_t product = kProductTabScoreSync;
    std::uint8_t majorVersion = kAppLicenseMajor;
    std::uint8_t flags = 0;
    std::string label;

    bool operator==(const LicenseClaims&) const = default;
};

struct TrialClaims
{
    MachineHash machine{};
    std::int64_t trialStart = 0;
    std::int64_t issuedAt = 0;

    bool operator==(const TrialClaims&) const = default;
};

/** A public key that the app trusts, with the id that tokens name it by. */
struct TrustedKey
{
    std::uint8_t id = 0;
    Ed25519PublicKey key{};
};

enum class TokenError
{
    None,
    Malformed,         // not base64url, wrong length, bad magic, reserved bits set, bad label
    UnsupportedFormat, // a format version this build does not know
    UnknownKey,        // no trusted key with the token's key id
    BadSignature,
    WrongKind,
    WrongMachine, // signed for another computer
    WrongProduct, // another product, or a major version this license does not cover
};

template<typename Claims> struct TokenCheck
{
    std::optional<Claims> claims; // set only when error == TokenError::None
    TokenError error = TokenError::Malformed;
    std::uint8_t keyId = 0;
};

/** The unsigned body of a token (the server signs these bytes). The label is cut to kMaxTokenLabelBytes. */
std::vector<std::uint8_t> encodeLicenseBody(std::uint8_t keyId, const LicenseClaims& claims);
std::vector<std::uint8_t> encodeTrialBody(std::uint8_t keyId, const TrialClaims& claims);

/** The token text without surrounding ASCII whitespace (spaces, tabs, line breaks), as it is verified and stored. */
std::string_view trimTokenText(std::string_view text) noexcept;

/** body || signature as base64url text. */
std::string encodeTokenText(std::span<const std::uint8_t> body, const Ed25519Signature& signature);

/**
 * Verifies a license token: format, a trusted key, the signature, the kind, the product and major version, and that it
 * was issued for `thisMachine`. Leading and trailing whitespace is ignored. Never throws.
 */
TokenCheck<LicenseClaims> verifyLicenseToken(std::string_view text, std::span<const TrustedKey> trustedKeys,
                                             const MachineHash& thisMachine) noexcept;

/** The same for a trial token. */
TokenCheck<TrialClaims> verifyTrialToken(std::string_view text, std::span<const TrustedKey> trustedKeys,
                                         const MachineHash& thisMachine) noexcept;

} // namespace tss::core::license
