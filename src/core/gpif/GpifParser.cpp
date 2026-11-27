// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/gpif/GpifParser.h"

#include "core/gpif/ParseDiagnostics.h"
#include "core/gpif/Utf8Text.h"
#include "core/gpif/XmlPrescan.h"
#include "core/text/ParseInteger.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <map>
#include <new>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include <juce_core/juce_core.h>

namespace tss::core
{

namespace
{

// GPIF property/XProperty identifiers.
constexpr std::int64_t kXPropBeamUnit = 1124139010;
constexpr std::int64_t kXPropBeamGroupFirst = 1124139264; // sizes of the groups: first id + k
constexpr std::int64_t kXPropBeamGroupCount = 64;

constexpr int kMaxFret = 127;
constexpr int kMaxCapo = 36;
constexpr int kMaxDots = 4;
constexpr int kMaxTuplet = 99;
constexpr int kMaxRepeatCount = 999;
constexpr int kMaxArticulations = 4096;
constexpr double kMaxBpm = 10000.0;
// Written pitches (standard notation). GPIF octaves count one higher than the scientific ones used by the model;
// MIDI 0..127 spans GPIF octaves 0..10, and a transposed staff can reach a little beyond that.
constexpr int kMinGpifOctave = -1;
constexpr int kMaxGpifOctave = 11;
constexpr int kMaxTransposeChromatic = 48;
constexpr int kMaxTransposeOctave = 4;

// ---------------------------------------------------------------------------------------------
// Text helpers
// ---------------------------------------------------------------------------------------------

bool isSpace(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

std::string_view trimView(std::string_view s)
{
    while (!s.empty() && isSpace(s.front()))
        s.remove_prefix(1);
    while (!s.empty() && isSpace(s.back()))
        s.remove_suffix(1);
    return s;
}

/** Parses a whole decimal integer; saturates instead of overflowing. nullopt when not a number. */
std::optional<std::int64_t> parseInteger(std::string_view s)
{
    return parseDecimalInteger(s);
}

/** Integer clamped to the int range; nullopt when not a number. */
std::optional<int> parseInt(std::string_view s)
{
    const auto v = parseInteger(s);
    if (!v)
        return std::nullopt;
    constexpr std::int64_t kLow = std::numeric_limits<int>::min();
    constexpr std::int64_t kHigh = std::numeric_limits<int>::max();
    return static_cast<int>(std::clamp(*v, kLow, kHigh));
}

/**
 * Finite floating point number in plain decimal or scientific notation. Degenerate tokens such as
 * "e", "-", "." or "1e" are rejected (nullopt), as are "nan" and "inf".
 */
std::optional<double> parseNumber(std::string_view s)
{
    s = trimView(s);
    if (s.empty() || s.size() > 64)
        return std::nullopt;

    std::size_t i = 0;
    const auto digits = [&]
    {
        std::size_t count = 0;
        while (i < s.size() && s[i] >= '0' && s[i] <= '9')
        {
            ++i;
            ++count;
        }
        return count;
    };

    if (s[i] == '-' || s[i] == '+')
        ++i;
    std::size_t mantissaDigits = digits();
    if (i < s.size() && s[i] == '.')
    {
        ++i;
        mantissaDigits += digits();
    }
    if (mantissaDigits == 0)
        return std::nullopt;
    if (i < s.size() && (s[i] == 'e' || s[i] == 'E'))
    {
        ++i;
        if (i < s.size() && (s[i] == '-' || s[i] == '+'))
            ++i;
        if (digits() == 0)
            return std::nullopt;
    }
    if (i != s.size())
        return std::nullopt;

    const double v = juce::String(juce::CharPointer_UTF8(std::string(s).c_str())).getDoubleValue();
    if (!std::isfinite(v))
        return std::nullopt;
    return v;
}

/** Calls f(token) for every whitespace-separated token; stops when f returns false. */
template<typename F> void forEachToken(std::string_view text, F&& f)
{
    std::size_t i = 0;
    const std::size_t n = text.size();
    while (i < n)
    {
        while (i < n && isSpace(text[i]))
            ++i;
        const std::size_t start = i;
        while (i < n && !isSpace(text[i]))
            ++i;
        if (i > start && !f(text.substr(start, i - start)))
            return;
    }
}

std::string lowerAscii(std::string s)
{
    for (auto& c : s)
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    return s;
}

/** The tag name of an element as a view into the element's own string (no copy; valid while the element lives). */
std::string_view tagOf(const juce::XmlElement& e)
{
    const juce::String& name = e.getTagName();
    return std::string_view(name.toRawUTF8(), name.getNumBytesAsUTF8());
}

std::string textOf(const juce::XmlElement* e)
{
    if (e == nullptr)
        return {};
    return sanitizeUtf8(std::string(trimView(e->getAllSubText().toStdString())));
}

std::string childText(const juce::XmlElement& parent, const char* name)
{
    return textOf(parent.getChildByName(name));
}

/** childText cut to at most maxBytes (file-controlled text must not be copied around unbounded). */
std::string limitedChildText(const juce::XmlElement& parent, const char* name, std::size_t maxBytes)
{
    return truncateUtf8(childText(parent, name), maxBytes);
}

/** Text of an element as raw (unsanitized) UTF-8; only for lists of numbers. */
class RawText
{
public:
    explicit RawText(const juce::XmlElement* e)
        : text(e != nullptr ? e->getAllSubText() : juce::String())
    {
    }

    std::string_view view() const
    {
        return std::string_view(text.toRawUTF8(), text.getNumBytesAsUTF8());
    }

private:
    juce::String text;
};

bool attributeIsTrue(const juce::XmlElement& e, const char* name)
{
    return lowerAscii(std::string(trimView(e.getStringAttribute(name).toStdString()))) == "true";
}

// ---------------------------------------------------------------------------------------------
// Intermediate tables (pass 1). References between them are resolved to pointers while they are
// read, so pass 2 never has to look anything up or deal with unknown ids.
// ---------------------------------------------------------------------------------------------

struct RhythmDef
{
    Rational noteValue = Rational(1, 4);
    int dots = 0;
    int tupletNum = 1;
    int tupletDen = 1;
    Rational duration = Rational(1, 4);
};

struct NoteDef
{
    int id = 0;
    std::optional<int> gpifString; // 0-based from the LOWEST string
    std::optional<int> fret;
    std::optional<int> midi;
    int articulation = 0;
    TieState tie = TieState::None;
    NoteEffects effects;
    std::optional<SpelledPitch> written; // TransposedPitch, already validated
};

struct BeatDef
{
    int id = 0;
    const RhythmDef* rhythm = nullptr; // nullptr: unresolvable, the beat is unusable
    std::vector<const NoteDef*> notes;
    GraceType grace = GraceType::None;
    Dynamic dynamic = Dynamic::F;
    std::string text; // already cut to GpifParser::kMaxFreeTextBytes
    BeatEffects effects; // everything but the text (which is `text`)
    StemHint stem = StemHint::None;
};

struct VoiceDef
{
    int id = 0;
    std::vector<const BeatDef*> beats; // only usable beats
};

struct BarDef
{
    int id = 0;
    Clef clef = Clef::G2;
    SimileMark simile = SimileMark::None;
    std::vector<const VoiceDef*> voices; // nullptr: unused slot
};

struct StaffDef
{
    std::vector<int> tuningLowestFirst; // as in GPIF; empty when absent or all zero
    int capo = 0;
};

struct TrackDef
{
    int id = 0;
    std::string name;
    std::string shortName;
    InstrumentKind kind = InstrumentKind::Other;
    std::string instrumentType; // InstrumentSet/Type as written
    bool tabCapable = true;     // see classifyInstrument
    std::vector<int> articulationMidi;
    std::vector<DrumArticulation> drumKit; // parallel to articulationMidi
    std::vector<StaffDef> staves;
    int transposeChromatic = 0;
    int transposeOctave = 0;
};

struct TempoDef
{
    int bar = 0;
    double position = 0.0;
    double bpmQuarter = 120.0;
    int unitRaw = 2;
    bool linear = false;
    bool visible = true;
};

// ---------------------------------------------------------------------------------------------
// Value mappers
// ---------------------------------------------------------------------------------------------

constexpr int kMaxStaffLine = 64; // GPIF StaffLine of a drum articulation is clamped to +-kMaxStaffLine
constexpr std::size_t kMaxElementTypeBytes = 32; // GPIF Element/Type of a drum kit ("snare", "hiHat", ...)

std::optional<DrumNotehead> drumNoteheadFromName(const std::string& name)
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
    return std::nullopt;
}

std::optional<DrumTechniqueSymbol> drumTechniqueSymbolFromName(const std::string& name)
{
    static const std::pair<const char*, DrumTechniqueSymbol> kNames[] = {
        {"pictEdgeOfCymbal", DrumTechniqueSymbol::EdgeOfCymbal},
        {"articStaccatoAbove", DrumTechniqueSymbol::StaccatoAbove},
        {"noteheadParenthesis", DrumTechniqueSymbol::Parenthesis},
        {"guitarGolpe", DrumTechniqueSymbol::Golpe},
        {"stringsUpBow", DrumTechniqueSymbol::UpBow},
        {"stringsDownBow", DrumTechniqueSymbol::DownBow},
    };
    if (name.empty())
        return DrumTechniqueSymbol::None;
    for (const auto& [text, value] : kNames)
        if (name == text)
            return value;
    return std::nullopt;
}

std::optional<Rational> noteValueFromName(const std::string& name)
{
    if (name == "Whole")
        return Rational(1, 1);
    if (name == "Half")
        return Rational(1, 2);
    if (name == "Quarter")
        return Rational(1, 4);
    if (name == "Eighth")
        return Rational(1, 8);
    if (name == "16th")
        return Rational(1, 16);
    if (name == "32nd")
        return Rational(1, 32);
    if (name == "64th")
        return Rational(1, 64);
    if (name == "128th")
        return Rational(1, 128);
    if (name == "256th")
        return Rational(1, 256);
    return std::nullopt;
}

std::optional<Dynamic> dynamicFromName(const std::string& name)
{
    static const std::pair<const char*, Dynamic> kTable[] = {
        {"PPP", Dynamic::PPP}, {"PP", Dynamic::PP}, {"P", Dynamic::P},   {"MP", Dynamic::MP},
        {"MF", Dynamic::MF},   {"F", Dynamic::F},   {"FF", Dynamic::FF}, {"FFF", Dynamic::FFF}};
    for (const auto& [text, value] : kTable)
        if (name == text)
            return value;
    return std::nullopt;
}

std::optional<Clef> clefFromName(const std::string& name)
{
    if (name == "G2")
        return Clef::G2;
    if (name == "F4")
        return Clef::F4;
    if (name == "C3")
        return Clef::C3;
    if (name == "C4")
        return Clef::C4;
    if (name == "Neutral")
        return Clef::Neutral;
    return std::nullopt;
}

/**
 * Alteration of a GPIF Accidental element. "" (no accidental) is 0. The spellings other than the empty string and
 * "#" are expected but not verified against Guitar Pro; anything else is rejected (nullopt).
 */
std::optional<int> alterFromAccidentalText(const std::string& text)
{
    const std::string lower = lowerAscii(text);
    if (lower.empty() || lower == "n" || lower == "natural")
        return 0;
    if (text == "#" || lower == "sharp" || text == "\xE2\x99\xAF")
        return 1;
    if (text == "b" || lower == "flat" || text == "\xE2\x99\xAD")
        return -1;
    if (lower == "x" || text == "##" || lower == "doublesharp")
        return 2;
    if (text == "bb" || lower == "doubleflat")
        return -2;
    return std::nullopt;
}

std::optional<KeySpelling> keySpellingFromName(const std::string& name)
{
    if (name == "Sharps")
        return KeySpelling::Sharps;
    if (name == "Flats")
        return KeySpelling::Flats;
    return std::nullopt;
}

std::optional<TripletFeel> tripletFeelFromName(const std::string& name)
{
    if (name == "None")
        return TripletFeel::None;
    if (name == "Triplet8th")
        return TripletFeel::Triplet8th;
    if (name == "Triplet16th")
        return TripletFeel::Triplet16th;
    if (name == "Dotted8th")
        return TripletFeel::Dotted8th;
    if (name == "Dotted16th")
        return TripletFeel::Dotted16th;
    if (name == "Scottish8th")
        return TripletFeel::Scottish8th;
    if (name == "Scottish16th")
        return TripletFeel::Scottish16th;
    return std::nullopt;
}

std::optional<DirectionTarget> targetFromName(const std::string& name)
{
    if (name == "Coda")
        return DirectionTarget::Coda;
    if (name == "DoubleCoda")
        return DirectionTarget::DoubleCoda;
    if (name == "Segno")
        return DirectionTarget::Segno;
    if (name == "SegnoSegno")
        return DirectionTarget::SegnoSegno;
    if (name == "Fine")
        return DirectionTarget::Fine;
    return std::nullopt;
}

std::optional<DirectionJump> jumpFromName(const std::string& name)
{
    static const std::pair<const char*, DirectionJump> kTable[] = {
        {"DaCapo", DirectionJump::DaCapo},
        {"DaCapoAlCoda", DirectionJump::DaCapoAlCoda},
        {"DaCapoAlDoubleCoda", DirectionJump::DaCapoAlDoubleCoda},
        {"DaCapoAlFine", DirectionJump::DaCapoAlFine},
        {"DaSegno", DirectionJump::DaSegno},
        {"DaSegnoAlCoda", DirectionJump::DaSegnoAlCoda},
        {"DaSegnoAlDoubleCoda", DirectionJump::DaSegnoAlDoubleCoda},
        {"DaSegnoAlFine", DirectionJump::DaSegnoAlFine},
        {"DaSegnoSegno", DirectionJump::DaSegnoSegno},
        {"DaSegnoSegnoAlCoda", DirectionJump::DaSegnoSegnoAlCoda},
        {"DaSegnoSegnoAlDoubleCoda", DirectionJump::DaSegnoSegnoAlDoubleCoda},
        {"DaSegnoSegnoAlFine", DirectionJump::DaSegnoSegnoAlFine},
        {"DaCoda", DirectionJump::DaCoda},
        {"DaDoubleCoda", DirectionJump::DaDoubleCoda}};
    for (const auto& [text, value] : kTable)
        if (name == text)
            return value;
    return std::nullopt;
}

/** What the instrument type of a track says: its kind and whether tablature makes sense for it. */
struct InstrumentClass
{
    InstrumentKind kind = InstrumentKind::Other;
    /** False for an instrument that is known not to be fretted: its tuning, string and fret (if any) are placeholders. */
    bool tabCapable = true;
};

/**
 * Classifies the InstrumentSet/Type of a track by Guitar Pro 8's own taxonomy (the types of its instrument library), by exact
 * name. The fretted ("stringed") types may show a tablature; every other known type is a pitched instrument that does not: Guitar
 * Pro and alphaTab write a dummy guitar tuning and string / fret numbers on the staves of a piano, so a tuning alone does not
 * make a track a tab track. A type that is not in the list (an older or odd file) keeps the previous behaviour: a name that
 * mentions drums or percussion is a drum kit, the tuning of the track decides about the tablature.
 */
InstrumentClass classifyInstrument(const std::string& setType)
{
    static constexpr const char* kBassTypes[] = {"acousticbass", "electricbass", "fretlessbass", "synthbass", "uprightbass"};
    static constexpr const char* kFrettedTypes[] = {"banjo",       "electricguitar",  "electricsitar", "mandolin",
                                                    "nylonguitar", "resonatorguitar", "steelguitar",   "ukulele"};
    static constexpr const char* kUnfrettedTypes[] = {
        "accordion",       "bandoneon",        "bagpipe",         "frenchhorn",
        "flugelhorn",     "trombone",        "trumpet",          "tuba",             "bassoon",         "bottlebow",
        "clarinet",       "contrabassoon",   "electricorgan",    "harmonica",        "englishhorn",     "oboe",
        "pipeorgan",      "saxophone",       "vocal",            "voice",            "choir",           "flute",
        "recorder",       "piccolo",         "acousticpiano",    "electricpiano",    "harp",            "harpsichord",
        "basssynthesizer", "brasssynthesizer",
        "keysynthesizer", "leadsynthesizer", "padsynthesizer",   "seqsynthesizer",   "mellotronbrass",  "mellotroncello",
        "mellotronchoir", "mellotronflute",  "mellotronstrings", "mellotronviolas",  "celesta",         "vibraphone",
        "xylophone",      "timpani"};
    // Unpitched percussion (Guitar Pro 8's idiophone and membranophone groups, and single kit pieces): drawn like a drum kit.
    static constexpr const char* kPercussionTypes[] = {
        "unpitched", "drumkit",    "agogo",      "belltree",      "bongo",      "cabasa",    "castanets", "claves",
        "cowbell",   "guiro",      "piatti",     "handclap",      "jinglebell", "maraca",    "reversecymbal",
        "shaker",    "tinkelbell", "triangle",   "vibraslap",     "whistle",    "woodblock", "cymbal",    "china",
        "crash",     "hihat",      "ride",       "splash",        "conga",      "cuica",     "grancassa", "melodictom",
        "surdo",     "synthdrum",  "taikodrum",  "tambourine",    "timbale",    "drum",      "kickdrum",  "snare"};
    const std::string t = lowerAscii(setType);
    const auto isOneOf = [&](const auto& names)
    {
        for (const char* name : names)
            if (t == name)
                return true;
        return false;
    };
    if (isOneOf(kBassTypes))
        return {InstrumentKind::Bass, true};
    if (isOneOf(kFrettedTypes))
        return {t.find("guitar") != std::string::npos ? InstrumentKind::Guitar : InstrumentKind::Other, true};
    if (isOneOf(kUnfrettedTypes))
        return {InstrumentKind::Other, false};
    // Bowed strings have a real tuning (Guitar Pro can show a tablature for them), and "pitched" is a generic category name: the
    // tuning decides about the tablature, but the name must not make them a bass ("contrabass").
    static constexpr const char* kTuningDecidesTypes[] = {"pitched", "cello", "contrabass", "viola", "violin"};
    if (isOneOf(kTuningDecidesTypes))
        return {InstrumentKind::Other, true};
    if (isOneOf(kPercussionTypes))
        return {InstrumentKind::Drums, true};
    // Not a known type: the name decides the kind as before, and the tuning decides about the tablature.
    if (t.find("drum") != std::string::npos || t.find("percussion") != std::string::npos)
        return {InstrumentKind::Drums, true};
    if (t.find("bass") != std::string::npos)
        return {InstrumentKind::Bass, true};
    if (t.find("guitar") != std::string::npos)
        return {InstrumentKind::Guitar, true};
    return {InstrumentKind::Other, true};
}

/**
 * Converts the AlternateEndings text of a master bar into a pass mask.
 *
 * The encoding is a space-separated list of 1-based pass numbers: "1 2" is a bracket that covers
 * the first and the second pass. CONFIRMED with a fixture saved by Guitar Pro 8 (8.1.5,
 * alternate_endings.gp, 2026-11-15): bar 4 holds "1 2" and bar 5 holds "3". It is NOT a bitmask.
 * Numbers outside 1..32 are ignored with a warning.
 */
std::uint32_t alternateEndingsMaskFromText(const std::string& text, ParseDiagnostics& diag)
{
    std::uint32_t mask = 0;
    forEachToken(
        text,
        [&](std::string_view token)
        {
            const auto pass = parseInteger(token);
            if (!pass || *pass < 1 || *pass > 32)
            {
                diag.warn([&]
                          { return "Ignored invalid alternate ending number '" + previewForMessage(token, 16) + "'"; });
                return true;
            }
            mask |= std::uint32_t{1} << (*pass - 1);
            return true;
        });
    return mask;
}

/** Quarter-note BPM from the value and the unit code of a tempo automation (see TempoChange). */
std::optional<double> unitFactorToQuarter(int unitRaw)
{
    return tempoUnitInQuarters(unitRaw);
}

BendKind classifyBend(double origin, double middle, double destination)
{
    constexpr double kEps = 0.01;
    if (origin > kEps)
    {
        if (destination < origin - kEps)
            return BendKind::PreBendRelease;
        if (std::abs(destination - origin) <= kEps && std::abs(middle - origin) <= kEps)
            return BendKind::PreBend;
        return BendKind::Custom;
    }
    if (destination > kEps && middle <= destination + kEps)
        return BendKind::Bend;
    if (middle > destination + kEps)
        return BendKind::BendRelease;
    return BendKind::Custom;
}

// ---------------------------------------------------------------------------------------------
// The parser
// ---------------------------------------------------------------------------------------------

class Parser
{
public:
    static constexpr std::size_t kPollInterval = 64;

