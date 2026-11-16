// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <cstdint>

namespace tss::core
{

/**
 * The characters that may appear in the text of a score (an ALLOWLIST). A character that no embedded
 * font has makes the UI look up a system fallback font, which is slow (about a millisecond per character
 * for scripts the system has to search for), so only these are drawn:
 *  - every code point that both embedded sans serif faces (Noto Sans Regular and Bold) really have: Latin,
 *    Greek, Cyrillic, punctuation and so on (the table LabelCharsetTable.inc is generated from the font
 *    files by tools/labelcharset/generate.mjs, and a test compares it with them);
 *  - enclosed alphanumerics (U+2460-24FF), the music characters of a note name (U+2669-266F, so "B" + flat
 *    stays "B" + flat), CJK symbols and punctuation, hiragana, katakana, katakana phonetic extensions
 *    (U+3000-30FF, U+31F0-31FF), CJK ideographs (U+3400-4DBF, U+4E00-9FFF), compatibility ideographs
 *    (U+F900-FAFF), Hangul syllables (U+AC00-D7A3) and halfwidth and fullwidth forms (U+FF00-FFEF): they
 *    need a fallback font, one lookup for a whole run of them;
 *  - never: the zero width joiner, variation selectors, combining marks for symbols (U+20D0-20FF), the
 *    object and replacement characters, surrogates and anything unassigned.
 */
bool isAllowedLabelCodePoint(char32_t codePoint) noexcept;

/** The opposite of isAllowedLabelCodePoint: such a character becomes "?" in sanitizeLabel. */
bool isBlockedLabelCodePoint(char32_t codePoint) noexcept;

/**
 * The width of an allowed character in em: the real advance in Noto Sans Regular for a character the
 * embedded font has (LabelAdvanceTable.inc, generated from the font file), 1.0 em for the allowed ranges
 * that the embedded font lacks (they are drawn with a CJK or symbol fallback font and are about that wide).
 * Negative for a character that is not allowed. Deterministic: a table, no font is asked.
 */
float labelAdvanceOf(char32_t codePoint) noexcept;

/**
 * Combining marks of the characters that can be allowed (general category M, and U+3099-309A): U+0300-036F,
 * U+0483-0489, U+1AB0-1ACE, U+1DC0-1DFF, U+2DE0-2DFF, U+302A-302F, U+3099-309A, U+A66F-A67D, U+A69E-A69F,
 * U+FE20-FE2F and so on. A generated table (LabelCombiningTable.inc, tools/labelcharset/generate.mjs).
 */
bool isCombiningMarkCodePoint(char32_t codePoint) noexcept;

} // namespace tss::core
