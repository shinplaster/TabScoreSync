// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tss::core::license
{

/** Appends fixed-size little-endian integers and raw bytes to a byte vector (the layout of the signed tokens). */
class ByteWriter
{
public:
    void u8(std::uint8_t value)
    {
        bytes.push_back(value);
    }
    void u64(std::uint64_t value)
    {
        for (int i = 0; i < 8; ++i)
            bytes.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
    }
    void i64(std::int64_t value)
    {
        u64(static_cast<std::uint64_t>(value));
    }
    void raw(std::span<const std::uint8_t> data)
    {
        bytes.insert(bytes.end(), data.begin(), data.end());
    }

    const std::vector<std::uint8_t>& data() const noexcept
    {
        return bytes;
    }
    std::vector<std::uint8_t> take() noexcept
    {
        return std::move(bytes);
    }

private:
    std::vector<std::uint8_t> bytes;
};

/**
 * Reads what ByteWriter wrote. Every read checks the remaining length; after a failed read the reader stays failed
 * and every later read returns zeros, so a parser can read all fields and check ok() once at the end.
 */
class ByteReader
{
public:
    explicit ByteReader(std::span<const std::uint8_t> data) noexcept
        : bytes(data)
    {
    }

    std::uint8_t u8() noexcept;
    std::uint64_t u64() noexcept;
    std::int64_t i64() noexcept
    {
        return static_cast<std::int64_t>(u64());
    }
    /** Copies `out.size()` bytes; zero-fills on failure. */
    void raw(std::span<std::uint8_t> out) noexcept;

    bool ok() const noexcept
    {
        return !failed;
    }
    std::size_t remaining() const noexcept
    {
        return failed ? 0 : bytes.size() - offset;
    }
    std::size_t position() const noexcept
    {
        return offset;
    }

private:
    bool take(std::size_t count) noexcept;

    std::span<const std::uint8_t> bytes;
    std::size_t offset = 0;
    bool failed = false;
};

/** Base64url (RFC 4648 section 5) without padding. */
std::string base64UrlEncode(std::span<const std::uint8_t> data);

/**
 * Strict base64url decoding: only the url-safe alphabet, no padding, no whitespace, and the unused bits of the last
 * character must be zero (so every byte string has exactly one accepted text form). Returns std::nullopt otherwise.
 */
std::optional<std::vector<std::uint8_t>> base64UrlDecode(std::string_view text);

/** Lowercase hex of the bytes. */
std::string toHex(std::span<const std::uint8_t> data);

/** Hex (either case) to bytes; std::nullopt for an odd length or a non-hex character. */
std::optional<std::vector<std::uint8_t>> fromHex(std::string_view text);

} // namespace tss::core::license
