// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// Phase 6c: the drum kit of a track (articulations: staff line, noteheads, technique) and the stem direction of the file.
// The expectations are properties of the fixtures (the producer edits them in Guitar Pro 8), not indices.

#include "TestSupport.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <sstream>
#include <string>
#include <vector>

using namespace tss::test;

namespace
{

bool anyWarningContains(const LoadResult& result, const std::string& text)
{
    return std::any_of(result.warnings.begin(), result.warnings.end(),
                       [&](const std::string& w) { return w.find(text) != std::string::npos; });
}

/** The first articulation of the kit that sounds `midi` and has the given noteheads[0]. */
const DrumArticulation* findArticulation(const Track& track, int midi, DrumNotehead black)
{
    for (const DrumArticulation& a : track.drumKit)
        if (a.outputMidi == midi && a.noteheads[0] == black)
            return &a;
    return nullptr;
}

const Track* drumTrackOf(const ScoreModel& score)
{
    for (const Track& track : score.tracks)
        if (track.instrument == InstrumentKind::Drums)
            return &track;
    return nullptr;
}

std::string kitTrack(const std::string& articulations)
{
    return "<Track id=\"0\"><Name>D</Name><InstrumentSet><Type>drumKit</Type><Elements><Element><Type>snare</Type>"
           "<Articulations>" +
           articulations + "</Articulations></Element></Elements></InstrumentSet><Staves><Staff><Properties/></Staff></Staves></Track>";
}

} // namespace

namespace
{

/** What the file says about one articulation of a drum kit (the text of its elements). */
struct RawArticulation
{
    std::string staffLine;
    std::vector<std::string> noteheads;
    std::string placement;
    std::string symbol;
    std::string output;
};

std::string tagText(const std::string& block, const std::string& tag)
{
    const std::string open = "<" + tag + ">";
    const auto begin = block.find(open);
    if (begin == std::string::npos)
        return {};
    const auto end = block.find("</" + tag + ">", begin);
    if (end == std::string::npos)
        return {};
    return block.substr(begin + open.size(), end - begin - open.size());
}

/** The articulations of the InstrumentSet of type drumKit in the XML of a fixture, in order. */
std::vector<RawArticulation> rawKitOf(const std::string& xml)
{
    std::vector<RawArticulation> out;
    std::size_t at = 0;
    while ((at = xml.find("<InstrumentSet>", at)) != std::string::npos)
    {
        const auto end = xml.find("</InstrumentSet>", at);
        if (end == std::string::npos)
            break;
        const std::string set = xml.substr(at, end - at);
        at = end;
        if (tagText(set, "Type") != "drumKit")
            continue;
        std::size_t pos = 0;
        while ((pos = set.find("<Articulation>", pos)) != std::string::npos)
        {
            const auto stop = set.find("</Articulation>", pos);
            if (stop == std::string::npos)
                break;
            const std::string block = set.substr(pos, stop - pos);
            pos = stop;
            RawArticulation a;
            a.staffLine = tagText(block, "StaffLine");
            std::istringstream words(tagText(block, "Noteheads"));
            for (std::string word; words >> word;)
                a.noteheads.push_back(word);
            a.placement = tagText(block, "TechniquePlacement");
            a.symbol = tagText(block, "TechniqueSymbol");
            a.output = tagText(block, "OutputMidiNumber");
            out.push_back(std::move(a));
        }
        break; // (the first drum kit of the file)
    }
    return out;
}

DrumNotehead headNamed(const std::string& name)
{
    static const std::pair<const char*, DrumNotehead> kNames[] = {
        {"noteheadBlack", DrumNotehead::Black},
        {"noteheadHalf", DrumNotehead::Half},
        {"noteheadWhole", DrumNotehead::Whole},
        {"noteheadXBlack", DrumNotehead::XBlack},
        {"noteheadXHalf", DrumNotehead::XHalf},
        {"noteheadXWhole", DrumNotehead::XWhole},
        {"noteheadCircleX", DrumNotehead::CircleX},
        {"noteheadCircleXHalf", DrumNotehead::CircleXHalf},
        {"noteheadCircleXWhole", DrumNotehead::CircleXWhole},
        {"noteheadCircleSlash", DrumNotehead::CircleSlash},
        {"noteheadHeavyX", DrumNotehead::HeavyX},
        {"noteheadHeavyXHat", DrumNotehead::HeavyXHat},
        {"noteheadDiamondWhite", DrumNotehead::DiamondWhite},
        {"noteheadTriangleUpBlack", DrumNotehead::TriangleUpBlack},
        {"noteheadTriangleUpHalf", DrumNotehead::TriangleUpHalf},
        {"noteheadTriangleUpWhole", DrumNotehead::TriangleUpWhole},
        {"noteheadSlashedBlack2", DrumNotehead::SlashedBlack2},
        {"noteheadNull", DrumNotehead::Null},
    };
    for (const auto& [text, value] : kNames)
        if (name == text)
            return value;
    return DrumNotehead::Unset; // (a name this test does not know: the test then fails on the comparison)
}

} // namespace

