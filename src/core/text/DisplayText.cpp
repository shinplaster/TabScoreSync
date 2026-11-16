// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/text/DisplayText.h"

#include <cstdint>

namespace tss::core
{

namespace
{

bool needsEscape(juce::juce_wchar c) noexcept
{
    const auto code = static_cast<std::uint32_t>(c);
    return code < 0x20 || (code >= 0x7F && code <= 0x9F) || code == 0xAD || code == 0x61C || code == 0x180E ||
           (code >= 0x200B && code <= 0x200F) || (code >= 0x2028 && code <= 0x202E) ||
           (code >= 0x2060 && code <= 0x206F) || code == 0xFEFF || code == 0x34F || code == 0x3164 || code == 0xFFA0 || (code >= 0xFFF9 && code <= 0xFFFB) ||
           code == 0xFFFE || code == 0xFFFF || (code >= 0xE0000 && code <= 0xE007F);
}

} // namespace

juce::String makeDisplaySafe(const juce::String& text)
{
    juce::String result;
    for (auto p = text.getCharPointer(); !p.isEmpty();)
    {
        const juce::juce_wchar c = p.getAndAdvance();
        if (needsEscape(c))
            result << "<U+" << juce::String::toHexString(static_cast<int>(c)).toUpperCase().paddedLeft('0', 4) << ">";
        else
            result << c;
    }
    return result;
}

} // namespace tss::core
