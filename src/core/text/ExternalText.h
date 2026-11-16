// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <string>
#include <string_view>

#include <juce_core/juce_core.h>

namespace tss::core
{

/**
 * Text that comes from outside the plugin and is shown to the user: the title and the file name of a score,
 * a path from a saved state, an error message that contains one of them. A file name or a state can hold
 * any character at all, and drawing one that no embedded font has makes JUCE look up a system fallback font
 * for each of them (a second for a few hundred rare characters, and every paint and every resize again), so
 * every such string goes through one of these functions where it is created AND where it is displayed:
 *
 *  - the allowlist of the characters of score text (sanitizeLabel: control characters become blanks,
 *    emoji, symbols and rare scripts become "?", invisible characters are escaped, combining marks are
 *    limited);
 *  - a cap on the number of characters (code points of the sanitized text), kMaxExternalTextCodePoints by
 *    default, with "..." where the text was cut.
 *
 * safeExternalText cuts the END; safeExternalPath cuts the MIDDLE (the ...Utf8 versions take UTF-8 text) ("C:\Users\x...\folder\name.gp"), because
 * the end of a path is the name of the file. The results are plain single-line text: draw them with
 * Graphics::drawText (with the ellipsis argument), never with drawFittedText, which shapes the text again
 * for every size it tries. Cheap enough for any input length: the input is cut at 16 KiB first.
 */
inline constexpr int kMaxExternalTextCodePoints = 120;

std::string safeExternalTextUtf8(std::string_view utf8, int maxCodePoints = kMaxExternalTextCodePoints);
std::string safeExternalPathUtf8(std::string_view utf8, int maxCodePoints = kMaxExternalTextCodePoints);

juce::String safeExternalText(const juce::String& text, int maxCodePoints = kMaxExternalTextCodePoints);
juce::String safeExternalPath(const juce::String& text, int maxCodePoints = kMaxExternalTextCodePoints);

} // namespace tss::core
