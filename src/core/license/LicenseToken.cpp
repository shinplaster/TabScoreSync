// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/license/LicenseToken.h"

#include "core/license/ByteCodec.h"

#include <juce_core/juce_core.h>

#include <algorithm>

namespace tss::core::license
{

namespace
{

constexpr std::uint8_t kMagic[4] = {'T', 'S', 'S', 'T'};
constexpr std::size_t kHeaderSize = 8 + kMachineHashSize; // magic, version, key id, kind, reserved, machine
constexpr std::size_t kLicenseFixedSize = kHeaderSize + 8 + 8 + 8 + 5; // up to and including the label length
constexpr std::size_t kTrialBodySize = kHeaderSize + 8 + 8;

/** Cuts UTF-8 text to at most `maxBytes` without splitting a character. */
std::string cutUtf8(const std::string& text, std::size_t maxBytes)
{
    if (text.size() <= maxBytes)
        return text;
    std::size_t end = maxBytes;
    // Step back over continuation bytes (10xxxxxx) to the start of the character that would be split.
    while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80)
        --end;
    return text.substr(0, end);
}

bool isAcceptableLabel(const std::string& label)
{
    if (label.size() > kMaxTokenLabelBytes)
        return false;
    if (!juce::CharPointer_UTF8::isValidString(label.data(), static_cast<int>(label.size())))
        return false;
    // No control characters (the label is drawn in the UI as one line).
    return std::none_of(label.begin(), label.end(),
                        [](char c)
                        {
                            const auto u = static_cast<unsigned char>(c);
                            return u < 0x20 || u == 0x7F;
                        });
}

void writeHeader(ByteWriter& out, std::uint8_t keyId, TokenKind kind, const MachineHash& machine)
{
    out.raw(kMagic);
    out.u8(kTokenFormatVersion);
    out.u8(keyId);
    out.u8(static_cast<std::uint8_t>(kind));
    out.u8(0);
    out.raw(machine);
}

struct Envelope
{
    std::vector<std::uint8_t> body;
    Ed25519Signature signature{};
};

/** Decodes the text and splits it into body and signature. */
std::optional<Envelope> openEnvelope(std::string_view text)
{
    // Byte-wise: the text is not assumed to be NUL-terminated, and any byte outside the alphabet (an embedded NUL
    // included) makes the decoding fail, so exactly one text form is accepted per token.
    const auto trimmed = trimTokenText(text);
    if (trimmed.empty() || trimmed.size() > kMaxTokenTextLength)
        return std::nullopt;
    const auto decoded = base64UrlDecode(trimmed);
    if (!decoded || decoded->size() < kHeaderSize + kEd25519SignatureSize)
        return std::nullopt;
    Envelope envelope;
    const auto bodySize = decoded->size() - kEd25519SignatureSize;
    envelope.body.assign(decoded->begin(), decoded->begin() + static_cast<std::ptrdiff_t>(bodySize));
    std::copy(decoded->begin() + static_cast<std::ptrdiff_t>(bodySize), decoded->end(), envelope.signature.begin());
    return envelope;
}

struct Header
{
    std::uint8_t version = 0;
    std::uint8_t keyId = 0;
    std::uint8_t kind = 0;
    std::uint8_t reserved = 0;
    MachineHash machine{};
    bool magicOk = false;
};

Header readHeader(ByteReader& in)
{
    Header header;
    std::uint8_t magic[4]{};
    in.raw(magic);
    header.magicOk = std::equal(std::begin(magic), std::end(magic), std::begin(kMagic));
    header.version = in.u8();
    header.keyId = in.u8();
    header.kind = in.u8();
    header.reserved = in.u8();
    in.raw(header.machine);
    return header;
}

/**
 * The checks every token kind shares, in an order that never reveals more than needed: format first, then the key and
 * the signature, and only then the claims inside.
 */
TokenError checkEnvelope(const Envelope& envelope, const Header& header, TokenKind expectedKind,
                         std::span<const TrustedKey> trustedKeys)
{
    if (!header.magicOk || header.reserved != 0)
        return TokenError::Malformed;
    if (header.version != kTokenFormatVersion)
        return TokenError::UnsupportedFormat;
    const auto key =
        std::find_if(trustedKeys.begin(), trustedKeys.end(), [&](const TrustedKey& k) { return k.id == header.keyId; });
    if (key == trustedKeys.end())
        return TokenError::UnknownKey;
    if (!verifyEd25519(key->key, envelope.body, envelope.signature))
        return TokenError::BadSignature;
    if (header.kind != static_cast<std::uint8_t>(expectedKind))
        return TokenError::WrongKind;
    return TokenError::None;
}

bool inTimeRange(std::int64_t t) noexcept
{
    return t > 0 && t <= kMaxTimestamp;
}

} // namespace

std::string_view trimTokenText(std::string_view text) noexcept
{
    const auto isSpace = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    while (!text.empty() && isSpace(text.front()))
        text.remove_prefix(1);
    while (!text.empty() && isSpace(text.back()))
        text.remove_suffix(1);
    return text;
}

