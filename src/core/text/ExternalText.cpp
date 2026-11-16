// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/text/ExternalText.h"

#include "core/layout/NotationText.h"

#include <algorithm>

namespace tss::core
{

namespace
{

constexpr std::size_t kMaxInputBytes = 16 * 1024;
constexpr std::size_t kHalfInputBytes = kMaxInputBytes / 2;
constexpr int kEllipsisLength = 3;
constexpr int kLongestEscape = 9; // "<U+XXXXX>" (makeDisplaySafe)

bool isContinuationByte(char c) noexcept
{
    return (static_cast<unsigned char>(c) & 0xC0) == 0x80;
}

/**
 * The input of the sanitizer, cut to kMaxInputBytes. The end variant keeps the beginning. The middle variant
 * (paths) keeps the first and the last 8 KiB, because the end of a path is the name of the file; both cuts are
 * moved to the start of a UTF-8 sequence so that no character is cut in half.
 */
std::string boundedInput(std::string_view utf8, bool middle)
{
    if (utf8.size() <= kMaxInputBytes)
        return std::string(utf8);

    if (!middle)
    {
        std::size_t end = kMaxInputBytes;
        while (end > 0 && isContinuationByte(utf8[end]))
            --end;
        return std::string(utf8.substr(0, end));
    }

    std::size_t headEnd = kHalfInputBytes;
    while (headEnd > 0 && isContinuationByte(utf8[headEnd]))
        --headEnd;
    std::size_t tailStart = utf8.size() - kHalfInputBytes;
    while (tailStart < utf8.size() && isContinuationByte(utf8[tailStart]))
        ++tailStart;
    return std::string(utf8.substr(0, headEnd)) + std::string(utf8.substr(tailStart));
}

/** True when position `pos` of the text lies inside an escape "<U+XXXX>" that makeDisplaySafe made (not at its start). */
bool insideEscape(const juce::String& text, int pos, int& escapeStart, int& escapeEnd)
{
    for (int start = pos - 1; start >= 0 && start >= pos - kLongestEscape; --start)
    {
        if (text[start] == '>')
            return false; // an escape ended before `pos`
        if (text[start] == '<' && text.substring(start, start + 3) == "<U+")
        {
            const int close = text.indexOfChar(start, '>');
            if (close >= pos)
            {
                escapeStart = start;
                escapeEnd = close + 1;
                return true;
            }
            return false;
        }
    }
    return false;
}

/** The sanitized text of at most `maxCodePoints` characters; the cut is at the end or in the middle. */
juce::String limited(std::string_view utf8, int maxCodePoints, bool middle)
{
    const int maxChars = std::max(maxCodePoints, 1);
    const std::string clean = sanitizeLabel(boundedInput(utf8, middle));
    const juce::String text = juce::String::fromUTF8(clean.c_str(), static_cast<int>(clean.size()));
    if (text.length() <= maxChars)
        return text;
    if (maxChars <= kEllipsisLength)
        return text.substring(0, maxChars);

    const int keep = maxChars - kEllipsisLength;
    int start = 0;
    int escapeStart = 0;
    int escapeEnd = 0;

    // A cut never goes through the middle of an escape like "<U+202E>": the whole escape goes, or stays.
    int headEnd = keep;
    int tailStart = text.length();
    if (middle)
    {
        // Two thirds of what is kept come from the end: the name of the file is there.
        const int tail = keep * 2 / 3;
        headEnd = keep - tail;
        tailStart = text.length() - tail;
    }
    if (insideEscape(text, headEnd, escapeStart, escapeEnd))
        headEnd = escapeStart;
    if (!middle)
        return text.substring(start, headEnd) + "...";

    if (insideEscape(text, tailStart, escapeStart, escapeEnd))
        tailStart = escapeEnd;
    return text.substring(0, headEnd) + "..." + text.substring(tailStart);
}

} // namespace

std::string safeExternalTextUtf8(std::string_view utf8, int maxCodePoints)
{
    return limited(utf8, maxCodePoints, false).toStdString();
}

std::string safeExternalPathUtf8(std::string_view utf8, int maxCodePoints)
{
    return limited(utf8, maxCodePoints, true).toStdString();
}

juce::String safeExternalText(const juce::String& text, int maxCodePoints)
{
    return limited(std::string_view(text.toRawUTF8(), text.getNumBytesAsUTF8()), maxCodePoints, false);
}

juce::String safeExternalPath(const juce::String& text, int maxCodePoints)
{
    return limited(std::string_view(text.toRawUTF8(), text.getNumBytesAsUTF8()), maxCodePoints, true);
}

} // namespace tss::core
