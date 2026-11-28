// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/ViewZoom.h"
#include "core/state/PluginState.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cmath>
#include <optional>
#include <string>
#include <utility>
#include <vector>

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
    CHECK(xml->getIntAttribute("version") == kPluginStateVersion);
    CHECK(kPluginStateVersion == 2);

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

TEST_CASE("A state with misparsed character references is rejected quickly", "[state][robustness][xml]")
{
    const auto repeated = [](const std::string& text, int count)
    {
        std::string out;
        for (int i = 0; i < count; ++i)
            out += text;
        return out;
    };
    const auto start = std::chrono::steady_clock::now();
    CHECK_FALSE(parseText("<TabScoreSyncState version=\"1\"><File path=\"&#x\"/>" + repeated("&amp;", 150000) +
                          "</TabScoreSyncState>")
                    .has_value());
    CHECK_FALSE(parseText("<TabScoreSyncState version=\"1\">&#x<!--" + repeated("<a/>", 100000) +
                          "--></TabScoreSyncState>")
                    .has_value());
    CHECK_FALSE(parseText("<TabScoreSyncState version=\"1\"><File path=\"&foo\"/>;\"/></TabScoreSyncState>")
                    .has_value());
    CHECK(std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() < 2.0);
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

// ------------------------------------------------------------------------------------------------
// The view (Phase 3c): track, zoom, auto-scroll mode
// ------------------------------------------------------------------------------------------------

TEST_CASE("The view has defaults and an empty state loads them", "[state][view]")
{
    const PluginState state;
    CHECK(state.view.trackIndex == -1);
    CHECK(state.view.trackName.isEmpty());
    CHECK(state.view.zoom == 1.0);
    CHECK(state.view.scrollMode == AutoScrollMode::Page);

    // No View element at all (a state of Phase 2 or earlier).
    const auto read = parseText("<TabScoreSyncState version=\"1\"><File path=\"/a/b.gp\"/></TabScoreSyncState>");
    REQUIRE(read.has_value());
    CHECK(read->view == ViewState{});
}

TEST_CASE("The view round-trips through XML", "[state][view]")
{
    PluginState state;
    // A Japanese word (UTF-8 escapes, so that the source stays ASCII) followed by markup characters.
    state.view.trackIndex = 3;
    state.view.trackName = juce::String::fromUTF8("\xE3\x82\xAE\xE3\x82\xBF\xE3\x83\xBC <1> & \"2\"");
    state.view.zoom = 1.25;
    state.view.scrollMode = AutoScrollMode::Smooth;

    const auto xml = toXml(state);
    REQUIRE(xml != nullptr);
    const auto* view = xml->getChildByName("View");
    REQUIRE(view != nullptr);
    CHECK(view->getIntAttribute("track") == 3);
    CHECK(view->getStringAttribute("scroll") == "smooth");

    SECTION("through the XmlElement")
    {
        const auto read = fromXml(*xml);
        REQUIRE(read.has_value());
        CHECK(read->view == state.view);
    }
    SECTION("through text")
    {
        const auto read = roundTrip(state);
        REQUIRE(read.has_value());
        CHECK(read->view == state.view);
        CHECK(read->view.zoom == 1.25);
    }

    SECTION("every zoom step survives exactly")
    {
        for (const int percent : kZoomPercentSteps)
        {
            PluginState one;
            one.view.zoom = percent / 100.0;
            const auto read = roundTrip(one);
            REQUIRE(read.has_value());
            CAPTURE(percent);
            CHECK(read->view.zoom == one.view.zoom);
        }
    }
}

TEST_CASE("An unset track is not written and reads back as unset", "[state][view]")
{
    PluginState state;
    state.view.zoom = 0.5;
    const auto xml = toXml(state);
    REQUIRE(xml != nullptr);
    const auto* view = xml->getChildByName("View");
    REQUIRE(view != nullptr);
    CHECK_FALSE(view->hasAttribute("track"));
    CHECK_FALSE(view->hasAttribute("trackName"));

    const auto read = roundTrip(state);
    REQUIRE(read.has_value());
    CHECK(read->view.trackIndex == -1);
    CHECK(read->view.trackName.isEmpty());
    CHECK(read->view.zoom == 0.5);
}

TEST_CASE("The row layout and the pinned header have defaults, round-trip and read tolerantly", "[state][view][row]")
{
    // Defaults: the page, with the header pinned (it only matters in the row).
    const ViewState defaults;
    CHECK(defaults.layoutMode == LayoutMode::Page);
    CHECK(defaults.pinHeader);

    PluginState state;
    state.view.layoutMode = LayoutMode::Horizontal;
    state.view.pinHeader = false;
    state.view.scrollMode = AutoScrollMode::Smooth;
    const auto xml = toXml(state);
    REQUIRE(xml != nullptr);
    const auto* view = xml->getChildByName("View");
    REQUIRE(view != nullptr);
    CHECK(view->getStringAttribute("layout") == "horizontal");
    CHECK(view->getIntAttribute("pinHeader") == 0);
    const auto read = roundTrip(state);
    REQUIRE(read.has_value());
    CHECK(read->view == state.view);

    PluginState page;
    page.view.pinHeader = true;
    const auto pageXml = toXml(page);
    REQUIRE(pageXml != nullptr);
    CHECK(pageXml->getChildByName("View")->getStringAttribute("layout") == "page");
    CHECK(pageXml->getChildByName("View")->getIntAttribute("pinHeader") == 1);
    CHECK(roundTrip(page)->view == page.view);

    const auto readView = [](const std::string& attributes)
    {
        const auto parsed = parseText("<TabScoreSyncState version=\"2\"><View " + attributes + "/></TabScoreSyncState>");
        REQUIRE(parsed.has_value());
        return parsed->view;
    };
    // A state written before Phase 4a has neither attribute: the defaults.
    CHECK(readView("track=\"1\" zoom=\"1.5\" scroll=\"smooth\"").layoutMode == LayoutMode::Page);
    CHECK(readView("track=\"1\" zoom=\"1.5\" scroll=\"smooth\"").pinHeader);
    CHECK(readView("layout=\"horizontal\"").layoutMode == LayoutMode::Horizontal);
    CHECK(readView("layout=\" horizontal \"").layoutMode == LayoutMode::Horizontal);
    // Unknown values fall back to the defaults.
    for (const char* bad : {"diagonal", "Horizontal", "", "row", "1"})
    {
        CAPTURE(bad);
        CHECK(readView(std::string("layout=\"") + bad + "\"").layoutMode == LayoutMode::Page);
    }
    CHECK_FALSE(readView("pinHeader=\"0\"").pinHeader);
    CHECK_FALSE(readView("pinHeader=\"false\"").pinHeader);
    CHECK(readView("pinHeader=\"1\"").pinHeader);
    for (const char* bad : {"maybe", "", "2", "-1", "yes"})
    {
        CAPTURE(bad);
        CHECK(readView(std::string("pinHeader=\"") + bad + "\"").pinHeader); // the default (on)
    }
    // The layout does not touch the other values.
    const auto mixed = readView("track=\"3\" zoom=\"2\" scroll=\"smooth\" layout=\"horizontal\" pinHeader=\"0\"");
    CHECK(mixed.trackIndex == 3);
    CHECK(mixed.zoom == 2.0);
    CHECK(mixed.scrollMode == AutoScrollMode::Smooth);
}

TEST_CASE("The paper of the score has a default, round-trips and is read tolerantly", "[state][view][paper]")
{
    // The light paper by default, written as such.
    const ViewState defaults;
    CHECK(defaults.paper == PaperMode::Light);
    const auto lightXml = toXml(PluginState{});
    REQUIRE(lightXml != nullptr);
    CHECK(lightXml->getChildByName("View")->getStringAttribute("paper") == "light");

    PluginState state;
    state.view.paper = PaperMode::Dark;
    state.view.zoom = 1.5;
    const auto xml = toXml(state);
    REQUIRE(xml != nullptr);
    CHECK(xml->getChildByName("View")->getStringAttribute("paper") == "dark");
    const auto read = roundTrip(state);
    REQUIRE(read.has_value());
    CHECK(read->view == state.view);
    CHECK(read->view.paper == PaperMode::Dark);

    const auto readView = [](const std::string& attributes)
    {
        const auto parsed = parseText("<TabScoreSyncState version=\"2\"><View " + attributes + "/></TabScoreSyncState>");
        REQUIRE(parsed.has_value());
        return parsed->view;
    };
    // A state written before the dark score has no attribute: the light paper.
    CHECK(readView("track=\"1\" zoom=\"1.5\"").paper == PaperMode::Light);
    CHECK(readView("paper=\"dark\"").paper == PaperMode::Dark);
    CHECK(readView("paper=\" dark \"").paper == PaperMode::Dark);
    for (const char* other : {"light", "Dark", "DARK", "", "sepia", "1", "true"})
    {
        CAPTURE(other);
        CHECK(readView(std::string("paper=\"") + other + "\"").paper == PaperMode::Light);
    }
    // The paper does not touch the other values.
    const auto mixed = readView("track=\"2\" zoom=\"2\" layout=\"horizontal\" pinHeader=\"0\" paper=\"dark\"");
    CHECK(mixed.trackIndex == 2);
    CHECK(mixed.zoom == 2.0);
    CHECK(mixed.layoutMode == LayoutMode::Horizontal);
    CHECK_FALSE(mixed.pinHeader);
}

TEST_CASE("Reading the view is tolerant", "[state][view]")
{
    const auto readView = [](const std::string& attributes)
    {
        const auto read = parseText("<TabScoreSyncState version=\"1\"><View " + attributes + "/></TabScoreSyncState>");
        REQUIRE(read.has_value());
        return read->view;
    };

    SECTION("an empty element gives the defaults")
    {
        CHECK(readView("") == ViewState{});
    }
    SECTION("unknown attributes and values are ignored")
    {
        const auto view = readView("future=\"1\" track=\"2\" scroll=\"diagonal\" zoom=\"2\"");
        CHECK(view.trackIndex == 2);
        CHECK(view.scrollMode == AutoScrollMode::Page); // unknown mode -> page
        CHECK(view.zoom == 2.0);
        CHECK(readView("scroll=\"smooth\"").scrollMode == AutoScrollMode::Smooth);
        CHECK(readView("scroll=\" smooth \"").scrollMode == AutoScrollMode::Smooth);
        CHECK(readView("scroll=\"Smooth\"").scrollMode == AutoScrollMode::Page); // exact spelling
        CHECK(readView("scroll=\"\"").scrollMode == AutoScrollMode::Page);
    }
    SECTION("the zoom is finite and clamped to 0.5 .. 3.0")
    {
        CHECK(readView("zoom=\"0.1\"").zoom == 0.5);
        CHECK(readView("zoom=\"0\"").zoom == 0.5);
        CHECK(readView("zoom=\"-3\"").zoom == 0.5);
        CHECK(readView("zoom=\"9\"").zoom == 3.0);
        CHECK(readView("zoom=\"1e300\"").zoom == 3.0);
        CHECK(readView("zoom=\"1.1\"").zoom == Approx(1.1)); // off the steps is fine
        for (const char* bad : {"nan", "NaN", "inf", "-inf", "Infinity", "abc", "", "1e999"})
        {
            CAPTURE(bad);
            const auto zoom = readView(std::string("zoom=\"") + bad + "\"").zoom;
            CHECK(std::isfinite(zoom));
            CHECK(zoom >= kMinViewZoom);
            CHECK(zoom <= kMaxViewZoom);
        }
        CHECK(readView("zoom=\"abc\"").zoom == 1.0);
        CHECK(readView("zoom=\"nan\"").zoom == 1.0);
    }
    SECTION("the track is a whole number; anything else is no choice")
    {
        CHECK(readView("track=\"0\"").trackIndex == 0);
        CHECK(readView("track=\" 7 \"").trackIndex == 7);
        for (const char* bad : {"-1", "-5", "abc", "", "1.5", "2x", "--3", "99999999999999999999",
                                "-99999999999999999999", "65536", "2147483648"})
        {
            CAPTURE(bad);
            CHECK(readView(std::string("track=\"") + bad + "\"").trackIndex == -1);
        }
        CHECK(readView("track=\"65535\"").trackIndex == 65535);
    }
    SECTION("a long track name is dropped, not cut")
    {
        const auto atLimit = readView("trackName=\"" + std::string(kMaxStateTrackNameLength, 'a') + "\"");
        CHECK(atLimit.trackName.length() == kMaxStateTrackNameLength);
        const auto over = readView("trackName=\"" + std::string(kMaxStateTrackNameLength + 1, 'a') + "\" track=\"1\"");
        CHECK(over.trackName.isEmpty());
        CHECK(over.trackIndex == 1); // the rest is kept
    }
}

TEST_CASE("A track name over the limit is not written", "[state][view]")
{
    PluginState state;
    state.view.trackIndex = 1;
    state.view.trackName = juce::String::repeatedString("a", kMaxStateTrackNameLength + 1);
    const auto xml = toXml(state);
    REQUIRE(xml != nullptr);
    CHECK_FALSE(xml->getChildByName("View")->hasAttribute("trackName"));

    state.view.trackName = juce::String::repeatedString("a", kMaxStateTrackNameLength);
    const auto read = roundTrip(state);
    REQUIRE(read.has_value());
    CHECK(read->view.trackName == state.view.trackName);
}

TEST_CASE("The longest legal view still loads quickly", "[state][view][robustness]")
{
    // Every character of the name written as an entity, next to a path of the longest legal size.
    std::string name;
    for (int i = 0; i < kMaxStateTrackNameLength; ++i)
        name += "&quot;";
    std::string path;
    for (int i = 0; i < kMaxStatePathLength; ++i)
        path += "&quot;";
    const auto text = "<TabScoreSyncState version=\"1\"><File path=\"" + path + "\"/><View track=\"1\" trackName=\"" +
                      name + "\" zoom=\"1.5\" scroll=\"smooth\"/></TabScoreSyncState>";
    const auto start = std::chrono::steady_clock::now();
    const auto read = parseText(text);
    const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    REQUIRE(read.has_value());
    CHECK(read->view.trackName.length() == kMaxStateTrackNameLength);
    CHECK(ms < 1000.0);
}

TEST_CASE("sanitizedView forces the values into range", "[state][view]")
{
    ViewState view;
    view.trackIndex = -4;
    view.zoom = std::nan("");
    CHECK(sanitizedView(view).trackIndex == -1);
    CHECK(sanitizedView(view).zoom == 1.0);

    view.trackIndex = kMaxStateTrackIndex + 1;
    view.zoom = 100.0;
    CHECK(sanitizedView(view).trackIndex == -1);
    CHECK(sanitizedView(view).zoom == kMaxViewZoom);

    view.trackIndex = 4;
    view.zoom = 0.25;
    CHECK(sanitizedView(view).trackIndex == 4);
    CHECK(sanitizedView(view).zoom == kMinViewZoom);
}

TEST_CASE("viewAfterLoadingFile resets the track for a new file and keeps it for a restored one", "[state][view]")
{
    const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("tss_view_reset.gp");
    const auto other = file.getSiblingFile("tss_view_other.gp");

    ViewState view;
    view.trackIndex = 3;
    view.trackName = "Lead";
    view.zoom = 2.0;
    view.scrollMode = AutoScrollMode::Smooth;

    SECTION("a file the user opened: no track, the zoom and the scroll mode stay")
    {
        const auto next = viewAfterLoadingFile(view, other.getFullPathName(), file);
        CHECK(next.trackIndex == -1);
        CHECK(next.trackName.isEmpty());
        CHECK(next.zoom == 2.0);
        CHECK(next.scrollMode == AutoScrollMode::Smooth);
    }
    SECTION("the file that the restored state names keeps its track")
    {
        CHECK(viewAfterLoadingFile(view, file.getFullPathName(), file) == view);
        // Another spelling of the same path (slashes) is the same file.
        CHECK(viewAfterLoadingFile(view, file.getFullPathName().replaceCharacter('\\', '/'), file) == view);
    }
    SECTION("no saved path or a refused one names no file")
    {
        CHECK(viewAfterLoadingFile(view, {}, file).trackIndex == -1);
        CHECK(viewAfterLoadingFile(view, "relative/x.gp", file).trackIndex == -1);
        CHECK(viewAfterLoadingFile(view, "relative/x.gp", file).zoom == 2.0);
    }
    SECTION("a view with no track stays as it is")
    {
        const ViewState none;
        CHECK(viewAfterLoadingFile(none, other.getFullPathName(), file) == none);
    }
}

TEST_CASE("PluginState: the standalone transport defaults and round-trips", "[state][standalone]")
{
    const PluginState defaults;
    CHECK(defaults.standalone.tempoMode == TempoMode::Score);
    CHECK(defaults.standalone.manualBpm == 120.0);
    CHECK(defaults.standalone.rate == 1.0);

    // Without a <Transport> element the defaults stay (an older state).
    const auto older = parseText("<TabScoreSyncState version=\"1\"><Sync anchorPpq=\"4\"/></TabScoreSyncState>");
    REQUIRE(older.has_value());
    CHECK(older->standalone == StandaloneSettings{});

    PluginState state;
    state.standalone.tempoMode = TempoMode::Manual;
    state.standalone.manualBpm = 87.5;
    state.standalone.rate = 0.75;

    const auto xml = toXml(state);
    REQUIRE(xml != nullptr);
    const auto* element = xml->getChildByName("Transport");
    REQUIRE(element != nullptr);
    CHECK(element->getStringAttribute("mode") == "manual");

    const auto read = roundTrip(state);
    REQUIRE(read.has_value());
    CHECK(read->standalone == state.standalone);

    state.standalone.tempoMode = TempoMode::Score;
    const auto score = roundTrip(state);
    REQUIRE(score.has_value());
    CHECK(score->standalone.tempoMode == TempoMode::Score);
    CHECK(score->standalone.manualBpm == 87.5);
}

TEST_CASE("PluginState: the standalone transport is validated when read", "[state][standalone]")
{
    const auto parse = [](const std::string& attributes)
    { return parseText("<TabScoreSyncState version=\"1\"><Transport " + attributes + "/></TabScoreSyncState>"); };

    SECTION("out-of-range numbers are clamped")
    {
        const auto state = parse("mode=\"manual\" bpm=\"5000\" rate=\"50\"");
        REQUIRE(state.has_value());
        CHECK(state->standalone.manualBpm == kMaxManualBpm);
        CHECK(state->standalone.rate == kMaxPlaybackRate);

        const auto low = parse("bpm=\"1\" rate=\"0\"");
        REQUIRE(low.has_value());
        CHECK(low->standalone.manualBpm == kMinManualBpm);
        CHECK(low->standalone.rate == kMinPlaybackRate);
    }
    SECTION("text that is not a number gives the default, not the lower limit")
    {
        const auto state = parse("bpm=\"fast\" rate=\"\"");
        REQUIRE(state.has_value());
        CHECK(state->standalone.manualBpm == kDefaultManualBpm);
        CHECK(state->standalone.rate == 1.0);
    }
    SECTION("non-finite numbers give the default")
    {
        const auto state = parse("bpm=\"inf\" rate=\"nan\"");
        REQUIRE(state.has_value());
        CHECK(state->standalone.manualBpm == kDefaultManualBpm);
        CHECK(state->standalone.rate == 1.0);
    }
    SECTION("an unknown mode is score, unknown attributes are ignored")
    {
        const auto state = parse("mode=\"turbo\" extra=\"1\" bpm=\"100\"");
        REQUIRE(state.has_value());
        CHECK(state->standalone.tempoMode == TempoMode::Score);
        CHECK(state->standalone.manualBpm == 100.0);
    }
    SECTION("a missing attribute gives its default")
    {
        const auto state = parse("mode=\"manual\"");
        REQUIRE(state.has_value());
        CHECK(state->standalone.tempoMode == TempoMode::Manual);
        CHECK(state->standalone.manualBpm == kDefaultManualBpm);
        CHECK(state->standalone.rate == 1.0);
    }
}

TEST_CASE("Notation overrides round-trip as children of <View> and are read tolerantly", "[state][view][notation]")
{
    PluginState state;
    state.view.notationOverrides = {{2, "Lead", NotationMode::Tab},
                                    {0, "", NotationMode::Standard},
                                    {5, "Bass", NotationMode::Both}};
    const auto xml = toXml(state);
    REQUIRE(xml != nullptr);
    const auto* view = xml->getChildByName("View");
    REQUIRE(view != nullptr);
    const auto* first = view->getChildByName("Notation");
    REQUIRE(first != nullptr);
    CHECK(first->getIntAttribute("track") == 2);
    CHECK(first->getStringAttribute("trackName") == "Lead");
    CHECK(first->getStringAttribute("mode") == "tab");
    CHECK_FALSE(first->getNextElement()->hasAttribute("trackName"));
    const auto read = roundTrip(state);
    REQUIRE(read.has_value());
    CHECK(read->view == state.view);

    // No overrides: no children, and a state from before Phase 4c reads as no overrides.
    CHECK(toXml(PluginState{})->getChildByName("View")->getNumChildElements() == 0);
    const auto old = parseText("<TabScoreSyncState version=\"2\"><View track=\"1\"/></TabScoreSyncState>");
    REQUIRE(old.has_value());
    CHECK(old->view.notationOverrides.empty());

    // Invalid entries are ignored; valid ones around them are kept.
    const auto text = std::string("<TabScoreSyncState version=\"2\"><View>") +
                      "<Notation track=\"1\" mode=\"tab\"/>" +
                      "<Notation track=\"2\" mode=\"both \"/>" +         // trimmed
                      "<Notation track=\"3\" mode=\"slash\"/>" +        // unknown mode
                      "<Notation track=\"-4\" mode=\"tab\"/>" +         // bad index
                      "<Notation mode=\"tab\"/>" +                       // no index
                      "<Notation track=\"99999999\" mode=\"tab\"/>" +   // index too large
                      "<Notation track=\"5\" trackName=\"" + std::string(1025, 'x') + "\" mode=\"tab\"/>" +
                      "<Notation track=\"6\" mode=\"standard\" extra=\"1\"/>" +
                      "</View></TabScoreSyncState>";
    const auto parsed = parseText(text);
    REQUIRE(parsed.has_value());
    const auto& list = parsed->view.notationOverrides;
    REQUIRE(list.size() == 3);
    CHECK(list[0].trackIndex == 1);
    CHECK(list[0].mode == NotationMode::Tab);
    CHECK(list[1].trackIndex == 2);
    CHECK(list[1].mode == NotationMode::Both);
    CHECK(list[2].trackIndex == 6);
    CHECK(list[2].mode == NotationMode::Standard);
}

TEST_CASE("Notation overrides are bounded", "[state][view][notation]")
{
    std::string text = "<TabScoreSyncState version=\"2\"><View>";
    for (int i = 0; i < 300; ++i)
        text += "<Notation track=\"" + std::to_string(i) + "\" mode=\"tab\"/>";
    text += "</View></TabScoreSyncState>";
    const auto parsed = parseText(text);
    REQUIRE(parsed.has_value());
    CHECK(parsed->view.notationOverrides.size() == kMaxNotationOverrides);

    // Writing never exceeds the limit either.
    PluginState state;
    for (int i = 0; i < 300; ++i)
        state.view.notationOverrides.push_back({i, "t", NotationMode::Tab});
    const auto xml = toXml(state);
    REQUIRE(xml != nullptr);
    CHECK(xml->getChildByName("View")->getNumChildElements() == static_cast<int>(kMaxNotationOverrides));
}

TEST_CASE("A repeated notation override of the same track keeps the first", "[state][view][notation]")
{
    const std::string text = "<TabScoreSyncState version=\"2\"><View>"
                             "<Notation track=\"1\" trackName=\"Lead\" mode=\"tab\"/>"
                             "<Notation track=\"2\" trackName=\"Lead\" mode=\"both\"/>"
                             "<Notation track=\"1\" trackName=\"Lead\" mode=\"standard\"/>"
                             "<Notation track=\"1\" mode=\"standard\"/>"
                             "</View></TabScoreSyncState>";
    const auto parsed = parseText(text);
    REQUIRE(parsed.has_value());
    const auto& list = parsed->view.notationOverrides;
    REQUIRE(list.size() == 3); // (1, Lead) twice: the first wins; (1, "") is another entry
    CHECK(list[0].mode == NotationMode::Tab);
    CHECK(list[1].trackIndex == 2);
    CHECK(list[2].trackName.isEmpty());

    ViewState view;
    view.notationOverrides = {{1, "A", NotationMode::Tab}, {1, "A", NotationMode::Both}};
    CHECK(sanitizedView(view).notationOverrides.size() == 1);
}

TEST_CASE("Opening another file drops the notation overrides", "[state][view][notation]")
{
    ViewState view;
    view.trackIndex = 1;
    view.notationOverrides = {{1, "Lead", NotationMode::Tab}};
    const auto next = viewAfterLoadingFile(view, "C:/music/a.gp", juce::File("C:/music/b.gp"));
    CHECK(next.notationOverrides.empty());
}

TEST_CASE("A state with the maximum number of notation overrides is read back whole", "[state][view][notation]")
{
    PluginState state;
    for (std::size_t i = 0; i < kMaxNotationOverrides; ++i)
        state.view.notationOverrides.push_back({static_cast<int>(i), "Track " + juce::String(static_cast<int>(i)),
                                                i % 2 ? NotationMode::Tab : NotationMode::Standard});
    const auto read = roundTrip(state);
    REQUIRE(read.has_value());
    CHECK(read->view == state.view);
}

// ---- Phase 6b: several shown tracks ----

namespace
{

std::string shownXml(const std::string& body)
{
    return "<TabScoreSyncState version=\"2\"><View track=\"9\" trackName=\"Old\">" + body +
           "</View></TabScoreSyncState>";
}

} // namespace

TEST_CASE("The shown tracks round-trip, and the view names the first of them", "[state][view][shown]")
{
    PluginState state;
    state.view.shownTracks = {{1, "Lead"}, {3, "Bass"}, {4, juce::String::fromUTF8("\xE3\x82\xAE\xE3\x82\xBF\xE3\x83\xBC <1> & \"2\"")}};
    state.view.zoom = 1.5;
    state.view.notationOverrides = {{3, "Bass", NotationMode::Tab}};

    const auto xml = toXml(state);
    REQUIRE(xml != nullptr);
    const auto* view = xml->getChildByName("View");
    REQUIRE(view != nullptr);
    // The attributes of the view are those of the first shown track: an older build opens that one track.
    CHECK(view->getIntAttribute("track") == 1);
    CHECK(view->getStringAttribute("trackName") == "Lead");
    int shownCount = 0;
    for (const auto* shown : view->getChildWithTagNameIterator("Shown"))
    {
        CHECK(shown->getIntAttribute("track") == state.view.shownTracks[static_cast<std::size_t>(shownCount)].trackIndex);
        ++shownCount;
    }
    CHECK(shownCount == 3);

    const auto read = roundTrip(state);
    REQUIRE(read.has_value());
    CHECK(read->view.shownTracks == state.view.shownTracks);
    CHECK(read->view.trackIndex == 1);
    CHECK(read->view.trackName == "Lead");
    CHECK(read->view.notationOverrides == state.view.notationOverrides);
    CHECK(read->view == sanitizedView(state.view));

    const auto direct = fromXml(*xml);
    REQUIRE(direct.has_value());
    CHECK(direct->view == read->view);
}

TEST_CASE("A state of one track keeps its one-track form: no <Shown> element", "[state][view][shown]")
{
    PluginState state;
    state.view.trackIndex = 2;
    state.view.trackName = "Lead";
    state.view.zoom = 1.25;
    state.view.scrollMode = AutoScrollMode::Smooth;
    state.view.notationOverrides = {{2, "Lead", NotationMode::Standard}};

    const auto plainFormat = juce::XmlElement::TextFormat().singleLine().withoutHeader();
    const auto before = toXml(state);
    REQUIRE(before != nullptr);
    // What the serializer writes for this state, on one line (no line wrapping to get in the way): the form of before
    // Phase 6b (no <Shown>), plus the <Metronome> element that Phase 6d always writes, the <Practice> element of the
    // practice features and the paper of the dark score.
    const std::string expected =
        "<TabScoreSyncState version=\"2\">"
        "<Embed enabled=\"1\"/>"
        "<Sync anchorPpq=\"0.000000000000\" expandRepeats=\"1\" displayOffsetMs=\"0.000000000000\" follow=\"1\"/>"
        "<Editor width=\"0\" height=\"0\"/>"
        "<View track=\"2\" trackName=\"Lead\" zoom=\"1.250000000000\" scroll=\"smooth\" layout=\"page\" "
        "pinHeader=\"1\" paper=\"light\">"
        "<Notation track=\"2\" trackName=\"Lead\" mode=\"standard\"/>"
        "</View>"
        "<Transport mode=\"score\" bpm=\"120.000000000000\" rate=\"1.000000000000\"/>"
        "<Metronome enabled=\"0\" volume=\"0.700000000000\"/>"
        "<Practice panel=\"0\" repeat=\"0\" range=\"whole\" countIn=\"0\" countInBars=\"1\" countInEveryPass=\"0\" trainer=\"0\" "
        "trainerFrom=\"60\" trainerTo=\"100\" trainerStep=\"5\" trainerEvery=\"1\" trainerEnd=\"keep\"/>"
        "<AudioTrack enabled=\"1\" volume=\"0.800000000000\"/>"
        "</TabScoreSyncState>";
    CHECK(before->toString(plainFormat).toStdString() == expected);

    // A list of one is the same state: it folds into the one-track form (no <Shown> element, the same bytes).
    PluginState listed = state;
    listed.view.trackIndex = -1;
    listed.view.trackName = juce::String();
    listed.view.shownTracks = {{2, "Lead"}};
    const auto after = toXml(listed);
    REQUIRE(after != nullptr);
    CHECK(after->toString(plainFormat).toStdString() == expected);
    CHECK(after->toString().indexOf("<Shown") < 0);
}

TEST_CASE("A state from an older build reads as one track", "[state][view][shown]")
{
    const std::string text = "<TabScoreSyncState version=\"2\"><View track=\"2\" trackName=\"Lead\" zoom=\"1\"/></TabScoreSyncState>";
    const auto read = parseText(text);
    REQUIRE(read.has_value());
    CHECK(read->view.trackIndex == 2);
    CHECK(read->view.trackName == "Lead");
    CHECK(read->view.shownTracks.empty());
}

TEST_CASE("The shown tracks are read tolerantly", "[state][view][shown]")
{
    SECTION("the list decides: the view names its first entry whatever its own attributes say")
    {
        const auto read = parseText(shownXml("<Shown track=\"3\" trackName=\"Bass\"/><Shown track=\"1\"/>"));
        REQUIRE(read.has_value());
        REQUIRE(read->view.shownTracks.size() == 2);
        CHECK(read->view.trackIndex == 3);
        CHECK(read->view.trackName == "Bass");
        CHECK(read->view.shownTracks[1].trackName.isEmpty());
    }
    SECTION("one entry folds into the track of the view")
    {
        const auto read = parseText(shownXml("<Shown track=\"5\" trackName=\"Keys\"/>"));
        REQUIRE(read.has_value());
        CHECK(read->view.shownTracks.empty());
        CHECK(read->view.trackIndex == 5);
        CHECK(read->view.trackName == "Keys");
    }
    SECTION("an invalid entry is dropped, the others stay")
    {
        const juce::String longName(std::string(kMaxStateTrackNameLength + 1, 'x').c_str());
        const std::string text = shownXml("<Shown track=\"-2\"/><Shown trackName=\"NoIndex\"/><Shown track=\"abc\"/>"
                                          "<Shown track=\"70000\"/><Shown track=\"2\" trackName=\"" +
                                          longName.toStdString() + "\"/><Shown track=\"1\" trackName=\"A\"/><Shown track=\"4\"/>");
        const auto read = parseText(text);
        REQUIRE(read.has_value());
        REQUIRE(read->view.shownTracks.size() == 2);
        CHECK(read->view.shownTracks[0] == ShownTrack{1, "A"});
        CHECK(read->view.shownTracks[1] == ShownTrack{4, juce::String()});
        CHECK(read->view.trackIndex == 1);
    }
    SECTION("a track named twice keeps its first entry")
    {
        const auto read = parseText(shownXml("<Shown track=\"2\" trackName=\"Lead\"/><Shown track=\"3\" trackName=\"Bass\"/>"
                                             "<Shown track=\"2\" trackName=\"Lead\"/><Shown track=\"2\"/>"));
        REQUIRE(read.has_value());
        REQUIRE(read->view.shownTracks.size() == 3); // (2, Lead) once; (2, "") is another entry
        CHECK(read->view.shownTracks[0] == ShownTrack{2, "Lead"});
        CHECK(read->view.shownTracks[1] == ShownTrack{3, "Bass"});
        CHECK(read->view.shownTracks[2] == ShownTrack{2, juce::String()});
    }
    SECTION("the unknown elements next to them are ignored")
    {
        const auto read = parseText(shownXml("<Other/><Shown track=\"1\"/><Shown track=\"2\"/><Shown/>"));
        REQUIRE(read.has_value());
        CHECK(read->view.shownTracks.size() == 2);
    }
}

TEST_CASE("At most kMaxStateShownTracks tracks are read or written", "[state][view][shown][robustness]")
{
    std::string body;
    for (int i = 0; i < kMaxStateShownTracks + 10; ++i)
        body += "<Shown track=\"" + std::to_string(i + 7) + "\"/>";
    const auto read = parseText(shownXml(body));
    REQUIRE(read.has_value());
    CHECK(read->view.shownTracks.size() == static_cast<std::size_t>(kMaxStateShownTracks));
    CHECK(read->view.trackIndex == 7);
    CHECK(read->view.shownTracks.back().trackIndex == 7 + kMaxStateShownTracks - 1);

    PluginState state;
    for (int i = 0; i < kMaxStateShownTracks + 10; ++i)
        state.view.shownTracks.push_back({i, "T" + juce::String(i)});
    const auto xml = toXml(state);
    REQUIRE(xml != nullptr);
    int written = 0;
    for (const auto* shown : xml->getChildByName("View")->getChildWithTagNameIterator("Shown"))
    {
        juce::ignoreUnused(shown);
        ++written;
    }
    CHECK(written == kMaxStateShownTracks);
}

TEST_CASE("The most shown tracks and notation overrides together are read back whole", "[state][view][shown][robustness]")
{
    // The node budget of the pre-scan holds both lists at their limits.
    PluginState state;
    for (int i = 0; i < kMaxStateShownTracks; ++i)
        state.view.shownTracks.push_back({i, "Track " + juce::String(i)});
    for (std::size_t i = 0; i < kMaxNotationOverrides; ++i)
        state.view.notationOverrides.push_back({static_cast<int>(i), "Track " + juce::String(static_cast<int>(i)),
                                                i % 2 ? NotationMode::Tab : NotationMode::Standard});
    const auto read = roundTrip(state);
    REQUIRE(read.has_value());
    CHECK(read->view == sanitizedView(state.view)); // (the view names its first shown track)
}

TEST_CASE("sanitizedView keeps the shown tracks in order with the view in step", "[state][view][shown]")
{
    ViewState view;
    view.trackIndex = 9;
    view.shownTracks = {{-1, "x"}, {kMaxStateTrackIndex + 1, "y"}, {4, "D"}, {2, "B"}, {4, "D"}};
    const auto clean = sanitizedView(view);
    REQUIRE(clean.shownTracks.size() == 2);
    CHECK(clean.shownTracks[0] == ShownTrack{4, "D"}); // the order given is kept (the editor writes score order)
    CHECK(clean.trackIndex == 4);
    CHECK(clean.trackName == "D");

    // One entry left: the one-track form.
    view.shownTracks = {{3, "C"}, {-5, "z"}};
    const auto one = sanitizedView(view);
    CHECK(one.shownTracks.empty());
    CHECK(one.trackIndex == 3);
    CHECK(one.trackName == "C");

    // Nothing left: the view keeps its own track.
    view.shownTracks = {{-5, "z"}};
    const auto none = sanitizedView(view);
    CHECK(none.shownTracks.empty());
    CHECK(none.trackIndex == 9);

    // An entry with a name over the limit goes.
    ViewState longName;
    longName.shownTracks = {{1, juce::String(std::string(kMaxStateTrackNameLength + 1, 'n').c_str())}, {2, "B"}, {3, "C"}};
    CHECK(sanitizedView(longName).shownTracks.size() == 2);
}

TEST_CASE("Opening another file drops the shown tracks, a restored file keeps them", "[state][view][shown]")
{
    ViewState view;
    view.shownTracks = {{1, "Lead"}, {2, "Bass"}};
    view = sanitizedView(view);
    const auto next = viewAfterLoadingFile(view, "C:/music/a.gp", juce::File("C:/music/b.gp"));
    CHECK(next.shownTracks.empty());
    CHECK(next.trackIndex == -1);
    CHECK(next.trackName.isEmpty());

    const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("tss_shown.gp");
    CHECK(viewAfterLoadingFile(view, file.getFullPathName(), file) == view);
}

TEST_CASE("PluginState: the metronome defaults and round-trips", "[state][metronome]")
{
    const PluginState defaults;
    CHECK_FALSE(defaults.metronome.enabled);
    CHECK(defaults.metronome.volume == 0.7);

    // Without a <Metronome> element (an older state) the defaults stay: off, 0.7.
    const auto older = parseText("<TabScoreSyncState version=\"2\"><Sync anchorPpq=\"4\"/></TabScoreSyncState>");
    REQUIRE(older.has_value());
    CHECK(older->metronome == MetronomeSettings{});

    PluginState state;
    state.metronome.enabled = true;
    state.metronome.volume = 0.35;
    const auto xml = toXml(state);
    REQUIRE(xml != nullptr);
    const auto* element = xml->getChildByName("Metronome");
    REQUIRE(element != nullptr);
    CHECK(element->getStringAttribute("enabled") == "1");

    const auto read = roundTrip(state);
    REQUIRE(read.has_value());
    CHECK(read->metronome == state.metronome);

    // The state of the plugin build carries the element too (it is read and written, never played).
    CHECK(toXml(PluginState{}, StateWriteOptions{{}, false})->getChildByName("Metronome") != nullptr);
}

TEST_CASE("PluginState: the metronome is validated when read", "[state][metronome]")
{
    const auto parse = [](const std::string& attributes)
    { return parseText("<TabScoreSyncState version=\"2\"><Metronome " + attributes + "/></TabScoreSyncState>"); };

    SECTION("the volume is clamped into 0..1")
    {
        const auto high = parse("enabled=\"1\" volume=\"7\"");
        REQUIRE(high.has_value());
        CHECK(high->metronome.enabled);
        CHECK(high->metronome.volume == 1.0);
        const auto low = parse("volume=\"-2\"");
        REQUIRE(low.has_value());
        CHECK(low->metronome.volume == 0.0);
    }
    SECTION("text that is not a number, NaN and infinity give the default")
    {
        for (const char* text : {"loud", "", "nan", "inf", "-inf"})
        {
            const auto state = parse(std::string("volume=\"") + text + "\"");
            REQUIRE(state.has_value());
            CHECK(state->metronome.volume == kDefaultMetronomeVolume);
        }
    }
    SECTION("a bad switch is off, a missing attribute is the default")
    {
        const auto state = parse("enabled=\"maybe\"");
        REQUIRE(state.has_value());
        CHECK_FALSE(state->metronome.enabled);
        CHECK(state->metronome.volume == kDefaultMetronomeVolume);
    }
}

TEST_CASE("PluginState: the practice settings default, round-trip and read tolerantly", "[state][practice]")
{
    const PluginState defaults;
    CHECK_FALSE(defaults.practice.repeat);

    // Without a <Practice> element (an older state) repeat stays off.
    const auto older = parseText("<TabScoreSyncState version=\"2\"><Sync anchorPpq=\"4\"/></TabScoreSyncState>");
    REQUIRE(older.has_value());
    CHECK(older->practice == PracticeSettings{});

    PluginState state;
    state.practice.repeat = true;
    const auto xml = toXml(state);
    REQUIRE(xml != nullptr);
    const auto* element = xml->getChildByName("Practice");
    REQUIRE(element != nullptr);
    CHECK(element->getStringAttribute("repeat") == "1");
    const auto read = roundTrip(state);
    REQUIRE(read.has_value());
    CHECK(read->practice.repeat);

    // The state of the plugin build carries the element too (read and written, never used there).
    CHECK(toXml(PluginState{}, StateWriteOptions{{}, false})->getChildByName("Practice") != nullptr);

    const auto parse = [](const std::string& attributes)
    { return parseText("<TabScoreSyncState version=\"2\"><Practice " + attributes + "/></TabScoreSyncState>"); };
    for (const char* text : {"1", "true", "TRUE", " 1 "})
    {
        const auto on = parse(std::string("repeat=\"") + text + "\"");
        REQUIRE(on.has_value());
        CHECK(on->practice.repeat);
    }
    for (const char* attributes : {"repeat=\"0\"", "repeat=\"maybe\"", "repeat=\"\"", "", "unknown=\"1\""})
    {
        const auto off = parse(attributes);
        REQUIRE(off.has_value());
        CHECK_FALSE(off->practice.repeat);
    }
}

TEST_CASE("PluginState: the audio track settings", "[state][audiotrack]")
{
    PluginState state;
    state.audioTrack.enabled = false;
    state.audioTrack.volume = 0.35;
    const auto xml = toXml(state);
    REQUIRE(xml != nullptr);
    const auto* element = xml->getChildByName("AudioTrack");
    REQUIRE(element != nullptr);
    const auto back = fromXml(*xml, {});
    REQUIRE(back.has_value());
    CHECK_FALSE(back->audioTrack.enabled);
    CHECK(back->audioTrack.volume == Catch::Approx(0.35));

    // Tolerant reading: missing element, bad values.
    juce::XmlElement old("TabScoreSyncState");
    const auto none = fromXml(old, {});
    REQUIRE(none.has_value());
    CHECK(none->audioTrack.enabled);
    CHECK(none->audioTrack.volume == kDefaultAudioTrackVolume);
    juce::XmlElement odd("TabScoreSyncState");
    auto* oddAudio = odd.createNewChildElement("AudioTrack");
    oddAudio->setAttribute("enabled", "maybe");
    oddAudio->setAttribute("volume", "7");
    const auto clamped = fromXml(odd, {});
    REQUIRE(clamped.has_value());
    CHECK(clamped->audioTrack.volume == 1.0);
    CHECK(clamped->audioTrack.enabled); // an unreadable switch keeps the default
}

TEST_CASE("PluginState: the panel and the bar range round-trip and read tolerantly", "[state][practice]")
{
    PluginState state;
    state.practice.panelShown = true;
    state.practice.rangeMode = RepeatRangeMode::Bars;
    state.practice.hasBars = true;
    state.practice.fromBar = 5;
    state.practice.toBar = 10;
    const auto xml = toXml(state);
    REQUIRE(xml != nullptr);
    const auto* element = xml->getChildByName("Practice");
    REQUIRE(element != nullptr);
    CHECK(element->getStringAttribute("panel") == "1");
    CHECK(element->getStringAttribute("range") == "bars");
    CHECK(element->getStringAttribute("fromBar") == "5");
    CHECK(element->getStringAttribute("toBar") == "10");
    const auto read = roundTrip(state);
    REQUIRE(read.has_value());
    CHECK(read->practice == state.practice);

    // Without a range the numbers are not written.
    PluginState whole;
    const auto wholeXml = toXml(whole);
    REQUIRE(wholeXml != nullptr);
    CHECK_FALSE(wholeXml->getChildByName("Practice")->hasAttribute("fromBar"));

    const auto parse = [](const std::string& attributes)
    { return parseText("<TabScoreSyncState version=\"2\"><Practice " + attributes + "/></TabScoreSyncState>"); };
    SECTION("numbers in the wrong order or out of range are put right")
    {
        const auto swapped = parse("range=\"bars\" fromBar=\"12\" toBar=\"3\"");
        REQUIRE(swapped.has_value());
        CHECK(swapped->practice.repeatsBars());
        CHECK(swapped->practice.fromBar == 3);
        CHECK(swapped->practice.toBar == 12);
        const auto huge = parse("range=\"bars\" fromBar=\"-4\" toBar=\"99999999999999999999\"");
        REQUIRE(huge.has_value());
        CHECK(huge->practice.fromBar == 0);
        CHECK(huge->practice.toBar == kMaxPracticeBarNumber);
    }
    SECTION("bars without both numbers is the whole song; an unknown range too")
    {
        for (const char* attributes : {"range=\"bars\"", "range=\"bars\" fromBar=\"3\"", "range=\"loop\" fromBar=\"3\" toBar=\"4\""})
        {
            const auto state2 = parse(attributes);
            REQUIRE(state2.has_value());
            CHECK_FALSE(state2->practice.repeatsBars());
        }
    }
    SECTION("text that is not a number gives the default")
    {
        const auto text = parse("range=\"bars\" fromBar=\"five\" toBar=\"7\"");
        REQUIRE(text.has_value());
        CHECK(text->practice.fromBar == 1);
        CHECK(text->practice.toBar == 7);
    }
}

TEST_CASE("practiceAfterLoadingFile drops the bar range for another file", "[state][practice]")
{
    PracticeSettings practice;
    practice.repeat = true;
    practice.panelShown = true;
    practice.rangeMode = RepeatRangeMode::Bars;
    practice.hasBars = true;
    practice.fromBar = 5;
    practice.toBar = 10;

    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory);
    const auto song = folder.getChildFile("practice-song.gp");
    const auto other = folder.getChildFile("practice-other.gp");

    const auto same = practiceAfterLoadingFile(practice, song.getFullPathName(), song);
    CHECK(same == practice);

    const auto changed = practiceAfterLoadingFile(practice, song.getFullPathName(), other);
    CHECK_FALSE(changed.hasBars);
    CHECK_FALSE(changed.repeatsBars());
    CHECK(changed.repeat);      // the switches carry over
    CHECK(changed.panelShown);
}

