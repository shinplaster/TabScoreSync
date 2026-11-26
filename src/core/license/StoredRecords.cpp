// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/license/StoredRecords.h"

#include "core/license/ByteCodec.h"
#include "core/license/LicenseToken.h"

#include <monocypher.h>

#include <algorithm>
#include <array>
#include <string_view>

namespace tss::core::license
{

namespace
{

constexpr std::size_t kChecksumSize = 16;
// A record is read only when its version matches exactly, so a later release must keep writing version 1 records
// as long as an earlier release may read the same places (otherwise going back to the older release would see
// damage and end the trial).
constexpr std::uint8_t kRecordVersion = 1;

constexpr std::uint8_t kTrialMagic[4] = {'T', 'S', 'S', 'R'};
constexpr std::uint8_t kActivationMagic[4] = {'T', 'S', 'S', 'A'};

std::array<std::uint8_t, kChecksumSize> checksum(std::string_view domain, std::span<const std::uint8_t> data)
{
    std::array<std::uint8_t, kChecksumSize> out{};
    crypto_blake2b_keyed(out.data(), out.size(), reinterpret_cast<const std::uint8_t*>(domain.data()), domain.size(),
                         data.data(), data.size());
    return out;
}

constexpr std::string_view kTrialDomain = "TabScoreSync trial record v1";
constexpr std::string_view kActivationDomain = "TabScoreSync activation record v1";

void appendChecksum(ByteWriter& out, std::string_view domain)
{
    const auto sum = checksum(domain, out.data());
    out.raw(sum);
}

/** Splits off and checks the trailing checksum; returns the covered bytes. */
std::optional<std::span<const std::uint8_t>> checkedPayload(std::span<const std::uint8_t> bytes,
                                                            std::string_view domain)
{
    if (bytes.size() < kChecksumSize)
        return std::nullopt;
    const auto payload = bytes.first(bytes.size() - kChecksumSize);
    const auto stored = bytes.last(kChecksumSize);
    const auto expected = checksum(domain, payload);
    if (crypto_verify16(stored.data(), expected.data()) != 0)
        return std::nullopt;
    return payload;
}

bool readMagic(ByteReader& in, const std::uint8_t (&magic)[4])
{
    std::uint8_t found[4]{};
    in.raw(found);
    const auto version = in.u8();
    return in.ok() && std::equal(std::begin(found), std::end(found), std::begin(magic)) && version == kRecordVersion;
}

void writeString(ByteWriter& out, const std::string& text)
{
    const auto size = std::min(text.size(), kMaxStoredTextBytes);
    out.u8(static_cast<std::uint8_t>(size & 0xFF));
    out.u8(static_cast<std::uint8_t>(size >> 8));
    out.raw(std::span(reinterpret_cast<const std::uint8_t*>(text.data()), size));
}

std::optional<std::string> readString(ByteReader& in)
{
    // Two statements: the order of evaluation of the operands of | is unspecified.
    const std::size_t low = in.u8();
    const std::size_t high = in.u8();
    const std::size_t size = low | (high << 8);
    if (!in.ok() || size > kMaxStoredTextBytes || size > in.remaining())
        return std::nullopt;
    std::string text(size, '\0');
    in.raw(std::span(reinterpret_cast<std::uint8_t*>(text.data()), size));
    return text;
}

} // namespace

std::vector<std::uint8_t> serializeTrialRecord(const TrialRecord& record)
{
    ByteWriter out;
    out.raw(kTrialMagic);
    out.u8(kRecordVersion);
    out.raw(record.machine);
    out.i64(record.firstRun);
    out.i64(record.lastSeen);
    out.u64(record.flags);
    appendChecksum(out, kTrialDomain);
    return out.take();
}

std::optional<TrialRecord> parseTrialRecord(std::span<const std::uint8_t> bytes)
{
    const auto payload = checkedPayload(bytes, kTrialDomain);
    if (!payload)
        return std::nullopt;
    ByteReader in(*payload);
    if (!readMagic(in, kTrialMagic))
        return std::nullopt;
    TrialRecord record;
    in.raw(record.machine);
    record.firstRun = in.i64();
    record.lastSeen = in.i64();
    record.flags = in.u64();
    if (!in.ok() || in.remaining() != 0 || record.firstRun <= 0 || record.lastSeen < record.firstRun ||
        record.lastSeen > kMaxTimestamp)
        return std::nullopt;
    return record;
}

std::vector<std::uint8_t> serializeActivationRecord(const ActivationRecord& record)
{
    ByteWriter out;
    out.raw(kActivationMagic);
    out.u8(kRecordVersion);
    writeString(out, record.licenseToken);
    writeString(out, record.trialToken);
    out.u8(static_cast<std::uint8_t>(record.credentialKind));
    writeString(out, record.credential);
    out.i64(record.lastRefresh);
    appendChecksum(out, kActivationDomain);
    return out.take();
}

std::optional<ActivationRecord> parseActivationRecord(std::span<const std::uint8_t> bytes)
{
    const auto payload = checkedPayload(bytes, kActivationDomain);
    if (!payload)
        return std::nullopt;
    ByteReader in(*payload);
    if (!readMagic(in, kActivationMagic))
        return std::nullopt;
    ActivationRecord record;
    auto licenseToken = readString(in);
    auto trialToken = readString(in);
    const auto kind = in.u8();
    auto credential = readString(in);
    record.lastRefresh = in.i64();
    if (!licenseToken || !trialToken || !credential || !in.ok() || in.remaining() != 0 ||
        kind > static_cast<std::uint8_t>(LicenseInputKind::BoothOrder))
        return std::nullopt;
    record.licenseToken = std::move(*licenseToken);
    record.trialToken = std::move(*trialToken);
    record.credentialKind = static_cast<LicenseInputKind>(kind);
    record.credential = std::move(*credential);
    return record;
}

} // namespace tss::core::license