TEST_CASE("fixtures with a drum kit: the kit is parsed into articulations and equals what the file says", "[gpif][fixture][drums]")
{
    for (const std::string name : {"drums", "band", "multitrack"})
    {
        const auto result = loadFixture(name);
        REQUIRE(result.ok());
        const Track* drums = drumTrackOf(*result.score);
        REQUIRE(drums != nullptr);
        INFO(name);
        // The kit runs parallel to the list of the output numbers: Note::articulation indexes both.
        REQUIRE(drums->drumKit.size() == drums->articulationMidi.size());
        REQUIRE_FALSE(drums->drumKit.empty());
        for (std::size_t i = 0; i < drums->drumKit.size(); ++i)
        {
            const DrumArticulation& a = drums->drumKit[i];
            CHECK(a.outputMidi == drums->articulationMidi[i]);
            CHECK(a.staffLine >= -64);
            CHECK(a.staffLine <= 64);
            CHECK_FALSE(a.elementType.empty());
            for (const DrumNotehead head : a.noteheads)
                CHECK(head != DrumNotehead::Unset);
        }

        // What the file says, articulation by articulation (the staff line, the three heads, the placement, the symbol).
        const auto raw = rawKitOf(fixtureXml(name));
        REQUIRE(raw.size() == drums->drumKit.size());
        for (std::size_t i = 0; i < raw.size(); ++i)
        {
            CAPTURE(i);
            const DrumArticulation& a = drums->drumKit[i];
            CHECK(a.staffLine == std::stoi(raw[i].staffLine));
            REQUIRE(raw[i].noteheads.size() == 3);
            for (std::size_t k = 0; k < 3; ++k)
                CHECK(a.noteheads[k] == headNamed(raw[i].noteheads[k]));
            CHECK((a.placement == DrumTechniquePlacement::Above) == (raw[i].placement == "above"));
            CHECK((a.placement == DrumTechniquePlacement::Below) == (raw[i].placement == "below"));
            CHECK((a.placement == DrumTechniquePlacement::Inside) == (raw[i].placement == "inside"));
            CHECK((a.technique == DrumTechniqueSymbol::None) == raw[i].symbol.empty());
            CHECK(a.outputMidi == std::stoi(raw[i].output));
        }
    }
}

