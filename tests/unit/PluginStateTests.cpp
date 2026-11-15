// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/state/PluginState.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cmath>
#include <optional>
#include <string>

#include <juce_core/juce_core.h>

using namespace tss::core;
using Catch::Approx;

namespace
{

std::optional<PluginState> parseText(const std::string& text)
{
    return parsePluginState(text.data(), text.size());
}

std::optional<PluginState> roundTrip(const PluginState& state)
{
    const auto xml = toXml(state);
    REQUIRE(xml != nullptr);
    const auto text = xml->toString().toStdString();
    return parseText(text);
}

} // namespace

TEST_CASE("PluginState has sensible defaults", "[state]")
{
    const PluginState state;
    CHECK(state.filePath.isEmpty());
    CHECK(state.sync.anchorDawPpq == 0.0);
    CHECK(state.sync.expandRepeats);
    CHECK(state.sync.displayOffsetMs == 0.0);
    CHECK(state.sync.followEnabled);
    CHECK(state.editorWidth == 0);
    CHECK(state.editorHeight == 0);
}

TEST_CASE("PluginState round-trips through XML", "[state]")
{
    PluginState state;
    // "日本" encoded as UTF-8 escapes, so the source file stays ASCII.
    state.filePath =
        juce::String::fromUTF8("C:\\Users\\Someone\\Music\\My <Song> & \"Friends\" \xE6\x97\xA5\xE6\x9C\xAC.gp");
    state.sync.anchorDawPpq = 1234.5;
    state.sync.expandRepeats = false;
    state.sync.displayOffsetMs = -37.25;
    state.sync.followEnabled = false;
    state.editorWidth = 1200;
    state.editorHeight = 800;

    const auto xml = toXml(state);
    REQUIRE(xml != nullptr);
    CHECK(xml->hasTagName("TabScoreSyncState"));
    CHECK(xml->getIntAttribute("version") == 1);

    SECTION("through the XmlElement")
    {
        const auto read = fromXml(*xml);
        REQUIRE(read.has_value());
        CHECK(read->filePath == state.filePath);
        CHECK(read->sync == state.sync);
        CHECK(read->editorWidth == 1200);
        CHECK(read->editorHeight == 800);
    }
    SECTION("through text")
    {
        const auto read = roundTrip(state);
        REQUIRE(read.has_value());
        CHECK(read->filePath == state.filePath);
        CHECK(read->sync.anchorDawPpq == Approx(1234.5));
        CHECK_FALSE(read->sync.expandRepeats);
        CHECK(read->sync.displayOffsetMs == Approx(-37.25));
        CHECK_FALSE(read->sync.followEnabled);
        CHECK(read->editorWidth == 1200);
        CHECK(read->editorHeight == 800);
    }
    SECTION("through a header-prefixed document")
    {
        const std::string text = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n" + xml->toString().toStdString();
        const auto read = parseText(text);
        REQUIRE(read.has_value());
        CHECK(read->filePath == state.filePath);
    }
}

TEST_CASE("PluginState round-trips awkward numbers", "[state]")
{
    for (const double anchor : {0.0, -4.0, 0.1, 7.0 / 3.0, 9'999'999.875, -1.0e7})
    {
        PluginState state;
        state.sync.anchorDawPpq = anchor;
        const auto read = roundTrip(state);
        REQUIRE(read.has_value());
        CAPTURE(anchor);
        CHECK(read->sync.anchorDawPpq == Approx(anchor).margin(1e-9));
    }
}

TEST_CASE("The empty Phase 0 state loads as defaults", "[state]")
{
    const auto read = parseText("<TabScoreSyncState version=\"1\"/>");
    REQUIRE(read.has_value());
    CHECK(read->filePath.isEmpty());
    CHECK(read->sync == SyncSettings{});
    CHECK(read->editorWidth == 0);

    // Also with the XML declaration juce::XmlElement::toString() may add.
    juce::XmlElement phase0("TabScoreSyncState");
    phase0.setAttribute("version", 1);
    const auto fromElement = fromXml(phase0);
    REQUIRE(fromElement.has_value());
    CHECK(fromElement->sync == SyncSettings{});
}

