// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "TestSupport.h"
#include "core/hash/Sha256.h"
#include "core/state/PluginStateBytes.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include <juce_core/juce_core.h>

using namespace tss::core;

namespace
{

std::shared_ptr<const juce::MemoryBlock> makeBlock(const std::string& content)
{
    return std::make_shared<const juce::MemoryBlock>(content.data(), content.size());
}

PluginState stateWithEmbedded(const std::string& content = "GP-BYTES\x01\x02\x03 payload")
{
    PluginState state;
    state.filePath = "C:\\Music\\song.gp";
    state.embeddedBytes = makeBlock(content);
    state.embeddedSha256 = sha256Hex(content.data(), content.size());
    return state;
}

std::string toText(const juce::MemoryBlock& block)
{
    return std::string(static_cast<const char*>(block.getData()), block.getSize());
}

/** Position of the NUL that ends the XML text. */
std::size_t nulPosition(const juce::MemoryBlock& block)
{
    const auto* bytes = static_cast<const unsigned char*>(block.getData());
    const void* nul = std::memchr(bytes, 0, block.getSize());
    REQUIRE(nul != nullptr);
    return static_cast<std::size_t>(static_cast<const unsigned char*>(nul) - bytes);
}

std::optional<PluginState> parse(const std::string& bytes)
{
    return parseStateBytes(bytes.data(), bytes.size());
}

void appendLE(std::string& out, std::uint64_t value, int numBytes)
{
    for (int i = 0; i < numBytes; ++i)
        out.push_back(static_cast<char>((value >> (8 * i)) & 0xff));
}

/** Builds XML text + a trailer by hand, so that every field can be made wrong. */
std::string craft(const std::string& xml, const std::string& magic, std::uint32_t format, std::uint64_t length,
                  const std::string& payload)
{
    std::string out = xml;
    out.push_back('\0');
    out += magic;
    appendLE(out, format, 4);
    appendLE(out, length, 8);
    out += payload;
    return out;
}

std::string embedXml(const std::string& sha, std::uint64_t size, const char* enabled = "1")
{
    return std::string("<TabScoreSyncState version=\"2\"><File path=\"C:\\Music\\song.gp\"/><Embed enabled=\"") +
           enabled + "\" sha256=\"" + sha + "\" size=\"" + std::to_string(size) +
           "\"/><Sync anchorPpq=\"4\" expandRepeats=\"0\"/></TabScoreSyncState>";
}

} // namespace

TEST_CASE("Embed: the byte format is XML, NUL, magic, format, length, payload", "[state][embed]")
{
    const std::string payload = "GP-BYTES\x01\x02\x03 payload";
    const auto bytes = serializeState(stateWithEmbedded(payload));
    REQUIRE(bytes.has_value());

    const auto nul = nulPosition(*bytes);
    const auto* raw = static_cast<const unsigned char*>(bytes->getData());
    REQUIRE(bytes->getSize() == nul + 1 + 8 + 4 + 8 + payload.size());
    CHECK(std::memcmp(raw + nul + 1, "TSSEMBED", 8) == 0);
    CHECK(raw[nul + 9] == 1); // format 1, little-endian
    CHECK(raw[nul + 10] == 0);
    CHECK(raw[nul + 11] == 0);
    CHECK(raw[nul + 12] == 0);
    CHECK(raw[nul + 13] == payload.size()); // length, little-endian
    for (int i = 14; i < 21; ++i)
        CHECK(raw[nul + i] == 0);
    CHECK(std::memcmp(raw + nul + 21, payload.data(), payload.size()) == 0);

    // The XML part names the digest and the size, and is plain UTF-8 text.
    const auto text = toText(*bytes).substr(0, nul);
    CHECK(text.find("<TabScoreSyncState version=\"2\">") != std::string::npos);
    CHECK(text.find("<Embed enabled=\"1\" sha256=\"" + sha256Hex(payload.data(), payload.size()).toStdString() +
                    "\" size=\"" + std::to_string(payload.size()) + "\"/>") != std::string::npos);
}

