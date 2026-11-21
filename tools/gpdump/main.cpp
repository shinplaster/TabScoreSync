// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// gpdump: loads a Guitar Pro 7/8 (.gp) file with the core library and prints the resulting model
// as readable text. Developer tool for inspecting what the parser understood.
//
// Usage: gpdump <file.gp>
// Exit code: 0 on success, 1 when the file could not be loaded, 2 on a usage error.
//
// The path is read as Unicode on Windows (wmain; the narrow argv uses the ANSI code page and would
// mangle non-ASCII file names). This platform guard lives in tools/ only; the core stays portable.

#include "core/gpif/ScoreLoader.h"
#include "core/notation/StaffPosition.h"

#include <cstdint>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>

#include <juce_core/juce_core.h>

using namespace tss::core;

namespace
{

/**
 * Text taken from the file is printed with control characters escaped (a backslash, 'x' and two hex
 * digits; C1 controls as backslash, 'u00' and two hex digits), so that a score cannot inject
 * terminal escape sequences into the output.
 */
std::string esc(std::string_view text)
{
    static const char* const kHex = "0123456789abcdef";
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        const auto c = static_cast<unsigned char>(text[i]);
        const bool c1 = c == 0xC2 && i + 1 < text.size() && static_cast<unsigned char>(text[i + 1]) >= 0x80 &&
                        static_cast<unsigned char>(text[i + 1]) <= 0x9F;
        if (c < 0x20 || c == 0x7F)
        {
            out += "\\x";
            out += kHex[c >> 4];
            out += kHex[c & 0xF];
        }
        else if (c1)
        {
            const auto next = static_cast<unsigned char>(text[++i]);
            out += "\\u00";
            out += kHex[next >> 4];
            out += kHex[next & 0xF];
        }
        else
        {
            out += static_cast<char>(c);
        }
    }
    return out;
}

std::string fmt(const Rational& r)
{
    return std::to_string(r.numerator()) + "/" + std::to_string(r.denominator());
}

std::string fmtDouble(double v, int digits = 2)
{
    std::ostringstream out;
    out.setf(std::ios::fixed);
    out.precision(digits);
    out << v;
    return out.str();
}

const char* name(InstrumentKind k)
{
    switch (k)
    {
    case InstrumentKind::Guitar:
        return "guitar";
    case InstrumentKind::Bass:
        return "bass";
    case InstrumentKind::Drums:
        return "drums";
    case InstrumentKind::Other:
        return "other";
    }
    return "?";
}

const char* name(Dynamic d)
{
    switch (d)
    {
    case Dynamic::PPP:
        return "ppp";
    case Dynamic::PP:
        return "pp";
    case Dynamic::P:
        return "p";
    case Dynamic::MP:
        return "mp";
    case Dynamic::MF:
        return "mf";
    case Dynamic::F:
        return "f";
    case Dynamic::FF:
        return "ff";
    case Dynamic::FFF:
        return "fff";
    }
    return "?";
}

const char* name(Clef c)
{
    switch (c)
    {
    case Clef::Neutral:
        return "Neutral";
    case Clef::G2:
        return "G2";
    case Clef::F4:
        return "F4";
    case Clef::C3:
        return "C3";
    case Clef::C4:
        return "C4";
    }
    return "?";
}

const char* name(DirectionTarget t)
{
    switch (t)
    {
    case DirectionTarget::Coda:
        return "Coda";
    case DirectionTarget::DoubleCoda:
        return "DoubleCoda";
    case DirectionTarget::Segno:
        return "Segno";
    case DirectionTarget::SegnoSegno:
        return "SegnoSegno";
    case DirectionTarget::Fine:
        return "Fine";
    }
    return "?";
}

const char* name(DirectionJump j)
{
    switch (j)
    {
    case DirectionJump::DaCapo:
        return "DaCapo";
    case DirectionJump::DaCapoAlCoda:
        return "DaCapoAlCoda";
    case DirectionJump::DaCapoAlDoubleCoda:
        return "DaCapoAlDoubleCoda";
    case DirectionJump::DaCapoAlFine:
        return "DaCapoAlFine";
    case DirectionJump::DaSegno:
        return "DaSegno";
    case DirectionJump::DaSegnoAlCoda:
        return "DaSegnoAlCoda";
    case DirectionJump::DaSegnoAlDoubleCoda:
        return "DaSegnoAlDoubleCoda";
    case DirectionJump::DaSegnoAlFine:
        return "DaSegnoAlFine";
    case DirectionJump::DaSegnoSegno:
        return "DaSegnoSegno";
    case DirectionJump::DaSegnoSegnoAlCoda:
        return "DaSegnoSegnoAlCoda";
    case DirectionJump::DaSegnoSegnoAlDoubleCoda:
        return "DaSegnoSegnoAlDoubleCoda";
    case DirectionJump::DaSegnoSegnoAlFine:
        return "DaSegnoSegnoAlFine";
    case DirectionJump::DaCoda:
        return "DaCoda";
    case DirectionJump::DaDoubleCoda:
        return "DaDoubleCoda";
    }
    return "?";
}

