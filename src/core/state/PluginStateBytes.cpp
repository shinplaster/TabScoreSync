// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/state/PluginStateBytes.h"

#include "core/hash/Sha256.h"

#include <cstdint>
#include <cstring>
#include <memory>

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

std::uint64_t readLittleEndian64(const unsigned char* bytes) noexcept
{
    std::uint64_t value = 0;
    for (int i = 7; i >= 0; --i)
        value = (value << 8) | bytes[i];
    return value;
}

void writeLittleEndian(unsigned char* out, std::uint64_t value, int numBytes) noexcept
{
    for (int i = 0; i < numBytes; ++i)
        out[i] = static_cast<unsigned char>((value >> (8 * i)) & 0xff);
}

/**
 * The embedded score in `tail` (the bytes after the NUL that ends the XML text), or null when anything about it is
 * wrong. `declaration` is what <Embed> says.
 */
std::shared_ptr<const juce::MemoryBlock> readTrailer(const unsigned char* tail, std::size_t tailSize,
                                                     const EmbedDeclaration& declaration, juce::String& sha256)
{
    constexpr std::size_t kHeader = kEmbedTrailerHeaderBytes - 1; // without the NUL
    if (tailSize < kHeader || std::memcmp(tail, kEmbedMagic, sizeof(kEmbedMagic)) != 0)
        return nullptr;
    if (readLittleEndian32(tail + 8) != kEmbedFormatVersion)
        return nullptr;

    const std::uint64_t length = readLittleEndian64(tail + 12);
    if (length == 0 || length > kMaxEmbeddedFileBytes || length != tailSize - kHeader)
        return nullptr;
    if (declaration.sha256.isEmpty() || declaration.size != length)
        return nullptr;

    const unsigned char* payload = tail + kHeader;
    const auto actual = sha256Hex(payload, static_cast<std::size_t>(length));
    if (actual.isEmpty() || actual != declaration.sha256)
        return nullptr;

    auto block = std::make_shared<juce::MemoryBlock>(payload, static_cast<std::size_t>(length));
    sha256 = actual;
    return block;
}

} // namespace

std::optional<juce::MemoryBlock> serializeState(const PluginState& state, const StateWriteOptions& options) noexcept
{
    try
    {
        const auto xml = toXml(state, options);
        if (xml == nullptr)
            return std::nullopt;
        const juce::String text = xml->toString(juce::XmlElement::TextFormat().singleLine().withoutHeader());
        const std::size_t textSize = text.getNumBytesAsUTF8();
        if (!willWriteEmbeddedScore(state, options))
            return juce::MemoryBlock(text.toRawUTF8(), textSize);

        // One allocation of the final size, filled in place.
        const auto& payload = *state.embeddedBytes;
        juce::MemoryBlock block(textSize + kEmbedTrailerHeaderBytes + payload.getSize());
        auto* out = static_cast<unsigned char*>(block.getData());
        std::memcpy(out, text.toRawUTF8(), textSize);
        out += textSize;
        *out++ = 0;
        std::memcpy(out, kEmbedMagic, sizeof(kEmbedMagic));
        out += sizeof(kEmbedMagic);
        writeLittleEndian(out, kEmbedFormatVersion, 4);
        out += 4;
        writeLittleEndian(out, payload.getSize(), 8);
        out += 8;
        std::memcpy(out, payload.getData(), payload.getSize());
        return block;
    }
    catch (...)
    {
        return std::nullopt;
    }
}

std::optional<PluginState> parseStateBytes(const void* data, std::size_t size, const juce::String& homePath)
{
    try
    {
        if (data == nullptr || size == 0 || size > kMaxStateBlockBytes)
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
            return parsePluginState(text, textSize, homePath);
        }

        // The XML text ends at the first NUL; what follows is the trailer (or junk, which is ignored).
        const auto* nul = static_cast<const unsigned char*>(std::memchr(data, 0, size));
        const std::size_t textSize = nul != nullptr ? static_cast<std::size_t>(nul - bytes) : size;

        EmbedDeclaration declaration;
        auto state = parsePluginState(bytes, textSize, homePath, &declaration);
        if (!state || nul == nullptr || !state->embedEnabled)
            return state;

        juce::String sha256;
        const std::size_t tailStart = textSize + 1;
        if (auto payload = readTrailer(bytes + tailStart, size - tailStart, declaration, sha256))
        {
            state->embeddedBytes = std::move(payload);
            state->embeddedSha256 = std::move(sha256);
        }
        return state;
    }
    catch (...)
    {
        return std::nullopt;
    }
}

} // namespace tss::core
