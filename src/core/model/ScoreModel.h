// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/model/Rational.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace tss::core
{

// ---------------------------------------------------------------------------------------------
// Enumerations
// ---------------------------------------------------------------------------------------------

enum class InstrumentKind
{
    Guitar,
    Bass,
    Drums,
    Other
};

enum class Clef
{
    Neutral,
    G2,
    F4,
    C3,
    C4
};

enum class TripletFeel
{
    None,
    Triplet8th,
    Triplet16th,
    Dotted8th,
    Dotted16th,
    Scottish8th,
    Scottish16th
};

/** Navigation symbols that are jumped TO. */
enum class DirectionTarget
{
    Coda,
    DoubleCoda,
    Segno,
    SegnoSegno,
    Fine
};

/** Navigation instructions that jump somewhere ("D.S. al Coda", ...). */
enum class DirectionJump
{
    DaCapo,
    DaCapoAlCoda,
    DaCapoAlDoubleCoda,
    DaCapoAlFine,
    DaSegno,
    DaSegnoAlCoda,
    DaSegnoAlDoubleCoda,
    DaSegnoAlFine,
    DaSegnoSegno,
    DaSegnoSegnoAlCoda,
    DaSegnoSegnoAlDoubleCoda,
    DaSegnoSegnoAlFine,
    DaCoda,
    DaDoubleCoda
};

enum class GraceType
{
    None,
    BeforeBeat,
    OnBeat
};

enum class Dynamic
{
    PPP,
    PP,
    P,
    MP,
    MF,
    F,
    FF,
    FFF
};

/** GPIF "Direction" of a brush stroke, an arpeggio or a pick stroke. GPIF Up is drawn as an arrow that points DOWN. */
enum class StrokeDirection : std::uint8_t
{
    None,
    Up,
    Down
};

/** Kind of a fermata (GPIF Fermata/Type). */
enum class FermataType : std::uint8_t
{
    Short,
    Medium,
    Long
};

/** Kind of an ornament of a note (GPIF Note/Ornament). */
enum class Ornament : std::uint8_t
{
    None,
    Turn,
    InvertedTurn,
    UpperMordent,
    LowerMordent
};

/** GPIF Beat/Wah. */
enum class WahKind : std::uint8_t
{
    None,
    Open,
    Closed
};

/** GPIF Beat/Golpe: a tap on the guitar body with a finger or with the thumb. */
enum class GolpeKind : std::uint8_t
{
    None,
    Finger,
    Thumb
};

/** GPIF Beat/Hairpin. */
enum class HairpinKind : std::uint8_t
{
    None,
    Crescendo,
    Decrescendo
};

/** GPIF Beat/Fadding (sic). */
enum class FadeKind : std::uint8_t
{
    None,
    FadeIn,
    FadeOut,
    VolumeSwell
};

/**
 * GPIF Beat/Ottavia (Phase 7a): the beat is written under an octave line. The written pitch (TransposedPitch) and the sound
 * (Midi) do NOT include the shift (Guitar Pro 8, ottava.gp): the notes are drawn this many octaves lower (8va, 15ma) or
 * higher (8vb, 15mb) than their written pitch.
 */
enum class Ottava : std::uint8_t
{
    None,
    Alta8,   // 8va
    Bassa8,  // 8vb
    Alta15,  // 15ma
    Bassa15  // 15mb
};

/** How many octaves the notes under an octave line are drawn above (+) or below (-) their written pitch. */
constexpr int ottavaDrawShift(Ottava ottava) noexcept
{
    switch (ottava)
    {
    case Ottava::Alta8:
        return -1;
    case Ottava::Bassa8:
        return 1;
    case Ottava::Alta15:
        return -2;
    case Ottava::Bassa15:
        return 2;
    case Ottava::None:
        break;
    }
    return 0;
}

/** GPIF Bar/SimileMark (Phase 7a): a repeat sign instead of the content (Guitar Pro 8 writes no voice in such a bar). */
enum class SimileMark : std::uint8_t
{
    None,
    Simple,         // the one-bar sign: repeat the bar before
    FirstOfDouble,  // the first bar of the two-bar sign (repeat the two bars before)
    SecondOfDouble  // its second bar (the sign stands on the bar line between the two)
};

/** GPIF Beat/TransposedPitchStemOrientation: the stem direction Guitar Pro wrote for the beat (kept for tests; the layout decides itself). */
enum class StemHint : std::uint8_t
{
    None,
    Up,
    Down
};

/**
 * The noteheads that a drum articulation can name (GPIF Articulation/Noteheads, SMuFL names). Black, Half and Whole are the normal
 * heads; the others are the percussion heads of the standard drum kit. Unset: the value of a note that is not a drum note.
 */
enum class DrumNotehead : std::uint8_t
{
    Unset,
    Black,
    Half,
    Whole,
    XBlack,
    XHalf,
    XWhole,
    CircleX,
    CircleXHalf,
    CircleXWhole,
    CircleSlash,
    HeavyX,
    HeavyXHat,
    DiamondWhite,
    TriangleUpBlack,
    TriangleUpHalf,
    TriangleUpWhole,
    SlashedBlack2,
    Null
};
inline constexpr int kDrumNoteheadCount = 19;

/** GPIF Articulation/TechniquePlacement: where the technique symbol of a drum articulation goes (Phase 6c). */
enum class DrumTechniquePlacement : std::uint8_t
{
    Outside,
    Inside,
    Above,
    Below
};

/** GPIF Articulation/TechniqueSymbol (Phase 6c). */
enum class DrumTechniqueSymbol : std::uint8_t
{
    None,
    EdgeOfCymbal,
    StaccatoAbove,
    Parenthesis,
    Golpe,
    UpBow,
    DownBow
};

enum class TieState
{
    None,
    Origin,      // the note is tied to the following note
    Destination, // the note is the continuation of the preceding note
    Both         // middle of a chain of ties
};

enum class Vibrato
{
    None,
    Slight,
    Wide
};

enum class HarmonicType
{
    None,
    Natural,
    Artificial,
    Pinch,
    Tap,
    Semi,
    Feedback
};

enum class BendKind
{
    None,
    Bend,           // starts at pitch, bends up
    BendRelease,    // bends up and returns
    PreBend,        // note starts already bent and stays
    PreBendRelease, // note starts already bent and is released
    Custom          // any other shape; see NoteEffects::bendPoints
};

/** Bit values of NoteEffects::slides (taken from the Slide property of GPIF). */
namespace SlideFlag
{
inline constexpr std::uint32_t kShift = 1;
inline constexpr std::uint32_t kLegato = 2;
inline constexpr std::uint32_t kOutDown = 4;
inline constexpr std::uint32_t kOutUp = 8;
inline constexpr std::uint32_t kInFromBelow = 16;
inline constexpr std::uint32_t kInFromAbove = 32;
/** Pick scrape: a rasp along the string after the note, downwards (64) or upwards (128). */
inline constexpr std::uint32_t kPickScrapeDown = 64;
inline constexpr std::uint32_t kPickScrapeUp = 128;
inline constexpr std::uint32_t kPickScrape = kPickScrapeDown | kPickScrapeUp;
inline constexpr std::uint32_t kAll =
    kShift | kLegato | kOutDown | kOutUp | kInFromBelow | kInFromAbove | kPickScrapeDown | kPickScrapeUp;
} // namespace SlideFlag

// ---------------------------------------------------------------------------------------------
// Score structure
// ---------------------------------------------------------------------------------------------

struct ScoreMetadata
{
    std::string title;
    std::string subTitle;
    std::string artist;
    std::string album;
    std::string words;
    std::string music;
    std::string copyright;
    std::string tabber;
    /** GPVersion element of the file (for diagnostics), e.g. "8.1.5". */
    std::string formatVersion;
};

struct TimeSignature
{
    int numerator = 4;
    int denominator = 4;

    /** Length of a bar in whole notes. */
    Rational duration() const
    {
        return Rational(numerator, denominator);
    }
};

/** Which accidentals Guitar Pro prefers when a key or a pitch can be spelled either way (GPIF "TransposeAs"). */
enum class KeySpelling : std::uint8_t
{
    Unspecified,
    Sharps,
    Flats
};

struct KeySignature
{
    /** Number of accidentals: positive = sharps, negative = flats (-7..7). */
    int accidentalCount = 0;
    bool minor = false;
    /**
     * GPIF Key/TransposeAs ("Sharps" or "Flats"; anything else Unspecified). Only used by the standard notation to
     * choose between enharmonic spellings (a written key of 6 sharps or flats, the notes of a key without
     * accidentals) when a pitch has no spelling of its own.
     */
    KeySpelling transposeAs = KeySpelling::Unspecified;
};

struct Section
{
    std::string letter;
    std::string text;
};

/**
 * A tempo change taken from MasterTrack/Automations (Type "Tempo").
 *
 * GPIF writes the value as "<bpm> <unit>", e.g. "100 2". The second number selects the note value
 * the BPM refers to. Only the code 2 (quarter note) occurs in the fixtures; the other codes follow
 * the tempo-unit choices of the Guitar Pro tempo dialog (1 eighth, 3 dotted quarter, 4 half,
 * 5 dotted half) and are UNVERIFIED. bpmQuarter is the BPM converted to quarter notes.
 */
struct TempoChange
{
    int barIndex = 0;           // 0-based master bar index
    double positionRatio = 0.0; // 0..1 within the bar (GPIF "Position")
    double bpmQuarter = 120.0;  // beats per minute, normalized to quarter notes
    int referenceUnitRaw = 2;   // raw unit code of the file (2 = quarter note)
    /**
     * GPIF "Linear". Confirmed in Guitar Pro 8: the flag is set on the START of a transition and
     * means that the tempo ramps linearly from THIS change to the NEXT tempo change.
     */
    bool linear = false;
    /**
     * GPIF "Visible": false when the author hid the tempo mark in the score. A hidden change still changes the tempo
     * (TempoMap); only its mark is not drawn.
     */
    bool visible = true;
};

/**
 * The length of the note value of a tempo reference unit code (TempoChange::referenceUnitRaw) in quarter notes: 1 eighth (0.5),
 * 2 quarter (1), 3 dotted quarter (1.5), 4 half (2), 5 dotted half (3). std::nullopt for an unknown code. Only 2 is verified
 * against Guitar Pro 8 (see TempoChange).
 */
inline std::optional<double> tempoUnitInQuarters(int unitRaw) noexcept
{
    switch (unitRaw)
    {
    case 1:
        return 0.5;
    case 2:
        return 1.0;
    case 3:
        return 1.5;
    case 4:
        return 2.0;
    case 5:
        return 3.0;
    default:
        return std::nullopt;
    }
}

/** A fermata of a master bar (GPIF MasterBar/Fermatas/Fermata). */
struct Fermata
{
    FermataType type = FermataType::Medium;
    /** Position from the start of the bar in QUARTER NOTES (GPIF Offset; verified in 4/4 only). Never negative. */
    Rational offsetQuarters;
};

struct MasterBar
{
    TimeSignature timeSig;
    KeySignature keySig;
    bool repeatStart = false;
    /** 0 = no repeat end; N = total number of times the section is played (GPIF "count"). */
    int repeatEndCount = 0;
    /** Bit k set: the bar is played on pass k+1 (alternate ending bracket). 0 = always played. */
    std::uint32_t alternateEndingsMask = 0;
    std::vector<DirectionTarget> targets;
    std::vector<DirectionJump> jumps;
    std::optional<Section> section;
    /** GPIF MasterBar/DoubleBar: the bar ends with a double bar line. */
    bool doubleBar = false;
    TripletFeel tripletFeel = TripletFeel::None;
    /**
     * Beam grouping override of the bar (empty = default). The group sizes are counted in units of
     * 1/beamGroupUnit notes, e.g. 7/8 grouped 2+2+3 is {2, 2, 3} with beamGroupUnit 8.
     * Source: MasterBar XProperty ids 1124139264 + k (sizes) and 1124139010 (unit).
     */
    std::vector<int> beamGroups;
    int beamGroupUnit = 0;
    /** The fermatas of the bar, in the order of the file (at most GpifParser::kMaxFermatasPerBar). */
    std::vector<Fermata> fermatas;
    /**
     * GPIF MasterBar/Anacrusis (Phase 7a): the bar is a pickup, shorter than its time signature. The parser keeps the flag on the
     * first bar only, and only when the bar is really shorter (see pickupDuration).
     */
    bool anacrusis = false;
    /**
     * The played length of a pickup bar in whole notes: the longest voice of the bar over all the tracks (Guitar Pro writes only
     * the notes of the pickup, not the missing beats). Zero for a normal bar.
     */
    Rational pickupDuration;

    /** True for a usable pickup: the flag is set and 0 < pickupDuration < the length of the time signature. */
    bool isPickup() const
    {
        return anacrusis && pickupDuration > Rational(0) && pickupDuration < timeSig.duration();
    }

    /** Played length of the bar in whole notes: the time signature, or the shorter content of a pickup. */
    Rational duration() const
    {
        return isPickup() ? pickupDuration : timeSig.duration();
    }

    /** Length of a full bar of the time signature in whole notes (also for a pickup). */
    Rational fullDuration() const
    {
        return timeSig.duration();
    }

    /**
     * The part of a full bar that comes before the notes of a pickup (whole notes): the pickup stands at the END of a full bar,
     * the missing beats count as a rest at its start (decision of 2026-11-24). Zero for a normal bar.
     */
    Rational pickupLeadIn() const
    {
        return isPickup() ? timeSig.duration() - pickupDuration : Rational(0);
    }
};

struct BendPoint
{
    double offset = 0.0;       // 0..1 along the note (GPIF stores 0..100)
    double quarterTones = 0.0; // pitch offset in quarter tones (4 = one whole tone; GPIF 100 = 4)
};

struct NoteEffects
{
    bool hammerOnOrigin = false;      // this note starts a hammer-on / pull-off
    bool hammerOnDestination = false; // this note is the target of a hammer-on / pull-off
    std::uint32_t slides = 0;         // SlideFlag bits
    BendKind bendKind = BendKind::None;
    std::vector<BendPoint> bendPoints; // origin, middle point(s), destination
    bool palmMute = false;
    bool deadNote = false; // GPIF "Muted"
    bool letRing = false;
    Vibrato vibrato = Vibrato::None;
    HarmonicType harmonic = HarmonicType::None;
    double harmonicFret = 0.0; // GPIF "HarmonicFret" (HFret)
    // Articulations (GPIF Note/Accent bit flags: 1 staccato, 4 heavy accent, 8 accent, 16 tenuto).
    bool staccato = false;
    bool accent = false;      // ">"
    bool heavyAccent = false; // "^" (marcato)
    bool tenuto = false;
    bool ghost = false;       // GPIF Note/AntiAccent "Normal": a note in parentheses
    bool tapped = false;      // Note property "Tapped"
    bool leftHandTapped = false; // Note property "LeftHandTapped"
    /** GPIF Note/Trill: the MIDI number of the note the trill alternates with; 0 = no trill. The speed is not kept. */
    int trillMidi = 0;
    Ornament ornament = Ornament::None; // GPIF Note/Ornament

    /** True when the note carries any of the staccato, accent, heavy accent and tenuto marks. */
    bool hasArticulation() const noexcept
    {
        return staccato || accent || heavyAccent || tenuto;
    }
};

/**
 * A pitch as it is written on a staff: a letter, an alteration and an octave. This is the SPELLING (E-flat and
 * D-sharp are different), which a MIDI number cannot express.
 *
 * The octave is the scientific one (middle C is C4; MIDI number = 12 * (octave + 1) + semitone of the letter +
 * alter). GPIF counts one higher (its middle C is octave 5): the parser subtracts 1.
 */
struct SpelledPitch
{
    int step = 0;   // 0 = C, 1 = D, 2 = E, 3 = F, 4 = G, 5 = A, 6 = B
    int alter = 0;  // -2 (double flat) .. +2 (double sharp)
    int octave = 4; // scientific octave number

    bool operator==(const SpelledPitch& other) const noexcept = default;
};

struct Note
{
    /**
     * Pitched tracks: 1-based string number where 1 is the HIGHEST-pitched string (the top line
     * of the tab), i.e. the reverse of GPIF, which counts from 0 at the lowest string.
     * Drum tracks and tracks without a tuning: 0.
     */
    int string = 0;
    /** Fret as shown in the tab (relative to the capo). Drum tracks: 0. */
    int fret = 0;
    /** Sounding MIDI note number. Drum tracks: OutputMidiNumber of the articulation. */
    int midiPitch = 0;
    /** Index into the track's flattened articulation list (InstrumentSet elements in order). */
    int articulation = 0;
    TieState tie = TieState::None;
    NoteEffects effects;
    /**
     * The pitch as Guitar Pro writes it on the staff (GPIF note property "TransposedPitch": already transposed for
     * the instrument, spelled for the key). Absent when the file has none or it was unusable; the standard notation
     * then derives a spelling from midiPitch / string / fret (see notation/StaffPosition.h). The "ConcertPitch"
     * property is not kept: it is the sounding pitch, which equals midiPitch (checked on the fixtures; only
     * harmonics differ, where Midi is the harmonic and ConcertPitch the fretted note). Never set on drum notes.
     */
    std::optional<SpelledPitch> writtenPitch;
};

/**
 * GPIF Beat/Whammy: the movement of the tremolo bar during the beat. Values are in hundredths of a whole tone (-100 = the bar
 * pressed down by a whole tone), offsets in percent of the beat (0..100).
 */
struct WhammyBar
{
    double originValue = 0.0;
    double middleValue = 0.0;
    double destinationValue = 0.0;
    double originOffset = 0.0;
    double middleOffset1 = 50.0;
    double middleOffset2 = 50.0;
    double destinationOffset = 100.0;
};

struct BeatEffects
{
    std::string text; // free text above the beat
    /** Slashes of a tremolo picking across the stem: 0 = none, 1 (eighth), 2 (sixteenth), 3 (thirty-second). */
    int tremoloSlashes = 0;
    StrokeDirection brush = StrokeDirection::None;     // GPIF Beat property "Brush"
    StrokeDirection arpeggio = StrokeDirection::None;  // GPIF Beat element "Arpeggio"
    StrokeDirection pickStroke = StrokeDirection::None; // GPIF Beat property "PickStroke" (Up = up bow V, Down = down bow)
    bool slapped = false;
    bool popped = false;
    // Phase 4d-2.
    std::optional<WhammyBar> whammy;
    WahKind wah = WahKind::None;
    bool rasgueado = false; // GPIF Beat property "Rasgueado" (the pattern is not kept)
    GolpeKind golpe = GolpeKind::None;
    bool deadSlapped = false; // GPIF Beat/DeadSlapped: a beat without notes that is a slap on the dead strings (drawn as an X)
    HairpinKind hairpin = HairpinKind::None;
    FadeKind fade = FadeKind::None;
    Ottava ottava = Ottava::None; // Phase 7a
};

/** One articulation of a drum kit (GPIF InstrumentSet/Elements/Element/Articulations/Articulation). */
struct DrumArticulation
{
    std::string elementType; // GPIF Element/Type: "snare", "hiHat", ...
    /** GPIF StaffLine: 0 = the top line of the staff, +1 = half a staff space further down (negative: above the staff). */
    int staffLine = 3;
    /** GPIF order: [black, half, whole] (the reverse of the layout's NoteheadKind: Whole = 0, Half = 1, Black = 2). */
    std::array<DrumNotehead, 3> noteheads{DrumNotehead::Black, DrumNotehead::Half, DrumNotehead::Whole};
    DrumTechniquePlacement placement = DrumTechniquePlacement::Outside;
    DrumTechniqueSymbol technique = DrumTechniqueSymbol::None;
    int outputMidi = 0;
};

struct Beat
{
    /** Offset of the beat within the bar, whole note = 1. Grace beats share the next beat's start. */
    Rational start;
    /**
     * Notated length including dots and tuplets. For grace beats this is the notated value; they do
     * not advance the position within the voice.
     */
    Rational duration;
    /** Base note value without dots or tuplet (1/4 = quarter note). */
    Rational noteValue = Rational(1, 4);
    int dots = 0;
    int tupletNumerator = 1;   // "num" notes ...
    int tupletDenominator = 1; // ... in the time of "den" notes (3:2 triplet = 3, 2)
    bool isRest = false;
    GraceType grace = GraceType::None;
    Dynamic dynamic = Dynamic::F;
    std::vector<Note> notes;
    BeatEffects effects;
    /** The stem direction of the file (TransposedPitchStemOrientation); only for comparing the layout with Guitar Pro. */
    StemHint fileStem = StemHint::None;
};

struct Voice
{
    std::vector<Beat> beats;
};

struct Bar
{
    Clef clef = Clef::G2;
    SimileMark simile = SimileMark::None;
    /** Voice slots, trailing empty slots removed; an unused slot in the middle is an empty Voice. */
    std::vector<Voice> voices;
};

struct Staff
{
    std::vector<Bar> bars; // bars[masterBarIndex]
};

struct Track
{
    std::string name;
    std::string shortName;
    InstrumentKind instrument = InstrumentKind::Other;
    /** GPIF InstrumentSet/Type as written (e.g. "electricGuitar", "acousticPiano"); empty when the file has none. */
    std::string instrumentType;
    /**
     * False when the instrument type is known not to be fretted (a piano, a violin, a flute...): the track has no strings, so
     * tuningMidi is empty and the notes carry no string or fret, only their pitch (a file may hold a placeholder guitar tuning
     * and string / fret numbers on such a track; the parser leaves them out). True for the fretted instruments and for a type
     * that is missing or unknown (the tuning then decides whether the track can be shown as tablature).
     */
    bool tabCapable = true;
    /** String 1 (highest) first. Empty for drums. Taken from the first staff that has a tuning. */
    std::vector<int> tuningMidi;
    int capo = 0;
    /** Flattened OutputMidiNumber of every articulation of the instrument set (drum tracks). */
    std::vector<int> articulationMidi;
    /** The articulations of the drum kit, in the order of articulationMidi (Note::articulation indexes both). Empty for other tracks. */
    std::vector<DrumArticulation> drumKit;
    std::vector<Staff> staves; // usually 1
    /**
     * GPIF Track/Transpose, as written there: the sounding pitch is the written pitch + transposeChromatic +
     * 12 * transposeOctave (a guitar has octave -1: it sounds an octave below the notation). Only the octave of a
     * guitar or a bass is verified (fixtures); the sign of the chromatic part follows the same convention and is not
     * verified.
     */
    int transposeChromatic = 0;
    int transposeOctave = 0;
    /**
     * Notation flags of the track from Content/PartConfiguration (0x01 standard, 0x02 tablature, 0x04 slash,
     * 0x08 numbered); unset when the file has no such entry or it could not be read.
     */
    std::optional<std::uint8_t> partFlags;

    /** Semitones to add to a sounding pitch to get the pitch that is written on the staff. */
    int writtenOffsetSemitones() const
    {
        return -(transposeChromatic + 12 * transposeOctave);
    }

    int stringCount() const
    {
        return static_cast<int>(tuningMidi.size());
    }
};

/**
 * GPIF FrameOffset and FramePadding count frames at this rate, whatever the sample rate of the audio file (confirmed on 48 kHz
 * files: dividing by 48000 makes every ModifiedTempo about 11 BPM off, dividing by 44100 matches it exactly).
 */
inline constexpr double kGpifAudioFrameRate = 44100.0;

/** Largest |FrameOffset| and |FramePadding| that is kept (24 hours at kGpifAudioFrameRate); larger values are clamped. */
inline constexpr double kMaxAudioFrames = 24.0 * 3600.0 * kGpifAudioFrameRate;

/** Where the audio of a backing track comes from (GPIF BackingTrack/Source). */
enum class BackingTrackSource
{
    /** "Local": a file embedded in the .gp archive (Content/Assets/...). */
    Local,
    /** Anything else (Guitar Pro 8 also knows a YouTube video); not playable. */
    Other
};

/**
 * The audio track of a Guitar Pro 8 score (GPIF BackingTrack, with the matching GPIF Assets/Asset). Only the fields TabScoreSync
 * uses are kept; in particular the asset's OriginalFilePath (a path on the author's computer) is never read.
 */
struct BackingTrack
{
    /** GPIF Enabled: false opens the score with the audio switched off (it can be switched on later). */
    bool enabled = true;
    BackingTrackSource source = BackingTrackSource::Local;
    /** GPIF AssetId, cut to a few bytes; empty when absent. */
    std::string assetId;
    /**
     * GPIF FramePadding in kGpifAudioFrameRate frames, clamped to +-kMaxAudioFrames. Negative: the audio at -framePadding frames
     * is the start of bar 1 (the audio before it is an intro before the score); positive: the audio starts that much after
     * bar 1. Audio time of a sync point = (frameOffset - framePadding) / kGpifAudioFrameRate.
     */
    double framePadding = 0.0;
    /** GPIF Semitones / Cents (a transposition of the audio; every file seen so far has 0). Clamped to +-48 / +-100. */
    int semitones = 0;
    int cents = 0;
    /** GPIF PlaybackState "Solo" (Guitar Pro plays only the audio); TabScoreSync ignores it. */
    bool solo = false;
    /**
     * Assets/Asset[@id = assetId]/EmbeddedFilePath: the ZIP entry of the audio ("Content/Assets/<name>"). Empty when the
     * asset is missing or its path is not a plain relative path below Content/Assets/ (see GpifParser).
     */
    std::string embeddedFilePath;
};

/**
 * A sync point of the audio track (GPIF MasterTrack/Automations/Automation with Type "SyncPoint"): the position of a bar
 * instance of the playback order that a frame of the audio belongs to.
 */
struct SyncPoint
{
    /** 0-based master bar index (Value/BarIndex; Automation/Bar is the index in the play order and is not used). */
    int barIndex = 0;
    /** 0..1 within the bar (Automation/Position); for a pickup, of the pickup's own length (confirmed with a fixture). */
    double positionRatio = 0.0;
    /** Value/BarOccurrence: which time the bar is played, 0 = the first time in the playback order. */
    int barOccurrence = 0;
    /** Value/FrameOffset in kGpifAudioFrameRate frames, clamped to +-kMaxAudioFrames. */
    double frameOffset = 0.0;
    /** Value/ModifiedTempo: the constant quarter-note tempo from this point to the next one; nullopt when unusable. */
    std::optional<double> modifiedTempo;
    /** Value/OriginalTempo: the tempo of the score here (informative only). */
    std::optional<double> originalTempo;
};

struct ScoreModel
{
    ScoreMetadata metadata;
    std::vector<Track> tracks;
    std::vector<MasterBar> masterBars; // index = bar number - 1
    /** Sorted by (barIndex, positionRatio). May be empty. */
    std::vector<TempoChange> tempos;
    /** The audio track; absent when the file has none. */
    std::optional<BackingTrack> backingTrack;
    /** The sync points of the audio track in file order (only barIndex inside the score). May be empty. */
    std::vector<SyncPoint> syncPoints;
};

/**
 * The number of a bar as Guitar Pro 8 prints it (decision of 2026-11-24): masterBarIndex + 1, except in a score that starts with
 * a pickup, where the pickup has no number (0) and the first full bar is 1.
 */
inline int printedBarNumber(const ScoreModel& score, int masterBarIndex) noexcept
{
    const bool pickup = !score.masterBars.empty() && score.masterBars.front().isPickup();
    return masterBarIndex + (pickup ? 0 : 1);
}

} // namespace tss::core