const char* name(TripletFeel f)
{
    switch (f)
    {
    case TripletFeel::None:
        return "None";
    case TripletFeel::Triplet8th:
        return "Triplet8th";
    case TripletFeel::Triplet16th:
        return "Triplet16th";
    case TripletFeel::Dotted8th:
        return "Dotted8th";
    case TripletFeel::Dotted16th:
        return "Dotted16th";
    case TripletFeel::Scottish8th:
        return "Scottish8th";
    case TripletFeel::Scottish16th:
        return "Scottish16th";
    }
    return "?";
}

const char* name(BendKind k)
{
    switch (k)
    {
    case BendKind::None:
        return "none";
    case BendKind::Bend:
        return "bend";
    case BendKind::BendRelease:
        return "bend-release";
    case BendKind::PreBend:
        return "pre-bend";
    case BendKind::PreBendRelease:
        return "pre-bend-release";
    case BendKind::Custom:
        return "custom";
    }
    return "?";
}

const char* name(HarmonicType h)
{
    switch (h)
    {
    case HarmonicType::None:
        return "none";
    case HarmonicType::Natural:
        return "natural";
    case HarmonicType::Artificial:
        return "artificial";
    case HarmonicType::Pinch:
        return "pinch";
    case HarmonicType::Tap:
        return "tap";
    case HarmonicType::Semi:
        return "semi";
    case HarmonicType::Feedback:
        return "feedback";
    }
    return "?";
}

std::string effectsText(const Note& n)
{
    std::string out;
    const auto add = [&out](const std::string& s) { out += out.empty() ? s : (", " + s); };
    switch (n.tie)
    {
    case TieState::Origin:
        add("tie-origin");
        break;
    case TieState::Destination:
        add("tie-destination");
        break;
    case TieState::Both:
        add("tie-both");
        break;
    case TieState::None:
        break;
    }
    const auto& e = n.effects;
    if (e.hammerOnOrigin)
        add("hopo-origin");
    if (e.hammerOnDestination)
        add("hopo-destination");
    if (e.slides & SlideFlag::kShift)
        add("slide-shift");
    if (e.slides & SlideFlag::kLegato)
        add("slide-legato");
    if (e.slides & SlideFlag::kOutDown)
        add("slide-out-down");
    if (e.slides & SlideFlag::kOutUp)
        add("slide-out-up");
    if (e.slides & SlideFlag::kInFromBelow)
        add("slide-in-below");
    if (e.slides & SlideFlag::kInFromAbove)
        add("slide-in-above");
    if (e.bendKind != BendKind::None)
    {
        std::string s = std::string("bend:") + name(e.bendKind) + "[";
        for (std::size_t i = 0; i < e.bendPoints.size(); ++i)
            s += (i ? " " : "") + fmtDouble(e.bendPoints[i].offset) + "@" + fmtDouble(e.bendPoints[i].quarterTones, 1);
        add(s + "]");
    }
    if (e.palmMute)
        add("palm-mute");
    if (e.deadNote)
        add("dead");
    if (e.letRing)
        add("let-ring");
    if (e.vibrato == Vibrato::Slight)
        add("vibrato-slight");
    if (e.vibrato == Vibrato::Wide)
        add("vibrato-wide");
    if (e.harmonic != HarmonicType::None)
        add(std::string("harmonic:") + name(e.harmonic) + "@" + fmtDouble(e.harmonicFret, 1));
    if (e.staccato)
        add("staccato");
    if (e.accent)
        add("accent");
    if (e.heavyAccent)
        add("heavy-accent");
    if (e.tenuto)
        add("tenuto");
    if (e.ghost)
        add("ghost");
    if (e.tapped)
        add("tapped");
    if (e.leftHandTapped)
        add("left-hand-tapped");
    if (e.trillMidi > 0)
        add("trill:" + std::to_string(e.trillMidi));
    if (e.ornament != Ornament::None)
    {
        static const char* const kOrnaments[] = {"", "turn", "inverted-turn", "upper-mordent", "lower-mordent"};
        add(std::string("ornament:") + kOrnaments[static_cast<int>(e.ornament)]);
    }
    if ((e.slides & SlideFlag::kPickScrapeDown) != 0)
        add("pick-scrape-down");
    if ((e.slides & SlideFlag::kPickScrapeUp) != 0)
        add("pick-scrape-up");
    return out;
}

