// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/notation/ChordLayout.h"

#include <catch2/catch_test_macros.hpp>

#include <vector>

using namespace tss::core;

namespace
{

using Side = NoteheadSide;
constexpr Side N = Side::Normal;
constexpr Side F = Side::Flipped;

StemDirection stemOf(std::vector<int> positions)
{
    return stemDirectionFor(positions);
}

std::vector<Side> sides(std::vector<int> positions, StemDirection direction)
{
    return noteheadSides(positions, direction);
}

} // namespace

TEST_CASE("the stem points away from the note that is farthest from the middle line", "[staff][chord]")
{
    CHECK(stemOf({0}) == StemDirection::Up);
    CHECK(stemOf({3}) == StemDirection::Up);
    CHECK(stemOf({5}) == StemDirection::Down);
    CHECK(stemOf({8}) == StemDirection::Down);
    CHECK(stemOf({-5}) == StemDirection::Up);
    CHECK(stemOf({14}) == StemDirection::Down);
    CHECK(stemOf({1, 8}) == StemDirection::Down); // 4 above the middle line against 3 below
    CHECK(stemOf({0, 7}) == StemDirection::Up);   // 4 below against 3 above
    CHECK(stemOf({2, 3, 4, 5, 6}) == StemDirection::Down); // evenly spread around the middle: a tie
    CHECK(stemOf({-2, 3, 12}) == StemDirection::Down);     // 6 below, 8 above
}

TEST_CASE("equal distances and the middle line itself give a down stem", "[staff][chord]")
{
    CHECK(stemOf({4}) == StemDirection::Down);
    CHECK(stemOf({0, 8}) == StemDirection::Down);
    CHECK(stemOf({2, 6}) == StemDirection::Down);
    CHECK(stemOf({4, 4}) == StemDirection::Down);
    CHECK(stemOf({}) == StemDirection::Down);
}

TEST_CASE("a beamed group takes one direction from all its notes", "[staff][chord]")
{
    // Notes alone: up, up, down; the group as a whole follows the farthest note.
    CHECK(stemOf({1}) == StemDirection::Up);
    CHECK(stemOf({2}) == StemDirection::Up);
    CHECK(stemOf({9}) == StemDirection::Down);
    CHECK(stemOf({1, 2, 9}) == StemDirection::Down);
    CHECK(stemOf({0, 2, 7}) == StemDirection::Up);
}

TEST_CASE("seconds put one notehead on the other side of the stem", "[staff][chord]")
{
    CHECK(sides({0, 1}, StemDirection::Up) == std::vector<Side>{N, F});   // the upper one goes right of an up stem
    CHECK(sides({0, 1}, StemDirection::Down) == std::vector<Side>{F, N}); // the lower one goes left of a down stem
    CHECK(sides({0, 2}, StemDirection::Up) == std::vector<Side>{N, N});   // a third: no overlap
    CHECK(sides({4}, StemDirection::Up) == std::vector<Side>{N});
    CHECK(sides({}, StemDirection::Up).empty());
    CHECK(sides({3, 3}, StemDirection::Up) == std::vector<Side>{N, F}); // a unison would overlap exactly
}

TEST_CASE("clusters of three and four neighbours alternate sides", "[staff][chord]")
{
    CHECK(sides({0, 1, 2}, StemDirection::Up) == std::vector<Side>{N, F, N});
    CHECK(sides({0, 1, 2}, StemDirection::Down) == std::vector<Side>{N, F, N});
    CHECK(sides({0, 1, 2, 3}, StemDirection::Up) == std::vector<Side>{N, F, N, F});
    CHECK(sides({0, 1, 2, 3}, StemDirection::Down) == std::vector<Side>{F, N, F, N});
    CHECK(sides({0, 1, 2, 3, 4}, StemDirection::Up) == std::vector<Side>{N, F, N, F, N});
    // Two separate seconds in one chord.
    CHECK(sides({0, 1, 3, 4}, StemDirection::Up) == std::vector<Side>{N, F, N, F});
    CHECK(sides({0, 1, 3, 4}, StemDirection::Down) == std::vector<Side>{F, N, F, N});
    // A second followed by a third: the note after the displaced one is free again.
    CHECK(sides({0, 1, 3}, StemDirection::Up) == std::vector<Side>{N, F, N});
}

