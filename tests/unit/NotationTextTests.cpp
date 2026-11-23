// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/NotationText.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <string>

using namespace tss::core;

TEST_CASE("NotationText: fret text with brackets, parentheses and dead notes", "[layout][text]")
{
    CHECK(fretText(7, 0) == "7");
    CHECK(fretText(12, FretStyle::kTieDestination) == "(12)");
    CHECK(fretText(12, FretStyle::kNaturalHarmonic) == "<12>");
    CHECK(fretText(5, FretStyle::kDead) == "x");
    CHECK(fretText(5, FretStyle::kDead | FretStyle::kTieDestination) == "(x)");
    CHECK(fretText(12, FretStyle::kNaturalHarmonic | FretStyle::kTieDestination) == "(<12>)");
    CHECK(fretText(5, FretStyle::kDead | FretStyle::kNaturalHarmonic) == "x");
    CHECK(fretText(-4, 0) == "0");
    CHECK(fretText(100000, 0) == "999");
}

TEST_CASE("NotationText: the amount of a bend", "[layout][text]")
{
    CHECK(bendLabel(1) == "\xC2\xBC");        // 1/4
    CHECK(bendLabel(2) == "\xC2\xBD");        // 1/2
    CHECK(bendLabel(3) == "\xC2\xBE");        // 3/4
    CHECK(bendLabel(4) == "full");
    CHECK(bendLabel(5) == "1\xC2\xBC");       // 1 1/4
    CHECK(bendLabel(6) == "1\xC2\xBD");       // 1 1/2
    CHECK(bendLabel(7) == "1\xC2\xBE");
    CHECK(bendLabel(8) == "2");
    CHECK(bendLabel(10) == "2\xC2\xBD");
    CHECK(bendLabel(12) == "3");
    CHECK(bendLabel(1.6) == "\xC2\xBD"); // rounded to whole quarter tones
    CHECK(bendLabel(0.4) == "");
    CHECK(bendLabel(0.0) == "");
    CHECK(bendLabel(-3.0) == "");
    CHECK(bendLabel(std::nan("")) == "");
    CHECK_FALSE(bendLabel(1.0e300).empty()); // clamped, no overflow
}

TEST_CASE("NotationText: the largest point of a bend", "[layout][text]")
{
    NoteEffects effects;
    CHECK(bendQuarterTonesOf(effects) == 0);

    effects.bendKind = BendKind::BendRelease;
    effects.bendPoints = {{0.0, 0.0}, {0.5, 6.0}, {1.0, 0.0}};
    CHECK(bendQuarterTonesOf(effects) == 6);

    effects.bendPoints = {{0.0, 0.0}, {1.0, 0.2}};
    CHECK(bendQuarterTonesOf(effects) == 0); // too small to draw

    effects.bendPoints = {{0.0, 1.0e9}};
    CHECK(bendQuarterTonesOf(effects) == 255);

    effects.bendPoints = {{0.0, std::nan("")}, {1.0, 4.0}};
    CHECK(bendQuarterTonesOf(effects) == 4);

    effects.bendKind = BendKind::None;
    CHECK(bendQuarterTonesOf(effects) == 0);
}

TEST_CASE("NotationText: the label of an alternate ending", "[layout][text]")
{
    CHECK(endingLabel(0).empty());
    CHECK(endingLabel(1) == "1.");
    CHECK(endingLabel(2) == "2.");
    CHECK(endingLabel(3) == "1-2");
    CHECK(endingLabel(6) == "2-3");
    CHECK(endingLabel(0b101) == "1, 3");
    CHECK(endingLabel(0b10111) == "1-3, 5");
    CHECK(endingLabel(0xFFFFFFFFu) == "1-32");
    CHECK(endingLabel(0x80000000u) == "32.");
    CHECK(endingLabel(0x55555555u) == "1, 3, 5, 7, 9, 11, 13, 15, ...");
}

TEST_CASE("NotationText: harmonic labels", "[layout][text]")
{
    CHECK(std::string(harmonicLabel(HarmonicType::Artificial)) == "A.H.");
    CHECK(std::string(harmonicLabel(HarmonicType::Pinch)) == "P.H.");
    CHECK(std::string(harmonicLabel(HarmonicType::Tap)) == "T.H.");
    CHECK(std::string(harmonicLabel(HarmonicType::Semi)) == "S.H.");
    CHECK(std::string(harmonicLabel(HarmonicType::Feedback)) == "Fb.");
    CHECK(std::string(harmonicLabel(HarmonicType::Natural)).empty()); // shown as "<12>"
    CHECK(std::string(harmonicLabel(HarmonicType::None)).empty());
}