void dumpMasterBar(std::ostream& out, int index, const MasterBar& mb)
{
    out << "  Bar " << (index + 1) << ": " << mb.timeSig.numerator << "/" << mb.timeSig.denominator
        << " key=" << mb.keySig.accidentalCount << (mb.keySig.minor ? " minor" : " major");
    if (mb.repeatStart)
        out << " | repeat-start";
    if (mb.repeatEndCount > 0)
        out << " | repeat-end x" << mb.repeatEndCount;
    if (mb.alternateEndingsMask != 0)
    {
        out << " | endings";
        for (int k = 0; k < 32; ++k)
            if (mb.alternateEndingsMask & (std::uint32_t{1} << k))
                out << " " << (k + 1);
    }
    for (const auto t : mb.targets)
        out << " | target " << name(t);
    for (const auto j : mb.jumps)
        out << " | jump " << name(j);
    if (mb.section)
        out << " | section " << esc(mb.section->letter) << " \"" << esc(mb.section->text) << "\"";
    if (mb.tripletFeel != TripletFeel::None)
        out << " | feel " << name(mb.tripletFeel);
    if (!mb.beamGroups.empty())
    {
        out << " | beams ";
        for (std::size_t i = 0; i < mb.beamGroups.size(); ++i)
            out << (i ? "+" : "") << mb.beamGroups[i];
        out << " /" << mb.beamGroupUnit;
    }
    for (const auto& f : mb.fermatas)
        out << " | fermata " << (f.type == FermataType::Short ? "short" : (f.type == FermataType::Medium ? "medium" : "long"))
            << " @" << fmt(f.offsetQuarters) << " quarters";
    out << "\n";
}

void dumpBar(std::ostream& out, const Track& track, const Bar& bar)
{
    for (std::size_t v = 0; v < bar.voices.size(); ++v)
    {
        out << "      voice " << (v + 1) << ":\n";
        for (const auto& beat : bar.voices[v].beats)
        {
            out << "        @" << fmt(beat.start) << " d=" << fmt(beat.duration);
            if (beat.dots > 0)
                out << " dots=" << beat.dots;
            if (beat.tupletNumerator != beat.tupletDenominator)
                out << " tuplet=" << beat.tupletNumerator << ":" << beat.tupletDenominator;
            if (beat.grace == GraceType::BeforeBeat)
                out << " grace(before)";
            if (beat.grace == GraceType::OnBeat)
                out << " grace(on)";
            if (!beat.effects.text.empty())
                out << " text=\"" << esc(beat.effects.text) << "\"";
            out << " dyn=" << name(beat.dynamic);
            if (beat.effects.tremoloSlashes > 0)
                out << " tremolo=" << beat.effects.tremoloSlashes;
            if (beat.effects.brush != StrokeDirection::None)
                out << " brush=" << (beat.effects.brush == StrokeDirection::Up ? "up" : "down");
            if (beat.effects.arpeggio != StrokeDirection::None)
                out << " arpeggio=" << (beat.effects.arpeggio == StrokeDirection::Up ? "up" : "down");
            if (beat.effects.pickStroke != StrokeDirection::None)
                out << " pick=" << (beat.effects.pickStroke == StrokeDirection::Up ? "up" : "down");
            if (beat.effects.slapped)
                out << " slap";
            if (beat.effects.popped)
                out << " pop";
            if (const auto& w = beat.effects.whammy)
                out << " whammy=" << fmtDouble(w->originValue, 0) << "@" << fmtDouble(w->originOffset, 0) << ","
                    << fmtDouble(w->middleValue, 0) << "@" << fmtDouble(w->middleOffset1, 0) << "-"
                    << fmtDouble(w->middleOffset2, 0) << "," << fmtDouble(w->destinationValue, 0) << "@"
                    << fmtDouble(w->destinationOffset, 0);
            if (beat.effects.wah != WahKind::None)
                out << (beat.effects.wah == WahKind::Open ? " wah=open" : " wah=closed");
            if (beat.effects.rasgueado)
                out << " rasgueado";
            if (beat.effects.golpe != GolpeKind::None)
                out << (beat.effects.golpe == GolpeKind::Finger ? " golpe=finger" : " golpe=thumb");
            if (beat.effects.deadSlapped)
                out << " dead-slap";
            if (beat.effects.hairpin != HairpinKind::None)
                out << (beat.effects.hairpin == HairpinKind::Crescendo ? " hairpin=cresc" : " hairpin=decresc");
            if (beat.effects.fade != FadeKind::None)
                out << (beat.effects.fade == FadeKind::FadeIn    ? " fade=in"
                        : beat.effects.fade == FadeKind::FadeOut ? " fade=out"
                                                                 : " fade=swell");
            if (beat.isRest)
                out << "  rest";
            for (const auto& note : beat.notes)
            {
                if (track.instrument == InstrumentKind::Drums)
                    out << "  [art " << note.articulation << " midi " << note.midiPitch;
                else
                    out << "  [s" << note.string << " f" << note.fret << " midi " << note.midiPitch;
                if (note.writtenPitch)
                    out << " w=" << spelledPitchName(*note.writtenPitch);
                const auto fx = effectsText(note);
                if (!fx.empty())
                    out << " {" << fx << "}";
                out << "]";
            }
            out << "\n";
        }
    }
}