    Parser(LoadResult& resultToFill, const CancellationToken* cancelToken)
        : result(resultToFill)
        , diag(resultToFill.warnings)
        , cancel(cancelToken)
    {
    }

    void run(const juce::XmlElement& root)
    {
        if (stopNow())
            return;

        ScoreModel model;
        readMetadata(root, model.metadata);

        readRhythms(root);
        readNotes(root);
        readBeats(root);
        readVoices(root);
        readBars(root);
        readTracks(root);
        readTempoAutomations(root);
        if (stopNow())
            return;

        const auto* masterBars = root.getChildByName("MasterBars");
        if (masterBars == nullptr)
        {
            fail(LoadError::EmptyScore, "The score has no master bars.");
            return;
        }

        std::vector<std::vector<int>> barIds;
        if (!readMasterBars(*masterBars, model, barIds))
            return;
        if (model.masterBars.empty())
        {
            fail(LoadError::EmptyScore, "The score has no master bars.");
            return;
        }

        buildTracks(model, barIds);
        if (stopNow())
            return;

        // Guitar Pro 8 stores the pickup as a setting of the score (MasterTrack/Anacrusis, an empty element), which always means
        // the first bar. (A MasterBar/Anacrusis element is read as well, see readMasterBar.)
        if (const auto* master = root.getChildByName("MasterTrack"))
            if (const auto* anacrusis = master->getChildByName("Anacrusis"))
                if (lowerAscii(textOf(anacrusis)) != "false")
                    model.masterBars.front().anacrusis = true;
        finishPickup(model);
        finishTempos(model);
        finishSyncPoints(model);
        readBackingTrack(root, model);

        result.score = std::move(model);
    }

    void finish()
    {
        diag.finish();
    }

    bool hasFailed() const
    {
        return failed;
    }

private:
    LoadResult& result;
    ParseDiagnostics diag;
    const CancellationToken* cancel;
    std::size_t pollCounter = 0;
    bool failed = false;

    // Tables. unordered_map nodes are stable, so the pointers stored in the defs stay valid.
    std::unordered_map<int, RhythmDef> rhythms;
    std::unordered_map<int, NoteDef> notes;
    std::unordered_map<int, BeatDef> beats;
    std::unordered_map<int, VoiceDef> voices;
    std::unordered_map<int, BarDef> bars;
    std::vector<TrackDef> tracks; // in score order
    std::vector<TempoDef> tempoDefs;
    std::vector<SyncPoint> syncDefs;
    bool syncPointLimitWarned = false;

    std::size_t tableRefs = 0;
    std::size_t workUnits = 0;
    std::size_t modelBytes = 0;
    std::size_t duplicateIds = 0;
    bool positionOverflowWarned = false;

