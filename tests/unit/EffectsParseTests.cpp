// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// Phase 4d-1 and 4d-2: the articulations, tremolo picking, brush strokes, arpeggios, pick strokes, tapping, slap, pop and fermatas
// that the parser reads (synthetic documents with malformed values, and the Guitar Pro 8 fixture effects.gp).

#include "TestSupport.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <string>

using namespace tss::test;
using Catch::Approx;

namespace
{

bool anyWarningContains(const LoadResult& result, const std::string& text)
{
    return std::any_of(result.warnings.begin(), result.warnings.end(),
                       [&](const std::string& w) { return w.find(text) != std::string::npos; });
}

const std::string kNoteProperties =
    "<Properties><Property name=\"String\"><String>3</String></Property><Property name=\"Fret\"><Fret>5</Fret></Property>";

/** A note (id 0) with extra child elements before its properties and extra properties at the end. */
std::string noteWith(const std::string& elements, const std::string& properties = "")
{
    return "<Note id=\"0\">" + elements + kNoteProperties + properties + "</Properties></Note>";
}

/** A one-beat document; `beatElements` go before the Notes element, `beatProperties` into the beat's Properties. */
LoadResult loadBeat(const std::string& note, const std::string& beatElements = "", const std::string& beatProperties = "",
                    const std::string& masterBarExtra = "")
{
    GpifBuilder g;
    g.notes = note;
    g.beats = "<Beat id=\"0\"><Rhythm ref=\"0\"/>" + beatElements + "<Notes>0</Notes>" +
              (beatProperties.empty() ? "" : "<Properties>" + beatProperties + "</Properties>") + "</Beat>";
    g.voices = "<Voice id=\"0\"><Beats>0</Beats></Voice>";
    g.masterBars = "<MasterBar><Time>4/4</Time><Bars>0</Bars>" + masterBarExtra + "</MasterBar>";
    return loadFromZip(g.str());
}

const Note& theNote(const LoadResult& r)
{
    return r.score->tracks.at(0).staves.at(0).bars.at(0).voices.at(0).beats.at(0).notes.at(0);
}

const Beat& theBeat(const LoadResult& r)
{
    return r.score->tracks.at(0).staves.at(0).bars.at(0).voices.at(0).beats.at(0);
}

std::string fermatas(const std::string& body)
{
    return "<Fermatas>" + body + "</Fermatas>";
}

std::string fermata(const std::string& type, const std::string& offset)
{
    return "<Fermata><Type>" + type + "</Type><Offset>" + offset + "</Offset><Length>0</Length></Fermata>";
}

} // namespace

TEST_CASE("Articulations: the bits of the Accent element", "[gpif][effects]")
{
    struct Case
    {
        int value;
        bool staccato, accent, heavy, tenuto;
    };
    const Case cases[] = {{1, true, false, false, false},  {8, false, true, false, false},  {4, false, false, true, false},
                          {16, false, false, false, true}, {9, true, true, false, false},   {25, true, true, false, true},
                          {0, false, false, false, false}, {2, false, false, false, false}};
    for (const auto& c : cases)
    {
        const auto r = loadBeat(noteWith("<Accent>" + std::to_string(c.value) + "</Accent>"));
        REQUIRE(r.ok());
        const auto& e = theNote(r).effects;
        CAPTURE(c.value);
        CHECK(e.staccato == c.staccato);
        CHECK(e.accent == c.accent);
        CHECK(e.heavyAccent == c.heavy);
        CHECK(e.tenuto == c.tenuto);
        CHECK(e.hasArticulation() == (c.staccato || c.accent || c.heavy || c.tenuto));
        // Bit 2 is not verified: ignored without a message.
        CHECK_FALSE(anyWarningContains(r, "accent"));
    }
}

