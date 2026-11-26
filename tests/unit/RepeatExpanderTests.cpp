// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// Tests of the repeat / alternate ending / jump expansion. The four orders in FixtureExpectations.h
// were verified in Guitar Pro 8 and are the ground truth. The synthetic cases marked "convention"
// describe behaviour that is NOT verified in Guitar Pro (jumps combined with repeats).

#include "FixtureExpectations.h"
#include "TestSupport.h"

#include "core/timeline/RepeatExpander.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <climits>
#include <cstdint>
#include <vector>

using namespace tss::test;

namespace
{

ScoreModel makeScore(std::size_t barCount)
{
    ScoreModel score;
    score.masterBars.resize(barCount);
    return score;
}

/** 1-based bar numbers in playing order. */
std::vector<int> numbers(const ExpansionResult& result)
{
    std::vector<int> out;
    for (const auto& bar : result.bars)
        out.push_back(bar.masterBarIndex + 1);
    return out;
}

std::vector<int> passes(const ExpansionResult& result)
{
    std::vector<int> out;
    for (const auto& bar : result.bars)
        out.push_back(bar.pass);
    return out;
}

using Order = std::vector<int>;

ExpansionResult expandFixture(const std::string& name)
{
    const auto loaded = loadFixture(name);
    REQUIRE(loaded.ok());
    return expandRepeats(*loaded.score);
}

} // namespace

TEST_CASE("Fixtures expand to the order verified in Guitar Pro 8", "[timeline][repeat]")
{
    SECTION("repeats.gp")
    {
        const auto result = expandFixture("repeats");
        CHECK(numbers(result) == expectations::kRepeatsOrder);
        CHECK(passes(result) == Order{1, 1, 1, 2, 2, 1, 1, 2, 2, 1, 1, 2, 2, 3, 3});
        CHECK(result.warnings.empty());
        CHECK_FALSE(result.truncated);
    }
    SECTION("ds_al_coda.gp")
    {
        const auto result = expandFixture("ds_al_coda");
        CHECK(numbers(result) == expectations::kDsAlCodaOrder);
        CHECK(result.warnings.empty());
    }
    SECTION("dc_al_fine.gp")
    {
        const auto result = expandFixture("dc_al_fine");
        CHECK(numbers(result) == expectations::kDcAlFineOrder);
        CHECK(result.warnings.empty());
    }
    SECTION("alternate_endings.gp")
    {
        const auto result = expandFixture("alternate_endings");
        CHECK(numbers(result) == expectations::kAlternateEndingsOrder);
        CHECK(passes(result) == Order{1, 1, 1, 1, 2, 2, 2, 3, 3, 3, 3});
        CHECK(result.warnings.empty());
    }
}

TEST_CASE("Fixtures without repeats expand to themselves", "[timeline][repeat]")
{
    for (const char* name : {"simple_44", "rhythm", "multitrack", "tempo", "techniques"})
    {
        CAPTURE(name);
        const auto loaded = loadFixture(name);
        REQUIRE(loaded.ok());
        const auto result = expandRepeats(*loaded.score);
        CHECK(result.bars.size() == loaded.score->masterBars.size());
        for (std::size_t i = 0; i < result.bars.size(); ++i)
            CHECK(result.bars[i] == ExpandedBar{static_cast<int>(i), 1});
        CHECK(result.warnings.empty());
    }
}

TEST_CASE("identityExpansion lists every bar once", "[timeline][repeat]")
{
    auto score = makeScore(4);
    score.masterBars[1].repeatStart = true;
    score.masterBars[2].repeatEndCount = 3;
    score.masterBars[3].jumps = {DirectionJump::DaCapo};

    const auto result = identityExpansion(score);
    CHECK(numbers(result) == Order{1, 2, 3, 4});
    CHECK(passes(result) == Order{1, 1, 1, 1});
    CHECK_FALSE(result.truncated);
    CHECK(identityExpansion(ScoreModel{}).bars.empty());

    // The fixtures expand differently with repeats on and off.
    const auto loaded = loadFixture("repeats");
    REQUIRE(loaded.ok());
    CHECK(identityExpansion(*loaded.score).bars.size() == 8);
    CHECK(expandRepeats(*loaded.score).bars.size() == 15);
}