TEST_CASE("Reading a state is tolerant", "[state]")
{
    SECTION("unknown elements and attributes are ignored")
    {
        const auto read = parseText("<TabScoreSyncState version=\"1\" future=\"yes\">"
                                    "<File path=\"/a/b.gp\" embedded=\"true\" sha256=\"abc\"/>"
                                    "<EmbeddedFile encoding=\"base64\">AAAA</EmbeddedFile>"
                                    "<Sync anchorPpq=\"8\" mystery=\"1\"/>"
                                    "<View tracks=\"0\"/>"
                                    "</TabScoreSyncState>");
        REQUIRE(read.has_value());
        CHECK(read->filePath == "/a/b.gp");
        CHECK(read->sync.anchorDawPpq == 8.0);
        CHECK(read->sync.expandRepeats); // missing -> default
        CHECK(read->sync.followEnabled);
    }
    SECTION("a newer version is read as far as it is understood")
    {
        const auto read = parseText("<TabScoreSyncState version=\"7\"><File path=\"x.gp\"/>"
                                    "<Sync anchorPpq=\"4\" follow=\"0\"/></TabScoreSyncState>");
        REQUIRE(read.has_value());
        CHECK(read->filePath == "x.gp");
        CHECK(read->sync.anchorDawPpq == 4.0);
        CHECK_FALSE(read->sync.followEnabled);
    }
    SECTION("a missing version is accepted")
    {
        CHECK(parseText("<TabScoreSyncState/>").has_value());
    }
    SECTION("the wrong root tag is rejected")
    {
        CHECK_FALSE(parseText("<VstScoreSyncState version=\"1\"/>").has_value());
        CHECK_FALSE(parseText("<Other/>").has_value());
        CHECK_FALSE(fromXml(juce::XmlElement("Other")).has_value());
    }
    SECTION("boolean spellings")
    {
        const auto read =
            parseText("<TabScoreSyncState><Sync expandRepeats=\"false\" follow=\"TRUE\"/></TabScoreSyncState>");
        REQUIRE(read.has_value());
        CHECK_FALSE(read->sync.expandRepeats);
        CHECK(read->sync.followEnabled);

        const auto junk =
            parseText("<TabScoreSyncState><Sync expandRepeats=\"maybe\" follow=\"\"/></TabScoreSyncState>");
        REQUIRE(junk.has_value());
        CHECK(junk->sync.expandRepeats); // default
        CHECK(junk->sync.followEnabled); // default
    }
}

TEST_CASE("Reading a state sanitises numbers", "[state]")
{
    SECTION("non-finite and unparsable numbers give the defaults")
    {
        for (const char* bad : {"nan", "NaN", "inf", "-inf", "Infinity", "abc", "", "--5"})
        {
            CAPTURE(bad);
            const std::string text = std::string("<TabScoreSyncState><Sync anchorPpq=\"") + bad +
                                     "\" displayOffsetMs=\"" + bad + "\"/></TabScoreSyncState>";
            const auto read = parseText(text);
            REQUIRE(read.has_value());
            CHECK(std::isfinite(read->sync.anchorDawPpq));
            CHECK(std::isfinite(read->sync.displayOffsetMs));
            CHECK(std::fabs(read->sync.anchorDawPpq) <= 1.0e7);
            CHECK(std::fabs(read->sync.displayOffsetMs) <= 2000.0);
        }
    }
    SECTION("out-of-range numbers are clamped")
    {
        const auto read = parseText("<TabScoreSyncState>"
                                    "<Sync anchorPpq=\"1e30\" displayOffsetMs=\"-99999\"/>"
                                    "<Editor width=\"100000\" height=\"-5\"/></TabScoreSyncState>");
        REQUIRE(read.has_value());
        CHECK(std::fabs(read->sync.anchorDawPpq) <= 1.0e7);
        CHECK(read->sync.displayOffsetMs == -2000.0);
        CHECK(read->editorWidth == 8192);
        CHECK(read->editorHeight == 0);

        const auto huge = parseText("<TabScoreSyncState><Sync anchorPpq=\"123456789012345678901234567890\"/>"
                                    "<Editor width=\"99999999999999999999\" height=\"x\"/></TabScoreSyncState>");
        REQUIRE(huge.has_value());
        CHECK(std::fabs(huge->sync.anchorDawPpq) <= 1.0e7);
        CHECK(huge->editorWidth >= 0);
        CHECK(huge->editorWidth <= 8192);
        CHECK(huge->editorHeight == 0);
    }
    SECTION("an overlong path is dropped, the limit itself is kept")
    {
        PluginState state;
        state.filePath = juce::String::repeatedString("a", kMaxStatePathLength);
        auto read = roundTrip(state);
        REQUIRE(read.has_value());
        CHECK(read->filePath.length() == kMaxStatePathLength);

        state.filePath = juce::String::repeatedString("a", kMaxStatePathLength + 1);
        read = roundTrip(state);
        REQUIRE(read.has_value());
        CHECK(read->filePath.isEmpty());
    }
}