TEST_CASE("Articulations: unknown bits and malformed values are ignored with a message", "[gpif][effects]")
{
    {
        const auto r = loadBeat(noteWith("<Accent>33</Accent>")); // 32 is not a known bit; the staccato stays
        REQUIRE(r.ok());
        CHECK(theNote(r).effects.staccato);
        CHECK(anyWarningContains(r, "accent bits in value '33'"));
    }
    for (const char* bad : {"abc", "-1", "99999999999999999999", "1.5"})
    {
        const auto r = loadBeat(noteWith(std::string("<Accent>") + bad + "</Accent>"));
        REQUIRE(r.ok());
        CAPTURE(bad);
        CHECK_FALSE(theNote(r).effects.hasArticulation());
    }
}

TEST_CASE("Ghost notes and tapping", "[gpif][effects]")
{
    {
        const auto r = loadBeat(noteWith("<AntiAccent>Normal</AntiAccent>"));
        REQUIRE(r.ok());
        CHECK(theNote(r).effects.ghost);
        CHECK_FALSE(anyWarningContains(r, "anti accent"));
    }
    for (const char* spelling : {"normal", "NORMAL"}) // (alphaTab writes it in lower case)
    {
        const auto r = loadBeat(noteWith(std::string("<AntiAccent>") + spelling + "</AntiAccent>"));
        REQUIRE(r.ok());
        CAPTURE(spelling);
        CHECK(theNote(r).effects.ghost);
        CHECK_FALSE(anyWarningContains(r, "anti accent"));
    }
    {
        const auto r = loadBeat(noteWith("<AntiAccent>Strange</AntiAccent>"));
        REQUIRE(r.ok());
        CHECK_FALSE(theNote(r).effects.ghost);
        CHECK(anyWarningContains(r, "anti accent 'Strange'"));
    }
    {
        const auto r = loadBeat(noteWith("", "<Property name=\"Tapped\"><Enable/></Property>"));
        REQUIRE(r.ok());
        CHECK(theNote(r).effects.tapped);
        CHECK_FALSE(theNote(r).effects.leftHandTapped);
    }
    {
        const auto r = loadBeat(noteWith("", "<Property name=\"LeftHandTapped\"><Enable/></Property>"));
        REQUIRE(r.ok());
        CHECK_FALSE(theNote(r).effects.tapped);
        CHECK(theNote(r).effects.leftHandTapped);
    }
    {
        // A property without the Enable child is off.
        const auto r = loadBeat(noteWith("", "<Property name=\"Tapped\"></Property>"));
        REQUIRE(r.ok());
        CHECK_FALSE(theNote(r).effects.tapped);
    }
}

TEST_CASE("Tremolo picking: 1/2, 1/4 and 1/8 are one, two and three slashes", "[gpif][effects]")
{
    const std::pair<const char*, int> cases[] = {{"1/2", 1}, {"1/4", 2}, {"1/8", 3}, {"1/16", 0}, {"junk", 0}, {"", 0}};
    for (const auto& [text, slashes] : cases)
    {
        const auto r = loadBeat(noteWith(""), std::string("<Tremolo>") + text + "</Tremolo>");
        REQUIRE(r.ok());
        CAPTURE(text);
        CHECK(theBeat(r).effects.tremoloSlashes == slashes);
        if (slashes == 0)
            CHECK(anyWarningContains(r, "tremolo picking"));
    }
}

