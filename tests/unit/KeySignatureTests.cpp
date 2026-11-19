// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/notation/KeySignatures.h"
#include "core/notation/StaffPosition.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <vector>

using namespace tss::core;

namespace
{

struct Sign
{
    int step;
    int octave;
};

// The pitches the seven signs of a key sit on, in drawing order, per clef.
struct ClefCase
{
    Clef clef;
    std::array<Sign, 7> sharps;
    std::array<Sign, 7> flats;
};

const std::vector<ClefCase>& clefCases()
{
    // Steps: C 0, D 1, E 2, F 3, G 4, A 5, B 6. Sharps are F C G D A E B, flats are B E A D G C F.
    static const std::vector<ClefCase> cases = {
        {Clef::G2,
         {{{3, 5}, {0, 5}, {4, 5}, {1, 5}, {5, 4}, {2, 5}, {6, 4}}},
         {{{6, 4}, {2, 5}, {5, 4}, {1, 5}, {4, 4}, {0, 5}, {3, 4}}}},
        {Clef::F4,
         {{{3, 3}, {0, 3}, {4, 3}, {1, 3}, {5, 2}, {2, 3}, {6, 2}}},
         {{{6, 2}, {2, 3}, {5, 2}, {1, 3}, {4, 2}, {0, 3}, {3, 2}}}},
        {Clef::C3,
         {{{3, 4}, {0, 4}, {4, 4}, {1, 4}, {5, 3}, {2, 4}, {6, 3}}},
         {{{6, 3}, {2, 4}, {5, 3}, {1, 4}, {4, 3}, {0, 4}, {3, 3}}}},
        {Clef::C4,
         {{{3, 3}, {0, 4}, {4, 3}, {1, 4}, {5, 3}, {2, 4}, {6, 3}}},
         {{{6, 3}, {2, 4}, {5, 3}, {1, 4}, {4, 3}, {0, 4}, {3, 3}}}},
    };
    return cases;
}

} // namespace

TEST_CASE("key signatures sit on the standard lines and spaces of every clef", "[staff][key]")
{
    for (const auto& c : clefCases())
    {
        for (int count = 1; count <= 7; ++count)
        {
            const auto sharps = keySignatureAccidentals(count, c.clef);
            const auto flats = keySignatureAccidentals(-count, c.clef);
            REQUIRE(sharps.size() == static_cast<std::size_t>(count));
            REQUIRE(flats.size() == static_cast<std::size_t>(count));
            for (int i = 0; i < count; ++i)
            {
                const auto idx = static_cast<std::size_t>(i);
                INFO("clef " << static_cast<int>(c.clef) << " sign " << i);
                CHECK(sharps[idx].kind == AccidentalKind::Sharp);
                CHECK(sharps[idx].step == c.sharps[idx].step);
                CHECK(sharps[idx].position == staffPosition(SpelledPitch{c.sharps[idx].step, 0, c.sharps[idx].octave}, c.clef));
                CHECK(flats[idx].kind == AccidentalKind::Flat);
                CHECK(flats[idx].step == c.flats[idx].step);
                CHECK(flats[idx].position == staffPosition(SpelledPitch{c.flats[idx].step, 0, c.flats[idx].octave}, c.clef));
            }
        }
    }
}

TEST_CASE("the signs of a key signature stay on or next to the staff", "[staff][key]")
{
    for (const auto& c : clefCases())
    {
        for (const int count : {7, -7})
        {
            for (const auto& a : keySignatureAccidentals(count, c.clef))
            {
                // Only the bass clef's seventh flat (F) is below the staff, in the space under the bottom line... and
                // the signs of the other clefs stay within the staff or the first space above it.
                CHECK(a.position >= -1);
                CHECK(a.position <= 9);
            }
        }
    }
}

TEST_CASE("the treble clef key signatures, spelled out", "[staff][key]")
{
    const auto d = keySignatureAccidentals(2, Clef::G2);
    REQUIRE(d.size() == 2);
    CHECK(d[0].position == 8); // F# on the top line
    CHECK(d[1].position == 5); // C# in the third space
    const auto e = keySignatureAccidentals(-3, Clef::G2);
    REQUIRE(e.size() == 3);
    CHECK(e[0].position == 4); // Bb on the middle line
    CHECK(e[1].position == 7); // Eb in the fourth space
    CHECK(e[2].position == 3); // Ab in the second space
    CHECK(keySignatureAccidentals(0, Clef::G2).empty());
    CHECK(keySignatureAccidentals(99, Clef::G2).size() == 7); // clamped
    CHECK(keySignatureAccidentals(-99, Clef::F4).size() == 7);
    CHECK(keySignatureAccidentals(3, Clef::Neutral) == keySignatureAccidentals(3, Clef::G2));
}