TEST_CASE("Embed: round trip with the score embedded", "[state][embed]")
{
    auto state = stateWithEmbedded();
    state.sync.anchorDawPpq = 12.5;
    state.view.trackIndex = 2;

    const auto bytes = serializeState(state);
    REQUIRE(bytes.has_value());
    const auto read = parseStateBytes(bytes->getData(), bytes->getSize());
    REQUIRE(read.has_value());

    REQUIRE(read->embeddedBytes != nullptr);
    CHECK(*read->embeddedBytes == *state.embeddedBytes);
    CHECK(read->embeddedSha256 == state.embeddedSha256);
    CHECK(read->embedEnabled);
    CHECK(read->filePath == state.filePath);
    CHECK(read->sync.anchorDawPpq == 12.5);
    CHECK(read->view.trackIndex == 2);
}

TEST_CASE("Embed: switched off, nothing to embed and the standalone app write no trailer", "[state][embed]")
{
    SECTION("embedding is off")
    {
        auto state = stateWithEmbedded();
        state.embedEnabled = false;
        const auto bytes = serializeState(state);
        REQUIRE(bytes.has_value());
        CHECK(toText(*bytes).find('\0') == std::string::npos);
        const auto read = parseStateBytes(bytes->getData(), bytes->getSize());
        REQUIRE(read.has_value());
        CHECK_FALSE(read->embedEnabled);
        CHECK(read->embeddedBytes == nullptr);
        CHECK(read->embeddedSha256.isEmpty());
    }
    SECTION("no copy")
    {
        PluginState state;
        state.filePath = "C:\\Music\\song.gp";
        const auto bytes = serializeState(state);
        REQUIRE(bytes.has_value());
        CHECK(toText(*bytes).find('\0') == std::string::npos);
        const auto read = parseStateBytes(bytes->getData(), bytes->getSize());
        REQUIRE(read.has_value());
        CHECK(read->embedEnabled); // the default
        CHECK(read->embeddedBytes == nullptr);
    }
    SECTION("the standalone app never embeds")
    {
        StateWriteOptions options;
        options.allowEmbedding = false;
        const auto state = stateWithEmbedded();
        CHECK_FALSE(willWriteEmbeddedScore(state, options));
        const auto bytes = serializeState(state, options);
        REQUIRE(bytes.has_value());
        CHECK(toText(*bytes).find('\0') == std::string::npos);
        const auto read = parseStateBytes(bytes->getData(), bytes->getSize());
        REQUIRE(read.has_value());
        CHECK(read->embeddedBytes == nullptr);
        CHECK(read->embedEnabled); // the user's setting is still stored
        CHECK(read->filePath == state.filePath);
    }
    SECTION("an invalid digest or an empty payload is not written")
    {
        auto state = stateWithEmbedded();
        state.embeddedSha256 = "nothex";
        CHECK_FALSE(willWriteEmbeddedScore(state, {}));
        state = stateWithEmbedded("");
        CHECK_FALSE(willWriteEmbeddedScore(state, {}));
    }
}

TEST_CASE("Embed: a state of version 1 and the Phase 0 wrapper still read", "[state][embed]")
{
    const std::string v1 =
        "<TabScoreSyncState version=\"1\"><File path=\"C:\\Music\\a.gp\"/><Sync anchorPpq=\"3\"/></TabScoreSyncState>";
    const auto read = parse(v1);
    REQUIRE(read.has_value());
    CHECK(read->filePath == "C:\\Music\\a.gp");
    CHECK(read->sync.anchorDawPpq == 3.0);
    CHECK(read->embedEnabled); // no <Embed>: the default
    CHECK(read->embeddedBytes == nullptr);

    // The wrapper of copyXmlToBinary: magic, length, text, NUL (no trailer).
    std::string wrapped;
    appendLE(wrapped, 0x21324356, 4);
    appendLE(wrapped, v1.size(), 4);
    wrapped += v1;
    wrapped.push_back('\0');
    const auto fromWrapper = parse(wrapped);
    REQUIRE(fromWrapper.has_value());
    CHECK(fromWrapper->filePath == "C:\\Music\\a.gp");
    CHECK(fromWrapper->embeddedBytes == nullptr);

    // A newer version is read as far as it is understood.
    const auto newer = parse("<TabScoreSyncState version=\"9\"><Sync anchorPpq=\"5\"/><Future/></TabScoreSyncState>");
    REQUIRE(newer.has_value());
    CHECK(newer->sync.anchorDawPpq == 5.0);
}

