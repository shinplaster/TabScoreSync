// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/state/StandaloneWindowState.h"

namespace tss::core
{

namespace
{

/** A token that is a whole number in the int range (an optional minus sign and digits only). */
std::optional<int> parseWholeNumber(const juce::String& token)
{
    const auto digits = token.startsWithChar('-') ? token.substring(1) : token;
    if (digits.isEmpty() || digits.length() > 9 || !digits.containsOnly("0123456789"))
        return std::nullopt;
    return token.getIntValue();
}

} // namespace

std::optional<WindowBounds> restoredWindowBounds(const juce::String& windowState) noexcept
{
    try
    {
        juce::StringArray tokens;
        tokens.addTokens(windowState, false);
        tokens.trim();
        tokens.removeEmptyStrings();

        const int first = tokens.size() > 0 && tokens[0].equalsIgnoreCase("fs") ? 1 : 0;
        if (tokens.size() < first + 4)
            return std::nullopt;

        int values[4]{};
        for (int i = 0; i < 4; ++i)
        {
            const auto value = parseWholeNumber(tokens[first + i]);
            if (!value)
                return std::nullopt;
            values[i] = *value;
        }
        if (values[2] <= 0 || values[3] <= 0)
            return std::nullopt;
        return WindowBounds{values[0], values[1], values[2], values[3]};
    }
    catch (...)
    {
        return std::nullopt; // out of memory: the caller keeps what JUCE wrote
    }
}

} // namespace tss::core
