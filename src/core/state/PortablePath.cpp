// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/state/PortablePath.h"

#include <algorithm>
#include <cstddef>

namespace tss::core
{

namespace
{

constexpr char kBackslash = static_cast<char>(0x5C);

bool isSeparator(char c, PathStyle style) noexcept
{
    return c == '/' || (style == PathStyle::Windows && c == kBackslash);
}

char lowerAscii(char c) noexcept
{
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

/** The home path without trailing separators. */
std::string_view trimmedHome(std::string_view home, PathStyle style) noexcept
{
    while (!home.empty() && isSeparator(home.back(), style))
        home.remove_suffix(1);
    return home;
}

bool prefixMatches(std::string_view text, std::string_view prefix, PathStyle style) noexcept
{
    if (text.size() < prefix.size())
        return false;
    for (std::size_t i = 0; i < prefix.size(); ++i)
    {
        const char a = text[i];
        const char b = prefix[i];
        if (style == PathStyle::Windows)
        {
            if (isSeparator(a, style) && isSeparator(b, style))
                continue;
            if (lowerAscii(a) != lowerAscii(b))
                return false;
        }
        else if (a != b)
        {
            return false;
        }
    }
    return true;
}

} // namespace

std::string toPortablePath(std::string_view absolute, std::string_view homePath, PathStyle style) noexcept
{
    try
    {
        const std::string_view home = trimmedHome(homePath, style);
        // POSIX "/" as home leaves nothing to strip: every path would be "inside" it; keep such paths absolute.
        if (home.empty() || absolute.size() <= home.size() + 1)
            return std::string(absolute);
        if (!prefixMatches(absolute, home, style) || !isSeparator(absolute[home.size()], style))
            return std::string(absolute);

        std::string relative(absolute.substr(home.size() + 1));
        if (style == PathStyle::Windows)
            std::replace(relative.begin(), relative.end(), kBackslash, '/');
        if (!isAcceptableRelativePath(relative, style))
            return std::string(absolute);
        return "~/" + relative;
    }
    catch (...)
    {
        return std::string(absolute);
    }
}

std::string expandPortablePath(std::string_view stored, std::string_view homePath, PathStyle style) noexcept
{
    try
    {
        if (stored.size() < 2 || stored[0] != '~' || stored[1] != '/')
            return std::string(stored);

        const std::string_view home = trimmedHome(homePath, style);
        const std::string_view relative = stored.substr(2);
        // An empty home is only usable on POSIX ("/" as home); a Windows home is never empty after trimming.
        if ((home.empty() && style == PathStyle::Windows) || homePath.empty() ||
            !isAcceptableRelativePath(relative, style))
            return std::string(stored);

        const char separator = style == PathStyle::Windows ? kBackslash : '/';
        std::string result(home);
        result += separator;
        for (const char c : relative)
            result += (style == PathStyle::Windows && c == '/') ? kBackslash : c;
        return result;
    }
    catch (...)
    {
        return std::string(stored);
    }
}

juce::String toPortablePath(const juce::String& absolute, const juce::String& homePath) noexcept
{
    try
    {
        const auto asView = [](const juce::String& s)
        { return std::string_view(s.toRawUTF8(), s.getNumBytesAsUTF8()); };
        return juce::String::fromUTF8(toPortablePath(asView(absolute), asView(homePath), nativePathStyle()).c_str());
    }
    catch (...)
    {
        return absolute;
    }
}

juce::String expandPortablePath(const juce::String& stored, const juce::String& homePath) noexcept
{
    try
    {
        const auto asView = [](const juce::String& s)
        { return std::string_view(s.toRawUTF8(), s.getNumBytesAsUTF8()); };
        return juce::String::fromUTF8(expandPortablePath(asView(stored), asView(homePath), nativePathStyle()).c_str());
    }
    catch (...)
    {
        return stored;
    }
}

} // namespace tss::core