    void fail(LoadError error, std::string message)
    {
        if (!failed)
        {
            failed = true;
            result.error = error;
            result.message = std::move(message);
        }
    }

    /**
     * True when parsing must stop: it has failed, or the caller cancelled. The token is polled only
     * every kPollInterval calls so that this stays cheap in the hot loops; a cancelled parse fails
     * with LoadError::Cancelled.
     */
    bool shouldStop()
    {
        if (failed)
            return true;
        if ((++pollCounter % kPollInterval) == 0)
            return stopNow();
        return false;
    }

    /** Polls the token immediately (used between the stages of the parse). */
    bool stopNow()
    {
        if (!failed && isCancelled(cancel))
            fail(LoadError::Cancelled, "The load was cancelled.");
        return failed;
    }

    /** Accounts for pass 1 references. Returns false (and fails) beyond the budget. */
    bool chargeRefs(std::size_t count)
    {
        tableRefs += count;
        if (tableRefs > GpifParser::kMaxTableRefs)
            fail(LoadError::TooComplex, "The score has too many references.");
        return !shouldStop();
    }

    /** Accounts for pass 2 work and (approximate) model memory. Returns false beyond the budget. */
    bool charge(std::size_t work, std::size_t bytes)
    {
        workUnits += work;
        modelBytes += bytes;
        if (workUnits > GpifParser::kMaxWorkUnits || modelBytes > GpifParser::kMaxModelBytes)
            fail(LoadError::TooComplex, "The score is too large.");
        return !shouldStop();
    }

    // ----- generic helpers -------------------------------------------------------------------

    /** Reads the "id" attribute; warns and returns nullopt when it is missing or invalid. */
    std::optional<int> readId(const juce::XmlElement& e, const char* what)
    {
        const auto id = parseInt(e.getStringAttribute("id").toStdString());
        if (!id)
            diag.warn([&] { return std::string(what) + " without a valid id was skipped"; });
        return id;
    }

    template<typename Map, typename Value>
    typename Map::mapped_type* insertUnique(Map& map, int id, Value&& value, const char* what)
    {
        const auto [it, inserted] = map.emplace(id, std::forward<Value>(value));
        if (!inserted)
        {
            if (++duplicateIds > 5)
                diag.countSuppressed();
            else
                diag.warn(
                    [&]
                    {
                        return std::string("Duplicate ") + what + " id " + std::to_string(id) +
                               "; the first definition is kept";
                    });
            return nullptr;
        }
        return &it->second;
    }

    /** Integers of a list element; stops after maxCount tokens. */
    std::vector<int> intList(const juce::XmlElement* e, std::size_t maxCount, bool invalidAsMinusOne, bool* truncated)
    {
        std::vector<int> out;
        const RawText text(e);
        forEachToken(text.view(),
                     [&](std::string_view token)
                     {
                         if (out.size() >= maxCount)
                         {
                             if (truncated != nullptr)
                                 *truncated = true;
                             return false;
                         }
                         const auto v = parseInt(token);
                         if (v)
                             out.push_back(*v);
                         else if (invalidAsMinusOne)
                             out.push_back(-1);
                         return true;
                     });
        return out;
    }

    // ----- metadata --------------------------------------------------------------------------

    void readMetadata(const juce::XmlElement& root, ScoreMetadata& meta)
    {
        meta.formatVersion = childText(root, "GPVersion");
        const auto* score = root.getChildByName("Score");
        if (score == nullptr)
            return;
        const auto field = [&](const char* name)
        { return limitedChildText(*score, name, GpifParser::kMaxMetadataBytes); };
        meta.title = field("Title");
        meta.subTitle = field("SubTitle");
        meta.artist = field("Artist");
        meta.album = field("Album");
        meta.words = field("Words");
        meta.music = field("Music");
        meta.copyright = field("Copyright");
        meta.tabber = field("Tabber");
    }

    // ----- pass 1: tables --------------------------------------------------------------------

    void readRhythms(const juce::XmlElement& root)
    {
        const auto* container = root.getChildByName("Rhythms");
        if (container == nullptr)
            return;
        for (const auto* e : container->getChildWithTagNameIterator("Rhythm"))
        {
            if (shouldStop())
                return;
            const auto id = readId(*e, "Rhythm");
            if (!id)
                continue;

            const auto value = noteValueFromName(childText(*e, "NoteValue"));
            if (!value)
            {
                diag.warn([&]
                          { return "Rhythm " + std::to_string(*id) + " has an unknown note value and was skipped"; });
                continue;
            }

            RhythmDef def;
            def.noteValue = *value;

            if (const auto* dot = e->getChildByName("AugmentationDot"))
            {
                const int count = parseInt(dot->getStringAttribute("count").toStdString()).value_or(0);
                def.dots = std::clamp(count, 0, kMaxDots);
                if (count != def.dots)
                    diag.warn(
                        [&]
                        {
                            return "Rhythm " + std::to_string(*id) + ": dot count " + std::to_string(count) +
                                   " out of range";
                        });
            }
            if (const auto* tuplet = e->getChildByName("PrimaryTuplet"))
            {
                const int num = parseInt(tuplet->getStringAttribute("num").toStdString()).value_or(0);
                const int den = parseInt(tuplet->getStringAttribute("den").toStdString()).value_or(0);
                if (num >= 1 && num <= kMaxTuplet && den >= 1 && den <= kMaxTuplet)
                {
                    def.tupletNum = num;
                    def.tupletDen = den;
                }
                else
                {
                    diag.warn(
                        [&]
                        {
                            return "Rhythm " + std::to_string(*id) + ": invalid tuplet " + std::to_string(num) + ":" +
                                   std::to_string(den) + " ignored";
                        });
                }
            }

            // value * (2 - 2^-dots) * den / num. The limits above guarantee that this fits.
            const Rational dotFactor((std::int64_t{1} << (def.dots + 1)) - 1, std::int64_t{1} << def.dots);
            def.duration = def.noteValue * dotFactor * Rational(def.tupletDen, def.tupletNum);
            insertUnique(rhythms, *id, std::move(def), "rhythm");
        }
    }

    /**
     * The <Pitch> of a TransposedPitch property: <Step>C..B</Step><Accidental>..</Accidental><Octave>n</Octave>.
     * An unusable pitch is dropped with a warning (the note then gets a spelling derived from its MIDI number).
     */
    std::optional<SpelledPitch> readWrittenPitch(const juce::XmlElement* pitch, int noteId)
    {
        if (pitch == nullptr || pitch->getTagName() != "Pitch")
        {
            diag.warn([&] { return "Note " + std::to_string(noteId) + ": TransposedPitch without a Pitch; ignored"; });
            return std::nullopt;
        }
        const std::string stepText = childText(*pitch, "Step");
        const auto alter = alterFromAccidentalText(childText(*pitch, "Accidental"));
        const auto octave = parseInt(childText(*pitch, "Octave"));
        const auto letter = stepText.size() == 1 ? lowerAscii(stepText)[0] : '\0';
        if (letter < 'a' || letter > 'g' || !alter || !octave || *octave < kMinGpifOctave || *octave > kMaxGpifOctave)
        {
            diag.warn(
                [&]
                {
                    return "Note " + std::to_string(noteId) + ": unusable TransposedPitch '" +
                           previewForMessage(stepText, 8) + previewForMessage(childText(*pitch, "Accidental"), 8) +
                           previewForMessage(childText(*pitch, "Octave"), 8) + "' ignored";
                });
            return std::nullopt;
        }
        static constexpr int kStepOfLetter[7] = {5, 6, 0, 1, 2, 3, 4}; // a b c d e f g -> 0 = C
        SpelledPitch out;
        out.step = kStepOfLetter[letter - 'a'];
        out.alter = *alter;
        out.octave = *octave - 1;
        return out;
    }

    /**
     * GPIF Note/Accent: bit flags. 1 staccato, 4 heavy accent, 8 accent, 16 tenuto (verified in a Guitar Pro 8 file).
     * Bit 2 is not verified and ignored without a message; other bits are ignored with a diagnostic.
     */
    void readAccent(const std::string& value, NoteEffects& effects)
    {
        const auto flags = parseInteger(value);
        if (!flags)
        {
            if (!value.empty())
                diag.unknown("accent value", value);
            return;
        }
        if (*flags < 0 || *flags > 1023) // (a saturated or absurd value is not a set of flags)
        {
            diag.unknown("accent value", value);
            return;
        }
        constexpr std::int64_t kStaccato = 1;
        constexpr std::int64_t kIgnoredBit = 2;
        constexpr std::int64_t kHeavy = 4;
        constexpr std::int64_t kAccent = 8;
        constexpr std::int64_t kTenuto = 16;
        effects.staccato = (*flags & kStaccato) != 0;
        effects.heavyAccent = (*flags & kHeavy) != 0;
        effects.accent = (*flags & kAccent) != 0;
        effects.tenuto = (*flags & kTenuto) != 0;
        if ((*flags & ~(kStaccato | kIgnoredBit | kHeavy | kAccent | kTenuto)) != 0)
            diag.unknown("accent bits in value", value);
    }

    void readNoteProperties(const juce::XmlElement& props, NoteDef& def)
    {
        double bendOriginValue = 0.0;
        double bendOriginOffset = 0.0;
        double bendMiddleValue = 0.0;
        double bendMiddleOffset1 = 50.0;
        double bendMiddleOffset2 = 50.0;
        double bendDestinationValue = 0.0;
        double bendDestinationOffset = 100.0;
        bool bended = false;
        bool harmonicFlag = false;

        for (const auto* p : props.getChildWithTagNameIterator("Property"))
        {
            const std::string name = p->getStringAttribute("name").toStdString();
            const auto* valueElement = p->getFirstChildElement();
            const std::string value = textOf(valueElement);
            const bool enabled = p->getChildByName("Enable") != nullptr;

            if (name == "Fret")
                def.fret = parseInt(value);
            else if (name == "Midi")
                def.midi = parseInt(value);
            else if (name == "String")
                def.gpifString = parseInt(value);
            else if (name == "HopoOrigin")
                def.effects.hammerOnOrigin = enabled;
            else if (name == "HopoDestination")
                def.effects.hammerOnDestination = enabled;
            else if (name == "Slide")
            {
                const auto flags = parseInteger(value).value_or(0);
                const auto known = static_cast<std::uint32_t>(flags & SlideFlag::kAll);
                if ((flags & ~static_cast<std::int64_t>(SlideFlag::kAll)) != 0)
                    diag.unknown("slide flag bits in value", value);
                def.effects.slides |= known;
            }
            else if (name == "Bended")
                bended = enabled;
            else if (name == "BendOriginValue")
                bendOriginValue = parseNumber(value).value_or(0.0);
            else if (name == "BendOriginOffset")
                bendOriginOffset = parseNumber(value).value_or(0.0);
            else if (name == "BendMiddleValue")
                bendMiddleValue = parseNumber(value).value_or(0.0);
            else if (name == "BendMiddleOffset1")
                bendMiddleOffset1 = parseNumber(value).value_or(50.0);
            else if (name == "BendMiddleOffset2")
                bendMiddleOffset2 = parseNumber(value).value_or(50.0);
            else if (name == "BendDestinationValue")
                bendDestinationValue = parseNumber(value).value_or(0.0);
            else if (name == "BendDestinationOffset")
                bendDestinationOffset = parseNumber(value).value_or(100.0);
            else if (name == "PalmMuted")
                def.effects.palmMute = enabled;
            else if (name == "Muted")
                def.effects.deadNote = enabled;
            else if (name == "Harmonic")
                harmonicFlag = enabled;
            else if (name == "HarmonicFret")
                def.effects.harmonicFret = parseNumber(value).value_or(0.0);
            else if (name == "HarmonicType")
            {
                static const std::pair<const char*, HarmonicType> kTypes[] = {
                    {"Natural", HarmonicType::Natural}, {"Artificial", HarmonicType::Artificial},
                    {"Pinch", HarmonicType::Pinch},     {"Tap", HarmonicType::Tap},
                    {"Semi", HarmonicType::Semi},       {"Feedback", HarmonicType::Feedback}};
                bool matched = false;
                for (const auto& [text, type] : kTypes)
                {
                    if (value == text)
                    {
                        def.effects.harmonic = type;
                        matched = true;
                    }
                }
                if (!matched)
                    diag.unknown("harmonic type", value);
            }
            else if (name == "TransposedPitch")
                def.written = readWrittenPitch(valueElement, def.id);
            else if (name == "Tapped")
                def.effects.tapped = enabled;
            else if (name == "LeftHandTapped")
                def.effects.leftHandTapped = enabled;
            else if (name == "ConcertPitch")
            {
                // Known, not needed (ConcertPitch is the sounding pitch, which the Midi property carries).
            }
            else
                diag.unknown("note property", name);
        }

        if (harmonicFlag && def.effects.harmonic == HarmonicType::None)
            def.effects.harmonic = HarmonicType::Natural;

        if (bended)
        {
            const auto point = [](double offset, double value)
            { return BendPoint{std::clamp(offset / 100.0, 0.0, 1.0), std::clamp(value / 25.0, -400.0, 400.0)}; };
            const BendPoint origin = point(bendOriginOffset, bendOriginValue);
            const BendPoint middle = point(bendMiddleOffset1, bendMiddleValue);
            const BendPoint destination = point(bendDestinationOffset, bendDestinationValue);
            auto& points = def.effects.bendPoints;
            points.push_back(origin);
            points.push_back(middle);
            if (bendMiddleOffset2 != bendMiddleOffset1)
                points.push_back(point(bendMiddleOffset2, bendMiddleValue));
            points.push_back(destination);
            def.effects.bendKind = classifyBend(origin.quarterTones, middle.quarterTones, destination.quarterTones);
        }
    }

