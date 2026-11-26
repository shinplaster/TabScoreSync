// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "LicenseTestKeys.h"

#include "core/license/ByteCodec.h"
#include "core/license/Ed25519.h"
#include "core/license/LicenseToken.h"

#include <catch2/catch_test_macros.hpp>

#include <juce_core/juce_core.h>

#include <iostream>
#include <limits>
#include <string>
#include <vector>

using namespace tss::core::license;
using namespace tss::test::license;

namespace
{

std::vector<std::uint8_t> hex(std::string_view text)
{
    auto bytes = fromHex(text);
    REQUIRE(bytes.has_value());
    return *bytes;
}

template<std::size_t N> std::array<std::uint8_t, N> hexArray(std::string_view text)
{
    const auto bytes = hex(text);
    REQUIRE(bytes.size() == N);
    std::array<std::uint8_t, N> out{};
    std::copy(bytes.begin(), bytes.end(), out.begin());
    return out;
}

/** Flips one bit of the decoded token and re-encodes it. */
std::string flipBit(const std::string& token, std::size_t byteIndex, int bit)
{
    auto bytes = base64UrlDecode(token);
    REQUIRE(bytes.has_value());
    REQUIRE(byteIndex < bytes->size());
    (*bytes)[byteIndex] ^= static_cast<std::uint8_t>(1u << bit);
    return base64UrlEncode(*bytes);
}

std::vector<TrustedKey> trusted()
{
    return {trustedVectorKey()};
}

} // namespace

TEST_CASE("Ed25519: RFC 8032 test vectors", "[license][ed25519]")
{
    // RFC 8032 section 7.1, TEST 1 (empty message) and TEST 2 (one byte).
    {
        const auto seed = hexArray<32>("9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60");
        const auto publicKey = hexArray<32>("d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a");
        const auto signature =
            hexArray<64>("e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555fb8821590a3"
                         "3bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b");
        CHECK(ed25519PublicKeyFromSeed(seed) == publicKey);
        CHECK(signEd25519(seed, {}) == signature);
        CHECK(verifyEd25519(publicKey, {}, signature));
    }
    {
        const auto seed = hexArray<32>("4ccd089b28ff96da9db6c346ec114e0f5b8a319f35aba624da8cf6ed4fb8a6fb");
        const auto publicKey = hexArray<32>("3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c");
        const auto signature =
            hexArray<64>("92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da085ac1e43e15"
                         "996e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00");
        const std::vector<std::uint8_t> message{0x72};
        CHECK(ed25519PublicKeyFromSeed(seed) == publicKey);
        CHECK(signEd25519(seed, message) == signature);
        CHECK(verifyEd25519(publicKey, message, signature));

        auto badSignature = signature;
        badSignature[10] ^= 0x01;
        CHECK_FALSE(verifyEd25519(publicKey, message, badSignature));
        const std::vector<std::uint8_t> otherMessage{0x73};
        CHECK_FALSE(verifyEd25519(publicKey, otherMessage, signature));
    }
}

TEST_CASE("base64url: strict round trip", "[license][codec]")
{
    for (std::size_t n = 0; n < 40; ++n)
    {
        std::vector<std::uint8_t> data(n);
        for (std::size_t i = 0; i < n; ++i)
            data[i] = static_cast<std::uint8_t>(i * 37 + 11);
        const auto text = base64UrlEncode(data);
        CHECK(text.find('=') == std::string::npos);
        const auto back = base64UrlDecode(text);
        REQUIRE(back.has_value());
        CHECK(*back == data);
    }
    CHECK(base64UrlEncode(std::vector<std::uint8_t>{0xFB, 0xFF}) == "-_8");
    CHECK_FALSE(base64UrlDecode("AA==").has_value()); // padding
    CHECK_FALSE(base64UrlDecode("A").has_value());    // impossible length
    CHECK_FALSE(base64UrlDecode("AB").has_value());   // non-zero leftover bits
    CHECK_FALSE(base64UrlDecode("A+/A").has_value()); // standard alphabet
    CHECK_FALSE(base64UrlDecode("AA AA").has_value());
    CHECK(base64UrlDecode("AA").has_value());
}

TEST_CASE("License token: sign, encode and verify", "[license][token]")
{
    const auto claims = sampleLicense();
    const auto token = signLicense(claims);
    CHECK(token.size() <= kMaxTokenTextLength);

    const auto check = verifyLicenseToken(token, trusted(), machineA());
    REQUIRE(check.error == TokenError::None);
    REQUIRE(check.claims.has_value());
    CHECK(*check.claims == claims);
    CHECK(check.keyId == kVectorKeyId);

    // Surrounding whitespace (a pasted token) is fine.
    CHECK(verifyLicenseToken("  " + token + "\r\n", trusted(), machineA()).claims.has_value());
}