TEST_CASE("PluginState: the count-in settings round-trip and read tolerantly", "[state][practice][countin]")
{
    const PluginState defaults;
    CHECK_FALSE(defaults.practice.countIn);
    CHECK(defaults.practice.countInBars == 1);
    CHECK_FALSE(defaults.practice.countInEveryPass);

    PluginState state;
    state.practice.countIn = true;
    state.practice.countInBars = 4;
    state.practice.countInEveryPass = true;
    const auto read = roundTrip(state);
    REQUIRE(read.has_value());
    CHECK(read->practice == state.practice);

    const auto parse = [](const std::string& attributes)
    { return parseText("<TabScoreSyncState version=\"2\"><Practice " + attributes + "/></TabScoreSyncState>"); };
    for (const auto& [attributes, bars] : std::vector<std::pair<std::string, int>>{
             {"countInBars=\"0\"", 1}, {"countInBars=\"12\"", 8}, {"countInBars=\"two\"", 1}, {"", 1}, {"countInBars=\"3\"", 3}})
    {
        const auto parsed = parse(attributes);
        REQUIRE(parsed.has_value());
        CHECK(parsed->practice.countInBars == bars);
    }
    PracticeSettings wild;
    wild.countInBars = -3;
    CHECK(sanitizedPractice(wild).countInBars == 1);
    wild.countInBars = 50;
    CHECK(sanitizedPractice(wild).countInBars == 8);
}