TEST_CASE("Brush, arpeggio and pick stroke directions", "[gpif][effects]")
{
    using tss::core::StrokeDirection;
    const auto direction = [](const char* name) { return std::string("<Direction>") + name + "</Direction>"; };
    {
        const auto r = loadBeat(noteWith(""), "", "<Property name=\"Brush\">" + direction("Up") + "</Property>");
        REQUIRE(r.ok());
        CHECK(theBeat(r).effects.brush == StrokeDirection::Up);
        CHECK(theBeat(r).effects.pickStroke == StrokeDirection::None);
        CHECK_FALSE(anyWarningContains(r, "beat property"));
    }
    {
        const auto r = loadBeat(noteWith(""), "", "<Property name=\"Brush\">" + direction("Down") + "</Property>");
        REQUIRE(r.ok());
        CHECK(theBeat(r).effects.brush == StrokeDirection::Down);
    }
    {
        const auto r = loadBeat(noteWith(""), "", "<Property name=\"PickStroke\">" + direction("Down") + "</Property>");
        REQUIRE(r.ok());
        CHECK(theBeat(r).effects.pickStroke == StrokeDirection::Down);
        CHECK(theBeat(r).effects.brush == StrokeDirection::None);
    }
    {
        const auto r = loadBeat(noteWith(""), "<Arpeggio>Up</Arpeggio>");
        REQUIRE(r.ok());
        CHECK(theBeat(r).effects.arpeggio == StrokeDirection::Up);
    }
    {
        const auto r = loadBeat(noteWith(""), "<Arpeggio>Down</Arpeggio>");
        REQUIRE(r.ok());
        CHECK(theBeat(r).effects.arpeggio == StrokeDirection::Down);
    }
    // Malformed values are ignored with a message.
    {
        const auto r = loadBeat(noteWith(""), "<Arpeggio>Sideways</Arpeggio>",
                                "<Property name=\"Brush\">" + direction("Left") + "</Property>"
                                "<Property name=\"PickStroke\"></Property>");
        REQUIRE(r.ok());
        CHECK(theBeat(r).effects.arpeggio == StrokeDirection::None);
        CHECK(theBeat(r).effects.brush == StrokeDirection::None);
        CHECK(theBeat(r).effects.pickStroke == StrokeDirection::None);
        CHECK(anyWarningContains(r, "arpeggio direction 'Sideways'"));
        CHECK(anyWarningContains(r, "brush direction 'Left'"));
    }
}

TEST_CASE("Slap and pop", "[gpif][effects]")
{
    const auto r = loadBeat(noteWith(""), "", "<Property name=\"Slapped\"><Enable/></Property>");
    REQUIRE(r.ok());
    CHECK(theBeat(r).effects.slapped);
    CHECK_FALSE(theBeat(r).effects.popped);
    const auto p = loadBeat(noteWith(""), "", "<Property name=\"Popped\"><Enable/></Property>");
    REQUIRE(p.ok());
    CHECK(theBeat(p).effects.popped);
    CHECK_FALSE(theBeat(p).effects.slapped);
}

TEST_CASE("Fermatas of a master bar", "[gpif][effects]")
{
    {
        const auto r = loadBeat(noteWith(""), "", "",
                                fermatas(fermata("Short", "0/1") + fermata("Medium", "1/1") + fermata("Long", "5/2")));
        REQUIRE(r.ok());
        const auto& list = r.score->masterBars.at(0).fermatas;
        REQUIRE(list.size() == 3);
        CHECK(list[0].type == FermataType::Short);
        CHECK(list[0].offsetQuarters == Rational(0));
        CHECK(list[1].type == FermataType::Medium);
        CHECK(list[1].offsetQuarters == Rational(1));
        CHECK(list[2].type == FermataType::Long);
        CHECK(list[2].offsetQuarters == Rational(5, 2));
        CHECK_FALSE(anyWarningContains(r, "ermata"));
    }
    {
        // A bar without fermatas has none; a plain integer is a whole number of quarters.
        const auto none = loadBeat(noteWith(""));
        REQUIRE(none.ok());
        CHECK(none.score->masterBars.at(0).fermatas.empty());
        const auto whole = loadBeat(noteWith(""), "", "", fermatas(fermata("Long", "2")));
        REQUIRE(whole.ok());
        REQUIRE(whole.score->masterBars.at(0).fermatas.size() == 1);
        CHECK(whole.score->masterBars.at(0).fermatas[0].offsetQuarters == Rational(2));
    }
}

