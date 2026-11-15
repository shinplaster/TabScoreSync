// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string_view>

namespace tss::core
{

/**
 * Parses a whole decimal integer (optional '+' or '-', then digits only; surrounding space, tab,
 * CR and LF are trimmed). Never overflows: a value beyond the int64 range saturates to
 * +-INT64_MAX (note: INT64_MIN itself is not produced). Returns std::nullopt for anything that is
 * not a number: empty text, a sign without digits, any other character, or more than `maxChars`
 * characters after trimming (an upper bound on the work for hostile input). Independent of the
 * locale and of juce, never throws.
 */
std::optional<std::int64_t>
parseDecimalInteger(std::string_view text, std::size_t maxChars = std::numeric_limits<std::size_t>::max()) noexcept;

} // namespace tss::core