TEST_CASE("PluginState: the speed trainer round-trips and reads tolerantly", "[state][practice][trainer]")
{
    PluginState state;
    state.practice.trainer = true;
    state.practice.trainerFrom = 55;
    state.practice.trainerTo = 120;
    state.practice.trainerStep = 3;
    state.practice.trainerEvery = 2;
    state.practice.trainerStopAtEnd = true;
    const auto read = roundTrip(state);
    REQUIRE(read.has_value());
    CHECK(read->practice == state.practice);

    const auto parse = [](const std::string& attributes)
    { return parseText("<TabScoreSyncState version=\"2\"><Practice " + attributes + "/></TabScoreSyncState>"); };
    const auto wild = parse("trainerFrom=\"150\" trainerTo=\"40\" trainerStep=\"30\" trainerEvery=\"0\" trainerEnd=\"maybe\"");
    REQUIRE(wild.has_value());
    CHECK(wild->practice.trainerFrom == 40); // swapped
    CHECK(wild->practice.trainerTo == 150);
    CHECK(wild->practice.trainerStep == 10);
    CHECK(wild->practice.trainerEvery == 1);
    CHECK_FALSE(wild->practice.trainerStopAtEnd);
    const auto defaults = parse("");
    REQUIRE(defaults.has_value());
    CHECK(defaults->practice.trainerFrom == 60);
    CHECK(defaults->practice.trainerTo == 100);
    CHECK(defaults->practice.trainerStep == 5);
    CHECK(defaults->practice.trainerEvery == 1);
}