TEST_CASE("Fermatas: malformed entries are skipped, the count is capped", "[gpif][effects]")
{
    const char* badOffsets[] = {"-1/1", "1/0", "x/2", "1/y", "", "99999999999/1", "1/-4"};
    for (const char* offset : badOffsets)
    {
        const auto r = loadBeat(noteWith(""), "", "", fermatas(fermata("Medium", offset) + fermata("Short", "1/1")));
        REQUIRE(r.ok());
        CAPTURE(offset);
        const auto& list = r.score->masterBars.at(0).fermatas;
        REQUIRE(list.size() == 1); // only the good one
        CHECK(list[0].type == FermataType::Short);
        CHECK(anyWarningContains(r, "fermata offset"));
    }
    {
        const auto r = loadBeat(noteWith(""), "", "", fermatas(fermata("Huge", "1/1") + fermata("Long", "1/1")));
        REQUIRE(r.ok());
        REQUIRE(r.score->masterBars.at(0).fermatas.size() == 1);
        CHECK(r.score->masterBars.at(0).fermatas[0].type == FermataType::Long);
        CHECK(anyWarningContains(r, "fermata type 'Huge'"));
    }
    {
        std::string many;
        for (int i = 0; i < 100; ++i)
            many += fermata("Short", std::to_string(i % 4) + "/1");
        const auto r = loadBeat(noteWith(""), "", "", fermatas(many));
        REQUIRE(r.ok());
        CHECK(r.score->masterBars.at(0).fermatas.size() == static_cast<std::size_t>(GpifParser::kMaxFermatasPerBar));
        CHECK(anyWarningContains(r, "too many fermatas"));
    }
}

TEST_CASE("effects.gp: the articulations, beat techniques and fermatas of the first eleven bars", "[gpif][effects][fixture]")
{
    const auto r = loadFixture("effects");
    REQUIRE(r.ok());
    const auto& score = *r.score;
    const auto beatAt = [&](std::size_t bar, std::size_t index) -> const Beat& { return beatOf(score, 0, bar, index); };
    const auto noteAt = [&](std::size_t bar, std::size_t index, std::size_t note = 0) -> const NoteEffects&
    { return beatAt(bar, index).notes.at(note).effects; };

    // Bar 1: accent, heavy accent, staccato, ghost note.
    CHECK(noteAt(0, 0).accent);
    CHECK_FALSE(noteAt(0, 0).staccato);
    CHECK(noteAt(0, 1).heavyAccent);
    CHECK(noteAt(0, 2).staccato);
    CHECK(noteAt(0, 3).ghost);
    CHECK_FALSE(noteAt(0, 3).hasArticulation());
    // Bar 2: tenuto, then a chord of two notes with accent, staccato and ghost notes.
    CHECK(noteAt(1, 0).tenuto);
    REQUIRE(beatAt(1, 1).notes.size() == 2);
    CHECK(noteAt(1, 1, 0).accent);
    CHECK(noteAt(1, 1, 1).accent);
    CHECK(noteAt(1, 2, 0).staccato);
    CHECK(noteAt(1, 3, 0).ghost);
    CHECK(noteAt(1, 3, 1).ghost);
    // Bars 3 and 4: the dynamics ppp .. fff.
    const Dynamic expected[] = {Dynamic::PPP, Dynamic::PP, Dynamic::P, Dynamic::MP, Dynamic::MF, Dynamic::F, Dynamic::FF, Dynamic::FFF};
    for (std::size_t i = 0; i < 8; ++i)
        CHECK(beatAt(2 + i / 4, i % 4).dynamic == expected[i]);
    // Bar 7: tremolo picking with 1, 2 and 3 slashes, then none.
    CHECK(beatAt(6, 0).effects.tremoloSlashes == 1);
    CHECK(beatAt(6, 1).effects.tremoloSlashes == 2);
    CHECK(beatAt(6, 2).effects.tremoloSlashes == 3);
    CHECK(beatAt(6, 3).effects.tremoloSlashes == 0);
    // Bar 8: brush up / down, arpeggio up / down of a chord of three notes.
    CHECK(beatAt(7, 0).effects.brush == StrokeDirection::Up);
    CHECK(beatAt(7, 1).effects.brush == StrokeDirection::Down);
    CHECK(beatAt(7, 2).effects.arpeggio == StrokeDirection::Up);
    CHECK(beatAt(7, 3).effects.arpeggio == StrokeDirection::Down);
    CHECK(beatAt(7, 0).notes.size() == 3);
    // Bar 9: pick strokes.
    CHECK(beatAt(8, 0).effects.pickStroke == StrokeDirection::Up);
    CHECK(beatAt(8, 1).effects.pickStroke == StrokeDirection::Down);
    CHECK(beatAt(8, 2).effects.pickStroke == StrokeDirection::Up);
    CHECK(beatAt(8, 3).effects.pickStroke == StrokeDirection::Down);
    // Bar 10: three fermatas (short on beat 1, medium on beat 2 which is a rest, long on beat 3).
    {
        const auto& list = score.masterBars.at(9).fermatas;
        REQUIRE(list.size() == 3);
        CHECK(list[0].type == FermataType::Short);
        CHECK(list[0].offsetQuarters == Rational(0));
        CHECK(list[1].type == FermataType::Medium);
        CHECK(list[1].offsetQuarters == Rational(1));
        CHECK(list[2].type == FermataType::Long);
        CHECK(list[2].offsetQuarters == Rational(2));
        CHECK(beatAt(9, 1).isRest);
    }
    // Bar 11: tap, left-hand tap, slap, pop.
    CHECK(noteAt(10, 0).tapped);
    CHECK(noteAt(10, 1).leftHandTapped);
    CHECK(beatAt(10, 2).effects.slapped);
    CHECK(beatAt(10, 3).effects.popped);
    // The other bars have none of these on the master bar.
    CHECK(score.masterBars.at(0).fermatas.empty());
    CHECK(score.masterBars.at(10).fermatas.empty());
}

