// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/text/DisplayText.h"

#include <catch2/catch_test_macros.hpp>

using namespace tss::core;

namespace
{

// UTF-8 in, display-safe text out. The literals are split after each escape so that the next
// character is not read as a hexadecimal digit of the escape.
juce::String safe(const char* utf8)
{
    return makeDisplaySafe(juce::String::fromUTF8(utf8));
}

} // namespace

TEST_CASE("makeDisplaySafe keeps ordinary text", "[text][display]")
{
    CHECK(makeDisplaySafe("").isEmpty());
    CHECK(makeDisplaySafe("\\\\server\\share\\song.gp") == "\\\\server\\share\\song.gp");
    const auto japanese =
        juce::String::fromUTF8("\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E \xE2\x80\x93 \xF0\x9F\x8E\xB8.gp");
    CHECK(makeDisplaySafe(japanese) == japanese);
}

TEST_CASE("makeDisplaySafe makes bidi and control characters visible", "[text][display]")
{
    // Right-to-left override, the classic way to fake a file extension.
    CHECK(safe("\\\\host\\share\\evil\xE2\x80\xAE"
               "pg.exe") == "\\\\host\\share\\evil<U+202E>pg.exe");

    CHECK(safe("a\xE2\x80\xAA"
               "b") == "a<U+202A>b"); // LRE
    CHECK(safe("a\xE2\x80\xAB"
               "b") == "a<U+202B>b"); // RLE
    CHECK(safe("a\xE2\x80\xAC"
               "b") == "a<U+202C>b"); // PDF
    CHECK(safe("a\xE2\x80\xAD"
               "b") == "a<U+202D>b"); // LRO
    CHECK(safe("a\xE2\x81\xA6"
               "b") == "a<U+2066>b"); // LRI
    CHECK(safe("a\xE2\x81\xA7"
               "b") == "a<U+2067>b"); // RLI
    CHECK(safe("a\xE2\x81\xA8"
               "b") == "a<U+2068>b"); // FSI
    CHECK(safe("a\xE2\x81\xA9"
               "b") == "a<U+2069>b"); // PDI
    CHECK(safe("a\xE2\x80\x8E"
               "b") == "a<U+200E>b"); // LRM
    CHECK(safe("a\xE2\x80\x8F"
               "b") == "a<U+200F>b"); // RLM
    CHECK(safe("a\xE2\x80\x8B"
               "b") == "a<U+200B>b"); // zero width space
    CHECK(safe("a\xD8\x9C"
               "b") == "a<U+061C>b"); // Arabic letter mark
    CHECK(safe("a\xEF\xBB\xBF"
               "b") == "a<U+FEFF>b"); // byte order mark
    CHECK(safe("a\xE2\x80\xA8"
               "b") == "a<U+2028>b"); // line separator
    CHECK(safe("a\xF3\xA0\x80\x81"
               "b") == "a<U+E0001>b"); // tag character

    CHECK(makeDisplaySafe("a\nb\r\tc") == "a<U+000A>b<U+000D><U+0009>c");
    CHECK(safe("a\x7F"
               "b") == "a<U+007F>b");
    CHECK(safe("a\xC2\x85"
               "b") == "a<U+0085>b"); // C1 control
}