TEST_CASE("Empty and trivial scores", "[timeline][repeat]")
{
    const auto empty = expandRepeats(ScoreModel{});
    CHECK(empty.bars.empty());
    CHECK(empty.warnings.empty());
    CHECK_FALSE(empty.truncated);

    CHECK(numbers(expandRepeats(makeScore(1))) == Order{1});
    CHECK(numbers(expandRepeats(makeScore(3))) == Order{1, 2, 3});
}

TEST_CASE("Repeat ends", "[timeline][repeat]")
{
    SECTION("a repeat end without a repeat start returns to the start of the score")
    {
        auto score = makeScore(4);
        score.masterBars[1].repeatEndCount = 2;
        CHECK(numbers(expandRepeats(score)) == Order{1, 2, 1, 2, 3, 4});
    }
    SECTION("a repeat end without a start returns to the last repeat start before it")
    {
        auto score = makeScore(5);
        score.masterBars[1].repeatStart = true;
        score.masterBars[2].repeatEndCount = 2;
        score.masterBars[3].repeatEndCount = 2;
        // The second repeat end also goes back to bar 2, and its own pass counter keeps running:
        // pass 2 is already reached, so it does not repeat again.
        CHECK(numbers(expandRepeats(score)) == Order{1, 2, 3, 2, 3, 4, 5});
    }
    SECTION("a count of 1 does not repeat")
    {
        auto score = makeScore(3);
        score.masterBars[0].repeatStart = true;
        score.masterBars[1].repeatEndCount = 1;
        CHECK(numbers(expandRepeats(score)) == Order{1, 2, 3});
    }
    SECTION("a repeat start on the first bar")
    {
        auto score = makeScore(2);
        score.masterBars[0].repeatStart = true;
        score.masterBars[0].repeatEndCount = 3;
        CHECK(numbers(expandRepeats(score)) == Order{1, 1, 1, 2});
        CHECK(passes(expandRepeats(score)) == Order{1, 2, 3, 3}); // the pass is kept after the repeat
    }
    SECTION("nested repeats: each end returns to its own start, the inner repeat is played again in the outer one")
    {
        auto score = makeScore(4);
        score.masterBars[0].repeatStart = true;
        score.masterBars[1].repeatStart = true;
        score.masterBars[2].repeatEndCount = 2;
        score.masterBars[3].repeatEndCount = 2;
        CHECK(numbers(expandRepeats(score)) == Order{1, 2, 3, 2, 3, 4, 1, 2, 3, 2, 3, 4});
        CHECK(passes(expandRepeats(score)) == Order{1, 1, 1, 2, 2, 1, 2, 1, 1, 2, 2, 2});
    }
    SECTION("the pass counter restarts at the next repeat start")
    {
        auto score = makeScore(4);
        score.masterBars[0].repeatStart = true;
        score.masterBars[1].repeatEndCount = 3;
        score.masterBars[2].repeatStart = true;
        score.masterBars[3].repeatEndCount = 2;
        CHECK(numbers(expandRepeats(score)) == Order{1, 2, 1, 2, 1, 2, 3, 4, 3, 4});
        CHECK(passes(expandRepeats(score)) == Order{1, 1, 2, 2, 3, 3, 1, 1, 2, 2});
    }
}