TEST_CASE("drums.gp: a minimal sanity check of the kit", "[gpif][fixture][drums]")
{
    const auto result = loadFixture("drums");
    REQUIRE(result.ok());
    const Track* drums = drumTrackOf(*result.score);
    REQUIRE(drums != nullptr);
    // The snare of Guitar Pro's own kit is on the third space with the plain heads.
    const DrumArticulation* snare = findArticulation(*drums, 38, DrumNotehead::Black);
    REQUIRE(snare != nullptr);
    CHECK(snare->staffLine == 3);
    CHECK(snare->noteheads == std::array<DrumNotehead, 3>{DrumNotehead::Black, DrumNotehead::Half, DrumNotehead::Whole});
    // A technique symbol goes with a placement.
    for (const DrumArticulation& a : drums->drumKit)
    {
        if (a.technique == DrumTechniqueSymbol::EdgeOfCymbal)
            CHECK(a.placement == DrumTechniquePlacement::Above);
        if (a.technique == DrumTechniqueSymbol::Parenthesis)
            CHECK(a.placement == DrumTechniquePlacement::Inside);
    }
    // The staves of a track that is not a drum kit carry no kit.
    for (const Track& track : result.score->tracks)
        if (track.instrument != InstrumentKind::Drums)
            CHECK(track.drumKit.empty());
}

TEST_CASE("a track that is not a drum kit reads no drum fields and warns of none", "[gpif][synthetic][drums]")
{
    GpifBuilder g;
    g.tracks = "<Track id=\"0\"><Name>G</Name><InstrumentSet><Type>steelGuitar</Type><Elements><Element><Type>pick</Type><Articulations>"
               "<Articulation><StaffLine>notanumber</StaffLine><Noteheads>noteheadNoSuchHead</Noteheads>"
               "<TechniquePlacement>sideways</TechniquePlacement><TechniqueSymbol>noSuchSymbol</TechniqueSymbol>"
               "<OutputMidiNumber>40</OutputMidiNumber></Articulation></Articulations></Element></Elements></InstrumentSet>"
               "<Staves><Staff><Properties><Property name=\"Tuning\"><Pitches>40 45 50 55 59 64</Pitches></Property></Properties></Staff></Staves></Track>";
    const auto r = loadFromZip(g.str());
    REQUIRE(r.ok());
    const Track& track = r.score->tracks.at(0);
    CHECK(track.instrument != InstrumentKind::Drums);
    CHECK(track.drumKit.empty());
    CHECK(track.articulationMidi == std::vector<int>{40});
    CHECK_FALSE(anyWarningContains(r, "noteheadNoSuchHead"));
    CHECK_FALSE(anyWarningContains(r, "sideways"));
    CHECK_FALSE(anyWarningContains(r, "noSuchSymbol"));
    CHECK_FALSE(anyWarningContains(r, "StaffLine"));
}

TEST_CASE("drum notes name an articulation of the kit; beats keep the stem direction of the file", "[gpif][fixture][drums]")
{
    for (const std::string name : {"drums", "band", "multitrack"})
    {
        const auto result = loadFixture(name);
        REQUIRE(result.ok());
        INFO(name);
        std::size_t withStem = 0;
        std::size_t notes = 0;
        for (const Track& track : result.score->tracks)
        {
            if (track.instrument != InstrumentKind::Drums)
                continue;
            for (const Staff& staff : track.staves)
                for (const Bar& bar : staff.bars)
                    for (const Voice& voice : bar.voices)
                        for (const Beat& beat : voice.beats)
                        {
                            if (beat.fileStem != StemHint::None)
                                ++withStem;
                            for (const Note& note : beat.notes)
                            {
                                ++notes;
                                CHECK(note.articulation >= 0);
                                CHECK(static_cast<std::size_t>(note.articulation) < track.drumKit.size());
                                CHECK(note.midiPitch == track.drumKit[static_cast<std::size_t>(note.articulation)].outputMidi);
                            }
                        }
        }
        CHECK(notes > 0);
        CHECK(withStem > 0);
    }
}

