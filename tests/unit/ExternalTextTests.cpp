// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/text/ExternalText.h"

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <string>

using namespace tss::core;

namespace
{

std::string repeatText(const std::string& unit, int times)
{
    std::string out;
    for (int i = 0; i < times; ++i)
        out += unit;
    return out;
}

int codePoints(const std::string& utf8)
{
    return juce::String::fromUTF8(utf8.c_str(), static_cast<int>(utf8.size())).length();
}

bool validUtf8(const std::string& s)
{
    return juce::CharPointer_UTF8::isValidString(s.c_str(), static_cast<int>(s.size()));
}

} // namespace

TEST_CASE("ExternalText: plain text is kept and a long text is cut at the end", "[text][external]")
{
    CHECK(safeExternalTextUtf8("score.gp") == "score.gp");
    CHECK(safeExternalTextUtf8("  Title  ") == "Title");
    CHECK(safeExternalTextUtf8("") == "");

    const std::string longText = repeatText("abcdefghij", 30); // 300 characters
    const auto cut = safeExternalTextUtf8(longText);
    CHECK(codePoints(cut) == kMaxExternalTextCodePoints);
    CHECK(cut.substr(0, 117) == longText.substr(0, 117));
    CHECK(cut.substr(cut.size() - 3) == "...");

    // Exactly at the limit nothing is cut; one more is.
    CHECK(safeExternalTextUtf8(std::string(kMaxExternalTextCodePoints, 'x')) == std::string(kMaxExternalTextCodePoints, 'x'));
    CHECK(safeExternalTextUtf8(std::string(kMaxExternalTextCodePoints + 1, 'x')).size() == kMaxExternalTextCodePoints);

    // A different limit; tiny limits do not misbehave.
    CHECK(safeExternalTextUtf8("abcdefghij", 6) == "abc...");
    CHECK(safeExternalTextUtf8("abcdefghij", 3) == "abc");
    CHECK(safeExternalTextUtf8("abcdefghij", 0) == "a");
    CHECK(safeExternalTextUtf8("abcdefghij", -5) == "a");
}

TEST_CASE("ExternalText: a path is cut in the middle and keeps the name of the file", "[text][external]")
{
    const std::string path = "C:\\Users\\someone\\" + repeatText("folder\\", 40) + "my song.gp";
    const auto cut = safeExternalPathUtf8(path);
    CHECK(codePoints(cut) == kMaxExternalTextCodePoints);
    CHECK(cut.substr(0, 3) == "C:\\");
    CHECK(cut.find("...") != std::string::npos);
    CHECK(cut.substr(cut.size() - 10) == "my song.gp");
    // The tail is longer than the head.
    CHECK(cut.size() - cut.find("...") > cut.find("...") + 3);

    CHECK(safeExternalPathUtf8("C:\\x\\y.gp") == "C:\\x\\y.gp");
    CHECK(safeExternalPathUtf8("abcdefghij", 3) == "abc");
}

TEST_CASE("ExternalText: emoji, rare scripts and control characters never reach the display", "[text][external]")
{
    CHECK(safeExternalTextUtf8("a\xF0\x9F\x8E\xB5" "a\xF0\x9F\x8E\xB5" "a") == "a?a?a");           // musical note emoji
    CHECK(safeExternalTextUtf8("a\xF0\x90\x80\x80" "a") == "a?a");                                 // Linear B
    CHECK(safeExternalTextUtf8("tab\there\nand\rthere") == "tab here and there");
    CHECK(safeExternalPathUtf8("\\\\server\\share\\\xF0\x9F\x98\x80\xF0\x9F\x98\x80.gp") == "\\\\server\\share\\?.gp");
    CHECK(safeExternalTextUtf8("x\xE2\x80\xAE y").find("<U+202E>") != std::string::npos); // bidi override is shown, not obeyed
    CHECK(safeExternalTextUtf8("\xE6\x97\xA5\xE6\x9C\xAC") == "\xE6\x97\xA5\xE6\x9C\xAC"); // Japanese stays
}

TEST_CASE("ExternalText: the length is bounded whatever goes in", "[text][external]")
{
    // The characters of the crafted state path of the review: 4096 characters of rare scripts and emoji.
    std::string crafted;
    for (int i = 0; i < 1000; ++i)
        crafted += "a\xF0\x90\x80\x80";
    for (int i = 0; i < 1000; ++i)
        crafted += "a\xF0\x9F\x8E\xB5";
    const auto start = std::chrono::steady_clock::now();
    const auto path = safeExternalPathUtf8(crafted);
    const auto text = safeExternalTextUtf8(crafted);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    CHECK(codePoints(path) <= kMaxExternalTextCodePoints);
    CHECK(codePoints(text) <= kMaxExternalTextCodePoints);
    CHECK(ms < 2000.0);

    // A huge string is cut before any work is done on all of it; invalid UTF-8 is harmless.
    const std::string huge(2 * 1024 * 1024, 'z');
    CHECK(codePoints(safeExternalTextUtf8(huge)) == kMaxExternalTextCodePoints);
    CHECK_NOTHROW(safeExternalTextUtf8(std::string("\xFF\xFE\xC3\xE3\x81")));
    CHECK(safeExternalTextUtf8(std::string("\xFF\xFE")) == "?");

    // A stack of combining marks is limited, so a text cannot grow into the rows around it.
    const std::string zalgo = "a" + repeatText("\xCC\x81", 50) + "b";
    CHECK(codePoints(safeExternalTextUtf8(zalgo)) == 4);
}