std::vector<std::uint8_t> encodeLicenseBody(std::uint8_t keyId, const LicenseClaims& claims)
{
    ByteWriter out;
    writeHeader(out, keyId, TokenKind::License, claims.machine);
    out.i64(claims.issuedAt);
    out.u64(claims.licenseId);
    out.u64(claims.activationId);
    out.u8(static_cast<std::uint8_t>(claims.source));
    out.u8(claims.product);
    out.u8(claims.majorVersion);
    out.u8(claims.flags);
    const auto label = cutUtf8(claims.label, kMaxTokenLabelBytes);
    out.u8(static_cast<std::uint8_t>(label.size()));
    out.raw(std::span(reinterpret_cast<const std::uint8_t*>(label.data()), label.size()));
    return out.take();
}

std::vector<std::uint8_t> encodeTrialBody(std::uint8_t keyId, const TrialClaims& claims)
{
    ByteWriter out;
    writeHeader(out, keyId, TokenKind::Trial, claims.machine);
    out.i64(claims.trialStart);
    out.i64(claims.issuedAt);
    return out.take();
}

std::string encodeTokenText(std::span<const std::uint8_t> body, const Ed25519Signature& signature)
{
    std::vector<std::uint8_t> bytes(body.begin(), body.end());
    bytes.insert(bytes.end(), signature.begin(), signature.end());
    return base64UrlEncode(bytes);
}

TokenCheck<LicenseClaims> verifyLicenseToken(std::string_view text, std::span<const TrustedKey> trustedKeys,
                                             const MachineHash& thisMachine) noexcept
{
    TokenCheck<LicenseClaims> result;
    try
    {
        const auto envelope = openEnvelope(text);
        if (!envelope)
            return result;
        ByteReader in(envelope->body);
        const auto header = readHeader(in);
        result.keyId = header.keyId;
        if (!in.ok())
            return result;
        result.error = checkEnvelope(*envelope, header, TokenKind::License, trustedKeys);
        if (result.error != TokenError::None)
            return result;

        LicenseClaims claims;
        claims.machine = header.machine;
        claims.issuedAt = in.i64();
        claims.licenseId = in.u64();
        claims.activationId = in.u64();
        const auto source = in.u8();
        claims.product = in.u8();
        claims.majorVersion = in.u8();
        claims.flags = in.u8();
        const auto labelLength = in.u8();
        std::string label(labelLength, '\0');
        in.raw(std::span(reinterpret_cast<std::uint8_t*>(label.data()), label.size()));
        claims.label = std::move(label);

        // The body must end exactly after the label, and every field must be in range.
        if (!in.ok() || in.remaining() != 0 || envelope->body.size() != kLicenseFixedSize + labelLength ||
            source < static_cast<std::uint8_t>(LicenseSource::Polar) ||
            source > static_cast<std::uint8_t>(LicenseSource::Offline) || !isAcceptableLabel(claims.label) ||
            !inTimeRange(claims.issuedAt))
        {
            result.error = TokenError::Malformed;
            return result;
        }
        claims.source = static_cast<LicenseSource>(source);
        if (claims.product != kProductTabScoreSync || claims.majorVersion < kAppLicenseMajor)
        {
            result.error = TokenError::WrongProduct;
            return result;
        }
        if (claims.machine != thisMachine)
        {
            result.error = TokenError::WrongMachine;
            return result;
        }
        result.claims = std::move(claims);
        return result;
    }
    catch (...)
    {
        result.claims.reset();
        result.error = TokenError::Malformed;
        return result;
    }
}

TokenCheck<TrialClaims> verifyTrialToken(std::string_view text, std::span<const TrustedKey> trustedKeys,
                                         const MachineHash& thisMachine) noexcept
{
    TokenCheck<TrialClaims> result;
    try
    {
        const auto envelope = openEnvelope(text);
        if (!envelope)
            return result;
        ByteReader in(envelope->body);
        const auto header = readHeader(in);
        result.keyId = header.keyId;
        if (!in.ok())
            return result;
        result.error = checkEnvelope(*envelope, header, TokenKind::Trial, trustedKeys);
        if (result.error != TokenError::None)
            return result;

        TrialClaims claims;
        claims.machine = header.machine;
        claims.trialStart = in.i64();
        claims.issuedAt = in.i64();
        if (!in.ok() || in.remaining() != 0 || envelope->body.size() != kTrialBodySize ||
            !inTimeRange(claims.trialStart) || !inTimeRange(claims.issuedAt) || claims.issuedAt < claims.trialStart)
        {
            result.error = TokenError::Malformed;
            return result;
        }
        if (claims.machine != thisMachine)
        {
            result.error = TokenError::WrongMachine;
            return result;
        }
        result.claims = claims;
        return result;
    }
    catch (...)
    {
        result.claims.reset();
        result.error = TokenError::Malformed;
        return result;
    }
}

} // namespace tss::core::license