TEST_CASE("notehead sides follow the notes, not their order in the chord", "[staff][chord]")
{
    CHECK(sides({2, 0, 1}, StemDirection::Up) == std::vector<Side>{N, N, F});
    CHECK(sides({3, 1, 0, 2}, StemDirection::Up) == std::vector<Side>{F, F, N, N});
    CHECK(sides({3, 1, 0, 2}, StemDirection::Down) == std::vector<Side>{N, N, F, F});
}

TEST_CASE("the standard stem is 3.5 spaces and reaches at least the middle line", "[staff][chord]")
{
    CHECK(standardStemEndPosition(2, 2, StemDirection::Up) == 9);
    CHECK(standardStemEndPosition(0, 4, StemDirection::Up) == 11);
    CHECK(standardStemEndPosition(-10, -10, StemDirection::Up) == 4);
    CHECK(standardStemEndPosition(6, 6, StemDirection::Down) == -1);
    CHECK(standardStemEndPosition(6, 12, StemDirection::Down) == -1);
    CHECK(standardStemEndPosition(14, 14, StemDirection::Down) == 4);
}

TEST_CASE("noteheads by note value, dead notes and harmonics", "[staff][chord]")
{
    CHECK(noteheadKindOf(Rational(1, 1)) == NoteheadKind::Whole);
    CHECK(noteheadKindOf(Rational(2, 1)) == NoteheadKind::Whole);
    CHECK(noteheadKindOf(Rational(1, 2)) == NoteheadKind::Half);
    CHECK(noteheadKindOf(Rational(1, 4)) == NoteheadKind::Black);
    CHECK(noteheadKindOf(Rational(1, 8)) == NoteheadKind::Black);
    CHECK(noteheadKindOf(Rational(1, 256)) == NoteheadKind::Black);

    NoteEffects fx;
    CHECK(noteheadStyleOf(fx) == NoteheadStyle::Normal);
    fx.deadNote = true;
    CHECK(noteheadStyleOf(fx) == NoteheadStyle::Dead);
    fx.deadNote = false;
    fx.harmonic = HarmonicType::Natural;
    CHECK(noteheadStyleOf(fx) == NoteheadStyle::Diamond);
    fx.harmonic = HarmonicType::Artificial;
    CHECK(noteheadStyleOf(fx) == NoteheadStyle::Normal);

    CHECK(noteheadMetrics(NoteheadKind::Black, NoteheadStyle::Normal).codepoint == smufl::kNoteheadBlack);
    CHECK(noteheadMetrics(NoteheadKind::Half, NoteheadStyle::Normal).codepoint == smufl::kNoteheadHalf);
    CHECK(noteheadMetrics(NoteheadKind::Whole, NoteheadStyle::Normal).codepoint == smufl::kNoteheadWhole);
    CHECK(noteheadMetrics(NoteheadKind::Black, NoteheadStyle::Dead).codepoint == smufl::kNoteheadXBlack);
    CHECK(noteheadMetrics(NoteheadKind::Half, NoteheadStyle::Diamond).codepoint == smufl::kNoteheadDiamondHalf);
    // A whole note has no stem anchor; the others have one on the right (up) and one on the left (down).
    CHECK(noteheadMetrics(NoteheadKind::Whole, NoteheadStyle::Normal).stemUpX == 0.0f);
    CHECK(noteheadMetrics(NoteheadKind::Black, NoteheadStyle::Normal).stemUpX > 1.0f);
    CHECK(noteheadMetrics(NoteheadKind::Black, NoteheadStyle::Normal).stemDownX == 0.0f);
}

TEST_CASE("voices 1 and 3 have stems up, 2 and 4 down", "[staff][voice]")
{
    CHECK(voiceStemDirection(0) == StemDirection::Up);
    CHECK(voiceStemDirection(1) == StemDirection::Down);
    CHECK(voiceStemDirection(2) == StemDirection::Up);
    CHECK(voiceStemDirection(3) == StemDirection::Down);
    CHECK(voiceStemDirection(15) == StemDirection::Down);
    CHECK(voiceStemDirection(-1) == StemDirection::Down); // total for any int
}

TEST_CASE("a bar is multi-voice when more than one voice has beats", "[staff][voice]")
{
    Bar bar;
    CHECK(activeVoiceCount(bar) == 0);
    CHECK_FALSE(isMultiVoice(bar));
    bar.voices.resize(3);
    CHECK(activeVoiceCount(bar) == 0);
    bar.voices[0].beats.push_back(Beat{});
    CHECK(activeVoiceCount(bar) == 1);
    CHECK_FALSE(isMultiVoice(bar));
    bar.voices[2].beats.push_back(Beat{}); // an empty slot in the middle does not count
    CHECK(activeVoiceCount(bar) == 2);
    CHECK(isMultiVoice(bar));
}

