// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// Direct tests of the XML pre-scan and the UTF-8 helpers.

#include "TestSupport.h"

#include "core/gpif/Utf8Text.h"
#include "core/gpif/XmlPrescan.h"

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <string>
#include <vector>

using namespace tss::test;

namespace
{

struct Case
{
    const char* name;
    std::string xml;
    LoadError expected;
};

void check(const Case& c, const XmlLimits& limits = XmlLimits())
{
    CAPTURE(c.name);
    const auto result = prescanXml(c.xml, limits);
    CHECK(result.error == c.expected);
    CHECK(result.ok() == (c.expected == LoadError::None));
    if (!result.ok())
        CHECK_FALSE(result.message.empty());
}

} // namespace

TEST_CASE("prescan accepts the XML that Guitar Pro writes", "[xml][prescan]")
{
    const std::vector<Case> cases = {
        {"minimal", "<a/>", LoadError::None},
        {"empty element pair", "<a></a>", LoadError::None},
        {"declaration and comments",
         "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<!-- c -->\n<a><b>t</b></a>\n<!-- d -->", LoadError::None},
        {"attributes of both quote kinds", "<a x=\"1\" y='2' z = \"3\"><b q=\"it's\" r='say \"hi\"'/></a>",
         LoadError::None},
        {"gt inside attribute values", "<a x=\">>>\" y='>'/>", LoadError::None},
        {"cdata", "<a><![CDATA[ <not> a tag & so on ]]></a>", LoadError::None},
        {"space before slash", "<a><b />\n</a>", LoadError::None},
        {"indentation and CRLF", "<a>\r\n\t<b>\r\n\t\t<c/>\r\n\t</b>\r\n</a>\r\n", LoadError::None},
        {"namespaces and dots in names", "<a:b c.d-e=\"1\"/>", LoadError::None},
        {"processing instruction inside", "<a><?pi data?></a>", LoadError::None},
    };
    for (const auto& c : cases)
        check(c);
}

TEST_CASE("prescan rejects structures it cannot follow", "[xml][prescan]")
{
    const std::vector<Case> cases = {
        {"empty", "", LoadError::MalformedXml},
        {"no root", "<!-- only a comment -->", LoadError::MalformedXml},
        {"plain text", "hello", LoadError::MalformedXml},
        {"text after root", "<a/>x", LoadError::MalformedXml},
        {"text before root", "x<a/>", LoadError::MalformedXml},
        {"two roots", "<a/><b/>", LoadError::MalformedXml},
        {"cdata outside root", "<![CDATA[x]]><a/>", LoadError::MalformedXml},
        {"dtd", "<!DOCTYPE a><a/>", LoadError::MalformedXml},
        {"entity declaration", "<!DOCTYPE a [<!ENTITY e \"x\">]><a>&e;</a>", LoadError::MalformedXml},
        {"comment inside start tag", "<a <!-- ' -->><b/></a>", LoadError::MalformedXml},
        {"comment between attributes", "<a x=\"1\" <!-- c --> y=\"2\"/>", LoadError::MalformedXml},
        {"pi inside start tag", "<a <?pi ?> x=\"1\"/>", LoadError::MalformedXml},
        {"unquoted attribute", "<a x=y/>", LoadError::MalformedXml},
        {"attribute without value", "<a x/>", LoadError::MalformedXml},
        {"attribute with stray quote", "<a x=\"1\"\"/>", LoadError::MalformedXml},
        {"lt in attribute value", "<a x=\"<\"/>", LoadError::MalformedXml},
        {"mismatched quotes", "<a x=\"1'/>", LoadError::MalformedXml},
        {"mismatched end tag", "<a></b>", LoadError::MalformedXml},
        {"end tag without start", "</a>", LoadError::MalformedXml},
        {"end tag with junk", "<a></a x>", LoadError::MalformedXml},
        {"name starting with a digit", "<1a/>", LoadError::MalformedXml},
        {"slash not followed by gt", "<a / >", LoadError::MalformedXml},
        {"eof in start tag", "<a", LoadError::MalformedXml},
        {"eof in attribute value", "<a x=\"1", LoadError::MalformedXml},
        {"eof in end tag", "<a></a", LoadError::MalformedXml},
        {"eof in comment", "<a><!-- x", LoadError::MalformedXml},
        {"eof in cdata", "<a><![CDATA[ x", LoadError::MalformedXml},
        {"eof in pi", "<a><?x", LoadError::MalformedXml},
        {"unterminated element", "<a><b></b>", LoadError::MalformedXml},
        {"lone lt", "<a>< </a>", LoadError::MalformedXml},
    };
    for (const auto& c : cases)
        check(c);
}