TEST_CASE("Embed: a trailer that is wrong drops the embedded copy only", "[state][embed]")
{
    const std::string payload = "some score bytes";
    const auto sha = sha256Hex(payload.data(), payload.size()).toStdString();
    const auto xml = embedXml(sha, payload.size());
    const std::string magic = "TSSEMBED";

    // The unmodified crafted state works (a reference for the variants).
    {
        const auto read = parse(craft(xml, magic, 1, payload.size(), payload));
        REQUIRE(read.has_value());
        REQUIRE(read->embeddedBytes != nullptr);
        CHECK(toText(*read->embeddedBytes) == payload);
    }

    const auto requireDropped = [](const std::string& bytes)
    {
        const auto read = parse(bytes);
        REQUIRE(read.has_value()); // the XML part is still read ...
        CHECK(read->filePath == "C:\\Music\\song.gp");
        CHECK(read->sync.anchorDawPpq == 4.0);
        CHECK_FALSE(read->sync.expandRepeats);
        CHECK(read->embeddedBytes == nullptr); // ... and only the copy is dropped
        CHECK(read->embeddedSha256.isEmpty());
    };

    SECTION("bad magic")
    {
        requireDropped(craft(xml, "TSSEMBEX", 1, payload.size(), payload));
        requireDropped(craft(xml, "tssembed", 1, payload.size(), payload));
    }
    SECTION("unknown format version")
    {
        requireDropped(craft(xml, magic, 0, payload.size(), payload));
        requireDropped(craft(xml, magic, 2, payload.size(), payload));
        requireDropped(craft(xml, magic, 0xffffffff, payload.size(), payload));
    }
    SECTION("length does not match the bytes that follow")
    {
        requireDropped(craft(xml, magic, 1, payload.size() + 1, payload));
        requireDropped(craft(xml, magic, 1, payload.size() - 1, payload));
        requireDropped(craft(xml, magic, 1, 0, payload));
        requireDropped(craft(xml, magic, 1, payload.size(), payload + "extra"));
        requireDropped(craft(xml, magic, 1, payload.size(), payload.substr(0, payload.size() - 3)));
    }
    SECTION("more than 64 MiB declared")
    {
        requireDropped(craft(xml, magic, 1, kMaxEmbeddedFileBytes + 1, payload));
        requireDropped(craft(xml, magic, 1, 0xffffffffffffffffULL, payload));
        requireDropped(craft(xml, magic, 1, 0x8000000000000000ULL + payload.size(), payload));
    }
    SECTION("truncated trailer")
    {
        const auto full = craft(xml, magic, 1, payload.size(), payload);
        for (std::size_t cut = xml.size() + 1; cut < xml.size() + 21; ++cut)
            requireDropped(full.substr(0, cut)); // every cut inside the header
        requireDropped(xml + std::string(1, '\0')); // the NUL only
    }
    SECTION("the digest or the size in <Embed> do not match")
    {
        requireDropped(craft(embedXml(std::string(64, '0'), payload.size()), magic, 1, payload.size(), payload));
        requireDropped(craft(embedXml(sha, payload.size() + 1), magic, 1, payload.size(), payload));
        requireDropped(craft(embedXml(sha.substr(1), payload.size()), magic, 1, payload.size(), payload));
        requireDropped(craft(embedXml(sha + "0", payload.size()), magic, 1, payload.size(), payload));
        requireDropped(craft(embedXml("zz" + sha.substr(2), payload.size()), magic, 1, payload.size(),
                             payload));
        requireDropped(craft(embedXml(sha, 0), magic, 1, payload.size(), payload));
        // A payload that was changed after saving (digest check).
        auto changed = payload;
        changed[3] ^= 1;
        requireDropped(craft(xml, magic, 1, changed.size(), changed));
    }
    SECTION("a trailer without <Embed sha256 size>")
    {
        requireDropped(craft("<TabScoreSyncState version=\"2\"><File path=\"C:\\Music\\song.gp\"/><Sync anchorPpq=\"4\" "
                             "expandRepeats=\"0\"/></TabScoreSyncState>",
                             magic, 1, payload.size(), payload));
        requireDropped(craft("<TabScoreSyncState version=\"2\"><File path=\"C:\\Music\\song.gp\"/><Embed enabled=\"1\"/>"
                             "<Sync anchorPpq=\"4\" expandRepeats=\"0\"/></TabScoreSyncState>",
                             magic, 1, payload.size(), payload));
    }
    SECTION("embedding switched off but a trailer is present")
    {
        const auto read = parse(craft(embedXml(sha, payload.size(), "0"), magic, 1, payload.size(), payload));
        REQUIRE(read.has_value());
        CHECK_FALSE(read->embedEnabled);
        CHECK(read->embeddedBytes == nullptr);
    }
    SECTION("junk after the NUL")
    {
        requireDropped(xml + std::string(1, '\0') + "garbage that is not a trailer at all, just junk bytes");
        requireDropped(xml + std::string(5, '\0'));
        requireDropped(xml + std::string(1, '\0') + std::string(100, '\0'));
    }
}