TEST_CASE("License token: every changed bit is rejected", "[license][token]")
{
    const auto token = signLicense(sampleLicense());
    const auto size = base64UrlDecode(token)->size();
    for (std::size_t i = 0; i < size; ++i)
    {
        for (int bit = 0; bit < 8; ++bit)
        {
            CAPTURE(i, bit);
            const auto check = verifyLicenseToken(flipBit(token, i, bit), trusted(), machineA());
            CHECK_FALSE(check.claims.has_value());
            CHECK(check.error != TokenError::None);
        }
    }
}

TEST_CASE("License token: other computers, keys and kinds are rejected", "[license][token]")
{
    const auto claims = sampleLicense();
    const auto token = signLicense(claims);

    CHECK(verifyLicenseToken(token, trusted(), machineB()).error == TokenError::WrongMachine);
    CHECK(verifyLicenseToken(token, {}, machineA()).error == TokenError::UnknownKey);

    // The right key id with another key behind it.
    const std::vector<TrustedKey> wrongKey{{kVectorKeyId, ed25519PublicKeyFromSeed(otherSeed())}};
    CHECK(verifyLicenseToken(token, wrongKey, machineA()).error == TokenError::BadSignature);

    // Signed by an untrusted key under the trusted key's id.
    CHECK(verifyLicenseToken(signLicense(claims, otherSeed()), trusted(), machineA()).error ==
          TokenError::BadSignature);

    // A trial token is not a license token, and the other way round.
    TrialClaims trial{machineA(), 1'795'000'000, 1'795'000'100};
    const auto trialToken = signTrial(trial);
    CHECK(verifyLicenseToken(trialToken, trusted(), machineA()).error == TokenError::WrongKind);
    CHECK(verifyTrialToken(token, trusted(), machineA()).error == TokenError::WrongKind);

    // Another product or an older major version.
    auto otherProduct = claims;
    otherProduct.product = 2;
    CHECK(verifyLicenseToken(signLicense(otherProduct), trusted(), machineA()).error == TokenError::WrongProduct);
    auto oldMajor = claims;
    oldMajor.majorVersion = 0;
    CHECK(verifyLicenseToken(signLicense(oldMajor), trusted(), machineA()).error == TokenError::WrongProduct);
    auto newerMajor = claims;
    newerMajor.majorVersion = 2;
    CHECK(verifyLicenseToken(signLicense(newerMajor), trusted(), machineA()).claims.has_value());
}

TEST_CASE("License token: malformed input never verifies", "[license][token]")
{
    const std::vector<std::string> inputs{
        "", " ", "not a token", "AAAA", std::string(600, 'A'), std::string("\0\0", 2)};
    for (const auto& text : inputs)
        CHECK_FALSE(verifyLicenseToken(text, trusted(), machineA()).claims.has_value());

    // A correctly signed body with trailing bytes, a bad label or an unknown source.
    const auto signRaw = [](std::vector<std::uint8_t> body)
    { return encodeTokenText(body, signEd25519(vectorSeed(), body)); };
    auto body = encodeLicenseBody(kVectorKeyId, sampleLicense());
    auto extra = body;
    extra.push_back(0);
    CHECK(verifyLicenseToken(signRaw(extra), trusted(), machineA()).error == TokenError::Malformed);

    auto badSource = body;
    badSource[48] = 9;
    CHECK(verifyLicenseToken(signRaw(badSource), trusted(), machineA()).error == TokenError::Malformed);

    auto reserved = body;
    reserved[7] = 1;
    CHECK(verifyLicenseToken(signRaw(reserved), trusted(), machineA()).error == TokenError::Malformed);

    auto version = body;
    version[4] = 2;
    CHECK(verifyLicenseToken(signRaw(version), trusted(), machineA()).error == TokenError::UnsupportedFormat);

    auto control = sampleLicense();
    control.label = "line\nbreak";
    CHECK(verifyLicenseToken(signLicense(control), trusted(), machineA()).error == TokenError::Malformed);

    auto invalidUtf8 = sampleLicense();
    invalidUtf8.label = std::string("\xC3\x28", 2);
    CHECK(verifyLicenseToken(signLicense(invalidUtf8), trusted(), machineA()).error == TokenError::Malformed);
}