TEST_CASE("prescan enforces the limits", "[xml][prescan]")
{
    XmlLimits tight;
    tight.maxDepth = 4;
    tight.maxNodes = 12;
    tight.maxDistinctNames = 5;
    tight.maxAttributesPerElement = 2;
    tight.maxNameLength = 8;

    SECTION("nesting")
    {
        check({"depth at the limit", "<a><b><c><d></d></c></b></a>", LoadError::None}, tight);
        check({"depth beyond the limit", "<a><b><c><d><e></e></d></c></b></a>", LoadError::TooComplex}, tight);
        check({"unterminated deep nesting", "<a><b><c><d><e>", LoadError::TooComplex}, tight);
    }
    SECTION("nodes")
    {
        // 6 elements, 6 attributes: exactly 12 nodes.
        check(
            {"at the limit", "<a x=\"\"><b x=\"\"/><b x=\"\"/><b x=\"\"/><b x=\"\"/><b x=\"\"/></a>", LoadError::None},
            tight);
        check({"one more attribute", "<a x=\"\"><b x=\"\"/><b x=\"\"/><b x=\"\"/><b x=\"\"/><b x=\"\" y=\"\"/></a>",
               LoadError::TooComplex},
              tight);
        check({"elements", "<a><b/><b/><b/><b/><b/><b/><b/><b/><b/><b/><b/><b/></a>", LoadError::TooComplex}, tight);
        check({"cdata sections",
               "<a><![CDATA[]]><![CDATA[]]><![CDATA[]]><![CDATA[]]><![CDATA[]]><![CDATA[]]><![CDATA[]]>"
               "<![CDATA[]]><![CDATA[]]><![CDATA[]]><![CDATA[]]><![CDATA[]]></a>",
               LoadError::TooComplex},
              tight);
        check({"text runs", "<a>1<b/>2<b/>3<b/>4<b/>5<b/>6<b/>7<b/></a>", LoadError::TooComplex}, tight);
        check({"blank text is free", "<a>  <b/>\n\t<b/>  <b/>  </a>", LoadError::None}, tight);
    }
    SECTION("distinct names")
    {
        check({"five names", "<a><b/><c/><d/><e/></a>", LoadError::None}, tight);
        check({"six names", "<a><b/><c/><d/><e/><f/></a>", LoadError::TooComplex}, tight);
        check({"attribute names count too", "<a><b x=\"\"/><c y=\"\"/><d z=\"\"/></a>", LoadError::TooComplex}, tight);
        check({"repeating a name is free", "<a><b x=\"\"/><b x=\"\"/><b x=\"\"/><b x=\"\"/></a>", LoadError::None},
              tight);
        check({"an element and an attribute share a name", "<a><b a=\"\"/><c b=\"\"/><d c=\"\"/></a>", LoadError::None},
              tight);
    }
    SECTION("attributes per element")
    {
        check({"at the limit", "<a x=\"\" y=\"\"/>", LoadError::None}, tight);
        check({"beyond the limit", "<a x=\"\" y=\"\" z=\"\"/>", LoadError::TooComplex}, tight);
    }
    SECTION("name length")
    {
        check({"at the limit", "<abcdefgh/>", LoadError::None}, tight);
        check({"element name too long", "<abcdefghi/>", LoadError::TooComplex}, tight);
        check({"attribute name too long", "<a abcdefghi=\"\"/>", LoadError::TooComplex}, tight);
        check({"very long name", "<a" + std::string(100000, 'b') + "/>", LoadError::TooComplex}, tight);
    }
}

TEST_CASE("prescan defaults leave room for real files and stop attacks", "[xml][prescan]")
{
    for (const char* name : {"simple_44", "rhythm", "repeats", "alternate_endings", "ds_al_coda", "dc_al_fine",
                             "multitrack", "tempo", "techniques"})
    {
        CAPTURE(name);
        const auto xml = fixtureXml(name);
        REQUIRE_FALSE(xml.empty());
        CHECK(prescanXml(xml).ok());
    }

    // Distinct names: the limit leaves more than 5x the 172 names of all fixtures together.
    CHECK(XmlLimits().maxDistinctNames >= 5 * 172);
    std::string many = "<a>";
    for (std::size_t i = 0; i < XmlLimits().maxDistinctNames + 1; ++i)
        many += "<n" + std::to_string(i) + "/>";
    CHECK(prescanXml(many + "</a>").error == LoadError::TooComplex);
    // One element short of the limit is accepted (the root counts as a name).
    std::string fits = "<a>";
    for (std::size_t i = 0; i + 1 < XmlLimits().maxDistinctNames; ++i)
        fits += "<n" + std::to_string(i) + "/>";
    CHECK(prescanXml(fits + "</a>").ok());
}

