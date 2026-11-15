// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/state/PluginState.h"

#include "core/gpif/Utf8Text.h"
#include "core/gpif/XmlPrescan.h"
#include "core/sync/SyncAnchor.h"
#include "core/text/ParseInteger.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <exception>
#include <string_view>

namespace tss::core
{

namespace
{

// Decimal places used when writing doubles. JUCE's own formatting and parsing are locale
// independent, unlike printf/strtod; 12 places are far finer than any value stored here needs.
constexpr int kDoublePlaces = 12;

// Longest integer attribute that is parsed at all (sign plus 18 digits is already beyond any limit).
constexpr std::size_t kMaxIntegerChars = 32;

juce::String formatDouble(double value)
{
    return juce::String(value, kDoublePlaces);
}

/** Reads a double attribute; missing, unparsable or non-finite values give the default. */
double readDouble(const juce::XmlElement& element, const char* name, double fallback, double minValue, double maxValue)
{
    if (!element.hasAttribute(name))
        return fallback;
    const double value = element.getStringAttribute(name).trim().getDoubleValue();
    if (!std::isfinite(value))
        return fallback;
    return std::clamp(value, minValue, maxValue);
}

int readInt(const juce::XmlElement& element, const char* name, int fallback, int minValue, int maxValue)
{
    if (!element.hasAttribute(name))
        return fallback;
    const juce::String text = element.getStringAttribute(name).trim();
    if (text.isEmpty())
        return fallback;
    // juce::String::getLargeIntValue overflows (undefined behaviour) on 19+ digit input, so use the
    // saturating parser; text that is not a number gives the default.
    const auto value = parseDecimalInteger(text.toStdString(), kMaxIntegerChars);
    if (!value)
        return fallback;
    return static_cast<int>(std::clamp<juce::int64>(*value, minValue, maxValue));
}

bool readBool(const juce::XmlElement& element, const char* name, bool fallback)
{
    if (!element.hasAttribute(name))
        return fallback;
    const juce::String text = element.getStringAttribute(name).trim();
    if (text == "1" || text.equalsIgnoreCase("true"))
        return true;
    if (text == "0" || text.equalsIgnoreCase("false"))
        return false;
    return fallback;
}

} // namespace

std::unique_ptr<juce::XmlElement> toXml(const PluginState& state) noexcept
{
    try
    {
        auto root = std::make_unique<juce::XmlElement>(kPluginStateTag);
        root->setAttribute("version", kPluginStateVersion);

        if (state.filePath.isNotEmpty())
            root->createNewChildElement("File")->setAttribute("path", state.filePath);

        auto* sync = root->createNewChildElement("Sync");
        sync->setAttribute("anchorPpq", formatDouble(state.sync.anchorDawPpq));
        sync->setAttribute("expandRepeats", state.sync.expandRepeats ? 1 : 0);
        sync->setAttribute("displayOffsetMs", formatDouble(state.sync.displayOffsetMs));
        sync->setAttribute("follow", state.sync.followEnabled ? 1 : 0);

        auto* editor = root->createNewChildElement("Editor");
        editor->setAttribute("width", state.editorWidth);
        editor->setAttribute("height", state.editorHeight);
        return root;
    }
    catch (...)
    {
        return nullptr;
    }
}

std::optional<PluginState> fromXml(const juce::XmlElement& xml)
{
    try
    {
        if (!xml.hasTagName(kPluginStateTag))
            return std::nullopt;

        PluginState state;

        if (const auto* file = xml.getChildByName("File"))
        {
            const juce::String path = file->getStringAttribute("path");
            if (path.length() <= kMaxStatePathLength)
                state.filePath = path;
        }

        if (const auto* sync = xml.getChildByName("Sync"))
        {
            const SyncSettings defaults;
            state.sync.anchorDawPpq =
                readDouble(*sync, "anchorPpq", defaults.anchorDawPpq, -kMaxAnchorPpq, kMaxAnchorPpq);
            state.sync.expandRepeats = readBool(*sync, "expandRepeats", defaults.expandRepeats);
            state.sync.displayOffsetMs = readDouble(*sync, "displayOffsetMs", defaults.displayOffsetMs,
                                                    -kMaxStateDisplayOffsetMs, kMaxStateDisplayOffsetMs);
            state.sync.followEnabled = readBool(*sync, "follow", defaults.followEnabled);
        }

        if (const auto* editor = xml.getChildByName("Editor"))
        {
            state.editorWidth = readInt(*editor, "width", 0, 0, kMaxStateEditorSize);
            state.editorHeight = readInt(*editor, "height", 0, 0, kMaxStateEditorSize);
        }

        return state;
    }
    catch (const std::exception&)
    {
        return std::nullopt;
    }
}

std::optional<PluginState> parsePluginState(const void* data, std::size_t size)
{
    try
    {
        if (data == nullptr || size == 0 || size > kMaxStateBytes)
            return std::nullopt;
        if (std::memchr(data, 0, size) != nullptr)
            return std::nullopt;

        // The bytes must be strictly valid UTF-8 before any XML code sees them. juce::String::fromUTF8
        // does not validate: a stray lead byte in front of a closing quote makes
        // CharPointer_UTF8::operator++ step over the quote (or the terminating NUL), so the prescan
        // (which works on bytes) and juce::XmlDocument (which works on characters) would disagree
        // about the structure, defeating the limits below and risking a read past the end.
        const std::string_view text(static_cast<const char*>(data), size);
        if (!isValidUtf8(text))
            return std::nullopt;

        // A state has about 5 elements; these limits are generous but keep XmlDocument (which
        // recurses and allocates per node) away from hostile input.
        XmlLimits limits;
        limits.maxDepth = 8;
        limits.maxNodes = 256;
        limits.maxDistinctNames = 64;
        limits.maxAttributesPerElement = 16;
        limits.maxNameLength = 64;
        // The only long value is the path: at most 4096 characters, so at most 16 KiB of UTF-8 or
        // 24 KiB when every character is written as an entity ("&quot;" is the longest). The
        // reference limit keeps juce::XmlDocument's quadratic attribute parsing at about 0.1 s
        // for a 1 MiB state; this runs on the message thread.
        limits.maxAttributeValueBytes = 32 * 1024;
        limits.maxReferencesPerAttributeValue = static_cast<std::size_t>(kMaxStatePathLength);
        if (!prescanXml(text, limits).ok())
            return std::nullopt;

        const auto xml =
            juce::XmlDocument::parse(juce::String::fromUTF8(static_cast<const char*>(data), static_cast<int>(size)));
        if (xml == nullptr)
            return std::nullopt;
        return fromXml(*xml);
    }
    catch (const std::exception&)
    {
        return std::nullopt;
    }
}

} // namespace tss::core