TEST_CASE("Alternate endings", "[timeline][repeat]")
{
    SECTION("a skipped ending bar does not process its repeat end")
    {
        auto score = makeScore(3);
        score.masterBars[0].repeatStart = true;
        score.masterBars[1].alternateEndingsMask = 0b10; // pass 2 only
        score.masterBars[1].repeatEndCount = 3;
        score.masterBars[2].repeatEndCount = 2;
        // pass 1: bar 2 skipped (its repeat end x3 is not processed), bar 3 repeats.
        // pass 2: bar 2 played and repeats (2 < 3). pass 3: bar 2 skipped, bar 3 ends (3 >= 2).
        CHECK(numbers(expandRepeats(score)) == Order{1, 3, 1, 2, 1, 3});
    }
    SECTION("a skipped ending bar does not process its jumps")
    {
        auto score = makeScore(3);
        score.masterBars[1].alternateEndingsMask = 0b10;
        score.masterBars[1].jumps = {DirectionJump::DaCapo};
        CHECK(numbers(expandRepeats(score)) == Order{1, 3});
    }
    SECTION("passes beyond 32 are not set")
    {
        // Nine bars so that 16 x the bar count leaves room for the 40 passes.
        auto score = makeScore(9);
        score.masterBars[0].repeatStart = true;
        score.masterBars[1].alternateEndingsMask = 0xFFFFFFFFu;
        score.masterBars[2].repeatEndCount = 40;
        const auto result = expandRepeats(score);
        CHECK_FALSE(result.truncated);
        const auto countOf = [&](int barIndex)
        {
            return std::count_if(result.bars.begin(), result.bars.end(),
                                 [&](const ExpandedBar& bar) { return bar.masterBarIndex == barIndex; });
        };
        CHECK(countOf(0) == 40);
        CHECK(countOf(1) == 32);
        CHECK(countOf(2) == 40);
        CHECK(result.bars.size() == 40 + 32 + 40 + 6);
    }
    SECTION("an ending bar without a surrounding repeat is played only on pass 1 when its mask has bit 0")
    {
        auto score = makeScore(3);
        score.masterBars[1].alternateEndingsMask = 0b1;
        CHECK(numbers(expandRepeats(score)) == Order{1, 2, 3});
        score.masterBars[1].alternateEndingsMask = 0b100;
        CHECK(numbers(expandRepeats(score)) == Order{1, 3});
    }
    SECTION("endings numbered beyond the repeat count are all played")
    {
        // "1." with a repeat end (2x) on bar 2, "2." with a repeat end (2x) on bar 3, "3." on bar 4.
        auto score = makeScore(5);
        score.masterBars[0].repeatStart = true;
        score.masterBars[1].alternateEndingsMask = 0b1;
        score.masterBars[1].repeatEndCount = 2;
        score.masterBars[2].alternateEndingsMask = 0b10;
        score.masterBars[2].repeatEndCount = 2;
        score.masterBars[3].alternateEndingsMask = 0b100;
        CHECK(numbers(expandRepeats(score)) == Order{1, 2, 1, 3, 1, 4, 5});
        CHECK(passes(expandRepeats(score)) == Order{1, 1, 2, 2, 3, 3, 3});
    }
    SECTION("a repeat count beyond the endings ends with the last ending, as before")
    {
        // "1." with a repeat end (3x) on bar 2, "2." on bar 3: pass 2 goes on through "2." (it has no repeat end), so
        // there is no third pass. (Not verified in Guitar Pro 8.)
        auto score = makeScore(4);
        score.masterBars[0].repeatStart = true;
        score.masterBars[1].alternateEndingsMask = 0b1;
        score.masterBars[1].repeatEndCount = 3;
        score.masterBars[2].alternateEndingsMask = 0b10;
        CHECK(numbers(expandRepeats(score)) == Order{1, 2, 1, 3, 4});
        CHECK(passes(expandRepeats(score)) == Order{1, 1, 2, 2, 2});
    }
    SECTION("a section kept open for a later ending is forgotten after a D.C.")
    {
        // "1." (3x) on bar 2, "2." on bar 3, D.C. on bar 4: after the jump the repeat and its endings play again.
        auto score = makeScore(4);
        score.masterBars[0].repeatStart = true;
        score.masterBars[1].alternateEndingsMask = 0b1;
        score.masterBars[1].repeatEndCount = 3;
        score.masterBars[2].alternateEndingsMask = 0b10;
        score.masterBars[3].jumps = {DirectionJump::DaCapo};
        CHECK(numbers(expandRepeats(score)) == Order{1, 2, 1, 3, 4, 1, 2, 1, 3, 4});
        CHECK(passes(expandRepeats(score)) == Order{1, 1, 2, 2, 2, 1, 1, 2, 2, 2});
    }
    SECTION("a section kept open for a later ending closes after its endings")
    {
        // As above, then a second repeat (bars 5-7, 3x) and "3." on bar 8: the second repeat's last pass reaches bar 8.
        auto score = makeScore(8);
        score.masterBars[0].repeatStart = true;
        score.masterBars[1].alternateEndingsMask = 0b1;
        score.masterBars[1].repeatEndCount = 3;
        score.masterBars[2].alternateEndingsMask = 0b10;
        score.masterBars[4].repeatStart = true;
        score.masterBars[6].repeatEndCount = 3;
        score.masterBars[7].alternateEndingsMask = 0b100;
        CHECK(numbers(expandRepeats(score)) == Order{1, 2, 1, 3, 4, 5, 6, 7, 5, 6, 7, 5, 6, 7, 8});
        CHECK(passes(expandRepeats(score)) == Order{1, 1, 2, 2, 2, 1, 1, 1, 2, 2, 2, 3, 3, 3, 3});
    }
    SECTION("a repeat start begins a new group of endings")
    {
        // "1." (2x) on bar 2, "2." on bar 3; bar 4 starts a repeat with "3." that bar 5 closes (2x): the second group
        // does not lengthen the first repeat to 3 passes (bar 4 itself is never played: no pass 3 in its repeat).
        auto score = makeScore(6);
        score.masterBars[0].repeatStart = true;
        score.masterBars[1].alternateEndingsMask = 0b1;
        score.masterBars[1].repeatEndCount = 2;
        score.masterBars[2].alternateEndingsMask = 0b10;
        score.masterBars[3].repeatStart = true;
        score.masterBars[3].alternateEndingsMask = 0b100;
        score.masterBars[4].repeatEndCount = 2;
        CHECK(numbers(expandRepeats(score)) == Order{1, 2, 1, 3, 5, 5, 6});
        CHECK(passes(expandRepeats(score)) == Order{1, 1, 2, 2, 1, 2, 2});
    }
    SECTION("the bars between an ending and the next one belong to the first")
    {
        // "1." on bar 2, bar 3 without endings closes it (2x), "2." on bar 4: bar 3 is not played on pass 2.
        auto score = makeScore(5);
        score.masterBars[0].repeatStart = true;
        score.masterBars[1].alternateEndingsMask = 0b1;
        score.masterBars[2].repeatEndCount = 2;
        score.masterBars[3].alternateEndingsMask = 0b10;
        CHECK(numbers(expandRepeats(score)) == Order{1, 2, 3, 1, 4, 5});
        CHECK(passes(expandRepeats(score)) == Order{1, 1, 1, 2, 2, 2});
    }
    SECTION("the bars after the last ending are played on every pass")
    {
        // "1." on bar 2, bar 3 without endings closes the repeat (2x), nothing follows: bar 3 is played twice.
        auto score = makeScore(4);
        score.masterBars[0].repeatStart = true;
        score.masterBars[1].alternateEndingsMask = 0b1;
        score.masterBars[2].repeatEndCount = 2;
        CHECK(numbers(expandRepeats(score)) == Order{1, 2, 3, 1, 3, 4});
    }
}