TEST_CASE("UTF-8 validation", "[utf8]")
{
    CHECK(isValidUtf8(""));
    CHECK(isValidUtf8("plain ascii"));
    CHECK(isValidUtf8("caf\xC3\xA9 \xE3\x81\x82 \xF0\x9F\x8E\xB8"));
    CHECK(isValidUtf8("\xEF\xBF\xBD"));               // U+FFFD
    CHECK_FALSE(isValidUtf8(std::string("a\0b", 3))); // NUL
    CHECK_FALSE(isValidUtf8("\xFF"));                 // never valid
    CHECK_FALSE(isValidUtf8("\x80"));                 // stray continuation byte
    CHECK_FALSE(isValidUtf8("\xC3"));                 // truncated
    CHECK_FALSE(isValidUtf8("\xE3\x81"));             // truncated
    CHECK_FALSE(isValidUtf8("\xC0\xAF"));             // overlong '/'
    CHECK_FALSE(isValidUtf8("\xE0\x80\xAF"));         // overlong
    CHECK_FALSE(isValidUtf8("\xED\xA0\x80"));         // surrogate U+D800
    CHECK_FALSE(isValidUtf8("\xF4\x90\x80\x80"));     // U+110000
    CHECK_FALSE(isValidUtf8("\xF8\x88\x80\x80\x80")); // five-byte form
}

TEST_CASE("UTF-8 sanitizing and truncation", "[utf8]")
{
    CHECK(sanitizeUtf8("ok \xC3\xA9") == "ok \xC3\xA9");
    CHECK(sanitizeUtf8("a\xFF"
                       "b") == "a\xEF\xBF\xBD"
                               "b");
    CHECK(sanitizeUtf8(std::string("a\0b", 3)) == "a\xEF\xBF\xBD"
                                                  "b");
    CHECK(sanitizeUtf8("\xED\xA0\x80") == "\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD");
    CHECK(isValidUtf8(sanitizeUtf8("\xC3\xF0\x9F\x8E x\xE3\x81")));

    CHECK(truncateUtf8("abcdef", 3) == "abc");
    CHECK(truncateUtf8("abc", 10) == "abc");
    CHECK(truncateUtf8("\xE3\x81\x82\xE3\x81\x82", 4) == "\xE3\x81\x82"); // would cut inside the second character
    CHECK(truncateUtf8("\xE3\x81\x82", 2).empty());
    CHECK(truncateUtf8("abc", 0).empty());

    const std::string longText(1000, 'a');
    const auto preview = previewForMessage(longText, 20);
    CHECK(preview == std::string(20, 'a') + "...");
    CHECK(previewForMessage("short", 20) == "short");
    CHECK(isValidUtf8(previewForMessage(repeated("\xE3\x81\x82", 100), 20)));
    CHECK(isValidUtf8(previewForMessage("\xFF\xFE\xFD", 20)));
}

TEST_CASE("prescan limits the length of an attribute value", "[xml][prescan]")
{
    const XmlLimits limits; // 16 KiB
    const auto doc = [](std::size_t length) { return "<GPIF><a b=\"" + std::string(length, 'x') + "\"/></GPIF>"; };

    check({"value at the limit", doc(limits.maxAttributeValueBytes), LoadError::None});
    check({"value one byte over", doc(limits.maxAttributeValueBytes + 1), LoadError::TooComplex});
    check({"huge value", doc(8 * 1024 * 1024), LoadError::TooComplex});

    // Single-quoted values and values on a later attribute follow the same rule.
    check({"single quotes", "<GPIF><a c=\"1\" b='" + std::string(limits.maxAttributeValueBytes + 1, 'x') + "'/></GPIF>",
           LoadError::TooComplex});

    // A reference is skipped as a whole: the written length counts, up to and including the last reference.
    const std::string filler(limits.maxAttributeValueBytes - 5, 'x');
    check({"reference ends at the limit", "<GPIF><a b=\"" + filler + "&amp;\"/></GPIF>", LoadError::None});
    check({"reference ends over the limit", "<GPIF><a b=\"" + filler + "&#x10FFFF;\"/></GPIF>", LoadError::TooComplex});

    // Custom limits are honoured.
    XmlLimits tight;
    tight.maxAttributeValueBytes = 8;
    check({"tight ok", "<GPIF><a b=\"12345678\"/></GPIF>", LoadError::None}, tight);
    check({"tight over", "<GPIF><a b=\"123456789\"/></GPIF>", LoadError::TooComplex}, tight);
}

