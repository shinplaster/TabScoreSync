// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace tss::core
{

/**
 * Strict UTF-8 validation of the whole range (it does not stop at a NUL byte). Overlong forms,
 * surrogates and code points above U+10FFFF are invalid; NUL (U+0000) is reported as invalid too,
 * because no text of a score may contain it.
 */
bool isValidUtf8(std::string_view text);

/**
 * Makes text valid UTF-8: every invalid or overlong sequence, surrogate, code point above
 * U+10FFFF and NUL byte is replaced by U+FFFD. Needed for text that went through XML character
 * reference decoding (&#xD800; and friends), which does not validate its output.
 */
std::string sanitizeUtf8(std::string text);

/** Cuts valid UTF-8 text to at most maxBytes without splitting a character. */
std::string truncateUtf8(std::string text, std::size_t maxBytes);

/**
 * Short, valid UTF-8 excerpt of file-controlled text for use in messages. Longer text is cut and
 * marked with "...", so a hostile file cannot inflate the warning list.
 */
std::string previewForMessage(std::string_view text, std::size_t maxBytes = 64);

} // namespace tss::core
