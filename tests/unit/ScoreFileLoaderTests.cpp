// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "TestSupport.h"
#include "core/gpif/ScoreFileLoader.h"
#include "core/hash/Sha256.h"
#include "core/score/LoadedScore.h"
#include "core/state/EmbedLimits.h"

#include <catch2/catch_test_macros.hpp>

using namespace tss::core;

TEST_CASE("loadScoreFile: a fixture gives the score, its bytes and their SHA-256", "[score][embed]")
{
    const auto file = tss::test::fixtureFile("simple_44");
    const auto result = loadScoreFile(file, true);
    REQUIRE(result.load.ok());
    REQUIRE(result.bytes != nullptr);
    CHECK_FALSE(result.tooLargeToEmbed);
    CHECK(result.bytes->getSize() == static_cast<std::size_t>(file.getSize()));
    CHECK(result.sha256 == sha256Hex(result.bytes->getData(), result.bytes->getSize()));
    CHECK(isValidSha256Hex(result.sha256));

    // The digest is that of the file on disk.
    juce::MemoryBlock onDisk;
    REQUIRE(file.loadFileAsData(onDisk));
    CHECK(*result.bytes == onDisk);

    // The same score as the plain file loader gives.
    const auto plain = loadScore(file);
    REQUIRE(plain.ok());
    CHECK(result.load.score->masterBars.size() == plain.score->masterBars.size());

    // The bytes load again as an embedded copy.
    const auto again = loadScore(result.bytes->getData(), result.bytes->getSize());
    REQUIRE(again.ok());
    CHECK(again.score->masterBars.size() == plain.score->masterBars.size());
}

TEST_CASE("loadScoreFile: without keepBytes the file is streamed and nothing is kept", "[score][embed]")
{
    const auto result = loadScoreFile(tss::test::fixtureFile("simple_44"), false);
    REQUIRE(result.load.ok());
    CHECK(result.bytes == nullptr);
    CHECK(result.sha256.isEmpty());
}

TEST_CASE("loadScoreFile: errors are those of loadScore", "[score][embed]")
{
    const auto missing = loadScoreFile(juce::File("does-not-exist.gp"), true);
    CHECK_FALSE(missing.load.ok());
    CHECK(missing.load.error == LoadError::FileNotFound);
    CHECK(missing.bytes == nullptr);
    CHECK(missing.load.message == loadScore(juce::File("does-not-exist.gp")).message);

    // A file that is not a ZIP.
    const auto temp = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("tss-not-a-gp-test.gp");
    REQUIRE(temp.replaceWithText("this is not a zip archive"));
    const auto notZip = loadScoreFile(temp, true);
    CHECK(notZip.load.error == LoadError::NotAZip);
    CHECK(notZip.bytes == nullptr); // bytes of a file that does not load are not kept
    temp.deleteFile();

    // An empty file.
    REQUIRE(temp.deleteFile());
    REQUIRE(temp.create().wasOk());
    CHECK(loadScoreFile(temp, true).load.error == LoadError::NotAZip);
    temp.deleteFile();

    // Cancelled before it starts.
    CancellationToken token;
    token.cancel();
    CHECK(loadScoreFile(tss::test::fixtureFile("simple_44"), true, &token).load.error == LoadError::Cancelled);
}

TEST_CASE("buildLoadedScore: records where the bytes came from", "[score][embed]")
{
    const auto file = tss::test::fixtureFile("simple_44");
    auto loaded = loadScoreFile(file, true);
    REQUIRE(loaded.load.ok());

    ScoreSource source;
    source.origin = ScoreOrigin::Embedded;
    source.bytes = loaded.bytes;
    source.sha256 = loaded.sha256;
    source.requestKind = ScoreRequestKind::NetworkConsent;
    const auto score = buildLoadedScore(juce::File(), std::move(loaded.load), nullptr, false, source);
    REQUIRE(score != nullptr);
    CHECK(score->origin == ScoreOrigin::Embedded);
    CHECK(score->requestKind == ScoreRequestKind::NetworkConsent); // travels with the score
    CHECK(score->file == juce::File());
    CHECK(score->fileBytes == source.bytes);
    CHECK(score->fileSha256 == source.sha256);

    // The default is a score read from a file.
    const auto plain = buildLoadedScore(file, tss::test::loadFixture("simple_44"));
    REQUIRE(plain != nullptr);
    CHECK(plain->origin == ScoreOrigin::File);
    CHECK(plain->requestKind == ScoreRequestKind::Restore); // the safe default
    CHECK(plain->fileBytes == nullptr);
    CHECK(plain->fileSha256.isEmpty());
}