TEST_CASE("ExternalText: the juce::String versions agree with the UTF-8 versions", "[text][external]")
{
    const juce::String text = juce::String::fromUTF8("Song \xE6\x97\xA5\xE6\x9C\xAC \xF0\x9F\x98\x80 title");
    CHECK(safeExternalText(text).toStdString() == safeExternalTextUtf8(text.toStdString()));
    CHECK(safeExternalPath(text).toStdString() == safeExternalPathUtf8(text.toStdString()));
    CHECK(safeExternalText(juce::String()).isEmpty());
}

TEST_CASE("ExternalText: inputs over 16 KiB keep the name of a path and the start of a text", "[text][external]")
{
    // A path of more than 16 KiB keeps its file name.
    const std::string longPath = "C:\\" + repeatText("folder\\", 4000) + "my song.gp";
    REQUIRE(longPath.size() > 16 * 1024);
    const auto path = safeExternalPathUtf8(longPath);
    CHECK(validUtf8(path));
    CHECK(codePoints(path) <= kMaxExternalTextCodePoints);
    CHECK(path.substr(0, 3) == "C:\\");
    CHECK(path.substr(path.size() - 10) == "my song.gp");

    // A plain text of more than 16 KiB keeps its beginning.
    const std::string longText = "Beginning " + std::string(40000, 'x');
    const auto text = safeExternalTextUtf8(longText);
    CHECK(validUtf8(text));
    CHECK(codePoints(text) == kMaxExternalTextCodePoints);
    CHECK(text.substr(0, 10) == "Beginning ");
}

TEST_CASE("ExternalText: a cut inside a multi-byte sequence never makes invalid UTF-8", "[text][external]")
{
    const std::string units[] = {"\xC3\xA9", "\xE6\x97\xA5", "\xF0\x9F\x8E\xB5"}; // 2, 3 and 4 bytes
    for (const auto& unit : units)
    {
        // Shift the characters so that the 8 KiB and 16 KiB boundaries fall on each byte of the sequence.
        for (int shift = 0; shift < 4; ++shift)
        {
            const std::string input = std::string(static_cast<std::size_t>(shift), 'a') + repeatText(unit, 12000) + "end.gp";
            REQUIRE(input.size() > 16 * 1024);
            INFO("shift " << shift << " unit size " << unit.size());
            for (const auto& out : {safeExternalPathUtf8(input), safeExternalTextUtf8(input)})
            {
                CHECK(validUtf8(out));
                CHECK(codePoints(out) <= kMaxExternalTextCodePoints);
                CHECK(out.find("\xEF\xBF\xBD") == std::string::npos); // no replacement character U+FFFD
            }
            CHECK(validUtf8(safeExternalPathUtf8(input, 100000)));
        }
    }
}

TEST_CASE("ExternalText: the ellipsis never splits an escape", "[text][external]")
{
    // "<U+202E>" is how makeDisplaySafe shows a bidi override. Try many lengths so that the cut lands in it.
    const std::string escapeSource = "\xE2\x80\xAE";
    for (int prefix = 0; prefix < 40; ++prefix)
    {
        const std::string input = std::string(static_cast<std::size_t>(prefix), 'a') + repeatText(escapeSource, 6) +
                                  std::string(60, 'b');
        for (int limit = 4; limit < 40; ++limit)
        {
            for (const bool middle : {false, true})
            {
                const auto out = middle ? safeExternalPathUtf8(input, limit) : safeExternalTextUtf8(input, limit);
                INFO("prefix " << prefix << " limit " << limit << " middle " << middle << " out " << out);
                CHECK(codePoints(out) <= limit);
                std::size_t opens = 0;
                std::size_t closes = 0;
                std::size_t pos = 0;
                while ((pos = out.find('<', pos)) != std::string::npos)
                {
                    CHECK(out.compare(pos, 8, "<U+202E>") == 0);
                    ++pos;
                }
                for (const char c : out)
                {
                    opens += c == '<' ? 1 : 0;
                    closes += c == '>' ? 1 : 0;
                }
                CHECK(opens == closes);
            }
        }
    }
}