TEST_CASE("Jumps", "[timeline][repeat]")
{
    SECTION("D.S. al Fine")
    {
        auto score = makeScore(4);
        score.masterBars[1].targets = {DirectionTarget::Segno};
        score.masterBars[2].targets = {DirectionTarget::Fine};
        score.masterBars[3].jumps = {DirectionJump::DaSegnoAlFine};
        CHECK(numbers(expandRepeats(score)) == Order{1, 2, 3, 4, 2, 3});
    }
    SECTION("Fine without a jump is ignored")
    {
        auto score = makeScore(3);
        score.masterBars[1].targets = {DirectionTarget::Fine};
        CHECK(numbers(expandRepeats(score)) == Order{1, 2, 3});
    }
    SECTION("plain D.C. and D.S. play to the end")
    {
        auto score = makeScore(4);
        score.masterBars[1].targets = {DirectionTarget::Segno};
        score.masterBars[2].jumps = {DirectionJump::DaSegno};
        score.masterBars[3].jumps = {DirectionJump::DaCapo};
        // 1 2 3 -> D.S. -> 2 3 (taken) 4 -> D.C. -> 1 2 3 4.
        CHECK(numbers(expandRepeats(score)) == Order{1, 2, 3, 2, 3, 4, 1, 2, 3, 4});
    }
    SECTION("D.C. al Coda")
    {
        auto score = makeScore(6);
        score.masterBars[1].jumps = {DirectionJump::DaCoda};
        score.masterBars[3].jumps = {DirectionJump::DaCapoAlCoda};
        score.masterBars[4].targets = {DirectionTarget::Coda};
        CHECK(numbers(expandRepeats(score)) == Order{1, 2, 3, 4, 1, 2, 5, 6});
    }
    SECTION("To Coda is inactive before the al Coda jump")
    {
        auto score = makeScore(3);
        score.masterBars[0].jumps = {DirectionJump::DaCoda};
        score.masterBars[1].targets = {DirectionTarget::Coda};
        CHECK(numbers(expandRepeats(score)) == Order{1, 2, 3});
    }
    SECTION("D.C. al Double Coda")
    {
        auto score = makeScore(6);
        score.masterBars[1].jumps = {DirectionJump::DaDoubleCoda};
        score.masterBars[3].jumps = {DirectionJump::DaCapoAlDoubleCoda};
        score.masterBars[4].targets = {DirectionTarget::DoubleCoda};
        CHECK(numbers(expandRepeats(score)) == Order{1, 2, 3, 4, 1, 2, 5, 6});
    }
    SECTION("To Double Coda is not activated by an al Coda jump and vice versa")
    {
        auto score = makeScore(6);
        score.masterBars[1].jumps = {DirectionJump::DaDoubleCoda};
        score.masterBars[3].jumps = {DirectionJump::DaCapoAlCoda};
        score.masterBars[4].targets = {DirectionTarget::DoubleCoda, DirectionTarget::Coda};
        // To Double Coda stays inactive, so the repeat plays through bar 3 and the end.
        CHECK(numbers(expandRepeats(score)) == Order{1, 2, 3, 4, 1, 2, 3, 4, 5, 6});
    }
    SECTION("D.S.S.")
    {
        auto score = makeScore(4);
        score.masterBars[1].targets = {DirectionTarget::SegnoSegno};
        score.masterBars[3].jumps = {DirectionJump::DaSegnoSegno};
        CHECK(numbers(expandRepeats(score)) == Order{1, 2, 3, 4, 2, 3, 4});
    }
    SECTION("D.S.S. al Coda uses the SegnoSegno sign, not the Segno sign")
    {
        auto score = makeScore(6);
        score.masterBars[0].targets = {DirectionTarget::Segno};
        score.masterBars[1].targets = {DirectionTarget::SegnoSegno};
        score.masterBars[2].jumps = {DirectionJump::DaCoda};
        score.masterBars[3].jumps = {DirectionJump::DaSegnoSegnoAlCoda};
        score.masterBars[4].targets = {DirectionTarget::Coda};
        CHECK(numbers(expandRepeats(score)) == Order{1, 2, 3, 4, 2, 3, 5, 6});
    }
    SECTION("a missing target ignores the jump with a warning")
    {
        auto score = makeScore(3);
        score.masterBars[1].jumps = {DirectionJump::DaSegno};
        const auto result = expandRepeats(score);
        CHECK(numbers(result) == Order{1, 2, 3});
        CHECK(result.warnings.size() == 1);

        auto noCoda = makeScore(4);
        noCoda.masterBars[3].jumps = {DirectionJump::DaCapoAlCoda};
        noCoda.masterBars[1].jumps = {DirectionJump::DaCoda};
        const auto second = expandRepeats(noCoda);
        CHECK(numbers(second) == Order{1, 2, 3, 4, 1, 2, 3, 4});
        CHECK(second.warnings.size() == 1);
    }
    SECTION("several jumps on one bar: an active To Coda wins over a D.S. that has not fired")
    {
        auto score = makeScore(6);
        score.masterBars[0].targets = {DirectionTarget::Segno};
        score.masterBars[1].jumps = {DirectionJump::DaCapoAlCoda};
        score.masterBars[2].jumps = {DirectionJump::DaSegno, DirectionJump::DaCoda};
        score.masterBars[4].targets = {DirectionTarget::Coda};
        // 1 2 -> D.C. al Coda -> 1 2 3 (To Coda is active and wins over the unused D.S.) -> 5 6.
        CHECK(numbers(expandRepeats(score)) == Order{1, 2, 1, 2, 3, 5, 6});
    }
    SECTION("several jumps on one bar: an inactive To Coda is skipped and the first D.S. fires")
    {
        auto score = makeScore(4);
        score.masterBars[0].targets = {DirectionTarget::Segno};
        score.masterBars[1].jumps = {DirectionJump::DaCoda, DirectionJump::DaSegno};
        score.masterBars[3].targets = {DirectionTarget::Coda};
        CHECK(numbers(expandRepeats(score)) == Order{1, 2, 1, 2, 3, 4});
    }
    SECTION("jump in a repeat-end bar is evaluated after the repeat is satisfied")
    {
        auto score = makeScore(3);
        score.masterBars[0].repeatStart = true;
        score.masterBars[1].repeatEndCount = 2;
        score.masterBars[1].jumps = {DirectionJump::DaCapo};
        // Pass 1 repeats back (no jump yet); pass 2 satisfies the repeat and jumps; after the jump
        // the repeat is played again (as Guitar Pro 8 does) and the jump is spent.
        CHECK(numbers(expandRepeats(score)) == Order{1, 2, 1, 2, 1, 2, 1, 2, 3});
    }
    SECTION("a bar that jumps to itself terminates")
    {
        auto score = makeScore(1);
        score.masterBars[0].jumps = {DirectionJump::DaCapo};
        CHECK(numbers(expandRepeats(score)) == Order{1, 1});
    }
}

