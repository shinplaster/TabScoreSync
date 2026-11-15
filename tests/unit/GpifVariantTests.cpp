// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// The same score written in the ways different tools and editors serialize XML must load to exactly
// the same model. Every variant goes through the full loader (zipped in memory, as a .gp file).

#include "TestSupport.h"

#include <catch2/catch_test_macros.hpp>

#include <functional>
#include <regex>
#include <string>
#include <vector>

using namespace tss::test;

namespace
{

std::string replaceAll(std::string text, const std::string& from, const std::string& to)
{
    std::size_t at = 0;
    while ((at = text.find(from, at)) != std::string::npos)
    {
        text.replace(at, from.size(), to);
        at += to.size();
    }
    return text;
}

/** Position just after the XML declaration (or 0 if there is none). */
std::size_t afterDeclaration(const std::string& xml)
{
    const auto end = xml.find("?>");
    return xml.compare(0, 5, "<?xml") == 0 && end != std::string::npos ? end + 2 : 0;
}

struct Variant
{
    const char* name;
    std::function<std::string(const std::string&)> apply;
};

std::string withBom(const std::string& xml)
{
    return "\xEF\xBB\xBF" + xml;
}

std::string withCrlf(const std::string& xml)
{
    return replaceAll(xml, "\n", "\r\n");
}

std::string withComments(const std::string& xml)
{
    std::string out = xml;
    out.insert(afterDeclaration(out), "\n<!-- before the root -->\n");
    return out + "\n<!-- after the root -->\n";
}

std::string withLeadingWhitespace(const std::string& xml)
{
    return "  \r\n\t " + xml;
}

std::string withTabs(const std::string& xml)
{
    return replaceAll(xml, "\n<", "\n\t\t<");
}

std::string withoutNewlines(const std::string& xml)
{
    return replaceAll(xml, "\n", "");
}

std::string withGtInAttributes(const std::string& xml)
{
    std::string out = replaceAll(xml, "<GPIF>", "<GPIF note=\"a>b\" other='>>'>");
    return replaceAll(out, "<MasterBar>", "<MasterBar note=\"x>y\">");
}

std::string withSingleQuotes(const std::string& xml)
{
    // Attribute values of GPIF never contain quotes, so a plain regex is safe on the markup.
    static const std::regex attribute(R"re(([ \t][A-Za-z_:][\w:.-]*)="([^"]*)")re");
    return std::regex_replace(xml, attribute, "$1='$2'");
}

std::string withUppercaseDeclaration(const std::string& xml)
{
    return replaceAll(xml, "<?xml version=\"1.0\" encoding=\"utf-8\"?>",
                      "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>");
}

std::string withEverything(const std::string& xml)
{
    return withBom(
        withCrlf(withComments(withTabs(withGtInAttributes(withSingleQuotes(withUppercaseDeclaration(xml)))))));
}

} // namespace

TEST_CASE("equivalent XML spellings load to the same model", "[gpif][variants]")
{
    const std::vector<Variant> variants = {
        {"UTF-8 BOM", withBom},
        {"CRLF line endings", withCrlf},
        {"comments before and after the root", withComments},
        {"leading whitespace", withLeadingWhitespace},
        {"tab indentation", withTabs},
        {"no newlines", withoutNewlines},
        {"'>' inside attribute values", withGtInAttributes},
        {"single-quoted attributes", withSingleQuotes},
        {"declaration with UPPERCASE encoding and standalone", withUppercaseDeclaration},
        {"everything at once", withEverything},
    };

    for (const char* fixture : {"simple_44", "rhythm", "repeats", "alternate_endings", "ds_al_coda", "dc_al_fine",
                                "multitrack", "tempo", "techniques"})
    {
        CAPTURE(fixture);
        const auto original = loadFixture(fixture);
        REQUIRE(original.ok());
        const std::string expected = describeModel(*original.score);
        const std::string xml = fixtureXml(fixture);
        REQUIRE_FALSE(xml.empty());

        // The helper itself is sound: the plain text goes through the same path and matches.
        const auto plain = loadFromZip(xml);
        REQUIRE(plain.ok());
        CHECK(describeModel(*plain.score) == expected);

        for (const auto& variant : variants)
        {
            CAPTURE(variant.name);
            const std::string changed = variant.apply(xml);
            CHECK(changed != xml);
            const auto result = loadFromZip(changed);
            REQUIRE(result.ok());
            CHECK(describeModel(*result.score) == expected);
            CHECK(result.warnings == original.warnings);
        }
    }
}