TEST_CASE("Parsing raw state text rejects hostile input", "[state][robustness]")
{
    SECTION("empty, null and oversized input")
    {
        CHECK_FALSE(parsePluginState(nullptr, 10).has_value());
        CHECK_FALSE(parsePluginState("x", 0).has_value());
        CHECK_FALSE(parseText("").has_value());
        const std::string big =
            "<TabScoreSyncState><File path=\"" + std::string(kMaxStateBytes, 'a') + "\"/></TabScoreSyncState>";
        CHECK_FALSE(parseText(big).has_value());
    }
    SECTION("not XML")
    {
        CHECK_FALSE(parseText("hello").has_value());
        CHECK_FALSE(parseText("{\"json\": true}").has_value());
        CHECK_FALSE(parseText("<TabScoreSyncState").has_value());
        CHECK_FALSE(parseText("<TabScoreSyncState><File path=\"x\"></TabScoreSyncState>").has_value());
        CHECK_FALSE(parseText("<TabScoreSyncState version=\"1\"/><TabScoreSyncState/>").has_value());
    }
    SECTION("NUL bytes")
    {
        const std::string text("<TabScoreSyncState version=\"1\"\0/>", 33);
        CHECK_FALSE(parseText(text).has_value());
    }
    SECTION("DTDs and entity declarations")
    {
        CHECK_FALSE(parseText("<!DOCTYPE x [<!ENTITY a \"aaaa\">]><TabScoreSyncState/>").has_value());
    }
    SECTION("deep nesting does not overflow the stack")
    {
        std::string text = "<TabScoreSyncState>";
        for (int i = 0; i < 100000; ++i)
            text += "<a>";
        CHECK_FALSE(parseText(text).has_value());

        std::string closed = "<TabScoreSyncState>";
        for (int i = 0; i < 20000; ++i)
            closed += "<a>";
        for (int i = 0; i < 20000; ++i)
            closed += "</a>";
        closed += "</TabScoreSyncState>";
        CHECK_FALSE(parseText(closed).has_value());
    }
    SECTION("many nodes or names")
    {
        std::string wide = "<TabScoreSyncState>";
        for (int i = 0; i < 5000; ++i)
            wide += "<x/>";
        wide += "</TabScoreSyncState>";
        CHECK_FALSE(parseText(wide).has_value());

        std::string names = "<TabScoreSyncState>";
        for (int i = 0; i < 200; ++i)
            names += "<n" + std::to_string(i) + "/>";
        names += "</TabScoreSyncState>";
        CHECK_FALSE(parseText(names).has_value());
    }
    SECTION("binary garbage never crashes")
    {
        std::string garbage;
        for (int i = 1; i < 2000; ++i)
            garbage.push_back(static_cast<char>((i * 37) % 255 + 1));
        CHECK_FALSE(parseText(garbage).has_value());
    }
}