TEST_CASE("Fixtures expand to the order of Guitar Pro 8's MIDI export (Phase 7a)", "[timeline][repeat]")
{
    const std::pair<const char*, const Order*> cases[] = {
        {"anacrusis", &expectations::kAnacrusisOrder},
        {"anacrusis_68", &expectations::kAnacrusis68Order},
        {"conv_repeat_after_jump", &expectations::kConvRepeatAfterJumpOrder},
        {"conv_ending_after_jump", &expectations::kConvEndingAfterJumpOrder},
        {"conv_nested_repeats", &expectations::kConvNestedRepeatsOrder},
        {"repeat_endings", &expectations::kRepeatEndingsOrder},
    };
    for (const auto& [name, order] : cases)
    {
        CAPTURE(name);
        const auto result = expandFixture(name);
        CHECK(numbers(result) == *order);
        CHECK(result.warnings.empty());
        CHECK_FALSE(result.truncated);
    }
    // The endings after the D.S. carry their passes again.
    CHECK(passes(expandFixture("conv_ending_after_jump")) == Order{1, 1, 1, 2, 2, 2, 2, 1, 1, 2, 2, 2, 2});
    // Eight passes for the endings 1-8 on bars 10-16 although the repeat ends there say 2x.
    CHECK(passes(expandFixture("repeat_endings")) ==
          Order{1, 1, 1, 2, 2, 1, 1, 2, 2, 1, 1, 2, 2, 3, 3, 3, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 7, 8, 8});
}