TEST_CASE("PluginState: practice and audio settings saved while the practice lock holds round-trip unchanged",
          "[state][practice][license]")
{
    // The lock after the trial never writes the settings (effectivePractice() only hides them): whatever the user had
    // on comes back from the saved state, so that a license brings it all back (standalone polish 2.8).
    PluginState state;
    state.practice.repeat = true;
    state.practice.panelShown = true;
    state.practice.rangeMode = RepeatRangeMode::Bars;
    state.practice.hasBars = true;
    state.practice.fromBar = 5;
    state.practice.toBar = 8;
    state.practice.countIn = true;
    state.practice.countInBars = 2;
    state.practice.countInEveryPass = true;
    state.practice.trainer = true;
    state.practice.trainerFrom = 70;
    state.practice.trainerTo = 110;
    state.practice.trainerStep = 4;
    state.practice.trainerEvery = 2;
    state.practice.trainerStopAtEnd = true;
    state.audioTrack.enabled = true;
    state.audioTrack.volume = 0.6;

    const auto once = roundTrip(state);
    REQUIRE(once.has_value());
    const auto twice = roundTrip(*once);
    REQUIRE(twice.has_value());
    CHECK(twice->practice == state.practice);
    CHECK(twice->audioTrack.enabled);
    CHECK(twice->audioTrack.volume == Catch::Approx(0.6));
}