TEST_CASE("Invalid UTF-8 in a path does not crash", "[state][robustness]")
{
    const std::string text = "<TabScoreSyncState><File path=\"\xFF\xFE\xC0\x80 bad.gp\"/></TabScoreSyncState>";
    // Text that is not strictly valid UTF-8 is rejected as a whole.
    CHECK_FALSE(parseText(text).has_value());
}

TEST_CASE("State text must be strictly valid UTF-8", "[state][robustness][utf8]")
{
    const std::string head = "<TabScoreSyncState version=\"1\"><File path=\"";
    const std::string tail = "\"/></TabScoreSyncState>";
    const auto withPath = [&](const std::string& path) { return parseText(head + path + tail); };

    // Sanity: the same text with a valid path loads.
    REQUIRE(withPath("C:/a.gp").has_value());

    // A lead byte right before the closing quote (JUCE would step over the quote).
    for (const char* lead : {"\xC3", "\xE3", "\xF0"})
        CHECK_FALSE(withPath(std::string("C:/a") + lead).has_value());
    // A lead byte with a truncated continuation before the quote.
    CHECK_FALSE(withPath(std::string("C:/a\xE3\x81")).has_value());
    CHECK_FALSE(withPath(std::string("C:/a\xF0\x9F\x98")).has_value());

    // A lead byte as the very last byte of the whole text.
    CHECK_FALSE(parseText(head + "C:/a.gp" + tail + "\xE3").has_value());
    CHECK_FALSE(parseText(head + "C:/a.gp" + tail + "\xC3").has_value());

    // Overlong encodings: "/" as C0 AF, NUL as C0 80, "A" as E0 81 81, U+0800 as F0 80 A0 80.
    CHECK_FALSE(withPath(std::string("C:\xC0\xAF"
                                     "a.gp"))
                    .has_value());
    CHECK_FALSE(withPath(std::string("C:\xC0\x80"
                                     "a.gp"))
                    .has_value());
    CHECK_FALSE(withPath(std::string("C:\xE0\x81\x81"
                                     "a.gp"))
                    .has_value());
    CHECK_FALSE(withPath(std::string("C:\xF0\x80\xA0\x80"
                                     "a.gp"))
                    .has_value());

    // Surrogates (CESU-8 style) and code points above U+10FFFF.
    CHECK_FALSE(withPath(std::string("C:/\xED\xA0\x80"
                                     "a.gp"))
                    .has_value());
    CHECK_FALSE(withPath(std::string("C:/\xED\xBF\xBF"
                                     "a.gp"))
                    .has_value());
    CHECK_FALSE(withPath(std::string("C:/\xF4\x90\x80\x80"
                                     "a.gp"))
                    .has_value());
    CHECK_FALSE(withPath(std::string("C:/\xF8\x88\x80\x80\x80"
                                     "a.gp"))
                    .has_value());

    // Stray continuation bytes and bytes that never occur in UTF-8.
    CHECK_FALSE(withPath(std::string("C:/\x80"
                                     "a.gp"))
                    .has_value());
    CHECK_FALSE(withPath(std::string("C:/\xFF"
                                     "a.gp"))
                    .has_value());

    // An invalid byte in an element name or between attributes is rejected as well.
    CHECK_FALSE(parseText("<TabScoreSyncState version=\"1\"><Fil\xE3>x</Fil\xE3></TabScoreSyncState>").has_value());
    CHECK_FALSE(parseText("<TabScoreSyncState \xC3 version=\"1\"/>").has_value());

    // An embedded NUL is rejected.
    CHECK_FALSE(parseText(std::string("<TabScoreSyncState version=\"1\"/>") + '\0').has_value());
    CHECK_FALSE(parseText(std::string("<TabScoreSyncState ver") + '\0' + "sion=\"1\"/>").has_value());
}

TEST_CASE("A valid Japanese and emoji path still round-trips", "[state][utf8]")
{
    PluginState original;
    original.filePath = juce::String(juce::CharPointer_UTF8("C:\\\xE6\x9B\xB2\\\xE3\x83\x86\xE3\x82\xB9\xE3\x83\x88 "
                                                            "\xF0\x9F\x8E\xB8.gp"));
    REQUIRE(original.filePath.length() > 8);
    const auto restored = roundTrip(original);
    REQUIRE(restored.has_value());
    CHECK(restored->filePath == original.filePath);
}