TEST_CASE("Embed: limits on the XML part and on the whole block", "[state][embed]")
{
    // The XML text keeps its own limit (kMaxStateBytes) whatever follows.
    std::string big = "<TabScoreSyncState version=\"2\"><Sync anchorPpq=\"1\"/><!--";
    big += std::string(kMaxStateBytes, 'x');
    big += "--></TabScoreSyncState>";
    CHECK_FALSE(parse(big).has_value());
    CHECK_FALSE(parse(big + std::string(1, '\0') + "junk").has_value());

    // An empty XML part, and a block larger than any state can be.
    CHECK_FALSE(parse(std::string(1, '\0') + "TSSEMBED").has_value());
    CHECK_FALSE(parseStateBytes(nullptr, 10).has_value());
    CHECK_FALSE(parseStateBytes("x", 0).has_value());
    CHECK(kMaxStateBlockBytes == kMaxStateBytes + kEmbedTrailerHeaderBytes + kMaxEmbeddedFileBytes);
}

TEST_CASE("Embed: the largest score that is embedded", "[state][embed]")
{
    // A payload of exactly 64 MiB round-trips; one byte more is not written.
    const std::string payload(static_cast<std::size_t>(kMaxEmbeddedFileBytes), 'z');
    auto state = stateWithEmbedded(payload);
    CHECK(willWriteEmbeddedScore(state, {}));
    const auto bytes = serializeState(state);
    REQUIRE(bytes.has_value());
    CHECK(bytes->getSize() <= kMaxStateBlockBytes);
    const auto read = parseStateBytes(bytes->getData(), bytes->getSize());
    REQUIRE(read.has_value());
    REQUIRE(read->embeddedBytes != nullptr);
    CHECK(read->embeddedBytes->getSize() == payload.size());

    // One byte more (a made-up digest: hashing another 64 MiB would only slow the test down).
    PluginState tooBig;
    tooBig.embeddedBytes = makeBlock(payload + "!");
    tooBig.embeddedSha256 = juce::String(std::string(64, 'c'));
    CHECK_FALSE(willWriteEmbeddedScore(tooBig, {}));
    const auto without = serializeState(tooBig);
    REQUIRE(without.has_value());
    CHECK(without->getSize() < 4096);
}