    void readNotes(const juce::XmlElement& root)
    {
        const auto* container = root.getChildByName("Notes");
        if (container == nullptr)
            return;
        for (const auto* e : container->getChildWithTagNameIterator("Note"))
        {
            if (shouldStop())
                return;
            const auto id = readId(*e, "Note");
            if (!id)
                continue;

            NoteDef def;
            def.id = *id;
            for (const auto* child : e->getChildIterator())
            {
                const std::string_view tag = tagOf(*child);
                if (tag == "Properties")
                    readNoteProperties(*child, def);
                else if (tag == "Tie")
                {
                    const bool origin = attributeIsTrue(*child, "origin");
                    const bool destination = attributeIsTrue(*child, "destination");
                    def.tie = origin && destination ? TieState::Both
                              : origin              ? TieState::Origin
                              : destination         ? TieState::Destination
                                                    : TieState::None;
                }
                else if (tag == "LetRing")
                    def.effects.letRing = true;
                else if (tag == "Vibrato")
                {
                    const std::string v = textOf(child);
                    if (v == "Slight")
                        def.effects.vibrato = Vibrato::Slight;
                    else if (v == "Wide")
                        def.effects.vibrato = Vibrato::Wide;
                    else
                        diag.unknown("vibrato type", v);
                }
                else if (tag == "Accent")
                    readAccent(textOf(child), def.effects);
                else if (tag == "AntiAccent")
                {
                    const std::string v = textOf(child);
                    if (lowerAscii(v) == "normal") // (Guitar Pro writes "Normal", alphaTab "normal")
                        def.effects.ghost = true;
                    else
                        diag.unknown("anti accent", v);
                }
                else if (tag == "InstrumentArticulation")
                    def.articulation = std::max(0, parseInt(textOf(child)).value_or(0));
                else if (tag == "Trill")
                {
                    // The MIDI number of the second note of the trill. An unusable value drops the trill.
                    const auto midi = parseInt(textOf(child));
                    if (midi && *midi >= 0 && *midi <= 127)
                        def.effects.trillMidi = *midi;
                    else
                        diag.unknown("trill note", textOf(child));
                }
                else if (tag == "Ornament")
                {
                    static const std::pair<const char*, Ornament> kOrnaments[] = {{"Turn", Ornament::Turn},
                                                                                  {"InvertedTurn", Ornament::InvertedTurn},
                                                                                  {"UpperMordent", Ornament::UpperMordent},
                                                                                  {"LowerMordent", Ornament::LowerMordent}};
                    const std::string v = textOf(child);
                    bool matched = false;
                    for (const auto& [text, ornament] : kOrnaments)
                        if (v == text)
                        {
                            def.effects.ornament = ornament;
                            matched = true;
                        }
                    if (!matched)
                        diag.unknown("ornament", v);
                }
                else if (tag == "LeftFingering" || tag == "RightFingering")
                {
                    // Known, not needed.
                }
                else
                    diag.unknown("note element", std::string(tag));
            }
            insertUnique(notes, *id, std::move(def), "note");
        }
    }

    StrokeDirection readDirection(const std::string& value, const char* what)
    {
        if (value == "Up")
            return StrokeDirection::Up;
        if (value == "Down")
            return StrokeDirection::Down;
        diag.unknown(what, value);
        return StrokeDirection::None;
    }

    /**
     * GPIF Beat/Whammy. Guitar Pro 8 writes the seven numbers as attributes; a Whammy element without them (an older
     * form with child elements, not seen so far) is ignored with a diagnostic. A missing or unusable attribute keeps its
     * default. Values are limited to +-1000 (ten whole tones) and the offsets to 0..100.
     */
    std::optional<WhammyBar> readWhammy(const juce::XmlElement& e)
    {
        static const char* const kNames[] = {"originValue",   "middleValue",   "destinationValue", "originOffset",
                                             "middleOffset1", "middleOffset2", "destinationOffset"};
        bool any = false;
        for (const char* name : kNames)
            any = any || e.hasAttribute(name);
        if (!any)
        {
            diag.unknown("whammy bar form", e.getTagName().toStdString());
            return std::nullopt;
        }
        const auto number = [&](const char* name, double fallback, double low, double high)
        {
            const auto value = parseNumber(e.getStringAttribute(name).toStdString());
            return std::clamp(value.value_or(fallback), low, high);
        };
        WhammyBar bar;
        bar.originValue = number("originValue", 0.0, -1000.0, 1000.0);
        bar.middleValue = number("middleValue", 0.0, -1000.0, 1000.0);
        bar.destinationValue = number("destinationValue", 0.0, -1000.0, 1000.0);
        bar.originOffset = number("originOffset", 0.0, 0.0, 100.0);
        bar.middleOffset1 = number("middleOffset1", 50.0, 0.0, 100.0);
        bar.middleOffset2 = number("middleOffset2", 50.0, 0.0, 100.0);
        bar.destinationOffset = number("destinationOffset", 100.0, 0.0, 100.0);
        return bar;
    }

    void readBeats(const juce::XmlElement& root)
    {
        const auto* container = root.getChildByName("Beats");
        if (container == nullptr)
            return;
        for (const auto* e : container->getChildWithTagNameIterator("Beat"))
        {
            if (shouldStop())
                return;
            const auto id = readId(*e, "Beat");
            if (!id)
                continue;

            BeatDef def;
            def.id = *id;
            std::vector<int> noteIds;
            bool noteIdsTruncated = false;
            bool sawRhythm = false;
            for (const auto* child : e->getChildIterator())
            {
                const std::string_view tag = tagOf(*child);
                if (tag == "Rhythm")
                {
                    sawRhythm = true;
                    const auto ref = parseInt(child->getStringAttribute("ref").toStdString());
                    const auto it = ref ? rhythms.find(*ref) : rhythms.end();
                    if (it != rhythms.end())
                        def.rhythm = &it->second;
                    else
                        diag.warn([&]
                                  { return "Beat " + std::to_string(*id) + " has no valid rhythm and is skipped"; });
                }
                else if (tag == "Notes")
                    noteIds = intList(child, GpifParser::kMaxNotesPerBeat, false, &noteIdsTruncated);
                else if (tag == "GraceNotes")
                {
                    const std::string v = textOf(child);
                    if (v == "BeforeBeat")
                        def.grace = GraceType::BeforeBeat;
                    else if (v == "OnBeat")
                        def.grace = GraceType::OnBeat;
                    else
                        diag.unknown("grace note type", v);
                }
                else if (tag == "Dynamic")
                {
                    const std::string v = textOf(child);
                    if (const auto d = dynamicFromName(v))
                        def.dynamic = *d;
                    else
                        diag.unknown("dynamic", v);
                }
                else if (tag == "FreeText")
                    def.text = truncateUtf8(textOf(child), GpifParser::kMaxFreeTextBytes);
                else if (tag == "Properties")
                {
                    for (const auto* p : child->getChildWithTagNameIterator("Property"))
                    {
                        const std::string name = p->getStringAttribute("name").toStdString();
                        const bool enabled = p->getChildByName("Enable") != nullptr;
                        if (name == "Brush")
                            def.effects.brush = readDirection(childText(*p, "Direction"), "brush direction");
                        else if (name == "PickStroke")
                            def.effects.pickStroke = readDirection(childText(*p, "Direction"), "pick stroke direction");
                        else if (name == "Slapped")
                            def.effects.slapped = enabled;
                        else if (name == "Popped")
                            def.effects.popped = enabled;
                        else if (name == "Rasgueado")
                            def.effects.rasgueado = true; // (the pattern, e.g. "ii_1", is not kept)
                        else if (name != "PrimaryPickupVolume" && name != "PrimaryPickupTone")
                            diag.unknown("beat property", name);
                    }
                }
                else if (tag == "Arpeggio")
                    def.effects.arpeggio = readDirection(textOf(child), "arpeggio direction");
                else if (tag == "Tremolo")
                {
                    // 1/2 = eighth notes (one slash), 1/4 = sixteenths (two), 1/8 = thirty-seconds (three).
                    const std::string v = textOf(child);
                    if (v == "1/2")
                        def.effects.tremoloSlashes = 1;
                    else if (v == "1/4")
                        def.effects.tremoloSlashes = 2;
                    else if (v == "1/8")
                        def.effects.tremoloSlashes = 3;
                    else
                        diag.unknown("tremolo picking", v);
                }
                else if (tag == "Whammy")
                    def.effects.whammy = readWhammy(*child);
                else if (tag == "Wah")
                {
                    const std::string v = textOf(child);
                    if (v == "Open")
                        def.effects.wah = WahKind::Open;
                    else if (v == "Closed")
                        def.effects.wah = WahKind::Closed;
                    else
                        diag.unknown("wah", v);
                }
                else if (tag == "Golpe")
                {
                    const std::string v = textOf(child);
                    if (v == "Finger")
                        def.effects.golpe = GolpeKind::Finger;
                    else if (v == "Thumb")
                        def.effects.golpe = GolpeKind::Thumb;
                    else
                        diag.unknown("golpe", v);
                }
                else if (tag == "DeadSlapped")
                    def.effects.deadSlapped = true;
                else if (tag == "Hairpin")
                {
                    const std::string v = textOf(child);
                    if (v == "Crescendo")
                        def.effects.hairpin = HairpinKind::Crescendo;
                    else if (v == "Decrescendo")
                        def.effects.hairpin = HairpinKind::Decrescendo;
                    else
                        diag.unknown("hairpin", v);
                }
                else if (tag == "Fadding") // (sic: the spelling of the file)
                {
                    const std::string v = textOf(child);
                    if (v == "FadeIn")
                        def.effects.fade = FadeKind::FadeIn;
                    else if (v == "FadeOut")
                        def.effects.fade = FadeKind::FadeOut;
                    else if (v == "VolumeSwell")
                        def.effects.fade = FadeKind::VolumeSwell;
                    else
                        diag.unknown("fade", v);
                }
                else if (tag == "Ottavia")
                {
                    const std::string v = textOf(child);
                    if (v == "8va")
                        def.effects.ottava = Ottava::Alta8;
                    else if (v == "8vb")
                        def.effects.ottava = Ottava::Bassa8;
                    else if (v == "15ma")
                        def.effects.ottava = Ottava::Alta15;
                    else if (v == "15mb")
                        def.effects.ottava = Ottava::Bassa15;
                    else
                        diag.unknown("ottava", v);
                }
                else if (tag == "TransposedPitchStemOrientation")
                {
                    const std::string v = textOf(child);
                    if (v == "Upward")
                        def.stem = StemHint::Up;
                    else if (v == "Downward")
                        def.stem = StemHint::Down;
                    // (anything else, e.g. "Auto": no hint)
                }
                else if (tag == "ConcertPitchStemOrientation" || tag == "XProperties" || tag == "Legato" ||
                         tag == "Variation")
                {
                    // Known, not needed.
                }
                else
                    diag.unknown("beat element", std::string(tag));
            }

            if (!sawRhythm)
                diag.warn([&] { return "Beat " + std::to_string(*id) + " has no rhythm and is skipped"; });
            if (noteIdsTruncated)
                diag.warn([&] { return "Beat " + std::to_string(*id) + " has too many notes; the rest are ignored"; });

            // Resolve the note references once, here, instead of on every use.
            std::size_t unresolved = 0;
            std::optional<int> firstUnresolved;
            for (const int noteId : noteIds)
            {
                const auto it = notes.find(noteId);
                if (it == notes.end())
                {
                    ++unresolved;
                    if (!firstUnresolved)
                        firstUnresolved = noteId;
                    continue;
                }
                def.notes.push_back(&it->second);
            }
            if (unresolved > 0)
                diag.warn(
                    [&]
                    {
                        return "Beat " + std::to_string(*id) + " refers to unknown note " +
                               std::to_string(*firstUnresolved) + " (" + std::to_string(unresolved) +
                               " unresolved reference(s) dropped)";
                    });
            if (!chargeRefs(def.notes.size()))
                return;
            insertUnique(beats, *id, std::move(def), "beat");
        }
    }

