// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/hash/Sha256.h"

#include <catch2/catch_test_macros.hpp>

#include <string>

#include <juce_core/juce_core.h>

using namespace tss::core;

TEST_CASE("sha256Hex: known vectors", "[hash]")
{
    CHECK(sha256Hex("", 0).toStdString() == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(sha256Hex(nullptr, 0).toStdString() == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(sha256Hex("abc", 3).toStdString() == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(sha256Hex(nullptr, 3).isEmpty()); // null data with a size is an error, not a crash

    // A longer input (two blocks): the NIST "abcdbcde..." vector.
    const std::string text = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    CHECK(sha256Hex(text.data(), text.size()).toStdString() ==
          "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
}

TEST_CASE("sha256 text validation", "[hash]")
{
    const juce::String good("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(isValidSha256Hex(good));
    CHECK(isValidSha256Hex(good.toUpperCase()));
    CHECK(normalizedSha256Hex(good.toUpperCase()) == good);

    CHECK_FALSE(isValidSha256Hex(juce::String()));
    CHECK_FALSE(isValidSha256Hex(good.dropLastCharacters(1)));
    CHECK_FALSE(isValidSha256Hex(good + "0"));
    CHECK_FALSE(isValidSha256Hex(good.replaceSection(10, 1, "g")));
    CHECK_FALSE(isValidSha256Hex(good.replaceSection(0, 1, " ")));
    CHECK(normalizedSha256Hex(good + "0").isEmpty());
}