TEST_CASE("License token: long labels are cut at a character boundary", "[license][token]")
{
    auto claims = sampleLicense();
    claims.label.clear();
    for (int i = 0; i < 30; ++i)
        claims.label += "\xE3\x81\x82"; // HIRAGANA LETTER A, 3 bytes
    const auto check = verifyLicenseToken(signLicense(claims), trusted(), machineA());
    REQUIRE(check.claims.has_value());
    CHECK(check.claims->label.size() == 63); // 21 whole characters
    CHECK(juce::CharPointer_UTF8::isValidString(check.claims->label.data(), 63));
}

TEST_CASE("Trial token: sign and verify", "[license][token]")
{
    const TrialClaims claims{machineA(), 1'795'000'000, 1'795'086'400};
    const auto token = signTrial(claims);
    const auto check = verifyTrialToken(token, trusted(), machineA());
    REQUIRE(check.claims.has_value());
    CHECK(*check.claims == claims);
    CHECK(verifyTrialToken(token, trusted(), machineB()).error == TokenError::WrongMachine);

    // issuedAt before trialStart cannot come from the server.
    const TrialClaims backwards{machineA(), 1'795'000'000, 1'794'000'000};
    CHECK(verifyTrialToken(signTrial(backwards), trusted(), machineA()).error == TokenError::Malformed);
}

namespace
{

/** The vectors that the server's tests share (tests/unit/license/token-vectors.json). */
struct Vector
{
    juce::String name;
    juce::var claims;
    juce::String token;
};

std::vector<Vector> loadVectors()
{
    const juce::File file(TSS_LICENSE_VECTORS_FILE);
    const auto json = juce::JSON::parse(file);
    REQUIRE(json.isObject());
    CHECK(json["seed"].toString() == juce::String(toHex(vectorSeed())));
    CHECK(json["publicKey"].toString() == juce::String(toHex(trustedVectorKey().key)));
    CHECK(static_cast<int>(json["keyId"]) == kVectorKeyId);
    std::vector<Vector> vectors;
    for (const auto& v : *json["vectors"].getArray())
        vectors.push_back({v["name"].toString(), v["claims"], v["token"].toString()});
    return vectors;
}

MachineHash machineFrom(const juce::var& hexText)
{
    const auto bytes = fromHex(hexText.toString().toStdString());
    REQUIRE(bytes.has_value());
    REQUIRE(bytes->size() == kMachineHashSize);
    MachineHash hash{};
    std::copy(bytes->begin(), bytes->end(), hash.begin());
    return hash;
}

std::int64_t int64From(const juce::var& value)
{
    // Large integers are written as decimal strings (JSON numbers lose precision above 2^53 in JavaScript).
    return value.toString().getLargeIntValue();
}

} // namespace

TEST_CASE("Token vectors shared with the server", "[license][token][vectors]")
{
    const auto vectors = loadVectors();
    REQUIRE(vectors.size() >= 3);
    for (const auto& v : vectors)
    {
        CAPTURE(v.name.toStdString());
        const auto& c = v.claims;
        const auto machine = machineFrom(c["machine"]);
        if (c["kind"].toString() == "license")
        {
            LicenseClaims claims;
            claims.machine = machine;
            claims.issuedAt = int64From(c["issuedAt"]);
            claims.licenseId = static_cast<std::uint64_t>(int64From(c["licenseId"]));
            claims.activationId = static_cast<std::uint64_t>(int64From(c["activationId"]));
            claims.source = static_cast<LicenseSource>(static_cast<int>(c["source"]));
            claims.product = static_cast<std::uint8_t>(static_cast<int>(c["product"]));
            claims.majorVersion = static_cast<std::uint8_t>(static_cast<int>(c["majorVersion"]));
            claims.flags = static_cast<std::uint8_t>(static_cast<int>(c["flags"]));
            claims.label = c["label"].toString().toStdString();
            CHECK(signLicense(claims) == v.token.toStdString());
            const auto check = verifyLicenseToken(v.token.toStdString(), trusted(), machine);
            REQUIRE(check.claims.has_value());
            CHECK(*check.claims == claims);
        }
        else
        {
            TrialClaims claims{machine, int64From(c["trialStart"]), int64From(c["issuedAt"])};
            CHECK(signTrial(claims) == v.token.toStdString());
            const auto check = verifyTrialToken(v.token.toStdString(), trusted(), machine);
            REQUIRE(check.claims.has_value());
            CHECK(*check.claims == claims);
        }
    }
}