    void readVoices(const juce::XmlElement& root)
    {
        const auto* container = root.getChildByName("Voices");
        if (container == nullptr)
            return;
        for (const auto* e : container->getChildWithTagNameIterator("Voice"))
        {
            if (shouldStop())
                return;
            const auto id = readId(*e, "Voice");
            if (!id)
                continue;

            bool truncated = false;
            const auto ids = intList(e->getChildByName("Beats"), GpifParser::kMaxBeatsPerVoice, false, &truncated);
            if (truncated)
                diag.warn([&] { return "Voice " + std::to_string(*id) + " has too many beats; the rest are ignored"; });

            VoiceDef def;
            def.id = *id;
            std::size_t unknown = 0;
            std::optional<int> firstUnknown;
            for (const int beatId : ids)
            {
                const auto it = beats.find(beatId);
                if (it == beats.end())
                {
                    ++unknown;
                    if (!firstUnknown)
                        firstUnknown = beatId;
                    continue;
                }
                if (it->second.rhythm == nullptr)
                    continue; // already reported when the beat was read
                def.beats.push_back(&it->second);
            }
            if (unknown > 0)
                diag.warn(
                    [&]
                    {
                        return "Voice " + std::to_string(*id) + " refers to unknown beat " +
                               std::to_string(*firstUnknown) + " (" + std::to_string(unknown) +
                               " unresolved reference(s) dropped)";
                    });
            if (!chargeRefs(def.beats.size()))
                return;
            insertUnique(voices, *id, std::move(def), "voice");
        }
    }

    void readBars(const juce::XmlElement& root)
    {
        const auto* container = root.getChildByName("Bars");
        if (container == nullptr)
            return;
        for (const auto* e : container->getChildWithTagNameIterator("Bar"))
        {
            if (shouldStop())
                return;
            const auto id = readId(*e, "Bar");
            if (!id)
                continue;

            BarDef def;
            def.id = *id;
            const std::string clef = childText(*e, "Clef");
            if (!clef.empty())
            {
                if (const auto c = clefFromName(clef))
                    def.clef = *c;
                else
                    diag.unknown("clef", clef);
            }

            const std::string simile = childText(*e, "SimileMark");
            if (simile == "Simple")
                def.simile = SimileMark::Simple;
            else if (simile == "FirstOfDouble")
                def.simile = SimileMark::FirstOfDouble;
            else if (simile == "SecondOfDouble")
                def.simile = SimileMark::SecondOfDouble;
            else if (!simile.empty() && simile != "None")
                diag.unknown("simile mark", simile);

            const auto ids = intList(e->getChildByName("Voices"), GpifParser::kMaxVoicesPerBar, true, nullptr);
            for (const int voiceId : ids)
            {
                const auto it = voiceId >= 0 ? voices.find(voiceId) : voices.end();
                if (it != voices.end())
                {
                    def.voices.push_back(&it->second);
                    continue;
                }
                if (voiceId >= 0)
                    diag.warn(
                        [&]
                        {
                            return "Bar " + std::to_string(*id) + " refers to unknown voice " + std::to_string(voiceId);
                        });
                def.voices.push_back(nullptr);
            }
            if (!chargeRefs(def.voices.size()))
                return;
            insertUnique(bars, *id, std::move(def), "bar");
        }
    }

    void readStaffProperties(const juce::XmlElement& props, StaffDef& staff)
    {
        for (const auto* p : props.getChildWithTagNameIterator("Property"))
        {
            const std::string name = p->getStringAttribute("name").toStdString();
            if (name == "CapoFret")
            {
                const int capo = parseInt(childText(*p, "Fret")).value_or(0);
                if (capo < 0 || capo > kMaxCapo)
                {
                    diag.warn([&] { return "Capo fret " + std::to_string(capo) + " out of range; ignored"; });
                    staff.capo = 0;
                }
                else
                    staff.capo = capo;
            }
            else if (name == "Tuning")
            {
                bool truncated = false;
                auto pitches = intList(p->getChildByName("Pitches"), GpifParser::kMaxStrings, false, &truncated);
                if (truncated)
                    diag.warn(
                        [&]
                        {
                            return "Tuning with more than " + std::to_string(GpifParser::kMaxStrings) +
                                   " strings truncated";
                        });
                for (auto& pitch : pitches)
                {
                    if (pitch < 0 || pitch > 127)
                    {
                        diag.warn([&] { return "Tuning pitch " + std::to_string(pitch) + " out of range; clamped"; });
                        pitch = std::clamp(pitch, 0, 127);
                    }
                }
                // An all-zero tuning (some files write "0 0 0 ..." for instruments without strings)
                // carries no information: treat it as "no tuning".
                const bool allZero = std::all_of(pitches.begin(), pitches.end(), [](int v) { return v == 0; });
                staff.tuningLowestFirst = allZero ? std::vector<int>() : std::move(pitches);
            }
            else if (name == "FretCount" || name == "PartialCapoFret" || name == "PartialCapoStringFlags" ||
                     name == "ChordCollection" || name == "ChordWorkingSet" || name == "DiagramCollection" ||
                     name == "DiagramWorkingSet" || name == "TuningFlat")
            {
                // Known, not needed.
            }
            else
                diag.unknown("staff property", name);
        }
    }

    /** One GPIF Articulation of a drum kit. Unknown or unusable values fall back to the defaults of DrumArticulation. */
    DrumArticulation readDrumArticulation(const juce::XmlElement& a, const std::string& elementType, int outputMidi)
    {
        DrumArticulation out;
        out.elementType = elementType;
        out.outputMidi = outputMidi;

        if (const auto* line = a.getChildByName("StaffLine"))
        {
            const std::string text = textOf(line);
            if (const auto value = parseInt(text))
                out.staffLine = std::clamp(*value, -kMaxStaffLine, kMaxStaffLine);
            else
                diag.warn([&] { return "Drum articulation: unusable StaffLine '" + previewForMessage(text) + "'; using the default"; });
        }

        if (const auto* heads = a.getChildByName("Noteheads"))
        {
            const std::string text = textOf(heads);
            std::size_t slot = 0;
            std::size_t pos = 0;
            while (pos < text.size() && slot < out.noteheads.size())
            {
                while (pos < text.size() && (text[pos] == ' ' || text[pos] == '\t' || text[pos] == '\n' || text[pos] == '\r'))
                    ++pos;
                const std::size_t begin = pos;
                while (pos < text.size() && text[pos] != ' ' && text[pos] != '\t' && text[pos] != '\n' && text[pos] != '\r')
                    ++pos;
                if (begin == pos)
                    break;
                const std::string word = text.substr(begin, std::min<std::size_t>(pos - begin, 64));
                if (const auto head = drumNoteheadFromName(word))
                    out.noteheads[slot] = *head;
                else
                    diag.unknown("drum notehead", word);
                ++slot;
            }
        }

        const std::string placement = lowerAscii(childText(a, "TechniquePlacement"));
        if (placement == "above")
            out.placement = DrumTechniquePlacement::Above;
        else if (placement == "below")
            out.placement = DrumTechniquePlacement::Below;
        else if (placement == "inside")
            out.placement = DrumTechniquePlacement::Inside;
        else if (!placement.empty() && placement != "outside")
            diag.unknown("technique placement", placement);

        const std::string symbol = childText(a, "TechniqueSymbol");
        if (const auto value = drumTechniqueSymbolFromName(symbol))
            out.technique = *value;
        else
            diag.unknown("technique symbol", symbol);
        return out;
    }

    void readTrack(const juce::XmlElement& e, TrackDef& def)
    {
        def.name = limitedChildText(e, "Name", GpifParser::kMaxNameBytes);
        def.shortName = limitedChildText(e, "ShortName", GpifParser::kMaxNameBytes);

        if (const auto* set = e.getChildByName("InstrumentSet"))
        {
            def.instrumentType = limitedChildText(*set, "Type", GpifParser::kMaxNameBytes);
            const InstrumentClass klass = classifyInstrument(def.instrumentType);
            def.kind = klass.kind;
            def.tabCapable = klass.tabCapable;
            if (const auto* elements = set->getChildByName("Elements"))
            {
                for (const auto* element : elements->getChildWithTagNameIterator("Element"))
                {
                    const auto* articulations = element->getChildByName("Articulations");
                    if (articulations == nullptr)
                        continue;
                    const std::string elementType = limitedChildText(*element, "Type", kMaxElementTypeBytes);
                    for (const auto* a : articulations->getChildWithTagNameIterator("Articulation"))
                    {
                        if (static_cast<int>(def.articulationMidi.size()) >= kMaxArticulations)
                            break;
                        // (a Midi note number: anything else is clamped, so a hostile value cannot reach the model)
                        const int outputMidi = std::clamp(parseInt(childText(*a, "OutputMidiNumber")).value_or(0), 0, 127);
                        def.articulationMidi.push_back(outputMidi);
                        // (the staff line, the heads and the technique matter to a drum kit only: nothing is read, and nothing warned, for
                        // an instrument that merely lists articulations)
                        if (def.kind == InstrumentKind::Drums)
                        {
                            // The kit is held here, in the definitions, until buildTracks copies it into the model (which
                            // charges the copy again): charge it as it is read, so that 256 tracks of 4096 articulations
                            // cannot hold about 100 MB uncounted before the budget notices (with the copy, the peak would
                            // otherwise reach well over the model budget).
                            if (!charge(0, sizeof(DrumArticulation) + kMaxElementTypeBytes))
                                return;
                            def.drumKit.push_back(readDrumArticulation(*a, elementType, outputMidi));
                        }
                    }
                }
            }
        }

        if (const auto* transpose = e.getChildByName("Transpose"))
        {
            const int chromatic = parseInt(childText(*transpose, "Chromatic")).value_or(0);
            const int octave = parseInt(childText(*transpose, "Octave")).value_or(0);
            // (explicit comparisons: std::abs(INT_MIN) is undefined)
            if (chromatic >= -kMaxTransposeChromatic && chromatic <= kMaxTransposeChromatic && octave >= -kMaxTransposeOctave &&
                octave <= kMaxTransposeOctave)
            {
                def.transposeChromatic = chromatic;
                def.transposeOctave = octave;
            }
            else
                diag.warn(
                    [&]
                    {
                        return "Track '" + previewForMessage(def.name) + "': transposition " +
                               std::to_string(chromatic) + "/" + std::to_string(octave) + " out of range; ignored";
                    });
        }

        if (const auto* staves = e.getChildByName("Staves"))
        {
            for (const auto* staff : staves->getChildWithTagNameIterator("Staff"))
            {
                if (static_cast<int>(def.staves.size()) >= GpifParser::kMaxStavesPerTrack)
                {
                    diag.warn(
                        [&]
                        {
                            return "Track '" + previewForMessage(def.name) +
                                   "' has too many staves; the rest are ignored";
                        });
                    break;
                }
                StaffDef s;
                if (const auto* props = staff->getChildByName("Properties"))
                    readStaffProperties(*props, s);
                def.staves.push_back(std::move(s));
            }
        }
        if (def.staves.empty())
        {
            diag.warn([&] { return "Track '" + previewForMessage(def.name) + "' has no staff; assuming one"; });
            def.staves.emplace_back();
        }
    }