TEST_CASE("After a D.C./D.S. jump the repeats and endings are played again", "[timeline][repeat]")
{
    SECTION("a repeat before the D.C.")
    {
        auto score = makeScore(3);
        score.masterBars[0].repeatStart = true;
        score.masterBars[1].repeatEndCount = 3;
        score.masterBars[2].jumps = {DirectionJump::DaCapo};
        CHECK(numbers(expandRepeats(score)) == Order{1, 2, 1, 2, 1, 2, 3, 1, 2, 1, 2, 1, 2, 3});
    }
    SECTION("alternate_endings.gp with a D.C. on the last bar plays all the endings again")
    {
        const auto loaded = loadFixture("alternate_endings");
        REQUIRE(loaded.ok());
        auto score = *loaded.score;
        score.masterBars[5].jumps = {DirectionJump::DaCapo};
        const auto result = expandRepeats(score);
        Order expected = expectations::kAlternateEndingsOrder;
        expected.insert(expected.end(), expectations::kAlternateEndingsOrder.begin(),
                        expectations::kAlternateEndingsOrder.end());
        CHECK(numbers(result) == expected);
        CHECK(result.warnings.empty());
    }
    SECTION("a spent jump does not fire again")
    {
        auto score = makeScore(3);
        score.masterBars[0].repeatStart = true;
        score.masterBars[1].repeatEndCount = 2;
        score.masterBars[1].alternateEndingsMask = 0b1;
        score.masterBars[2].alternateEndingsMask = 0b10;
        score.masterBars[2].jumps = {DirectionJump::DaCapo};
        // 1 2 (repeat) 1 [2 skipped] 3 (D.C.) 1 2 (repeat) 1 [2 skipped] 3 (D.C. spent).
        CHECK(numbers(expandRepeats(score)) == Order{1, 2, 1, 3, 1, 2, 1, 3});
    }
    SECTION("a D.C. does not play a pickup again")
    {
        auto score = makeScore(3);
        score.masterBars[0].anacrusis = true;
        score.masterBars[0].pickupDuration = Rational(1, 4);
        score.masterBars[2].jumps = {DirectionJump::DaCapo};
        CHECK(numbers(expandRepeats(score)) == Order{1, 2, 3, 2, 3});
    }
}