// ---------------------------------------------------------------------------------------------
// Phase 4d-2: whammy bar, trills, ornaments, wah, rasgueado, golpe, dead slap, pick scrape, hairpins and fades
// ---------------------------------------------------------------------------------------------

TEST_CASE("Whammy bar: the attributes of the element are read", "[gpif][effects][whammy]")
{
    const auto r = loadBeat(noteWith(""),
                            "<Whammy originValue=\"0.000000\" middleValue=\"-50.000000\" destinationValue=\"-100.000000\" "
                            "originOffset=\"0.000000\" middleOffset1=\"25.000000\" middleOffset2=\"42.000000\" "
                            "destinationOffset=\"68.000000\" />");
    REQUIRE(r.ok());
    REQUIRE(theBeat(r).effects.whammy.has_value());
    const auto& w = *theBeat(r).effects.whammy;
    CHECK(w.originValue == Approx(0.0));
    CHECK(w.middleValue == Approx(-50.0));
    CHECK(w.destinationValue == Approx(-100.0));
    CHECK(w.originOffset == Approx(0.0));
    CHECK(w.middleOffset1 == Approx(25.0));
    CHECK(w.middleOffset2 == Approx(42.0));
    CHECK(w.destinationOffset == Approx(68.0));
    CHECK_FALSE(anyWarningContains(r, "whammy"));
}

TEST_CASE("Whammy bar: a missing or unusable attribute keeps its default, values are limited", "[gpif][effects][whammy]")
{
    {
        const auto r = loadBeat(noteWith(""), "<Whammy destinationValue=\"-100\" middleValue=\"oops\" />");
        REQUIRE(r.ok());
        REQUIRE(theBeat(r).effects.whammy.has_value());
        const auto& w = *theBeat(r).effects.whammy;
        CHECK(w.destinationValue == Approx(-100.0));
        CHECK(w.middleValue == Approx(0.0));
        CHECK(w.middleOffset1 == Approx(50.0));
        CHECK(w.destinationOffset == Approx(100.0));
    }
    {
        const auto r = loadBeat(noteWith(""),
                                "<Whammy originValue=\"1e9\" destinationValue=\"-1e9\" originOffset=\"-5\" destinationOffset=\"900\" />");
        REQUIRE(r.ok());
        const auto& w = *theBeat(r).effects.whammy;
        CHECK(w.originValue == Approx(1000.0));
        CHECK(w.destinationValue == Approx(-1000.0));
        CHECK(w.originOffset == Approx(0.0));
        CHECK(w.destinationOffset == Approx(100.0));
    }
}