    void readTracks(const juce::XmlElement& root)
    {
        std::unordered_map<int, TrackDef> byId;
        std::vector<int> documentOrder;
        if (const auto* container = root.getChildByName("Tracks"))
        {
            for (const auto* e : container->getChildWithTagNameIterator("Track"))
            {
                if (shouldStop())
                    return;
                const auto id = readId(*e, "Track");
                if (!id)
                    continue;
                if (static_cast<int>(byId.size()) >= GpifParser::kMaxTracks)
                {
                    diag.warn("Too many tracks; the rest are ignored");
                    break;
                }
                TrackDef def;
                def.id = *id;
                readTrack(*e, def);
                if (byId.emplace(*id, std::move(def)).second)
                    documentOrder.push_back(*id);
                else
                    diag.warn(
                        [&] { return "Duplicate track id " + std::to_string(*id) + "; the first definition is kept"; });
            }
        }

        // The order of the tracks in the score is given by MasterTrack/Tracks.
        std::vector<int> order;
        if (const auto* master = root.getChildByName("MasterTrack"))
            order = intList(master->getChildByName("Tracks"), GpifParser::kMaxTracks * 4, false, nullptr);

        std::vector<int> used;
        for (const int id : order)
        {
            const auto it = byId.find(id);
            if (it == byId.end())
            {
                diag.warn([&] { return "MasterTrack refers to unknown track " + std::to_string(id); });
                continue;
            }
            if (std::find(used.begin(), used.end(), id) != used.end())
                continue;
            used.push_back(id);
            tracks.push_back(it->second);
        }
        for (const int id : documentOrder)
        {
            if (std::find(used.begin(), used.end(), id) == used.end())
            {
                diag.warn([&] { return "Track " + std::to_string(id) + " is not listed in MasterTrack; appended"; });
                tracks.push_back(byId.at(id));
            }
        }
    }

    void readTempoAutomations(const juce::XmlElement& root)
    {
        const auto* master = root.getChildByName("MasterTrack");
        if (master == nullptr)
            return;
        const auto* automations = master->getChildByName("Automations");
        if (automations == nullptr)
            return;

        for (const auto* a : automations->getChildWithTagNameIterator("Automation"))
        {
            if (shouldStop())
                return;
            const std::string type = childText(*a, "Type");
            if (type == "SyncPoint")
            {
                readSyncPoint(*a);
                continue;
            }
            if (type != "Tempo")
                continue;

            // Value is "<bpm> <unit>".
            const std::string valueText = childText(*a, "Value");
            std::optional<double> bpm;
            std::optional<int> unit;
            std::size_t index = 0;
            forEachToken(valueText,
                         [&](std::string_view token)
                         {
                             if (index == 0)
                                 bpm = parseNumber(token);
                             else
                                 unit = parseInt(token);
                             return ++index < 2;
                         });
            if (!bpm || *bpm <= 0.0 || *bpm > kMaxBpm)
            {
                diag.warn("Tempo automation with an invalid value was skipped");
                continue;
            }

            TempoDef def;
            def.unitRaw = unit.value_or(2);
            double factor = 1.0;
            if (const auto f = unitFactorToQuarter(def.unitRaw))
                factor = *f;
            else
                diag.warn(
                    [&]
                    {
                        return "Unknown tempo reference unit " + std::to_string(def.unitRaw) +
                               "; assuming quarter note";
                    });
            def.bpmQuarter = *bpm * factor;
            def.bar = parseInt(childText(*a, "Bar")).value_or(0);
            def.position = std::clamp(parseNumber(childText(*a, "Position")).value_or(0.0), 0.0, 1.0);
            def.linear = lowerAscii(childText(*a, "Linear")) == "true";
            // Only an explicit "false" hides the mark (a file without the element shows it).
            def.visible = lowerAscii(childText(*a, "Visible")) != "false";
            tempoDefs.push_back(def);
        }
    }

    // ----- pass 2: master bars and model construction ----------------------------------------

    bool readMasterBars(const juce::XmlElement& container, ScoreModel& model, std::vector<std::vector<int>>& barIds)
    {
        for (const auto* e : container.getChildWithTagNameIterator("MasterBar"))
        {
            if (shouldStop())
                return false;
            if (static_cast<int>(model.masterBars.size()) >= GpifParser::kMaxMasterBars)
            {
                fail(LoadError::TooComplex, "The score has too many bars.");
                return false;
            }
            MasterBar mb;
            std::vector<int> ids;
            readMasterBar(*e, static_cast<int>(model.masterBars.size()), mb, ids);
            model.masterBars.push_back(std::move(mb));
            barIds.push_back(std::move(ids));
        }
        return true;
    }

    /** MasterBar/Fermatas: Type (Short, Medium, Long) and Offset ("a/b" quarter notes from the start of the bar). */
    void readFermatas(const juce::XmlElement& e, const std::string& where, MasterBar& mb)
    {
        for (const auto* f : e.getChildWithTagNameIterator("Fermata"))
        {
            if (static_cast<int>(mb.fermatas.size()) >= GpifParser::kMaxFermatasPerBar)
            {
                diag.warn([&] { return where + ": too many fermatas; the rest are ignored"; });
                return;
            }
            Fermata fermata;
            const std::string type = childText(*f, "Type");
            if (type == "Short")
                fermata.type = FermataType::Short;
            else if (type == "Medium")
                fermata.type = FermataType::Medium;
            else if (type == "Long")
                fermata.type = FermataType::Long;
            else
            {
                diag.unknown("fermata type", type);
                continue;
            }
            const std::string offset = childText(*f, "Offset");
            const auto slash = offset.find('/');
            const auto num = slash == std::string::npos ? parseInt(offset) : parseInt(offset.substr(0, slash));
            const auto den = slash == std::string::npos ? std::optional<int>(1) : parseInt(offset.substr(slash + 1));
            if (!num || !den || *num < 0 || *den < 1 || *num > 1'000'000 || *den > 1'000'000)
            {
                diag.warn([&] { return where + ": invalid fermata offset '" + previewForMessage(offset, 16) + "'; ignored"; });
                continue;
            }
            fermata.offsetQuarters = Rational(*num, *den);
            mb.fermatas.push_back(fermata);
        }
    }

    void readMasterBar(const juce::XmlElement& e, int index, MasterBar& mb, std::vector<int>& ids)
    {
        const std::string where = "Master bar " + std::to_string(index + 1);
        std::map<std::int64_t, int> groupSizes;

        for (const auto* child : e.getChildIterator())
        {
            const std::string_view tag = tagOf(*child);
            if (tag == "Time")
            {
                const std::string text = textOf(child);
                const auto slash = text.find('/');
                const auto num = slash == std::string::npos ? std::nullopt : parseInt(text.substr(0, slash));
                const auto den = slash == std::string::npos ? std::nullopt : parseInt(text.substr(slash + 1));
                const bool denOk = den && *den >= 1 && *den <= 64 && (*den & (*den - 1)) == 0;
                if (num && *num >= 1 && *num <= 255 && denOk)
                {
                    mb.timeSig.numerator = *num;
                    mb.timeSig.denominator = *den;
                }
                else
                    diag.warn(
                        [&]
                        {
                            return where + ": invalid time signature '" + previewForMessage(text, 16) + "'; using 4/4";
                        });
            }
            else if (tag == "Key")
            {
                const int count = parseInt(childText(*child, "AccidentalCount")).value_or(0);
                mb.keySig.accidentalCount = std::clamp(count, -7, 7);
                mb.keySig.minor = childText(*child, "Mode") == "Minor";
                const std::string transposeAs = childText(*child, "TransposeAs");
                if (const auto spelling = keySpellingFromName(transposeAs))
                    mb.keySig.transposeAs = *spelling;
                else if (!transposeAs.empty())
                    diag.unknown("key spelling", transposeAs);
            }
            else if (tag == "Bars")
                ids = intList(child, GpifParser::kMaxTracks * GpifParser::kMaxStavesPerTrack, true, nullptr);
            else if (tag == "Repeat")
            {
                mb.repeatStart = attributeIsTrue(*child, "start");
                if (attributeIsTrue(*child, "end"))
                {
                    const int count = parseInt(child->getStringAttribute("count").toStdString()).value_or(0);
                    mb.repeatEndCount = std::clamp(count, 2, kMaxRepeatCount);
                    if (count != mb.repeatEndCount)
                        diag.warn(
                            [&]
                            {
                                return where + ": repeat count " + std::to_string(count) + " adjusted to " +
                                       std::to_string(mb.repeatEndCount);
                            });
                }
            }
            else if (tag == "AlternateEndings")
                mb.alternateEndingsMask = alternateEndingsMaskFromText(textOf(child), diag);
            else if (tag == "Directions")
            {
                for (const auto* d : child->getChildIterator())
                {
                    if (shouldStop())
                        break;
                    const std::string kind = d->getTagName().toStdString();
                    const std::string name = textOf(d);
                    if (kind == "Target")
                    {
                        if (const auto t = targetFromName(name))
                        {
                            // Each kind counts once per bar; the walk and the lookups stay bounded.
                            if (std::find(mb.targets.begin(), mb.targets.end(), *t) == mb.targets.end())
                                mb.targets.push_back(*t);
                        }
                        else
                            diag.warn(
                                [&]
                                {
                                    return where + ": unknown direction target '" + previewForMessage(name, 32) +
                                           "' skipped";
                                });
                    }
                    else if (kind == "Jump")
                    {
                        if (const auto j = jumpFromName(name))
                        {
                            if (std::find(mb.jumps.begin(), mb.jumps.end(), *j) == mb.jumps.end())
                                mb.jumps.push_back(*j);
                        }
                        else
                            diag.warn(
                                [&]
                                {
                                    return where + ": unknown direction jump '" + previewForMessage(name, 32) +
                                           "' skipped";
                                });
                    }
                    else
                        diag.unknown("direction element", kind);
                }
            }
            else if (tag == "Section")
            {
                Section s;
                s.letter = limitedChildText(*child, "Letter", 32);
                s.text = limitedChildText(*child, "Text", GpifParser::kMaxNameBytes);
                mb.section = std::move(s);
            }
            else if (tag == "TripletFeel")
            {
                const std::string name = textOf(child);
                if (const auto f = tripletFeelFromName(name))
                    mb.tripletFeel = *f;
                else
                    diag.unknown("triplet feel", name);
            }
            else if (tag == "XProperties")
            {
                for (const auto* x : child->getChildWithTagNameIterator("XProperty"))
                {
                    const auto id = parseInteger(x->getStringAttribute("id").toStdString());
                    if (!id)
                        continue;
                    const auto value = parseInt(childText(*x, "Int"));
                    if (!value)
                        continue;
                    if (*id == kXPropBeamUnit)
                        mb.beamGroupUnit = std::clamp(*value, 0, 256);
                    else if (*id >= kXPropBeamGroupFirst && *id < kXPropBeamGroupFirst + kXPropBeamGroupCount)
                        groupSizes[*id - kXPropBeamGroupFirst] = std::clamp(*value, 0, 255);
                }
            }
            else if (tag == "Fermatas")
                readFermatas(*child, where, mb);
            else if (tag == "Anacrusis")
            {
                if (lowerAscii(textOf(child)) == "false")
                    continue;
                if (index == 0)
                    mb.anacrusis = true; // (measured in finishPickup once the tracks are built)
                else
                    diag.warn([&] { return where + ": a pickup (anacrusis) that is not the first bar is ignored"; });
            }
            else if (tag == "DoubleBar")
                mb.doubleBar = lowerAscii(textOf(child)) != "false"; // (an empty element: the flag is set)
            else if (tag == "FreeTime")
            {
                // Known, not needed.
            }
            else
                diag.unknown("master bar element", std::string(tag));
        }

        for (const auto& [offset, size] : groupSizes)
            mb.beamGroups.push_back(size);
    }