TEST_CASE("rests move aside only when there is more than one voice", "[staff][voice]")
{
    // Single voice: the whole rest hangs from the fourth line, the others are on or around the middle line.
    CHECK(restBaselinePosition(0, StemDirection::Up, false) == 6);
    CHECK(restBaselinePosition(1, StemDirection::Up, false) == 4);
    CHECK(restBaselinePosition(2, StemDirection::Down, false) == 4);
    CHECK(restBaselinePosition(7, StemDirection::Down, false) == 4);
    // Several voices: the upper voice's rests go up, the lower voice's go down.
    CHECK(restBaselinePosition(2, StemDirection::Up, true) == 8);
    CHECK(restBaselinePosition(2, StemDirection::Down, true) == 0);
    CHECK(restBaselinePosition(4, StemDirection::Up, true) == 8);
    CHECK(restBaselinePosition(0, StemDirection::Up, true) == 8);
    CHECK(restBaselinePosition(0, StemDirection::Down, true) == 4);
    CHECK(restBaselinePosition(1, StemDirection::Up, true) == 6);
    CHECK(restBaselinePosition(1, StemDirection::Down, true) == 2);
    CHECK(restBaselinePosition(99, StemDirection::Down, false) == 4); // clamped to the shortest rest
    CHECK(restBaselinePosition(-5, StemDirection::Down, false) == 6);  // clamped to the whole rest
}

TEST_CASE("voices that do not touch need no adjustment", "[staff][voice]")
{
    const std::vector<int> upper{8, 10};
    const std::vector<int> lower{2, 4};
    CHECK(voiceOverlap(upper, NoteheadKind::Black, lower, NoteheadKind::Black) == VoiceOverlap::None);
    CHECK(voiceOverlap({}, NoteheadKind::Black, lower, NoteheadKind::Black) == VoiceOverlap::None);
    CHECK(voiceOverlap(upper, NoteheadKind::Black, {}, NoteheadKind::Black) == VoiceOverlap::None);
    // Two steps apart: the heads do not touch.
    CHECK(voiceOverlap(std::vector<int>{6}, NoteheadKind::Black, std::vector<int>{4}, NoteheadKind::Black) ==
          VoiceOverlap::None);
}

TEST_CASE("voices a second apart are offset", "[staff][voice]")
{
    CHECK(voiceOverlap(std::vector<int>{5}, NoteheadKind::Black, std::vector<int>{4}, NoteheadKind::Black) ==
          VoiceOverlap::OffsetLowerVoice);
    // Same notes, the other way around (crossed by one step).
    CHECK(voiceOverlap(std::vector<int>{4}, NoteheadKind::Black, std::vector<int>{5}, NoteheadKind::Black) ==
          VoiceOverlap::OffsetLowerVoice);
}

TEST_CASE("a unison of the same notehead shape is shared, anything else is offset", "[staff][voice]")
{
    CHECK(voiceOverlap(std::vector<int>{4}, NoteheadKind::Black, std::vector<int>{4}, NoteheadKind::Black) ==
          VoiceOverlap::SharedNotehead);
    CHECK(voiceOverlap(std::vector<int>{4}, NoteheadKind::Half, std::vector<int>{4}, NoteheadKind::Black) ==
          VoiceOverlap::OffsetLowerVoice); // a half and a quarter note differ in the notehead
    // A unison inside bigger chords is still shared when nothing else is close.
    CHECK(voiceOverlap(std::vector<int>{4, 8}, NoteheadKind::Black, std::vector<int>{4, 0}, NoteheadKind::Black) ==
          VoiceOverlap::SharedNotehead);
    // ...but not when a second is also present.
    CHECK(voiceOverlap(std::vector<int>{4, 5}, NoteheadKind::Black, std::vector<int>{4}, NoteheadKind::Black) ==
          VoiceOverlap::OffsetLowerVoice);
    CHECK(voiceOverlap(std::vector<int>{4}, NoteheadKind::Black, std::vector<int>{4, 3}, NoteheadKind::Black) ==
          VoiceOverlap::OffsetLowerVoice);
}

TEST_CASE("crossed voices are offset even when no notes are close", "[staff][voice]")
{
    CHECK(voiceOverlap(std::vector<int>{2}, NoteheadKind::Black, std::vector<int>{8}, NoteheadKind::Black) ==
          VoiceOverlap::OffsetLowerVoice);
}