TEST_CASE("Whammy bar: an element without attributes (another form) is ignored with a message", "[gpif][effects][whammy]")
{
    const auto r = loadBeat(noteWith(""), "<Whammy><Origin>0</Origin><Middle>-50</Middle></Whammy>");
    REQUIRE(r.ok());
    CHECK_FALSE(theBeat(r).effects.whammy.has_value());
    CHECK(anyWarningContains(r, "whammy bar form"));
}

TEST_CASE("Trill: the MIDI number of the second note", "[gpif][effects][trill]")
{
    {
        const auto r = loadBeat(noteWith("<Trill>62</Trill>"));
        REQUIRE(r.ok());
        CHECK(theNote(r).effects.trillMidi == 62);
        CHECK_FALSE(anyWarningContains(r, "trill"));
    }
    for (const char* bad : {"-1", "200", "x", ""})
    {
        const auto r = loadBeat(noteWith(std::string("<Trill>") + bad + "</Trill>"));
        REQUIRE(r.ok());
        CAPTURE(bad);
        CHECK(theNote(r).effects.trillMidi == 0);
        CHECK(anyWarningContains(r, "trill note"));
    }
}

TEST_CASE("Ornaments: the four kinds, anything else is ignored with a message", "[gpif][effects][ornament]")
{
    const std::pair<const char*, Ornament> cases[] = {{"Turn", Ornament::Turn},
                                                      {"InvertedTurn", Ornament::InvertedTurn},
                                                      {"UpperMordent", Ornament::UpperMordent},
                                                      {"LowerMordent", Ornament::LowerMordent}};
    for (const auto& [name, kind] : cases)
    {
        const auto r = loadBeat(noteWith(std::string("<Ornament>") + name + "</Ornament>"));
        REQUIRE(r.ok());
        CAPTURE(name);
        CHECK(theNote(r).effects.ornament == kind);
        CHECK_FALSE(anyWarningContains(r, "ornament"));
    }
    const auto r = loadBeat(noteWith("<Ornament>Slide</Ornament>"));
    REQUIRE(r.ok());
    CHECK(theNote(r).effects.ornament == Ornament::None);
    CHECK(anyWarningContains(r, "ornament 'Slide'"));
}

TEST_CASE("Wah, golpe, hairpin and fade: the known values, unknown ones are ignored with a message", "[gpif][effects]")
{
    {
        const auto open = loadBeat(noteWith(""), "<Wah>Open</Wah>");
        const auto closed = loadBeat(noteWith(""), "<Wah>Closed</Wah>");
        const auto bad = loadBeat(noteWith(""), "<Wah>Half</Wah>");
        REQUIRE((open.ok() && closed.ok() && bad.ok()));
        CHECK(theBeat(open).effects.wah == WahKind::Open);
        CHECK(theBeat(closed).effects.wah == WahKind::Closed);
        CHECK(theBeat(bad).effects.wah == WahKind::None);
        CHECK(anyWarningContains(bad, "wah 'Half'"));
    }
    {
        const auto finger = loadBeat(noteWith(""), "<Golpe>Finger</Golpe>");
        const auto thumb = loadBeat(noteWith(""), "<Golpe>Thumb</Golpe>");
        const auto bad = loadBeat(noteWith(""), "<Golpe>Palm</Golpe>");
        REQUIRE((finger.ok() && thumb.ok() && bad.ok()));
        CHECK(theBeat(finger).effects.golpe == GolpeKind::Finger);
        CHECK(theBeat(thumb).effects.golpe == GolpeKind::Thumb);
        CHECK(theBeat(bad).effects.golpe == GolpeKind::None);
        CHECK(anyWarningContains(bad, "golpe 'Palm'"));
    }
    {
        const auto up = loadBeat(noteWith(""), "<Hairpin>Crescendo</Hairpin>");
        const auto down = loadBeat(noteWith(""), "<Hairpin>Decrescendo</Hairpin>");
        const auto bad = loadBeat(noteWith(""), "<Hairpin>Sforzando</Hairpin>");
        REQUIRE((up.ok() && down.ok() && bad.ok()));
        CHECK(theBeat(up).effects.hairpin == HairpinKind::Crescendo);
        CHECK(theBeat(down).effects.hairpin == HairpinKind::Decrescendo);
        CHECK(theBeat(bad).effects.hairpin == HairpinKind::None);
        CHECK(anyWarningContains(bad, "hairpin 'Sforzando'"));
    }
    {
        const auto in = loadBeat(noteWith(""), "<Fadding>FadeIn</Fadding>");
        const auto out = loadBeat(noteWith(""), "<Fadding>FadeOut</Fadding>");
        const auto swell = loadBeat(noteWith(""), "<Fadding>VolumeSwell</Fadding>");
        const auto bad = loadBeat(noteWith(""), "<Fadding>Dip</Fadding>");
        REQUIRE((in.ok() && out.ok() && swell.ok() && bad.ok()));
        CHECK(theBeat(in).effects.fade == FadeKind::FadeIn);
        CHECK(theBeat(out).effects.fade == FadeKind::FadeOut);
        CHECK(theBeat(swell).effects.fade == FadeKind::VolumeSwell);
        CHECK(theBeat(bad).effects.fade == FadeKind::None);
        CHECK(anyWarningContains(bad, "fade 'Dip'"));
    }
}