TEST_CASE("NotationText: labels are made safe to draw on one line", "[layout][text]")
{
    CHECK(sanitizeLabel("  Free text  ") == "Free text");
    CHECK(sanitizeLabel("a\nb\tc\r") == "a b c");
    CHECK(sanitizeLabel("").empty());
    CHECK(sanitizeLabel("\n\n").empty());
    // A bidirectional override is shown as a visible escape instead of reordering the text.
    CHECK(sanitizeLabel("x\xE2\x80\xAE y").find("<U+202E>") != std::string::npos);
    CHECK(sanitizeLabel("\xE3\x81\x82") == "\xE3\x81\x82"); // Japanese stays
}

TEST_CASE("NotationText: fitText shortens with an ellipsis", "[layout][text]")
{
    const FontMetrics metrics = FontMetrics::nominal(); // 0.5 em per character
    // At size 1: "abcdef" is 3 wide.
    CHECK(fitText("abcdef", 10.0, 1.0, metrics) == "abcdef");
    CHECK(fitText("abcdef", 3.0, 1.0, metrics) == "abcdef");
    // 2.5 wide: "..." takes 1.5, so one character (0.5 each, 2 fit in 1.0) ... two characters stay.
    CHECK(fitText("abcdef", 2.5, 1.0, metrics) == "ab...");
    CHECK(fitText("abcdef", 1.5, 1.0, metrics) == "...");
    CHECK(fitText("abcdef", 1.4, 1.0, metrics).empty());
    CHECK(fitText("abcdef", -1.0, 1.0, metrics).empty());
    CHECK(fitText("abcdef", 3.0, 0.0, metrics).empty());
    CHECK(fitText("abcdef", std::nan(""), 1.0, metrics).empty());
}

TEST_CASE("NotationText: fitText does not cut inside a UTF-8 sequence", "[layout][text]")
{
    const FontMetrics metrics = FontMetrics::nominal();
    const std::string japanese = "\xE3\x81\x82\xE3\x81\x84\xE3\x81\x86\xE3\x81\x88\xE3\x81\x8A\xE3\x81\x8B"; // six characters
    const std::string cut = fitText(japanese, 2.5, 1.0, metrics); // a wide character is 1 em: one + "..." (1.5)
    CHECK(cut == "\xE3\x81\x82...");

    // Invalid input counts byte by byte and never reads outside the string.
    const std::string broken = "ab\xE3\x81";
    CHECK_NOTHROW(fitText(broken, 1.6, 1.0, metrics));
    CHECK_NOTHROW(fitText("\xFF\xFE\xFD", 1.6, 1.0, metrics));
}

TEST_CASE("NotationText: emoji, symbols and private use are replaced by one question mark per run", "[layout][text]")
{
    // A smiling face (U+1F600), two in a row, and with a variation selector and a zero width joiner.
    CHECK(sanitizeLabel("a\xF0\x9F\x98\x80" "b") == "a?b");
    CHECK(sanitizeLabel("a\xF0\x9F\x98\x80\xF0\x9F\x98\x80" "b") == "a?b");
    CHECK(sanitizeLabel("\xF0\x9F\x91\xA8\xE2\x80\x8D\xF0\x9F\x91\xA9\xEF\xB8\x8F") == "?"); // family: ZWJ and VS16 too
    CHECK(sanitizeLabel("x\xF0\x9F\x98\x80y\xF0\x9F\x98\x80z") == "x?y?z");
    // Symbols and arrows (U+2605 star, U+2192 arrow, U+2600 sun, U+2705 check mark in the dingbats).
    CHECK(sanitizeLabel("\xE2\x98\x85 \xE2\x86\x92 \xE2\x98\x80 \xE2\x9C\x85") == "? ? ? ?");
    // Private use (U+E000, U+F8FF), plane 15 and 16 private use, the tag block and variation selector supplement.
    CHECK(sanitizeLabel("a\xEE\x80\x80" "b") == "a?b");
    CHECK(sanitizeLabel("a\xEF\xA3\xBF" "b") == "a?b");
    CHECK(sanitizeLabel("a\xF3\xB0\x80\x80" "b") == "a?b");
    CHECK(sanitizeLabel("a\xF4\x8F\xBF\xBF" "b") == "a?b");
    CHECK(sanitizeLabel("a\xF3\xA0\x84\x80" "b") == "a?b"); // U+E0100
    // Combining marks for symbols and mathematical alphanumerics.
    CHECK(sanitizeLabel("a\xE2\x83\x9D" "b") == "a?b");             // U+20DD
    CHECK(sanitizeLabel("\xF0\x9D\x90\x80") == "?");                // U+1D400
    // A long run of emoji is one question mark.
    std::string flood;
    for (int i = 0; i < 100; ++i)
        flood += "\xF0\x9F\x98\x80";
    CHECK(sanitizeLabel(flood) == "?");
}