void dump(std::ostream& out, const ScoreModel& score)
{
    const auto& meta = score.metadata;
    out << "Title: " << esc(meta.title) << "\n";
    if (!meta.artist.empty())
        out << "Artist: " << esc(meta.artist) << "\n";
    if (!meta.album.empty())
        out << "Album: " << esc(meta.album) << "\n";
    out << "Format version: " << esc(meta.formatVersion) << "\n\n";

    out << "Tracks (" << score.tracks.size() << "):\n";
    for (std::size_t t = 0; t < score.tracks.size(); ++t)
    {
        const auto& track = score.tracks[t];
        out << "  [" << (t + 1) << "] \"" << esc(track.name) << "\" (" << esc(track.shortName)
            << ") kind=" << name(track.instrument) << " staves=" << track.staves.size() << " capo=" << track.capo;
        if (track.partFlags)
            out << " partFlags=0x" << std::hex << static_cast<int>(*track.partFlags) << std::dec;
        if (!track.tuningMidi.empty())
        {
            out << " tuning(high->low)=";
            for (std::size_t i = 0; i < track.tuningMidi.size(); ++i)
                out << (i ? " " : "") << track.tuningMidi[i];
        }
        if (track.transposeChromatic != 0 || track.transposeOctave != 0)
            out << " transpose=" << track.transposeChromatic << "/" << track.transposeOctave;
        if (track.instrument == InstrumentKind::Drums)
            out << " articulations=" << track.articulationMidi.size();
        out << "\n";
    }

    out << "\nTempo changes (" << score.tempos.size() << "):\n";
    for (const auto& t : score.tempos)
        out << "  bar " << (t.barIndex + 1) << " pos " << fmtDouble(t.positionRatio) << ": "
            << fmtDouble(t.bpmQuarter, 1) << " bpm (quarter), unit code " << t.referenceUnitRaw
            << (t.linear ? ", linear to next" : "") << "\n";

    out << "\nMaster bars (" << score.masterBars.size() << "):\n";
    for (std::size_t m = 0; m < score.masterBars.size(); ++m)
    {
        dumpMasterBar(out, static_cast<int>(m), score.masterBars[m]);
        for (std::size_t t = 0; t < score.tracks.size(); ++t)
        {
            const auto& track = score.tracks[t];
            for (std::size_t s = 0; s < track.staves.size(); ++s)
            {
                if (m >= track.staves[s].bars.size())
                    continue;
                const auto& bar = track.staves[s].bars[m];
                out << "    track " << (t + 1) << " \"" << esc(track.name) << "\" staff " << (s + 1) << " clef "
                    << name(bar.clef) << "\n";
                dumpBar(out, track, bar);
            }
        }
    }
}

int run(const juce::File& file)
{
    const auto result = loadScore(file);

    std::ostringstream out;
    if (result.ok())
        dump(out, *result.score);
    else
        out << "ERROR " << toString(result.error) << ": " << esc(result.message) << "\n";

    out << "\nWarnings (" << result.warnings.size() << "):\n";
    for (const auto& w : result.warnings)
        out << "  - " << esc(w) << "\n";

    std::cout << out.str();
    return result.ok() ? 0 : 1;
}

} // namespace

#if JUCE_WINDOWS
int wmain(int argc, wchar_t** argv)
{
    if (argc != 2)
    {
        std::cerr << "usage: gpdump <file.gp>\n";
        return 2;
    }
    return run(juce::File::getCurrentWorkingDirectory().getChildFile(juce::String(argv[1])));
}
#else
int main(int argc, char** argv)
{
    if (argc != 2)
    {
        std::cerr << "usage: gpdump <file.gp>\n";
        return 2;
    }
    return run(juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[1])));
}
#endif