TEST_CASE("Rasgueado and dead slap", "[gpif][effects]")
{
    const auto rasg = loadBeat(noteWith(""), "", "<Property name=\"Rasgueado\"><Rasgueado>ii_1</Rasgueado></Property>");
    REQUIRE(rasg.ok());
    CHECK(theBeat(rasg).effects.rasgueado);
    CHECK_FALSE(anyWarningContains(rasg, "beat property"));

    // A dead slap is a beat without notes.
    GpifBuilder g;
    g.beats = "<Beat id=\"0\"><Rhythm ref=\"0\"/><DeadSlapped /></Beat>";
    g.voices = "<Voice id=\"0\"><Beats>0</Beats></Voice>";
    const auto r = loadFromZip(g.str());
    REQUIRE(r.ok());
    CHECK(theBeat(r).effects.deadSlapped);
    CHECK(theBeat(r).isRest);
    CHECK(theBeat(r).notes.empty());
    CHECK_FALSE(anyWarningContains(r, "beat element"));
}

TEST_CASE("Pick scrape: the slide flags 64 and 128", "[gpif][effects][scrape]")
{
    const auto prop = [](int flags) { return "<Property name=\"Slide\"><Flags>" + std::to_string(flags) + "</Flags></Property>"; };
    {
        const auto r = loadBeat(noteWith("", prop(64)));
        REQUIRE(r.ok());
        CHECK(theNote(r).effects.slides == SlideFlag::kPickScrapeDown);
        CHECK_FALSE(anyWarningContains(r, "slide flag"));
    }
    {
        const auto r = loadBeat(noteWith("", prop(128 | 1)));
        REQUIRE(r.ok());
        CHECK(theNote(r).effects.slides == (SlideFlag::kPickScrapeUp | SlideFlag::kShift));
    }
    {
        const auto r = loadBeat(noteWith("", prop(256)));
        REQUIRE(r.ok());
        CHECK(theNote(r).effects.slides == 0);
        CHECK(anyWarningContains(r, "slide flag"));
    }
}