TEST_CASE("prescan limits the references in an attribute value", "[xml][prescan]")
{
    const XmlLimits limits; // 256 references
    const auto doc = [](std::size_t references, const char* reference = "&amp;")
    {
        std::string value;
        for (std::size_t i = 0; i < references; ++i)
            value += reference;
        return "<GPIF><a b=\"" + value + "\"/></GPIF>";
    };

    check({"references at the limit", doc(limits.maxReferencesPerAttributeValue), LoadError::None});
    check({"one reference too many", doc(limits.maxReferencesPerAttributeValue + 1), LoadError::TooComplex});
    check({"numeric references", doc(limits.maxReferencesPerAttributeValue + 1, "&#65;"), LoadError::TooComplex});
    check({"hex references", doc(limits.maxReferencesPerAttributeValue + 1, "&#x41;"), LoadError::TooComplex});
    // Anything but the accepted forms is malformed, however few there are.
    check({"bare ampersands", doc(limits.maxReferencesPerAttributeValue + 1, "&"), LoadError::MalformedXml});
    check({"unknown entities", doc(limits.maxReferencesPerAttributeValue + 1, "&zz;"), LoadError::MalformedXml});

    // The budget is per value, not per document.
    std::string many = "<GPIF>";
    for (int i = 0; i < 50; ++i)
        many += "<a b=\"" + repeated("&amp;", 200) + "\"/>";
    many += "</GPIF>";
    check({"many values under the limit", many, LoadError::None});

    // References in text nodes are not limited.
    check({"text references", "<GPIF><a>" + repeated("&amp;", 100000) + "</a></GPIF>", LoadError::None});
}

TEST_CASE("prescan accepts exactly the character references juce::XmlDocument reads as written", "[xml][prescan]")
{
    const auto attr = [](const std::string& v) { return "<a><b c=\"" + v + "\"/></a>"; };
    const auto text = [](const std::string& v) { return "<a><b>x" + v + "y</b></a>"; };

    for (const char* ok : {"&amp;", "&lt;", "&gt;", "&quot;", "&apos;", "&#65;", "&#0000065;", "&#1114111;", "&#x41;",
                           "&#xa9;", "&#xAB;", "&#x10FFFF;", "&#x000041;", "&#10;", "&#x9;"})
    {
        CAPTURE(ok);
        CHECK(prescanXml(attr(ok)).ok());
        CHECK(prescanXml(text(ok)).ok());
    }

    for (const char* bad : {"&", "&;", "&#;", "&#x;", "&#x", "&#", "&#1", "&#12", "&#1x;", "&#x4g;", "&#X41;", "&#x41",
                            "&#12345678;", "&#x1234567;", "&#1114112;", "&#x110000;", "&#0;", "&#x0;", "&#xD800;",
                            "&#55296;", "&#xDFFF;", "&foo;", "&foo", "&amp", "&AMP;", "&lt", "&#-1;", "&# 1;",
                            "&#x-1;", "& amp;", "&&amp;", "&#65&amp;", "&#x<!-- <a1/> -->", "&foo<a1/>;"})
    {
        CAPTURE(bad);
        const auto a = prescanXml(attr(bad));
        CHECK(a.error == LoadError::MalformedXml);
        const auto t = prescanXml(text(bad));
        CHECK(t.error == LoadError::MalformedXml);
    }

    // References are not decoded in CDATA sections, comments or processing instructions.
    CHECK(prescanXml("<a><![CDATA[&#x &foo & ]]><!-- &#x --><?pi &#1 ?></a>").ok());
}

TEST_CASE("prescan stops the character reference attacks that juce::XmlDocument misreads", "[xml][prescan]")
{
    using clock = std::chrono::steady_clock;
    const auto start = clock::now();

    // A: "&#x" swallows the closing quote in juce::XmlDocument, so the whole rest becomes one value.
    check({"hex escape eats the quote", "<a><x v=\"&#x\"/>" + repeated("&amp;", 6'700'000) + "</a>",
           LoadError::MalformedXml});
    check({"hex escape eats the quote (single)", "<a><x v='&#x'/>" + repeated("&amp;", 1000) + "</a>",
           LoadError::MalformedXml});

    // B: "&#x" eats the '<' of a comment that juce::XmlDocument then parses as nodes.
    std::string flood = "<a>&#x<!--";
    for (int i = 0; i < 200'000; ++i)
        flood += "<a" + std::to_string(i) + "/>";
    flood += "--></a>";
    check({"hex escape eats a comment start", flood, LoadError::MalformedXml});

    check({"decimal escape swallows 12 characters", "<a>&#1<b/><b/><b/><b/>;</a>", LoadError::MalformedXml});
    check({"unknown name swallows markup", "<a>&foo<b x=\"1\"/>;</a>", LoadError::MalformedXml});
    check({"unknown name swallows quotes", "<a><b c=\"&foo\"/>;\"/></a>", LoadError::MalformedXml});

    CHECK(std::chrono::duration<double>(clock::now() - start).count() < 5.0);
}
