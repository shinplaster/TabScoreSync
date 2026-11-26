// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace tss::core::license
{

/** What the user typed or pasted into the one license field. */
enum class LicenseInputKind : std::uint8_t
{
    Invalid = 0,
    PolarKey = 1,  // "TSS-" + a UUID (8-4-4-4-12 hex digits), as Polar issues it with the prefix "TSS"
    IssuedKey = 2, // "TSSK-" + 20 Crockford base32 characters (100 bits), issued by the maker
    BoothOrder = 3 // a BOOTH order number: 5 to 15 digits, optionally written with a leading '#'
};

struct LicenseInput
{
    LicenseInputKind kind = LicenseInputKind::Invalid;
    /** The canonical form that is sent to the server and stored (uppercase, dashes as described above). */
    std::string normalized;
};

/**
 * Recognises the kind of a license credential. Surrounding whitespace is ignored, letters may be in either case, and
 * an issued key may be typed without dashes or with spaces; its Crockford look-alikes (O -> 0, I and L -> 1) are
 * accepted, and so are the full-width forms of a Japanese input method. Anything else is Invalid. The server applies
 * the same rules.
 */
LicenseInput classifyLicenseInput(std::string_view text);

} // namespace tss::core::license