TEST_CASE("effects.gp: the whammy bar, trills, ornaments and the other effects of bars 12 to 19", "[gpif][effects][fixture]")
{
    const auto r = loadFixture("effects");
    REQUIRE(r.ok());
    const auto& score = *r.score;
    const auto beatAt = [&](std::size_t bar, std::size_t index) -> const Beat& { return beatOf(score, 0, bar - 1, index); };
    const auto noteAt = [&](std::size_t bar, std::size_t index, std::size_t note = 0) -> const NoteEffects&
    { return beatAt(bar, index).notes.at(note).effects; };

    // Bars 12 and 13: the whammy bar.
    for (std::size_t i = 0; i < 3; ++i)
        CHECK(beatAt(12, i).effects.whammy.has_value());
    CHECK_FALSE(beatAt(12, 3).effects.whammy.has_value());
    REQUIRE(beatAt(12, 0).effects.whammy.has_value());
    CHECK(beatAt(12, 0).effects.whammy->middleValue == Approx(-50.0));
    CHECK(beatAt(12, 0).effects.whammy->destinationValue == Approx(-100.0));
    for (std::size_t i = 0; i < 4; ++i)
        CHECK(beatAt(13, i).effects.whammy.has_value());
    CHECK(beatAt(13, 3).effects.whammy->middleOffset1 == Approx(25.0));
    CHECK(beatAt(13, 3).effects.whammy->middleOffset2 == Approx(42.0));
    CHECK(beatAt(13, 3).effects.whammy->destinationOffset == Approx(68.0));
    // Bar 14: trills of 62, 62 and 61 on a note of MIDI 60; the fourth beat has none.
    CHECK(noteAt(14, 0).trillMidi == 62);
    CHECK(noteAt(14, 1).trillMidi == 62);
    CHECK(noteAt(14, 2).trillMidi == 61);
    CHECK(noteAt(14, 3).trillMidi == 0);
    CHECK(beatAt(14, 0).notes.at(0).midiPitch == 60);
    // Bar 15: ornaments.
    CHECK(noteAt(15, 0).ornament == Ornament::Turn);
    CHECK(noteAt(15, 1).ornament == Ornament::InvertedTurn);
    CHECK(noteAt(15, 2).ornament == Ornament::UpperMordent);
    CHECK(noteAt(15, 3).ornament == Ornament::LowerMordent);
    // Bar 16: wah open and closed, rasgueado on a chord of three, golpe with a finger.
    CHECK(beatAt(16, 0).effects.wah == WahKind::Open);
    CHECK(beatAt(16, 1).effects.wah == WahKind::Closed);
    CHECK(beatAt(16, 2).effects.rasgueado);
    CHECK(beatAt(16, 2).notes.size() == 3);
    CHECK(beatAt(16, 3).effects.golpe == GolpeKind::Finger);
    // Bar 17: golpe with the thumb, a dead slap (a beat without notes), pick scrapes down and up.
    CHECK(beatAt(17, 0).effects.golpe == GolpeKind::Thumb);
    CHECK(beatAt(17, 1).effects.deadSlapped);
    CHECK(beatAt(17, 1).notes.empty());
    CHECK(beatAt(17, 1).isRest);
    CHECK((noteAt(17, 2).slides & SlideFlag::kPickScrapeDown) != 0);
    CHECK((noteAt(17, 3).slides & SlideFlag::kPickScrapeUp) != 0);
    // Bar 18: a hairpin on beat 1 (crescendo) and on beat 3 (decrescendo).
    CHECK(beatAt(18, 0).effects.hairpin == HairpinKind::Crescendo);
    CHECK(beatAt(18, 1).effects.hairpin == HairpinKind::None);
    CHECK(beatAt(18, 2).effects.hairpin == HairpinKind::Decrescendo);
    // Bar 19: fades.
    CHECK(beatAt(19, 0).effects.fade == FadeKind::FadeIn);
    CHECK(beatAt(19, 1).effects.fade == FadeKind::FadeOut);
    CHECK(beatAt(19, 2).effects.fade == FadeKind::VolumeSwell);
    CHECK(beatAt(19, 3).effects.fade == FadeKind::None);
    // None of these is reported as unknown any more.
    for (const char* name : {"Whammy", "Wah", "Golpe", "DeadSlapped", "Hairpin", "Fadding", "Trill", "Ornament", "Rasgueado"})
        CHECK_FALSE(anyWarningContains(r, name));
    CHECK_FALSE(anyWarningContains(r, "slide flag"));
}
