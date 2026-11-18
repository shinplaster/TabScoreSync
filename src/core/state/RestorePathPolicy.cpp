// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/state/RestorePathPolicy.h"

#include <cstddef>
#include <exception>
#include <string_view>

namespace tss::core
{

namespace
{

constexpr std::string_view kExtension = ".gp";

bool isSeparator(char c, PathStyle style) noexcept
{
    return c == '/' || (style == PathStyle::Windows && c == '\\');
}

bool isAsciiLetter(char c) noexcept
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

char lowerAscii(char c) noexcept
{
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

bool hasForbiddenCharacter(std::string_view path, PathStyle style) noexcept
{
    for (std::size_t i = 0; i < path.size(); ++i)
    {
        const auto byte = static_cast<unsigned char>(path[i]);
        if (byte < 0x20 || byte == 0x7F)
            return true;
        if (style == PathStyle::Windows)
        {
            const char c = path[i];
            if (c == '<' || c == '>' || c == '"' || c == '|' || c == '?' || c == '*')
                return true;
            if (c == ':' && i != 1)
                return true;
        }
    }
    return false;
}

/** True when the last path component is "<something>.gp" (ASCII case-insensitive). */
bool hasScoreExtension(std::string_view path, PathStyle style) noexcept
{
    std::size_t nameStart = 0;
    for (std::size_t i = 0; i < path.size(); ++i)
    {
        if (isSeparator(path[i], style))
            nameStart = i + 1;
    }
    const std::string_view name = path.substr(nameStart);
    if (name.size() <= kExtension.size())
        return false; // no name before the extension
    const std::string_view tail = name.substr(name.size() - kExtension.size());
    for (std::size_t i = 0; i < kExtension.size(); ++i)
    {
        if (lowerAscii(tail[i]) != kExtension[i])
            return false;
    }
    return true;
}

bool equalsIgnoreCase(std::string_view text, std::string_view lowerAsciiWord) noexcept
{
    if (text.size() != lowerAsciiWord.size())
        return false;
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        if (lowerAscii(text[i]) != lowerAsciiWord[i])
            return false;
    }
    return true;
}

/**
 * True when a Windows path segment names a legacy DOS device (CON, PRN, AUX, NUL, COM0-9, LPT0-9,
 * the superscript forms COM1-3 / LPT1-3 written with U+00B9, U+00B2 and U+00B3, CONIN$, CONOUT$).
 * Windows ignores everything from the first dot on and trailing spaces, in every segment of a
 * path, so "con.gp", "CON .txt" and "Nul." all open the device.
 */
bool isReservedDeviceName(std::string_view segment) noexcept
{
    std::string_view base = segment.substr(0, segment.find('.'));
    while (!base.empty() && base.back() == ' ')
        base.remove_suffix(1);

    if (equalsIgnoreCase(base, "con") || equalsIgnoreCase(base, "prn") || equalsIgnoreCase(base, "aux") ||
        equalsIgnoreCase(base, "nul") || equalsIgnoreCase(base, "conin$") || equalsIgnoreCase(base, "conout$"))
        return true;

    if (base.size() >= 4 && (equalsIgnoreCase(base.substr(0, 3), "com") || equalsIgnoreCase(base.substr(0, 3), "lpt")))
    {
        const std::string_view suffix = base.substr(3);
        if (suffix.size() == 1 && suffix[0] >= '0' && suffix[0] <= '9')
            return true;
        // UTF-8 of the superscript digits U+00B9 (1), U+00B2 (2), U+00B3 (3).
        if (suffix.size() == 2 && static_cast<unsigned char>(suffix[0]) == 0xC2)
        {
            const auto second = static_cast<unsigned char>(suffix[1]);
            if (second == 0xB9 || second == 0xB2 || second == 0xB3)
                return true;
        }
    }
    return false;
}

/** True for "", ".", ".." and (Windows) anything made of dots and spaces only, such as "..." or ". ". */
bool isDotSegment(std::string_view segment, PathStyle style) noexcept
{
    if (segment.empty() || segment == "." || segment == "..")
        return true;
    if (style == PathStyle::Windows)
    {
        // Win32 strips trailing dots and spaces from a segment, so ".. " or "..." means ".." or less.
        for (const char c : segment)
        {
            if (c != '.' && c != ' ')
                return false;
        }
        return true;
    }
    return false;
}

/**
 * Checks every segment that follows the root. A path that is going to be handed to juce::File must
 * not contain anything that File would rewrite: an empty segment (consecutive separators), "." or
 * "..", because File collapses them lexically ("C:\..\\\server\share\x.gp" becomes the UNC path
 * "\\server\share\x.gp"). On Windows, reserved device names are refused in every segment.
 */
bool segmentsAreAcceptable(std::string_view rest, PathStyle style) noexcept
{
    std::size_t start = 0;
    for (;;)
    {
        std::size_t end = start;
        while (end < rest.size() && !isSeparator(rest[end], style))
            ++end;

        const std::string_view segment = rest.substr(start, end - start);
        if (isDotSegment(segment, style))
            return false;
        if (style == PathStyle::Windows)
        {
            // Win32 strips a trailing '.' or ' ' from every segment, so the opened path would differ
            // from the stored one ("C:\x.\y.gp" opens "C:\x\y.gp").
            if (segment.back() == '.' || segment.back() == ' ')
                return false;
            if (isReservedDeviceName(segment))
                return false;
        }

        if (end >= rest.size())
            return true;
        start = end + 1;
    }
}

/** First segment of a POSIX path below the root ("/net/host/x" -> "net"). */
std::string_view firstSegment(std::string_view rest, PathStyle style) noexcept
{
    std::size_t end = 0;
    while (end < rest.size() && !isSeparator(rest[end], style))
        ++end;
    return rest.substr(0, end);
}

} // namespace

PathStyle nativePathStyle() noexcept
{
#if JUCE_WINDOWS
    return PathStyle::Windows;
#else
    return PathStyle::Posix;
#endif
}

RestorePathClass classifyRestorePath(std::string_view path, PathStyle style) noexcept
{
    if (path.empty() || hasForbiddenCharacter(path, style) || !hasScoreExtension(path, style))
        return RestorePathClass::Rejected;

    const bool windows = style == PathStyle::Windows;

    // Two leading separators: a network path, unless it names a device or namespace ("//?/", "//./").
    if (path.size() >= 2 && isSeparator(path[0], style) && isSeparator(path[1], style))
    {
        if (path.size() >= 3)
        {
            const char third = path[2];
            if (isSeparator(third, style))
                return RestorePathClass::Rejected; // empty host ("\\\x" or "///x")
            if (third == '?' || third == '.')
            {
                if (path.size() == 3 || isSeparator(path[3], style))
                    return RestorePathClass::Rejected;
            }
        }
        return segmentsAreAcceptable(path.substr(2), style) ? RestorePathClass::Network : RestorePathClass::Rejected;
    }

    if (windows)
    {
        if (path.size() >= 3 && isAsciiLetter(path[0]) && path[1] == ':' && isSeparator(path[2], style))
            return segmentsAreAcceptable(path.substr(3), style) ? RestorePathClass::Local : RestorePathClass::Rejected;
        return RestorePathClass::Rejected; // "C:foo", "\foo", relative, ...
    }

    if (path.front() != '/')
        return RestorePathClass::Rejected;

    const std::string_view rest = path.substr(1);
    if (!segmentsAreAcceptable(rest, style))
        return RestorePathClass::Rejected;

    // macOS automounts network shares below /net and /Network (the Linux automounter also uses
    // /net). Volumes are normal local disks and stay Local. The match is case-insensitive because
    // the default macOS file system is.
    const std::string_view top = firstSegment(rest, style);
    if (equalsIgnoreCase(top, "net") || equalsIgnoreCase(top, "network"))
        return RestorePathClass::Network;
    return RestorePathClass::Local;
}

bool isAcceptableRelativePath(std::string_view relative, PathStyle style) noexcept
{
    if (relative.empty() || !hasScoreExtension(relative, style))
        return false;
    for (const char c : relative)
    {
        const auto byte = static_cast<unsigned char>(c);
        if (byte < 0x20 || byte == 0x7F)
            return false;
        if (style == PathStyle::Windows && (c == '<' || c == '>' || c == '"' || c == '|' || c == '?' || c == '*' || c == ':'))
            return false;
    }
    return segmentsAreAcceptable(relative, style);
}

RestorePathClass classifyRestorePath(const juce::String& path) noexcept
{
    return classifyRestorePath(std::string_view(path.toRawUTF8(), path.getNumBytesAsUTF8()), nativePathStyle());
}

CheckedRestorePath checkNormalisedRestorePath(const juce::String& rawPath, const juce::String& normalisedPath,
                                              PathStyle style) noexcept
{
    try
    {
        const auto asView = [](const juce::String& s)
        { return std::string_view(s.toRawUTF8(), s.getNumBytesAsUTF8()); };

        const auto rawClass = classifyRestorePath(asView(rawPath), style);
        if (rawClass == RestorePathClass::Rejected)
            return {};
        if (classifyRestorePath(asView(normalisedPath), style) != rawClass)
            return {};

        // The path classification has already refused everything juce::File rewrites except the
        // separator style, so the two texts must be identical apart from that.
        juce::String expected = rawPath;
        if (style == PathStyle::Windows)
            expected = expected.replaceCharacter('/', '\\');
        if (normalisedPath != expected)
            return {};

        return CheckedRestorePath{rawClass, normalisedPath};
    }
    catch (const std::exception&)
    {
        return {};
    }
}

CheckedRestorePath checkRestorePath(const juce::String& rawPath) noexcept
{
    try
    {
        // Only the class of the raw text decides whether juce::File may even look at it: for an
        // absolute path the constructor is a pure string operation (no file system access), but it
        // is skipped for anything the classifier refuses.
        if (classifyRestorePath(rawPath) == RestorePathClass::Rejected)
            return {};
        return checkNormalisedRestorePath(rawPath, juce::File(rawPath).getFullPathName(), nativePathStyle());
    }
    catch (const std::exception&)
    {
        return {};
    }
}

juce::String persistedRestorePath(const juce::String& statePath) noexcept
{
    try
    {
        if (statePath.isEmpty())
            return {};
        return checkRestorePath(statePath).path; // empty when Rejected
    }
    catch (...)
    {
        return {};
    }
}

bool statePathNamesFile(const juce::String& statePath, const juce::File& file) noexcept
{
    try
    {
        if (statePath.isEmpty())
            return false;
        const auto checked = checkRestorePath(statePath);
        if (checked.pathClass == RestorePathClass::Rejected)
            return false;
        return juce::File(checked.path) == file;
    }
    catch (...)
    {
        return false;
    }
}

} // namespace tss::core