    struct StaffRef
    {
        std::size_t track = 0;
        std::size_t staff = 0;
    };

    void buildTracks(ScoreModel& model, const std::vector<std::vector<int>>& barIds)
    {
        std::vector<StaffRef> staffRefs;
        for (std::size_t t = 0; t < tracks.size(); ++t)
        {
            const auto& def = tracks[t];
            Track track;
            track.name = def.name;
            track.shortName = def.shortName;
            track.instrument = def.kind;
            track.instrumentType = def.instrumentType;
            track.tabCapable = def.tabCapable;
            track.articulationMidi = def.articulationMidi;
            if (def.kind == InstrumentKind::Drums)
            {
                // (the model memory of the kit: charged like the notes are)
                if (!charge(def.drumKit.size(), def.drumKit.size() * (sizeof(DrumArticulation) + kMaxElementTypeBytes)))
                    return;
                track.drumKit = def.drumKit;
            }
            track.transposeChromatic = def.transposeChromatic;
            track.transposeOctave = def.transposeOctave;
            track.staves.resize(def.staves.size());
            // (A piano and the like: the tuning that the file carries is a placeholder, the track has no strings.)
            if (def.kind != InstrumentKind::Drums && def.tabCapable)
            {
                for (const auto& staff : def.staves)
                {
                    if (!staff.tuningLowestFirst.empty())
                    {
                        track.tuningMidi.assign(staff.tuningLowestFirst.rbegin(), staff.tuningLowestFirst.rend());
                        track.capo = staff.capo;
                        break;
                    }
                }
            }
            for (std::size_t s = 0; s < def.staves.size(); ++s)
                staffRefs.push_back({t, s});
            model.tracks.push_back(std::move(track));
        }

        // One Bar object per staff and master bar, allocated up front.
        const std::size_t masterBarCount = model.masterBars.size();
        if (!charge(0, staffRefs.size() * masterBarCount * sizeof(Bar)))
            return;
        for (auto& track : model.tracks)
            for (auto& staff : track.staves)
                staff.bars.reserve(masterBarCount);

        bool extraBarsWarned = false;
        bool missingBarsWarned = false;
        for (std::size_t m = 0; m < masterBarCount && !failed; ++m)
        {
            const auto& ids = barIds[m];
            if (ids.size() > staffRefs.size() && !extraBarsWarned)
            {
                diag.warn(
                    [&]
                    {
                        return "Master bar " + std::to_string(m + 1) +
                               " lists more bars than there are staves; extras ignored";
                    });
                extraBarsWarned = true;
            }
            if (ids.size() < staffRefs.size() && !missingBarsWarned)
            {
                diag.warn(
                    [&] { return "Master bar " + std::to_string(m + 1) + " lists fewer bars than there are staves"; });
                missingBarsWarned = true;
            }

            for (std::size_t i = 0; i < staffRefs.size(); ++i)
            {
                if (!charge(1, 0))
                    return;
                const auto& ref = staffRefs[i];
                const int barId = i < ids.size() ? ids[i] : -1;
                model.tracks[ref.track].staves[ref.staff].bars.push_back(
                    buildBar(barId, tracks[ref.track], tracks[ref.track].staves[ref.staff], static_cast<int>(m)));
                if (failed)
                    return;
            }
        }
    }

    Bar buildBar(int barId, const TrackDef& track, const StaffDef& staff, int masterBarIndex)
    {
        Bar bar;
        if (track.kind == InstrumentKind::Drums)
            bar.clef = Clef::Neutral;
        if (barId < 0)
            return bar;

        const auto it = bars.find(barId);
        if (it == bars.end())
        {
            diag.warn(
                [&]
                {
                    return "Master bar " + std::to_string(masterBarIndex + 1) + " refers to unknown bar " +
                           std::to_string(barId);
                });
            return bar;
        }
        const BarDef& def = it->second;
        bar.clef = def.clef;
        bar.simile = def.simile;

        // Empty voice slots in the middle are kept, so they are part of the model size.
        if (!charge(def.voices.size(), def.voices.size() * sizeof(Voice)))
            return bar;
        bar.voices.reserve(def.voices.size());
        for (const VoiceDef* voiceDef : def.voices)
        {
            Voice voice;
            buildVoice(voiceDef, track, staff, voice);
            if (failed)
                return bar;
            bar.voices.push_back(std::move(voice));
        }
        while (!bar.voices.empty() && bar.voices.back().beats.empty())
            bar.voices.pop_back();
        return bar;
    }

    void buildVoice(const VoiceDef* def, const TrackDef& track, const StaffDef& staff, Voice& voice)
    {
        if (def == nullptr || def->beats.empty())
            return;
        if (!charge(def->beats.size(), def->beats.size() * sizeof(Beat)))
            return;
        voice.beats.reserve(def->beats.size());

        Rational position;
        for (const BeatDef* bd : def->beats)
        {
            const RhythmDef& rd = *bd->rhythm;
            if (!charge(bd->notes.size(), bd->notes.size() * sizeof(Note) + bd->text.size()))
                return;

            Beat beat;
            beat.start = position;
            beat.duration = rd.duration;
            beat.noteValue = rd.noteValue;
            beat.dots = rd.dots;
            beat.tupletNumerator = rd.tupletNum;
            beat.tupletDenominator = rd.tupletDen;
            beat.grace = bd->grace;
            beat.dynamic = bd->dynamic;
            beat.effects = bd->effects;
            beat.effects.text = bd->text;
            beat.fileStem = bd->stem;

            beat.notes.reserve(bd->notes.size());
            for (const NoteDef* nd : bd->notes)
            {
                Note note;
                if (!convertNote(*nd, track, staff, note))
                    continue;
                if (!charge(0, note.effects.bendPoints.size() * sizeof(BendPoint)))
                    return;
                beat.notes.push_back(std::move(note));
            }
            beat.isRest = beat.notes.empty();
            const Rational duration = beat.duration;
            const bool isGrace = beat.grace != GraceType::None;
            voice.beats.push_back(std::move(beat));

            // Grace notes borrow time from their neighbours: they do not advance the position.
            if (!isGrace)
            {
                const auto next = Rational::tryAdd(position, duration);
                if (!next)
                {
                    if (!positionOverflowWarned)
                    {
                        positionOverflowWarned = true;
                        diag.warn("Beat positions overflowed; the rest of the voice was dropped");
                    }
                    return;
                }
                position = *next;
            }
        }
    }

    bool convertNote(const NoteDef& def, const TrackDef& track, const StaffDef& staff, Note& out)
    {
        out.tie = def.tie;
        out.effects = def.effects;
        out.articulation = def.articulation;

        if (track.kind == InstrumentKind::Drums)
        {
            // The Midi property of a drum note is the INPUT number; the sound is defined by the
            // articulation, whose OutputMidiNumber is what plays.
            int midi = -1;
            const auto idx = static_cast<std::size_t>(def.articulation);
            if (idx < track.articulationMidi.size() && track.articulationMidi[idx] > 0)
                midi = track.articulationMidi[idx]; // (clamped to 127 where it is read)
            else if (def.midi && *def.midi >= 0 && *def.midi <= 127)
                midi = *def.midi;
            if (midi < 0)
            {
                diag.warn(
                    [&]
                    {
                        return "Drum note " + std::to_string(def.id) +
                               " has no resolvable articulation and was skipped";
                    });
                return false;
            }
            out.string = 0;
            out.fret = 0;
            out.midiPitch = midi;
            return true;
        }

        out.writtenPitch = def.written;
        const bool hasMidi = def.midi && *def.midi >= 0 && *def.midi <= 127;
        // A track whose instrument is not fretted has no strings, whatever tuning, string and fret the file holds on it.
        const int tuningSize = static_cast<int>(staff.tuningLowestFirst.size());
        const int stringCount = track.tabCapable ? tuningSize : 0;
        if (def.gpifString && def.fret && stringCount > 0)
        {
            const int fret = *def.fret;
            if (fret < 0 || fret > kMaxFret)
            {
                diag.warn(
                    [&]
                    {
                        return "Note " + std::to_string(def.id) + ": fret " + std::to_string(fret) +
                               " out of range; skipped";
                    });
                return false;
            }
            const int gpifString = *def.gpifString;
            if (gpifString < 0 || gpifString >= stringCount)
            {
                diag.warn(
                    [&]
                    {
                        return "Note " + std::to_string(def.id) + ": string " + std::to_string(gpifString) +
                               " out of range; skipped";
                    });
                return false;
            }
            // GPIF counts from the lowest string (0); the model counts from the highest (1).
            out.string = stringCount - gpifString;
            out.fret = fret;
            out.midiPitch =
                hasMidi ? *def.midi
                        : std::clamp(staff.tuningLowestFirst[static_cast<std::size_t>(gpifString)] + staff.capo + fret,
                                     0, 127);
            return true;
        }

        // No usable string/fret (a staff without a tuning, an instrument that is not fretted, or a standard-notation-only
        // note): the note is a plain pitch, string and fret stay 0.
        if (!hasMidi && !track.tabCapable && def.gpifString && def.fret && tuningSize > 0 && *def.gpifString >= 0 &&
            *def.gpifString < tuningSize && *def.fret >= 0 && *def.fret <= kMaxFret)
        {
            // (No Midi on a note of such a track: the placeholder string and fret still give a pitch.)
            out.string = 0;
            out.fret = 0;
            out.midiPitch = std::clamp(
                staff.tuningLowestFirst[static_cast<std::size_t>(*def.gpifString)] + staff.capo + *def.fret, 0, 127);
            return true;
        }
        if (!hasMidi)
        {
            diag.warn([&]
                      { return "Note " + std::to_string(def.id) + " has no usable string/fret or pitch; skipped"; });
            return false;
        }
        out.string = 0;
        out.fret = 0;
        out.midiPitch = *def.midi;
        return true;
    }