TEST_CASE("a key change cancels the signs that the new key lacks", "[staff][key]")
{
    const auto steps = [](const std::vector<KeyAccidental>& v)
    {
        std::vector<int> out;
        for (const auto& a : v)
        {
            CHECK(a.kind == AccidentalKind::Natural);
            out.push_back(a.step);
        }
        return out;
    };

    // As in Guitar Pro 8, only a change to a key without accidentals draws naturals: all signs of the old key, where they were.
    const auto old = keySignatureAccidentals(3, Clef::G2);
    const auto cancel = keyCancellationNaturals(3, 0, Clef::G2);
    REQUIRE(cancel.size() == 3);
    for (std::size_t i = 0; i < 3; ++i)
        CHECK(cancel[i].position == old[i].position);
    CHECK(steps(cancel) == std::vector<int>{3, 0, 4});
    CHECK(steps(keyCancellationNaturals(-7, 0, Clef::F4)).size() == 7);
    // Every other change shows only the new signature.
    CHECK(keyCancellationNaturals(3, 1, Clef::G2).empty());   // fewer of the same kind
    CHECK(keyCancellationNaturals(3, -2, Clef::G2).empty());  // sharps -> flats
    CHECK(keyCancellationNaturals(-2, 3, Clef::G2).empty());  // flats -> sharps
    CHECK(keyCancellationNaturals(-3, -1, Clef::G2).empty());
    CHECK(keyCancellationNaturals(7, 6, Clef::F4).empty());

    CHECK(keyCancellationNaturals(0, 3, Clef::G2).empty());  // from C: nothing
    CHECK(keyCancellationNaturals(0, 0, Clef::G2).empty());
    CHECK(keyCancellationNaturals(2, 3, Clef::G2).empty());  // more of the same kind: the new signature covers it
    CHECK(keyCancellationNaturals(2, 2, Clef::G2).empty());
    CHECK(keyCancellationNaturals(-2, -5, Clef::G2).empty());
    CHECK(keyCancellationNaturals(99, 0, Clef::G2).size() == 7); // clamped
}

TEST_CASE("transposing a key picks the key with fewer accidentals", "[staff][key]")
{
    CHECK(transposeKeyCount(0, 0) == 0);
    CHECK(transposeKeyCount(0, 2) == 2);    // C -> D major
    CHECK(transposeKeyCount(0, -2) == -2);  // C -> Bb major
    CHECK(transposeKeyCount(0, 7) == 1);    // C -> G
    CHECK(transposeKeyCount(0, 5) == -1);   // C -> F
    CHECK(transposeKeyCount(0, 1) == -5);   // C -> Db rather than C# (7 sharps)
    CHECK(transposeKeyCount(7, 2) == -3);   // C# -> D#, which is Eb major
    CHECK(transposeKeyCount(2, 1) == -3);   // D -> Eb
    CHECK(transposeKeyCount(-1, 2) == 1);   // F -> G
    CHECK(transposeKeyCount(3, -3) == 6);   // A -> F# major (6 sharps; Gb major is the same key)
    CHECK(transposeKeyCount(0, 12) == 0);
    CHECK(transposeKeyCount(0, -12) == 0);
    CHECK(transposeKeyCount(0, 14) == 2);
    CHECK(transposeKeyCount(0, -14) == -2);
    // An exact multiple of an octave keeps the key, even an extreme one.
    CHECK(transposeKeyCount(7, 12) == 7);
    CHECK(transposeKeyCount(-7, 0) == -7);
    CHECK(transposeKeyCount(-7, -24) == -7);
    CHECK(transposeKeyCount(99, 0) == 7);
    // 6 sharps and 6 flats are the same key: the file's preference decides, sharps by default.
    CHECK(transposeKeyCount(0, 6) == 6);
    CHECK(transposeKeyCount(0, 6, KeySpelling::Sharps) == 6);
    CHECK(transposeKeyCount(0, 6, KeySpelling::Flats) == -6);
    CHECK(transposeKeyCount(0, -6, KeySpelling::Flats) == -6);
    // The result is always in -7..7.
    for (int count = -7; count <= 7; ++count)
    {
        for (int semitones = -30; semitones <= 30; ++semitones)
        {
            const int result = transposeKeyCount(count, semitones);
            REQUIRE(result >= -7);
            REQUIRE(result <= 7);
        }
    }
}

TEST_CASE("the written key of a track", "[staff][key]")
{
    Track guitar;
    guitar.transposeOctave = -1;
    KeySignature concert{2, true, KeySpelling::Flats};
    const KeySignature same = writtenKey(concert, guitar);
    CHECK(same.accidentalCount == 2); // a pure octave transposition does not change the key
    CHECK(same.minor);
    CHECK(same.transposeAs == KeySpelling::Flats);

    Track clarinet; // written a whole tone above the sound
    clarinet.transposeChromatic = -2;
    CHECK(writtenKey(KeySignature{0}, clarinet).accidentalCount == 2);
    CHECK(writtenKey(KeySignature{-2}, clarinet).accidentalCount == 0); // Bb major sounds, C major is written

    Track horn; // sounds a fifth below the written note
    horn.transposeChromatic = -7;
    horn.transposeOctave = -1;
    CHECK(horn.writtenOffsetSemitones() == 19);
    CHECK(writtenKey(KeySignature{0}, horn).accidentalCount == 1); // +19 semitones = +7: G major
    CHECK(writtenKey(KeySignature{0, false, KeySpelling::Flats}, Track{}).accidentalCount == 0);

    Track tritone;
    tritone.transposeChromatic = -6;
    CHECK(writtenKey(KeySignature{0, false, KeySpelling::Flats}, tritone).accidentalCount == -6);
    CHECK(writtenKey(KeySignature{0, false, KeySpelling::Sharps}, tritone).accidentalCount == 6);
}
