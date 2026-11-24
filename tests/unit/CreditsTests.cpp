// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/Credits.h"

#include <catch2/catch_test_macros.hpp>

using namespace tss::core;

namespace
{

juce::String entryOf(const Credit& credit)
{
    return credit.version.isEmpty() ? credit.name : credit.name + " " + credit.version;
}

/** Collapses the white space, so that a line break or the columns of a table do not matter. */
juce::String collapsed(juce::String text)
{
    for (const auto* space : {"\r", "\n", "\t"})
        text = text.replace(space, " ");
    while (text.contains("  "))
        text = text.replace("  ", " ");
    return text;
}

bool continuesToken(juce::juce_wchar c)
{
    return juce::CharacterFunctions::isLetterOrDigit(c);
}

/** `entry` appears in `text` as a whole token: "1.3.2" does not match inside "1.3.20" or "11.3.2". */
bool containsToken(const juce::String& text, const juce::String& entry)
{
    int from = 0;
    for (;;)
    {
        const int at = text.indexOf(from, entry);
        if (at < 0)
            return false;
        const int end = at + entry.length();
        const bool startsClean = at == 0 || !continuesToken(text[at - 1]);
        // After the entry: no letter or digit, and no further version part (".5", "-rc1") either.
        bool endsClean = end >= text.length() || !continuesToken(text[end]);
        if (endsClean && end + 1 < text.length() && (text[end] == '.' || text[end] == '-') && continuesToken(text[end + 1]))
            endsClean = false;
        if (startsClean && endsClean)
            return true;
        from = at + 1;
    }
}

juce::String loadNotices()
{
    const juce::File notices(TSS_NOTICES_FILE);
    REQUIRE(notices.existsAsFile());
    return notices.loadFileAsString();
}

} // namespace

TEST_CASE("every credit of the About box is in the third-party notices, with the same version", "[core][credits]")
{
    const auto text = collapsed(loadNotices());
    for (const auto& credit : thirdPartyCredits())
    {
        INFO(credit.name << " " << credit.version);
        CHECK(containsToken(text, entryOf(credit)));
        CHECK(credit.licence.isNotEmpty());
    }
}

TEST_CASE("every item that the notices list as part of the software has a credit", "[core][credits]")
{
    std::vector<juce::String> entries;
    for (const auto& credit : thirdPartyCredits())
        entries.push_back(entryOf(credit));
    const auto hasCredit = [&](const juce::String& entry)
    {
        for (const auto& known : entries)
            if (known == entry)
                return true;
        return false;
    };

    const auto lines = juce::StringArray::fromLines(loadNotices());
    int checked = 0;
    bool inTable = false;
    for (const auto& raw : lines)
    {
        const auto line = raw.trimEnd();
        // The numbered items with a web address: "1. JUCE 9.0.5 (https://juce.com/)".
        if (line.isNotEmpty() && juce::CharacterFunctions::isDigit(line[0]) && line.contains(". ") &&
            line.contains(" (http"))
        {
            const auto entry = line.fromFirstOccurrenceOf(". ", false, false).upToFirstOccurrenceOf(" (http", false, false);
            INFO("item: " << entry);
            CHECK(hasCredit(entry));
            ++checked;
            continue;
        }
        // The table of the libraries: "     zlib 1.3.2   zlib   all"; the columns are separated by two or more spaces.
        if (line.trimStart().startsWith("Library (version)"))
        {
            inTable = true;
            continue;
        }
        if (inTable)
        {
            if (line.trim().isEmpty())
            {
                inTable = false;
                continue;
            }
            const auto entry = line.trim().upToFirstOccurrenceOf("  ", false, false);
            INFO("table row: " << entry);
            CHECK(hasCredit(entry));
            ++checked;
        }
    }
    // The first sections of the notices: JUCE, Bravura and Noto, and the table of 11 rows.
    CHECK(checked >= 14);
}

TEST_CASE("the version matching is by whole tokens", "[core][credits]")
{
    CHECK(containsToken("zlib 1.3.2 zlib", "zlib 1.3.2"));
    CHECK(containsToken("see zlib 1.3.2.", "zlib 1.3.2"));
    CHECK_FALSE(containsToken("zlib 1.3.20 zlib", "zlib 1.3.2"));
    CHECK_FALSE(containsToken("zlib 1.3.2.1", "zlib 1.3.2"));
    CHECK_FALSE(containsToken("xzlib 1.3.2", "zlib 1.3.2"));
}

TEST_CASE("the JUCE credit carries the version the build is pinned to", "[core][credits]")
{
    CHECK(juceVersionString().isNotEmpty());
    const auto& credits = thirdPartyCredits();
    REQUIRE_FALSE(credits.empty());
    CHECK(credits.front().name == "JUCE");
    CHECK(credits.front().version == juceVersionString());
}