    /**
     * The length of a pickup bar (Phase 7a): the longest voice of the first bar over all the tracks and staves (the end of its last
     * beat that is not a grace note; voices of rests only are left out). A pickup that is empty or not shorter than its time
     * signature is a normal bar.
     */
    void finishPickup(ScoreModel& model)
    {
        if (model.masterBars.empty() || !model.masterBars.front().anacrusis)
            return;
        MasterBar& first = model.masterBars.front();
        Rational longest;
        for (const auto& track : model.tracks)
            for (const auto& staff : track.staves)
            {
                if (staff.bars.empty())
                    continue;
                for (const auto& voice : staff.bars.front().voices)
                {
                    // A voice of rests only (a track that is silent in the pickup) does not set its length.
                    const bool silent = std::all_of(voice.beats.begin(), voice.beats.end(),
                                                    [](const Beat& beat) { return beat.isRest || beat.notes.empty(); });
                    if (silent)
                        continue;
                    for (const auto& beat : voice.beats)
                    {
                        if (beat.grace != GraceType::None)
                            continue;
                        const auto end = Rational::tryAdd(beat.start, beat.duration);
                        if (end && *end > longest)
                            longest = *end;
                    }
                }
            }
        if (longest > Rational(0) && longest < first.timeSig.duration())
        {
            first.pickupDuration = longest;
            return;
        }
        first.anacrusis = false;
        diag.warn("Master bar 1: the notes of the pickup (anacrusis) are not shorter than its time signature, or there are none; "
                  "it is played as a full bar");
    }

    // ----- audio track (BackingTrack, Assets, sync points) ------------------------------------

    /** A tempo of a sync point: usable when it is in (0, kMaxBpm]. */
    static std::optional<double> usableTempo(const std::optional<double>& bpm)
    {
        if (bpm && *bpm > 0.0 && *bpm <= kMaxBpm)
            return bpm;
        return std::nullopt;
    }

    /** One Automation of Type "SyncPoint" (MasterTrack/Automations). */
    void readSyncPoint(const juce::XmlElement& a)
    {
        if (syncDefs.size() >= GpifParser::kMaxSyncPoints)
        {
            if (!syncPointLimitWarned)
            {
                syncPointLimitWarned = true;
                diag.warn(
                    [&]
                    {
                        return "The audio track has more than " + std::to_string(GpifParser::kMaxSyncPoints) +
                               " sync points; the rest were skipped";
                    });
            }
            return;
        }
        const auto* value = a.getChildByName("Value");
        if (value == nullptr)
        {
            diag.warn("Sync point without a value was skipped");
            return;
        }
        // Guitar Pro 8 writes the master bar in Value/BarIndex, and in Automation/Bar the index of the bar in the play order
        // (repeats expanded; confirmed with a fixture: Bar 5 = BarIndex 2, BarOccurrence 1). The play-order index depends on
        // how Guitar Pro expands the repeats, so it is used only when BarIndex is missing (then the two are equal when the
        // score has no repeats).
        const auto barIndex = parseInt(childText(*value, "BarIndex"));
        const std::optional<int> bar = barIndex ? barIndex : parseInt(childText(a, "Bar"));
        const auto frame = parseNumber(childText(*value, "FrameOffset"));
        // A missing BarOccurrence means the first pass; one that is there but unreadable or negative would put the
        // point on a wrong pass, so the point is skipped.
        const auto* occurrenceElement = value->getChildByName("BarOccurrence");
        const auto occurrence = occurrenceElement != nullptr ? parseInt(textOf(occurrenceElement)) : std::optional<int>(0);
        if (!bar || !frame || !occurrence || *occurrence < 0)
        {
            diag.warn("Sync point without a valid bar, bar occurrence or frame offset was skipped");
            return;
        }

        SyncPoint sp;
        sp.barIndex = *bar;
        const auto position = parseNumber(childText(a, "Position"));
        if (!position && a.getChildByName("Position") != nullptr)
            diag.warn("Sync point with an invalid position; the start of the bar is used");
        sp.positionRatio = std::clamp(position.value_or(0.0), 0.0, 1.0);
        sp.barOccurrence = *occurrence;
        sp.frameOffset = std::clamp(*frame, -kMaxAudioFrames, kMaxAudioFrames);
        sp.modifiedTempo = usableTempo(parseNumber(childText(*value, "ModifiedTempo")));
        sp.originalTempo = usableTempo(parseNumber(childText(*value, "OriginalTempo")));
        syncDefs.push_back(sp);
    }

    void finishSyncPoints(ScoreModel& model)
    {
        const auto barCount = static_cast<int>(model.masterBars.size());
        std::size_t outside = 0;
        for (const auto& sp : syncDefs)
        {
            if (sp.barIndex < 0 || sp.barIndex >= barCount)
            {
                ++outside;
                continue;
            }
            model.syncPoints.push_back(sp);
        }
        if (outside > 0)
            diag.warn(
                [&]
                {
                    return std::to_string(outside) + " sync point(s) of the audio track are outside the score; skipped";
                });
        syncDefs.clear();
        syncDefs.shrink_to_fit();
    }

    /**
     * Content/Assets/<name> with a plain file name ([A-Za-z0-9._-], not starting with a dot): the ZIP entry of embedded audio.
     * Anything else (another folder, "..", a backslash, a drive, an absolute path, control or non-ASCII characters) is
     * refused, so that the path can be used as a ZIP entry name later without further checks.
     */
    static bool isPlainAssetPath(const std::string& path)
    {
        static constexpr std::string_view kFolder = "Content/Assets/";
        if (path.size() <= kFolder.size() || path.size() > GpifParser::kMaxEmbeddedPathBytes ||
            path.compare(0, kFolder.size(), kFolder) != 0)
            return false;
        const std::string_view name = std::string_view(path).substr(kFolder.size());
        if (name.front() == '.')
            return false;
        return std::all_of(name.begin(), name.end(),
                           [](char c)
                           {
                               return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                                      c == '.' || c == '_' || c == '-';
                           });
    }

    /** GPIF BackingTrack (a child of the root) and the matching Assets/Asset. */
    void readBackingTrack(const juce::XmlElement& root, ScoreModel& model)
    {
        const auto* bt = root.getChildByName("BackingTrack");
        if (bt == nullptr)
            return;

        BackingTrack track;
        // Only an explicit "false" switches the audio off (as for Visible).
        track.enabled = lowerAscii(childText(*bt, "Enabled")) != "false";
        const std::string source = lowerAscii(limitedChildText(*bt, "Source", 32));
        track.source = (source.empty() || source == "local") ? BackingTrackSource::Local : BackingTrackSource::Other;
        track.assetId = limitedChildText(*bt, "AssetId", GpifParser::kMaxAssetIdBytes);
        if (bt->getChildByName("FramePadding") != nullptr)
        {
            if (const auto padding = parseNumber(childText(*bt, "FramePadding")))
                track.framePadding = std::clamp(*padding, -kMaxAudioFrames, kMaxAudioFrames);
            else
                diag.warn("The audio track has an invalid FramePadding; 0 is used");
        }
        track.semitones = std::clamp(parseInt(childText(*bt, "Semitones")).value_or(0), -48, 48);
        track.cents = std::clamp(parseInt(childText(*bt, "Cents")).value_or(0), -100, 100);
        track.solo = lowerAscii(childText(*bt, "PlaybackState")) == "solo";

        if (const auto* assets = root.getChildByName("Assets"); assets != nullptr && !track.assetId.empty())
            for (const auto* asset : assets->getChildWithTagNameIterator("Asset"))
            {
                if (shouldStop())
                    return;
                if (std::string(trimView(asset->getStringAttribute("id").toStdString())) != track.assetId)
                    continue;
                // Only EmbeddedFilePath is read: OriginalFilePath is a path on the author's computer.
                // Cut a little over the limit: a cut (on a UTF-8 boundary, at most 3 bytes short) still leaves a path
                // over the limit, which is refused.
                std::string path = limitedChildText(*asset, "EmbeddedFilePath", GpifParser::kMaxEmbeddedPathBytes + 4);
                if (isPlainAssetPath(path))
                    track.embeddedFilePath = std::move(path);
                else if (!path.empty())
                    diag.warn("The embedded file of the audio track has an unusual path; the audio is ignored");
                break;
            }

        model.backingTrack = std::move(track);
    }

    void finishTempos(ScoreModel& model)
    {
        const auto barCount = static_cast<int>(model.masterBars.size());
        for (const auto& t : tempoDefs)
        {
            if (t.bar < 0 || t.bar >= barCount)
            {
                diag.warn(
                    [&]
                    {
                        return "Tempo automation at bar " + std::to_string(static_cast<long long>(t.bar) + 1) +
                               " is outside the score; skipped";
                    });
                continue;
            }
            TempoChange c;
            c.barIndex = t.bar;
            c.positionRatio = t.position;
            c.bpmQuarter = t.bpmQuarter;
            c.referenceUnitRaw = t.unitRaw;
            c.linear = t.linear;
            c.visible = t.visible;
            model.tempos.push_back(c);
        }
        std::stable_sort(model.tempos.begin(), model.tempos.end(),
                         [](const TempoChange& a, const TempoChange& b)
                         {
                             if (a.barIndex != b.barIndex)
                                 return a.barIndex < b.barIndex;
                             return a.positionRatio < b.positionRatio;
                         });
    }
};

LoadResult makeError(LoadError error, std::string message)
{
    LoadResult result;
    result.error = error;
    result.message = std::move(message);
    return result;
}

LoadResult parseChecked(const std::string& gpifXml, const CancellationToken* cancel)
{
    std::string_view text(gpifXml);
    if (text.size() >= 3 && text.substr(0, 3) == "\xEF\xBB\xBF")
        text.remove_prefix(3);

    if (isCancelled(cancel))
        return makeError(LoadError::Cancelled, "The load was cancelled.");

    if (text.empty())
        return makeError(LoadError::MalformedXml, "The score data is empty.");
    if (text.size() > static_cast<std::size_t>(kMaxScoreXmlBytes))
        return makeError(LoadError::TooLarge, "The score data is larger than the supported maximum.");

    // Both checks scan the whole text themselves; nothing below relies on how juce::String treats
    // NUL bytes or invalid sequences.
    if (std::memchr(text.data(), 0, text.size()) != nullptr)
        return makeError(LoadError::MalformedXml, "The score data contains NUL bytes.");
    if (!isValidUtf8(text))
        return makeError(LoadError::MalformedXml, "The score data is not valid UTF-8.");

    const auto scan = prescanXml(text);
    if (scan.error != LoadError::None)
        return makeError(scan.error, scan.message);
    if (isCancelled(cancel))
        return makeError(LoadError::Cancelled, "The load was cancelled.");

    // The document tree is the only copy of the text that is kept alive; the temporary String
    // handed to the parser is released as soon as parsing is done.
    const auto xml = juce::XmlDocument::parse(juce::String::fromUTF8(text.data(), static_cast<int>(text.size())));
    if (xml == nullptr)
        return makeError(LoadError::MalformedXml, "The score data is not well-formed XML.");
    if (!xml->hasTagName("GPIF"))
        return makeError(LoadError::NotGpif, "The XML document is not a GPIF score (root element is not GPIF).");
    if (isCancelled(cancel))
        return makeError(LoadError::Cancelled, "The load was cancelled.");

    LoadResult result;
    Parser parser(result, cancel);
    parser.run(*xml);
    parser.finish();
    if (parser.hasFailed())
        result.score.reset();
    return result;
}

} // namespace

LoadResult GpifParser::parse(const std::string& gpifXml, const CancellationToken* cancel)
{
    try
    {
        return parseChecked(gpifXml, cancel);
    }
    catch (const std::bad_alloc&)
    {
        return makeError(LoadError::OutOfMemory, "Not enough memory to load the score.");
    }
    catch (...)
    {
        return makeError(LoadError::InternalError, "Unexpected error while loading the score.");
    }
}

} // namespace tss::core