TEST_CASE("Hostile repeat structures terminate quickly", "[timeline][repeat][robustness]")
{
    SECTION("a huge repeat count is cut off at 16 times the bar count")
    {
        auto score = makeScore(3);
        score.masterBars[2].repeatEndCount = INT_MAX;
        const auto result = expandRepeats(score);
        CHECK(result.bars.size() == 3 * kMaxExpansionFactor);
        CHECK(result.truncated);
        CHECK_FALSE(result.warnings.empty());
    }
    SECTION("a negative or absurd repeat count")
    {
        auto score = makeScore(2);
        score.masterBars[0].repeatEndCount = INT_MIN;
        score.masterBars[1].repeatEndCount = -5;
        CHECK(numbers(expandRepeats(score)) == Order{1, 2});
    }
    SECTION("the step limit bounds skipped bars as well")
    {
        // Every pass skips almost 60000 bars; without a step limit this would need billions of steps.
        auto score = makeScore(60000);
        score.masterBars[0].repeatStart = true;
        for (std::size_t i = 1; i + 1 < score.masterBars.size(); ++i)
            score.masterBars[i].alternateEndingsMask = 1;
        score.masterBars.back().repeatEndCount = INT_MAX;

        const auto start = std::chrono::steady_clock::now();
        const auto result = expandRepeats(score);
        const auto elapsed = std::chrono::steady_clock::now() - start;
        CHECK(result.truncated);
        CHECK(elapsed < std::chrono::seconds(5));
    }
    SECTION("every kind of jump on every bar terminates")
    {
        auto score = makeScore(20);
        for (std::size_t i = 0; i < score.masterBars.size(); ++i)
        {
            auto& bar = score.masterBars[i];
            bar.targets = {DirectionTarget::Coda, DirectionTarget::DoubleCoda, DirectionTarget::Segno,
                           DirectionTarget::SegnoSegno, DirectionTarget::Fine};
            bar.repeatStart = i % 3 == 0;
            bar.repeatEndCount = static_cast<int>(i % 5);
            bar.alternateEndingsMask = i % 4 == 0 ? 0u : static_cast<std::uint32_t>(1u << (i % 7));
            for (int jump = 0; jump <= static_cast<int>(DirectionJump::DaDoubleCoda); ++jump)
                bar.jumps.push_back(static_cast<DirectionJump>(jump));
        }
        const auto result = expandRepeats(score);
        CHECK(result.bars.size() <= score.masterBars.size() * kMaxExpansionFactor);
    }
}

TEST_CASE("Repeat starts that no end closes and stray repeat ends", "[timeline][repeat]")
{
    SECTION("an unclosed start does not swallow the pass of a later section with endings")
    {
        // Start on bar 1 that nothing closes; a section on bars 3-5: "1." with the end on bar 4, "2." on bar 5.
        auto score = makeScore(6);
        score.masterBars[0].repeatStart = true;
        score.masterBars[2].repeatStart = true;
        score.masterBars[3].repeatEndCount = 2;
        score.masterBars[3].alternateEndingsMask = 0b1;
        score.masterBars[4].alternateEndingsMask = 0b10;
        CHECK(numbers(expandRepeats(score)) == Order{1, 2, 3, 4, 3, 5, 6});
        CHECK(passes(expandRepeats(score)) == Order{1, 1, 1, 1, 2, 2, 2});
    }
    SECTION("a stray end goes back to the last start reached, as before")
    {
        auto score = makeScore(5);
        score.masterBars[1].repeatStart = true; // never closed by a matching end ...
        score.masterBars[3].repeatEndCount = 0;
        score.masterBars[4].repeatEndCount = 2; // ... this end closes it (brackets)
        CHECK(numbers(expandRepeats(score)) == Order{1, 2, 3, 4, 5, 2, 3, 4, 5});
    }
    SECTION("after a jump a stray end goes back to the nearest start at or before the target")
    {
        // A section on bars 2-4 whose end is reached after a D.S. to bar 3 (inside it): back to bar 2, not to bar 1.
        auto score = makeScore(6);
        score.masterBars[1].repeatStart = true;
        score.masterBars[2].targets = {DirectionTarget::Segno};
        score.masterBars[3].repeatEndCount = 2;
        score.masterBars[5].jumps = {DirectionJump::DaSegno};
        CHECK(numbers(expandRepeats(score)) == Order{1, 2, 3, 4, 2, 3, 4, 5, 6, 3, 4, 2, 3, 4, 5, 6});
    }
}