TEST_CASE("Print the shared token vectors", "[.vectors]")
{
    // Regenerates the body of token-vectors.json (run manually; the format must stay the same once released).
    LicenseClaims polar = sampleLicense();
    LicenseClaims booth = sampleLicense();
    booth.source = LicenseSource::BoothOrder;
    booth.licenseId = 9'007'199'254'740'993ULL; // above 2^53
    booth.activationId = 1;
    booth.flags = kLicenseFlagNotForResale;
    booth.label = "BOOTH \xE6\xB3\xA8\xE6\x96\x87 1234****"; // "BOOTH 注文 1234****"
    const TrialClaims trial{machineB(), 1'795'000'000, 1'795'003'600};

    const auto licenseJson = [](const char* name, const LicenseClaims& c)
    {
        std::cout << "    {\"name\": \"" << name << "\", \"claims\": {\"kind\": \"license\", \"machine\": \""
                  << toHex(c.machine) << "\", \"issuedAt\": \"" << c.issuedAt << "\", \"licenseId\": \"" << c.licenseId
                  << "\", \"activationId\": \"" << c.activationId << "\", \"source\": " << static_cast<int>(c.source)
                  << ", \"product\": " << static_cast<int>(c.product)
                  << ", \"majorVersion\": " << static_cast<int>(c.majorVersion)
                  << ", \"flags\": " << static_cast<int>(c.flags) << ", \"label\": \"" << c.label
                  << "\"}, \"token\": \"" << signLicense(c) << "\"},\n";
    };
    std::cout << "{\n  \"seed\": \"" << toHex(vectorSeed()) << "\",\n  \"publicKey\": \""
              << toHex(trustedVectorKey().key) << "\",\n  \"keyId\": " << int(kVectorKeyId) << ",\n  \"vectors\": [\n";
    licenseJson("polar", polar);
    licenseJson("booth-nfr-utf8-large-id", booth);
    std::cout << "    {\"name\": \"trial\", \"claims\": {\"kind\": \"trial\", \"machine\": \"" << toHex(trial.machine)
              << "\", \"trialStart\": \"" << trial.trialStart << "\", \"issuedAt\": \"" << trial.issuedAt
              << "\"}, \"token\": \"" << signTrial(trial) << "\"}\n  ]\n}\n";
}

TEST_CASE("License token: embedded NUL and out-of-range times are rejected", "[license][token]")
{
    const auto token = signLicense(sampleLicense());
    CHECK_FALSE(verifyLicenseToken(token + std::string("\0", 1), trusted(), machineA()).claims.has_value());
    CHECK_FALSE(verifyLicenseToken(std::string_view(token.data(), token.size() - 1), trusted(), machineA()).claims);

    auto future = sampleLicense();
    future.issuedAt = kMaxTimestamp + 1;
    CHECK(verifyLicenseToken(signLicense(future), trusted(), machineA()).error == TokenError::Malformed);
    auto zero = sampleLicense();
    zero.issuedAt = 0;
    CHECK(verifyLicenseToken(signLicense(zero), trusted(), machineA()).error == TokenError::Malformed);

    const TrialClaims huge{machineA(), std::numeric_limits<std::int64_t>::max() - 10,
                           std::numeric_limits<std::int64_t>::max()};
    CHECK(verifyTrialToken(signTrial(huge), trusted(), machineA()).error == TokenError::Malformed);
}

TEST_CASE("License token: a label of exactly 64 bytes is kept", "[license][token]")
{
    auto claims = sampleLicense();
    claims.label = std::string(64, 'x');
    const auto check = verifyLicenseToken(signLicense(claims), trusted(), machineA());
    REQUIRE(check.claims.has_value());
    CHECK(check.claims->label == claims.label);
}

TEST_CASE("Public keys: degenerate keys are never usable", "[license][ed25519]")
{
    CHECK(isUsablePublicKey(trustedVectorKey().key));
    Ed25519PublicKey zero{};
    CHECK_FALSE(isUsablePublicKey(zero));
    Ed25519PublicKey identity{};
    identity[0] = 1; // the neutral element
    CHECK_FALSE(isUsablePublicKey(identity));
    identity[31] = 0x80; // the same with the sign bit
    CHECK_FALSE(isUsablePublicKey(identity));
    const auto order8 = hexArray<32>("c7176a703d4dd84fba3c0b760d10670f2a2053fa2c39ccc64ec7fd7792ac037a");
    CHECK_FALSE(isUsablePublicKey(order8));
}
