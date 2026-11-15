// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// Cooperative cancellation of loading: archive reading, parsing, repeat expansion and the combined
// loadScore() / buildLoadedScore(). A cancelled call must return a Cancelled result (never throw,
// never return a half-built score).

#include "TestSupport.h"

#include "core/CancellationToken.h"
#include "core/score/LoadedScore.h"
#include "core/timeline/RepeatExpander.h"

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <utility>

using namespace tss::test;

namespace
{

/** A valid score with many master bars, so that every loop of the parser runs many iterations. */
std::string bigGpif(std::size_t masterBars)
{
    GpifBuilder g;
    g.masterBars = repeated("<MasterBar><Time>4/4</Time><Bars>0</Bars></MasterBar>", masterBars);
    return g.str();
}

} // namespace

TEST_CASE("CancellationToken basics", "[cancel]")
{
    CancellationToken token;
    CHECK_FALSE(token.isCancelled());
    CHECK_FALSE(isCancelled(nullptr));
    CHECK_FALSE(isCancelled(&token));

    token.cancel();
    CHECK(token.isCancelled());
    CHECK(isCancelled(&token));

    SECTION("the test hook cancels on the n-th poll")
    {
        CancellationToken hooked;
        hooked.cancelAfterPolls(3);
        CHECK_FALSE(hooked.isCancelled());
        CHECK_FALSE(hooked.isCancelled());
        CHECK(hooked.isCancelled());
        CHECK(hooked.isCancelled()); // stays cancelled
    }
}

TEST_CASE("LoadError::Cancelled has a name", "[cancel]")
{
    CHECK(std::string(toString(LoadError::Cancelled)) == "Cancelled");
}

TEST_CASE("a cancelled token stops loadScore before any work", "[cancel][gpif]")
{
    CancellationToken token;
    token.cancel();

    SECTION("from a file")
    {
        const auto result = loadScore(fixtureFile("simple_44"), &token);
        CHECK(result.error == LoadError::Cancelled);
        CHECK_FALSE(result.ok());
        CHECK_FALSE(result.message.empty());
    }
    SECTION("from memory")
    {
        const auto zip = makeZip({{"Content/score.gpif", bigGpif(3)}});
        const auto result = loadScore(zip.getData(), zip.getSize(), &token);
        CHECK(result.error == LoadError::Cancelled);
        CHECK_FALSE(result.ok());
    }
    SECTION("the archive reader on its own")
    {
        const auto archive = GpArchiveReader::readScoreXml(fixtureFile("simple_44"), &token);
        CHECK(archive.error == LoadError::Cancelled);
        CHECK(archive.scoreXml.empty());
    }
    SECTION("the parser on its own")
    {
        const auto result = GpifParser::parse(bigGpif(3), &token);
        CHECK(result.error == LoadError::Cancelled);
        CHECK_FALSE(result.ok());
    }
}

TEST_CASE("an untriggered token changes nothing", "[cancel][gpif]")
{
    CancellationToken token;
    const auto withToken = loadScore(fixtureFile("repeats"), &token);
    const auto without = loadScore(fixtureFile("repeats"));
    REQUIRE(withToken.ok());
    REQUIRE(without.ok());
    CHECK(describeModel(*withToken.score) == describeModel(*without.score));
}

TEST_CASE("the archive reader stops between chunks of a large entry", "[cancel][gpif]")
{
    // 4 MiB of XML-ish text: many 64 KiB chunks. The token cancels on its 4th poll: the 1st is at the
    // start of the entry extraction, the others are in the chunk loop.
    const std::string big = "<GPIF>" + std::string(4 * 1024 * 1024, ' ') + "</GPIF>";
    const auto zip = makeZip({{"Content/score.gpif", big}});

    CancellationToken token;
    token.cancelAfterPolls(4);
    const auto archive = GpArchiveReader::readScoreXml(zip.getData(), zip.getSize(), &token);
    CHECK(archive.error == LoadError::Cancelled);
    CHECK(archive.scoreXml.empty());

    CancellationToken never;
    const auto full = GpArchiveReader::readScoreXml(zip.getData(), zip.getSize(), &never);
    CHECK(full.ok());
    CHECK(full.scoreXml.size() == big.size());
}

TEST_CASE("the parser stops in the middle of its work loops", "[cancel][gpif]")
{
    // 4000 master bars: pass 1 and pass 2 poll the token many times. Cancelling at various poll counts
    // must always end in Cancelled (never a partial score), well before the end of the document.
    const auto xml = bigGpif(4000);

    for (const std::uint64_t polls : {1u, 2u, 3u, 5u, 20u, 60u})
    {
        CAPTURE(polls);
        CancellationToken token;
        token.cancelAfterPolls(polls);
        const auto result = GpifParser::parse(xml, &token);
        CHECK(result.error == LoadError::Cancelled);
        CHECK_FALSE(result.score.has_value());
    }

    // The same document parses fine without cancellation (so the loop above was not cancelled by a
    // problem with the input).
    const auto ok = GpifParser::parse(xml);
    REQUIRE(ok.ok());
    CHECK(ok.score->masterBars.size() == 4000);
}

TEST_CASE("repeat expansion honours the token", "[cancel][timeline]")
{
    ScoreModel score;
    score.masterBars.resize(5000); // the walk runs far more than kCancelPollSteps steps
    score.masterBars[0].repeatStart = true;
    score.masterBars[4999].repeatEndCount = 3;

    SECTION("cancelled before the walk")
    {
        CancellationToken token;
        token.cancel();
        const auto result = expandRepeats(score, &token);
        CHECK(result.cancelled);
        CHECK(result.bars.empty());
    }
    SECTION("cancelled in the middle of the walk")
    {
        CancellationToken token;
        token.cancelAfterPolls(2); // the first poll is before the walk, the second after 1024 steps
        const auto result = expandRepeats(score, &token);
        CHECK(result.cancelled);
        CHECK(result.bars.size() < 5000 * 3);
    }
    SECTION("not cancelled")
    {
        CancellationToken token;
        const auto result = expandRepeats(score, &token);
        CHECK_FALSE(result.cancelled);
        CHECK(result.bars.size() == 5000 * 3);
        CHECK(result.bars.size() == expandRepeats(score).bars.size());
    }
}

TEST_CASE("buildLoadedScore returns nullptr when cancelled", "[cancel][timeline]")
{
    auto loaded = loadFixture("repeats");
    REQUIRE(loaded.ok());

    CancellationToken token;
    token.cancel();
    const auto cancelled = buildLoadedScore(fixtureFile("repeats"), std::move(loaded), &token);
    CHECK(cancelled == nullptr);

    auto again = loadFixture("repeats");
    REQUIRE(again.ok());
    CancellationToken fresh;
    const auto built = buildLoadedScore(fixtureFile("repeats"), std::move(again), &fresh);
    CHECK(built != nullptr);
}