TEST_CASE("drum kit: unusable values fall back to the defaults without failing the load", "[gpif][synthetic][drums]")
{
    GpifBuilder g;
    g.tracks = kitTrack(
        // 0: everything fine
        "<Articulation><StaffLine>3</StaffLine><Noteheads>noteheadXBlack noteheadXHalf noteheadXWhole</Noteheads>"
        "<TechniquePlacement>above</TechniquePlacement><TechniqueSymbol>pictEdgeOfCymbal</TechniqueSymbol>"
        "<OutputMidiNumber>38</OutputMidiNumber></Articulation>"
        // 1: a staff line that is not a number, an unknown head, an unknown placement and symbol
        "<Articulation><StaffLine>abc</StaffLine><Noteheads>noteheadNoSuchHead noteheadHalf</Noteheads>"
        "<TechniquePlacement>sideways</TechniquePlacement><TechniqueSymbol>noSuchSymbol</TechniqueSymbol>"
        "<OutputMidiNumber>40</OutputMidiNumber></Articulation>"
        // 2: a staff line far out of range
        "<Articulation><StaffLine>999999</StaffLine><OutputMidiNumber>41</OutputMidiNumber></Articulation>"
        // 3: nothing at all
        "<Articulation/>"
        // 4: a negative staff line out of range, extra words
        "<Articulation><StaffLine>-2147483648</StaffLine><Noteheads>noteheadBlack noteheadHalf noteheadWhole noteheadNull</Noteheads>"
        "<OutputMidiNumber>43</OutputMidiNumber></Articulation>");
    const auto r = loadFromZip(g.str());
    REQUIRE(r.ok());
    const Track& track = r.score->tracks.at(0);
    REQUIRE(track.drumKit.size() == 5);
    REQUIRE(track.articulationMidi.size() == 5);

    CHECK(track.drumKit[0].elementType == "snare");
    CHECK(track.drumKit[0].staffLine == 3);
    CHECK(track.drumKit[0].noteheads ==
          std::array<DrumNotehead, 3>{DrumNotehead::XBlack, DrumNotehead::XHalf, DrumNotehead::XWhole});
    CHECK(track.drumKit[0].placement == DrumTechniquePlacement::Above);
    CHECK(track.drumKit[0].technique == DrumTechniqueSymbol::EdgeOfCymbal);
    CHECK(track.drumKit[0].outputMidi == 38);

    CHECK(track.drumKit[1].staffLine == 3); // the default
    CHECK(track.drumKit[1].noteheads ==
          std::array<DrumNotehead, 3>{DrumNotehead::Black, DrumNotehead::Half, DrumNotehead::Whole}); // unknown and missing: the defaults
    CHECK(track.drumKit[1].placement == DrumTechniquePlacement::Outside);
    CHECK(track.drumKit[1].technique == DrumTechniqueSymbol::None);
    CHECK(anyWarningContains(r, "noteheadNoSuchHead"));
    CHECK(anyWarningContains(r, "sideways"));
    CHECK(anyWarningContains(r, "noSuchSymbol"));
    CHECK(anyWarningContains(r, "StaffLine"));

    CHECK(track.drumKit[2].staffLine == 64); // 999999 is clamped to the limit
    CHECK(track.drumKit[2].staffLine >= -64);
    CHECK(track.drumKit[2].staffLine <= 64);
    CHECK(track.drumKit[3].staffLine == 3);
    CHECK(track.drumKit[4].staffLine >= -64);
    CHECK(track.drumKit[4].staffLine <= 64);
    CHECK(track.drumKit[4].noteheads ==
          std::array<DrumNotehead, 3>{DrumNotehead::Black, DrumNotehead::Half, DrumNotehead::Whole});
}

