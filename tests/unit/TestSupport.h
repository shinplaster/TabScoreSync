// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/gpif/GpArchiveReader.h"
#include "core/gpif/GpifParser.h"
#include "core/gpif/ScoreLoader.h"
#include "core/layout/LayoutResult.h"
#include "core/model/Rational.h"

#include <cstddef>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_tostring.hpp>

#include <juce_core/juce_core.h>

// Prints exact fractions in assertion failures.
namespace Catch
{
template<> struct StringMaker<tss::core::Rational>
{
    static std::string convert(const tss::core::Rational& value)
    {
        return std::to_string(value.numerator()) + "/" + std::to_string(value.denominator());
    }
};
} // namespace Catch

// Helpers shared by the GPIF tests.
namespace tss::test
{

using namespace tss::core;

/**
 * True for a technique label of either face: the plain TechniqueLabel ("P.M.", "H", "P", "A.H." ...) and the italic labels
 * "sl." and "let ring" (TextRole::TechniqueItalic since Phase 4d-3). "rasg." is italic too, but it is a mark and not a label.
 */
inline bool isTechniqueLabel(const Text& text)
{
    return text.role == TextRole::TechniqueLabel || (text.role == TextRole::TechniqueItalic && text.utf8 != "rasg.");
}

/** `isTechniqueLabel` when the wanted role is TechniqueLabel, else the role itself. */
inline bool hasRole(const Text& text, TextRole wanted)
{
    return wanted == TextRole::TechniqueLabel ? isTechniqueLabel(text) : text.role == wanted;
}

inline juce::File fixtureFile(const std::string& name)
{
    return juce::File(juce::String::fromUTF8(TSS_FIXTURES_DIR)).getChildFile(juce::String(name + ".gp"));
}

inline LoadResult loadFixture(const std::string& name)
{
    return loadScore(fixtureFile(name));
}

/** Text of Content/score.gpif of a fixture. */
inline std::string fixtureXml(const std::string& name)
{
    return GpArchiveReader::readScoreXml(fixtureFile(name)).scoreXml;
}

/** Builds a ZIP archive in memory from (entry name, content) pairs. */
inline juce::MemoryBlock makeZip(const std::vector<std::pair<std::string, std::string>>& entries, int level = 5)
{
    juce::ZipFile::Builder builder;
    for (const auto& [name, content] : entries)
    {
        auto stream = std::make_unique<juce::MemoryInputStream>(content.data(), content.size(), true);
        builder.addEntry(std::move(stream), level, juce::String(name), juce::Time());
    }
    juce::MemoryBlock block;
    juce::MemoryOutputStream out(block, false);
    builder.writeToStream(out, nullptr);
    out.flush();
    return block;
}

inline LoadResult loadFromZip(const std::string& gpifXml)
{
    const auto zip = makeZip({{"Content/score.gpif", gpifXml}});
    return loadScore(zip.getData(), zip.getSize());
}

/** Convenience accessors; they throw std::out_of_range (a test failure) on bad indices. */
inline const Voice& voiceOf(const ScoreModel& score, std::size_t track, std::size_t bar, std::size_t voice = 0)
{
    return score.tracks.at(track).staves.at(0).bars.at(bar).voices.at(voice);
}

inline const Beat& beatOf(const ScoreModel& score, std::size_t track, std::size_t bar, std::size_t beat,
                          std::size_t voice = 0)
{
    return voiceOf(score, track, bar, voice).beats.at(beat);
}

/**
 * A complete, deterministic text rendering of everything the parser extracts. Two loads produced the
 * same model if and only if their descriptions are equal.
 */
inline std::string describeModel(const ScoreModel& score)
{
    std::ostringstream o;
    o.precision(17);
    const auto frac = [](const Rational& r)
    { return std::to_string(r.numerator()) + "/" + std::to_string(r.denominator()); };

    const auto& m = score.metadata;
    o << "meta|" << m.title << '|' << m.subTitle << '|' << m.artist << '|' << m.album << '|' << m.words << '|'
      << m.music << '|' << m.copyright << '|' << m.tabber << '|' << m.formatVersion << '\n';

    for (const auto& t : score.tracks)
    {
        o << "track|" << t.name << '|' << t.shortName << '|' << static_cast<int>(t.instrument) << "|capo=" << t.capo
          << "|tuning=";
        for (const int p : t.tuningMidi)
            o << p << ',';
        o << "|art=";
        for (const int p : t.articulationMidi)
            o << p << ',';
        o << '\n';
        for (const auto& staff : t.staves)
        {
            for (const auto& bar : staff.bars)
            {
                o << " bar|clef=" << static_cast<int>(bar.clef) << '\n';
                for (const auto& voice : bar.voices)
                {
                    o << "  voice\n";
                    for (const auto& b : voice.beats)
                    {
                        o << "   beat|" << frac(b.start) << '|' << frac(b.duration) << '|' << frac(b.noteValue)
                          << "|dots=" << b.dots << "|tup=" << b.tupletNumerator << ':' << b.tupletDenominator
                          << "|rest=" << b.isRest << "|grace=" << static_cast<int>(b.grace)
                          << "|dyn=" << static_cast<int>(b.dynamic) << "|text=" << b.effects.text
                          << "|trem=" << b.effects.tremoloSlashes << "|brush=" << static_cast<int>(b.effects.brush)
                          << "|arp=" << static_cast<int>(b.effects.arpeggio)
                          << "|pick=" << static_cast<int>(b.effects.pickStroke) << "|slap=" << b.effects.slapped
                          << "|pop=" << b.effects.popped << "|wah=" << static_cast<int>(b.effects.wah)
                          << "|rasg=" << b.effects.rasgueado << "|golpe=" << static_cast<int>(b.effects.golpe)
                          << "|dslap=" << b.effects.deadSlapped << "|hair=" << static_cast<int>(b.effects.hairpin)
                          << "|fade=" << static_cast<int>(b.effects.fade);
                        if (const auto& w = b.effects.whammy)
                            o << "|whammy=" << w->originValue << '@' << w->originOffset << ',' << w->middleValue << '@'
                              << w->middleOffset1 << '-' << w->middleOffset2 << ',' << w->destinationValue << '@'
                              << w->destinationOffset;
                        o << '\n';
                        for (const auto& n : b.notes)
                        {
                            const auto& e = n.effects;
                            o << "    note|s" << n.string << "|f" << n.fret << "|m" << n.midiPitch << "|a"
                              << n.articulation << "|tie=" << static_cast<int>(n.tie) << "|ho=" << e.hammerOnOrigin
                              << e.hammerOnDestination << "|sl=" << e.slides
                              << "|bend=" << static_cast<int>(e.bendKind);
                            for (const auto& p : e.bendPoints)
                                o << ';' << p.offset << '@' << p.quarterTones;
                            o << "|pm=" << e.palmMute << "|dead=" << e.deadNote << "|lr=" << e.letRing
                              << "|vib=" << static_cast<int>(e.vibrato) << "|har=" << static_cast<int>(e.harmonic)
                              << '@' << e.harmonicFret << "|acc=" << e.staccato << e.heavyAccent << e.accent << e.tenuto
                              << "|ghost=" << e.ghost << "|tap=" << e.tapped << e.leftHandTapped
                              << "|trill=" << e.trillMidi << "|orn=" << static_cast<int>(e.ornament) << '\n';
                        }
                    }
                }
            }
        }
    }

    for (const auto& mb : score.masterBars)
    {
        o << "masterbar|" << mb.timeSig.numerator << '/' << mb.timeSig.denominator
          << "|key=" << mb.keySig.accidentalCount << mb.keySig.minor << "|rs=" << mb.repeatStart
          << "|re=" << mb.repeatEndCount << "|alt=" << mb.alternateEndingsMask
          << "|feel=" << static_cast<int>(mb.tripletFeel) << "|targets=";
        for (const auto t : mb.targets)
            o << static_cast<int>(t) << ',';
        o << "|jumps=";
        for (const auto j : mb.jumps)
            o << static_cast<int>(j) << ',';
        if (mb.section)
            o << "|section=" << mb.section->letter << ':' << mb.section->text;
        o << "|beams=";
        for (const int g : mb.beamGroups)
            o << g << ',';
        o << '/' << mb.beamGroupUnit << "|ferm=";
        for (const auto& f : mb.fermatas)
            o << static_cast<int>(f.type) << '@' << frac(f.offsetQuarters) << ',';
        o << '\n';
    }

    for (const auto& t : score.tempos)
        o << "tempo|" << t.barIndex << '|' << t.positionRatio << '|' << t.bpmQuarter << '|' << t.referenceUnitRaw << '|'
          << t.linear << '\n';
    if (const auto& bt = score.backingTrack)
        o << "backing|" << bt->enabled << '|' << static_cast<int>(bt->source) << '|' << bt->assetId << '|'
          << bt->framePadding << '|' << bt->semitones << '|' << bt->cents << '|' << bt->solo << '|' << bt->embeddedFilePath
          << '\n';
    for (const auto& sp : score.syncPoints)
        o << "sync|" << sp.barIndex << '|' << sp.positionRatio << '|' << sp.barOccurrence << '|' << sp.frameOffset << '|'
          << sp.modifiedTempo.value_or(-1.0) << '|' << sp.originalTempo.value_or(-1.0) << '\n';
    return o.str();
}

/** The text repeated count times. */
inline std::string repeated(const std::string& text, std::size_t count)
{
    std::string out;
    out.reserve(text.size() * count);
    for (std::size_t i = 0; i < count; ++i)
        out += text;
    return out;
}

/** Minimal GPIF document whose sections can be replaced one by one. */
struct GpifBuilder
{
    std::string title = "test";
    std::string automations;
    std::string tracks = "<Track id=\"0\"><Name>G</Name><InstrumentSet><Type>steelGuitar</Type></InstrumentSet>"
                         "<Staves><Staff><Properties><Property name=\"Tuning\"><Pitches>40 45 50 55 59 64</Pitches>"
                         "</Property></Properties></Staff></Staves></Track>";
    std::string masterBars = "<MasterBar><Time>4/4</Time><Bars>0</Bars></MasterBar>";
    std::string bars = "<Bar id=\"0\"><Clef>G2</Clef><Voices>0 -1 -1 -1</Voices></Bar>";
    std::string voices = "<Voice id=\"0\"><Beats>0 1 2 3</Beats></Voice>";
    std::string beats = "<Beat id=\"0\"><Rhythm ref=\"0\"/><Notes>0</Notes></Beat>"
                        "<Beat id=\"1\"><Rhythm ref=\"0\"/><Notes>1</Notes></Beat>"
                        "<Beat id=\"2\"><Rhythm ref=\"0\"/></Beat>"
                        "<Beat id=\"3\"><Rhythm ref=\"0\"/><Notes>0 1</Notes></Beat>";
    std::string notes = note(0, 3, 0) + note(1, 3, 2);
    std::string rhythms = "<Rhythm id=\"0\"><NoteValue>Quarter</NoteValue></Rhythm>";
    /** Extra children of the root (for example BackingTrack and Assets), placed after the master track. */
    std::string extraRoot;

    static std::string note(int id, int string, int fret)
    {
        return "<Note id=\"" + std::to_string(id) + "\"><Properties><Property name=\"String\"><String>" +
               std::to_string(string) + "</String></Property><Property name=\"Fret\"><Fret>" + std::to_string(fret) +
               "</Fret></Property></Properties></Note>";
    }

    std::string str() const
    {
        return "<?xml version=\"1.0\" encoding=\"utf-8\"?><GPIF><GPVersion>8.1.5</GPVersion>"
               "<Score><Title><![CDATA[" +
               title + "]]></Title></Score><MasterTrack><Tracks>0</Tracks><Automations>" + automations +
               "</Automations></MasterTrack>" + extraRoot + "<Tracks>" + tracks + "</Tracks><MasterBars>" + masterBars +
               "</MasterBars><Bars>" + bars + "</Bars><Voices>" + voices + "</Voices><Beats>" + beats +
               "</Beats><Notes>" + notes + "</Notes><Rhythms>" + rhythms + "</Rhythms></GPIF>";
    }
};

} // namespace tss::test