TEST_CASE("Embed: the path is saved relative to the home folder", "[state][embed][portable]")
{
    PluginState state;
    state.filePath = "C:\\Users\\bob\\Music\\song.gp";
    StateWriteOptions options;
    options.homePath = "C:\\Users\\bob";

    const auto xml = toXml(state, options);
    REQUIRE(xml != nullptr);
    const auto* file = xml->getChildByName("File");
    REQUIRE(file != nullptr);
#if JUCE_WINDOWS
    CHECK(file->getStringAttribute("path") == "~/Music/song.gp"); // the platform's own rules decide
#endif

    // Without a home the path stays as it is.
    const auto plain = toXml(state);
    CHECK(plain->getChildByName("File")->getStringAttribute("path") == state.filePath);

    // Reading expands "~/" with the home folder of the reading computer (rules of this platform).
    const auto text = std::string("<TabScoreSyncState version=\"2\"><File path=\"~/Music/song.gp\"/></TabScoreSyncState>");
#if JUCE_WINDOWS
    const auto read = parseStateBytes(text.data(), text.size(), "D:\\Home\\alice");
    REQUIRE(read.has_value());
    CHECK(read->filePath == "D:\\Home\\alice\\Music\\song.gp");
#else
    const auto read = parseStateBytes(text.data(), text.size(), "/home/alice");
    REQUIRE(read.has_value());
    CHECK(read->filePath == "/home/alice/Music/song.gp");
#endif

    // An unusable "~/" path stays as written (and is rejected later as a relative path).
    const auto bad = std::string("<TabScoreSyncState version=\"2\"><File path=\"~/../x.gp\"/></TabScoreSyncState>");
    const auto badRead = parseStateBytes(bad.data(), bad.size(), "/home/alice");
    REQUIRE(badRead.has_value());
    CHECK(badRead->filePath == "~/../x.gp");

    // No home known: the same.
    const auto noHome = parseStateBytes(text.data(), text.size(), juce::String());
    REQUIRE(noHome.has_value());
    CHECK(noHome->filePath == "~/Music/song.gp");
}

TEST_CASE("Embed: no digest of the score file is written or read", "[state][embed]")
{
    // Rule A: a state that names a path must not reveal anything about what is at that path.
    PluginState state = stateWithEmbedded();
    state.embedEnabled = false; // even then
    const auto bytes = serializeState(state);
    REQUIRE(bytes.has_value());
    const auto text = toText(*bytes);
    const auto file = text.substr(text.find("<File"), text.find("/>", text.find("<File")) - text.find("<File"));
    CHECK(file.find("sha256") == std::string::npos);
    CHECK(text.find(sha256Hex("GP-BYTES", 8).toStdString()) == std::string::npos);

    // A <File sha256> attribute in a state (from anywhere) is ignored.
    const std::string withDigest = "<TabScoreSyncState version=\"2\"><File path=\"C:\\a.gp\" sha256=\"" +
                                   std::string(64, 'a') + "\"/></TabScoreSyncState>";
    const auto read = parse(withDigest);
    REQUIRE(read.has_value());
    CHECK(read->filePath == "C:\\a.gp");
    CHECK(read->embeddedBytes == nullptr);
}

TEST_CASE("Embed: a SHA-256 in <Embed> that is not exactly 64 hex characters counts as absent", "[state][embed]")
{
    const std::string payload = "bytes";
    const auto good = sha256Hex(payload.data(), payload.size()).toStdString();
    const auto readWith = [&](const std::string& sha)
    {
        std::string xml = "<TabScoreSyncState version=\"2\"><Embed enabled=\"1\" sha256=\"" + sha + "\" size=\"5\"/>" +
                          "</TabScoreSyncState>";
        std::string bytes = xml;
        bytes.push_back('\0');
        bytes += "TSSEMBED";
        appendLE(bytes, 1, 4);
        appendLE(bytes, payload.size(), 8);
        bytes += payload;
        return parse(bytes);
    };
    REQUIRE(readWith(good).has_value());
    CHECK(readWith(good)->embeddedBytes != nullptr);
    CHECK(readWith(juce::String(good).toUpperCase().toStdString())->embeddedBytes != nullptr); // case-insensitive
    CHECK(readWith(good.substr(1))->embeddedBytes == nullptr);
    CHECK(readWith(good + "0")->embeddedBytes == nullptr);
    CHECK(readWith("g" + good.substr(1))->embeddedBytes == nullptr);
    CHECK(readWith("")->embeddedBytes == nullptr);
}