TEST_CASE("Reading a state survives integers that overflow", "[state]")
{
    // juce::String::getLargeIntValue overflows (undefined behaviour) on these; the saturating parser
    // must turn them into clamped values without any UB.
    SECTION("INT64_MIN and beyond in the editor size")
    {
        const auto read = parseText("<TabScoreSyncState><Editor width=\"-9223372036854775808\" "
                                    "height=\"9223372036854775808\"/></TabScoreSyncState>");
        REQUIRE(read.has_value());
        CHECK(read->editorWidth == 0);
        CHECK(read->editorHeight == kMaxStateEditorSize);
    }
    SECTION("absurdly long digit strings")
    {
        const std::string digits(20000, '9'); // below the per-value limit of the pre-scan
        const auto read = parseText("<TabScoreSyncState><Editor width=\"" + digits + "\" height=\"-" + digits +
                                    "\"/></TabScoreSyncState>");
        REQUIRE(read.has_value());
        // Too long to be a number at all: the defaults apply.
        CHECK(read->editorWidth == 0);
        CHECK(read->editorHeight == 0);
    }
    SECTION("ordinary values, signs and whitespace")
    {
        const auto read = parseText("<TabScoreSyncState><Editor width=\" +900 \" height=\"640\"/></TabScoreSyncState>");
        REQUIRE(read.has_value());
        CHECK(read->editorWidth == 900);
        CHECK(read->editorHeight == 640);
    }
    SECTION("text that is not an integer gives the default")
    {
        const auto read = parseText("<TabScoreSyncState><Editor width=\"12px\" height=\"1e3\"/></TabScoreSyncState>");
        REQUIRE(read.has_value());
        CHECK(read->editorWidth == 0);
        CHECK(read->editorHeight == 0);
    }
}

TEST_CASE("toXml returns a document that fromXml accepts", "[state]")
{
    const auto xml = toXml(PluginState{});
    REQUIRE(xml != nullptr);
    CHECK(fromXml(*xml).has_value());
}

TEST_CASE("A state path made of entities is rejected quickly", "[state][robustness][xml]")
{
    // juce::XmlDocument takes seconds for a value like this (it runs on the message thread).
    const auto timed = [](const std::string& text)
    {
        const auto start = std::chrono::steady_clock::now();
        const auto result = parseText(text);
        const auto seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        CHECK(seconds < 1.0);
        return result;
    };

    std::string entities;
    while (entities.size() < kMaxStateBytes - 200)
        entities += "&amp;";
    CHECK_FALSE(
        timed("<TabScoreSyncState version=\"1\"><File path=\"" + entities + "\"/></TabScoreSyncState>").has_value());

    // Over the byte limit of one value, without any entity.
    CHECK_FALSE(timed("<TabScoreSyncState version=\"1\"><File path=\"" + std::string(100 * 1024, 'a') +
                      "\"/></TabScoreSyncState>")
                    .has_value());

    // The longest legal path (4096 characters, each one escaped, 24 KiB of text) still loads:
    std::string legal;
    for (int i = 0; i < kMaxStatePathLength; ++i)
        legal += "&quot;";
    const auto state = timed("<TabScoreSyncState version=\"1\"><File path=\"" + legal + "\"/></TabScoreSyncState>");
    REQUIRE(state.has_value());
    CHECK(state->filePath.length() == kMaxStatePathLength);

    // A real 4096-character path written normally round-trips.
    PluginState original;
    original.filePath = juce::String("C:\\") + juce::String::repeatedString("a", kMaxStatePathLength - 6) + ".gp";
    REQUIRE(original.filePath.length() == kMaxStatePathLength);
    const auto restored = roundTrip(original);
    REQUIRE(restored.has_value());
    CHECK(restored->filePath == original.filePath);
}
