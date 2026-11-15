// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/state/PluginStateBytes.h"

#include <cstdint>

namespace tss::core
{

namespace
{

// Layout of juce::AudioProcessor::copyXmlToBinary.
constexpr std::uint32_t kJuceXmlMagic = 0x21324356;
constexpr std::size_t kJuceXmlHeaderSize = 8;

std::uint32_t readLittleEndian32(const unsigned char* bytes) noexcept
{
    return static_cast<std::uint32_t>(bytes[0]) | (static_cast<std::uint32_t>(bytes[1]) << 8) |
           (static_cast<std::uint32_t>(bytes[2]) << 16) | (static_cast<std::uint32_t>(bytes[3]) << 24);
}

} // namespace

std::optional<juce::MemoryBlock> serializeState(const PluginState& state) noexcept
{
    try
    {
        const auto xml = toXml(state);
        if (xml == nullptr)
            return std::nullopt;
        const juce::String text = xml->toString(juce::XmlElement::TextFormat().singleLine().withoutHeader());
        return juce::MemoryBlock(text.toRawUTF8(), text.getNumBytesAsUTF8());
    }
    catch (...)
    {
        return std::nullopt;
    }
}

std::optional<PluginState> parseStateBytes(const void* data, std::size_t size)
{
    if (data == nullptr || size == 0)
        return std::nullopt;

    const auto* bytes = static_cast<const unsigned char*>(data);

    if (size >= kJuceXmlHeaderSize && readLittleEndian32(bytes) == kJuceXmlMagic)
    {
        const std::size_t declared = readLittleEndian32(bytes + 4);
        const std::size_t available = size - kJuceXmlHeaderSize;
        std::size_t textSize = declared < available ? declared : available;

        // The wrapper stores the text with a terminating NUL; parsePluginState rejects NULs.
        const unsigned char* text = bytes + kJuceXmlHeaderSize;
        while (textSize > 0 && text[textSize - 1] == 0)
            --textSize;
        return parsePluginState(text, textSize);
    }

    return parsePluginState(data, size);
}

} // namespace tss::core