TEST_CASE("drum kit: the stem orientation of a beat is read, anything else is no hint", "[gpif][synthetic][drums]")
{
    GpifBuilder g;
    g.tracks = kitTrack("<Articulation><OutputMidiNumber>38</OutputMidiNumber></Articulation>");
    g.notes = "<Note id=\"0\"><InstrumentArticulation>0</InstrumentArticulation><Properties/></Note>";
    g.beats = "<Beat id=\"0\"><Rhythm ref=\"0\"/><Notes>0</Notes><TransposedPitchStemOrientation>Upward</TransposedPitchStemOrientation></Beat>"
              "<Beat id=\"1\"><Rhythm ref=\"0\"/><Notes>0</Notes><TransposedPitchStemOrientation>Downward</TransposedPitchStemOrientation></Beat>"
              "<Beat id=\"2\"><Rhythm ref=\"0\"/><Notes>0</Notes><TransposedPitchStemOrientation>Sideways</TransposedPitchStemOrientation></Beat>"
              "<Beat id=\"3\"><Rhythm ref=\"0\"/><Notes>0</Notes></Beat>";
    const auto r = loadFromZip(g.str());
    REQUIRE(r.ok());
    CHECK(beatOf(*r.score, 0, 0, 0).fileStem == StemHint::Up);
    CHECK(beatOf(*r.score, 0, 0, 1).fileStem == StemHint::Down);
    CHECK(beatOf(*r.score, 0, 0, 2).fileStem == StemHint::None);
    CHECK(beatOf(*r.score, 0, 0, 3).fileStem == StemHint::None);
}

TEST_CASE("drum kit: a kit with more articulations than the limit is cut, not crashed on", "[gpif][synthetic][drums]")
{
    std::string many;
    for (int i = 0; i < 5000; ++i)
        many += "<Articulation><StaffLine>" + std::to_string(i % 9) + "</StaffLine><OutputMidiNumber>38</OutputMidiNumber></Articulation>";
    GpifBuilder g;
    g.tracks = kitTrack(many);
    g.notes = "<Note id=\"0\"><InstrumentArticulation>4999</InstrumentArticulation><Properties><Property name=\"Midi\"><Number>38</Number></Property></Properties></Note>";
    const auto r = loadFromZip(g.str());
    REQUIRE(r.ok());
    const Track& track = r.score->tracks.at(0);
    CHECK(track.drumKit.size() == track.articulationMidi.size());
    CHECK(track.drumKit.size() <= 4096);
    // The note names an articulation beyond the kit: it falls back on its Midi property and carries its index as it is.
    CHECK(beatOf(*r.score, 0, 0, 0).notes.at(0).midiPitch == 38);
}

TEST_CASE("drum kit: OutputMidiNumber is clamped to a Midi note number", "[gpif][synthetic][drums]")
{
    GpifBuilder g;
    g.tracks = kitTrack("<Articulation><OutputMidiNumber>300</OutputMidiNumber></Articulation>"
                        "<Articulation><OutputMidiNumber>-5</OutputMidiNumber></Articulation>"
                        "<Articulation><OutputMidiNumber>2147483647</OutputMidiNumber></Articulation>");
    g.notes = "<Note id=\"0\"><InstrumentArticulation>0</InstrumentArticulation><Properties/></Note>";
    const auto r = loadFromZip(g.str());
    REQUIRE(r.ok());
    const Track& track = r.score->tracks.at(0);
    REQUIRE(track.drumKit.size() == 3);
    CHECK(track.drumKit[0].outputMidi == 127);
    CHECK(track.drumKit[1].outputMidi == 0);
    CHECK(track.drumKit[2].outputMidi == 127);
    CHECK(track.articulationMidi == std::vector<int>({127, 0, 127}));
    CHECK(beatOf(*r.score, 0, 0, 0).notes.at(0).midiPitch == 127);
}

TEST_CASE("drum kit: hundreds of full kits are refused while they are read", "[gpif][synthetic][drums][robustness]")
{
    // 256 drum tracks of 4096 empty articulations (about 16 MB of XML): the kits are charged to the model budget as they are read,
    // not only when they are copied into the model.
    std::string kit;
    for (int i = 0; i < 4096; ++i)
        kit += "<Articulation/>";
    std::string tracks;
    for (int t = 0; t < 256; ++t)
    {
        std::string track = kitTrack(kit);
        track.replace(track.find("id=\"0\""), 6, "id=\"" + std::to_string(t) + "\"");
        tracks += track;
    }
    GpifBuilder g;
    g.tracks = tracks;
    const auto r = loadFromZip(g.str());
    CHECK_FALSE(r.ok());
    CHECK(r.error == LoadError::TooComplex);
}