TEST_CASE("NotationText: the scripts of the score are kept", "[layout][text]")
{
    for (const char* text : {"Caf\xC3\xA9 \xC3\xA0 la carte",                                   // Latin
                             "\xCE\x91\xCE\xB2\xCE\xB3\xCE\xAC",                                  // Greek
                             "\xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82",                  // Cyrillic
                             "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E",                              // CJK
                             "\xE3\x81\x82\xE3\x82\xA2\xEF\xBD\xB1",                              // kana and half width kana
                             "\xED\x95\x9C\xEA\xB8\x80",                                          // Hangul
                             "\xE3\x80\x82\xE2\x80\x94 \xE2\x80\xA6 \xE2\x80\x9C" "q\xE2\x80\x9D \xC2\xA9 \xC2\xBD \xE2\x82\xAC", // punctuation
                             "B\xE2\x99\xAD \xE2\x99\xAF \xE2\x99\xA9 \xE2\x99\xAA",               // B flat, sharp, quarter and eighth note
                             "\xE2\x91\xA0 \xE2\x91\xA1 \xE2\x92\xB6"})                            // circled digits and letter
        CHECK(sanitizeLabel(text) == text);
}

TEST_CASE("NotationText: scripts that need a font search are replaced", "[layout][text]")
{
    // Linear B (U+10000), Aegean numbers (U+10100), Mro (U+16A40), Sharada (U+11180), CJK extension B (U+20000).
    CHECK(sanitizeLabel("a\xF0\x90\x80\x80\xF0\x90\x80\x81" "b") == "a?b");
    CHECK(sanitizeLabel("a\xF0\x90\x84\x80" "b") == "a?b");
    CHECK(sanitizeLabel("a\xF0\x96\xA9\x80" "b") == "a?b");
    CHECK(sanitizeLabel("a\xF0\x91\x86\x80" "b") == "a?b");
    CHECK(sanitizeLabel("a\xF0\xA0\x80\x80" "b") == "a?b");
    // Unassigned or missing in the embedded font: U+0378, U+03E2 .. U+03EF are in the Coptic block the font lacks.
    CHECK(sanitizeLabel("a\xCD\xB8" "b") == "a?b");
    CHECK(sanitizeLabel("a\xCF\xA2" "b") == "a?b");
    CHECK(sanitizeLabel("a\xE2\x81\xA5" "b") == "a?b");     // U+2065
    CHECK(sanitizeLabel("a\xE2\x83\x81" "b") == "a?b");     // U+20C1
}

TEST_CASE("NotationText: which code points are blocked", "[layout][text]")
{
    for (const char32_t blocked : {char32_t{0x200D}, char32_t{0x20D0}, char32_t{0x20FF}, char32_t{0x2190}, char32_t{0x2605},
                                   char32_t{0x2BFF}, char32_t{0xE000}, char32_t{0xF8FF}, char32_t{0xFE00}, char32_t{0xFE0F},
                                   char32_t{0xFFFD}, char32_t{0xD800}, char32_t{0xDFFF}, char32_t{0x10000}, char32_t{0x1D000},
                                   char32_t{0x1F600}, char32_t{0x1FAFF}, char32_t{0x1FFFF}, char32_t{0x20000}, char32_t{0x3FFFD},
                                   char32_t{0x40000}, char32_t{0xE0100}, char32_t{0xF0000}, char32_t{0x10FFFF}, char32_t{0x110000}})
    {
        INFO(static_cast<unsigned>(blocked));
        CHECK(isBlockedLabelCodePoint(blocked));
    }
    for (const char32_t allowed : {char32_t{'a'}, char32_t{'Z'}, char32_t{'0'}, char32_t{0xE9}, char32_t{0x391}, char32_t{0x416},
                                   char32_t{0x2018}, char32_t{0x20AC}, char32_t{0x2189}, char32_t{0x2460}, char32_t{0x24FF},
                                   char32_t{0x266D}, char32_t{0x2669}, char32_t{0x266F}, char32_t{0x3000}, char32_t{0x3042},
                                   char32_t{0x30A2}, char32_t{0x31F0}, char32_t{0x3400}, char32_t{0x65E5}, char32_t{0x9FFF},
                                   char32_t{0xAC00}, char32_t{0xD7A3}, char32_t{0xF900}, char32_t{0xFAFF}, char32_t{0xFF21},
                                   char32_t{0xFFEF}})
    {
        INFO(static_cast<unsigned>(allowed));
        CHECK_FALSE(isBlockedLabelCodePoint(allowed));
    }
}

TEST_CASE("FontMetrics: East Asian wide characters are one em, whatever the font", "[layout][text]")
{
    FontMetrics metrics = FontMetrics::nominal();
    metrics.fallbackAdvance = 0.6f;

    for (const char32_t wide : {char32_t{0x1100}, char32_t{0x115F}, char32_t{0x2E80}, char32_t{0x3000}, char32_t{0x3042}, char32_t{0x65E5}, char32_t{0xA4CF}, char32_t{0xAC00},
                                char32_t{0xD7A3}, char32_t{0xF900}, char32_t{0xFAFF}, char32_t{0xFE30}, char32_t{0xFE6F}, char32_t{0xFF01}, char32_t{0xFF60}, char32_t{0xFFE0},
                                char32_t{0xFFE6}, U'\U00020000', U'\U0003FFFD'})
    {
        INFO(static_cast<unsigned>(wide));
        CHECK(isWideCodePoint(wide));
        CHECK(metrics.advanceOf(wide) == 1.0f);
    }
    for (const char32_t narrow : {U'a', char32_t{0xE9}, char32_t{0x416}, char32_t{0x1160}, char32_t{0x2E7F}, char32_t{0xA4D0}, char32_t{0xD7A4}, char32_t{0xFF61}, char32_t{0xFFE7}, char32_t{0x3099}, char32_t{0x309A},
                                  U'\U00040000'})
    {
        INFO(static_cast<unsigned>(narrow));
        CHECK_FALSE(isWideCodePoint(narrow));
    }
    CHECK(metrics.advanceOf(char32_t{0x1F600}) == 0.6f); // not allowed: the fallback

    // Four kana and two Latin letters.
    CHECK(metrics.textAdvance("\xE3\x81\x82\xE3\x81\x84\xE3\x81\x86\xE3\x81\x88" "ab") == Catch::Approx(4.0f + 1.0f));
}

TEST_CASE("NotationText: stacks of combining marks are limited to two", "[layout][text]")
{
    const std::string acute = "\xCC\x81";   // U+0301
    const std::string grave = "\xCC\x80";   // U+0300
    std::string stack = "e";
    for (int i = 0; i < 40; ++i)
        stack += (i % 2 == 0) ? acute : grave;
    CHECK(sanitizeLabel(stack) == "e" + acute + grave); // the first two marks stay
    CHECK(sanitizeLabel("e" + acute + "x" + acute + acute + acute) == "e" + acute + "x" + acute + acute);
    // The count starts again after a base character, and after a blocked character.
    CHECK(sanitizeLabel("a" + acute + acute + "a" + acute + acute) == "a" + acute + acute + "a" + acute + acute);
    // Combining marks at the start of a text count too.
    std::string onlyMarks;
    for (int i = 0; i < 10; ++i)
        onlyMarks += acute;
    CHECK(sanitizeLabel(onlyMarks) == acute + acute);
}

TEST_CASE("NotationText: invisible fillers are shown as escapes", "[layout][text]")
{
    CHECK(sanitizeLabel("a\xCD\x8F" "b") == "a<U+034F>b");             // combining grapheme joiner
    CHECK(sanitizeLabel("a\xEF\xBE\xA0" "b") == "a<U+FFA0>b");         // halfwidth Hangul filler
    CHECK(sanitizeLabel("a\xE3\x85\xA4" "b") == "a?b");                 // U+3164: not allowed at all
}

TEST_CASE("NotationText: half notes and longer are circled, judged by the base note value", "[layout][text][circle]")
{
    CHECK(isFretCircled(Rational(2, 1)));  // double whole
    CHECK(isFretCircled(Rational(1, 1)));  // whole
    CHECK(isFretCircled(Rational(1, 2)));  // half (dotted halves share this base value)
    CHECK_FALSE(isFretCircled(Rational(1, 4)));
    CHECK_FALSE(isFretCircled(Rational(1, 8)));
    CHECK_FALSE(isFretCircled(Rational(3, 8))); // not a note value, still shorter than a half
    CHECK_FALSE(isFretCircled(Rational(1, 128)));
    // Odd values never crash and are not circled when they are not positive.
    CHECK_FALSE(isFretCircled(Rational()));
    CHECK_FALSE(isFretCircled(Rational(-1, 2)));
}

TEST_CASE("fretText: a ghost note is in parentheses, once", "[layout][notation][effects]")
{
    CHECK(fretText(5, FretStyle::kGhost) == "(5)");
    CHECK(fretText(5, FretStyle::kGhost | FretStyle::kTieDestination) == "(5)");
    CHECK(fretText(5, FretStyle::kGhost | FretStyle::kDead) == "(x)");
    CHECK(fretText(12, FretStyle::kGhost | FretStyle::kNaturalHarmonic) == "(<12>)");
}
