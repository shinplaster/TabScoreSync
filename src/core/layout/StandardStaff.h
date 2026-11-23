// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/layout/LayoutEngine.h"
#include "core/layout/LayoutResult.h"
#include "core/model/Rational.h"
#include "core/model/ScoreModel.h"
#include "core/notation/Accidentals.h"
#include "core/notation/ChordLayout.h"
#include "core/notation/KeySignatures.h"
#include "core/notation/PitchCurves.h"
#include "core/notation/StaffPosition.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace tss::core
{

/**
 * The five-line staff of the layout (Phase 4b, NotationMode::Standard).
 *
 * The engine (LayoutEngine.cpp) breaks bars into systems and stacks the rows; this module measures what a bar of the
 * standard notation needs (the extents of every onset, the height above and below the staff) and draws it.
 *
 * UNITS. Everything is in the engine's "u" (the distance between two tab lines at zoom 1). One staff space is
 * kStdSpace u. Positions on the staff are the steps of core/notation/StaffPosition.h (0 = bottom line, one step =
 * half a staff space, up is larger); vertical measures inside this module are in steps or in staff spaces ("sp").
 * The primitives are written in page units: the functions that draw take `unit` (page units per u).
 */

/** One staff space in u. The five lines are 4 staff spaces high (the tab staff of a guitar is 5 u high). */
inline constexpr double kStdSpace = 0.8;
inline constexpr double kStdStaffHeight = 4.0 * kStdSpace;

/**
 * Limits of one bar. A hostile file can ask for 16 voices of 4096 beats of 64 notes in a bar; everything beyond these
 * is dropped (the layout is then marked truncated). With them the primitives of a bar stay below kMaxStdBarPrimitives.
 */
inline constexpr std::size_t kMaxStdBeatsPerBar = 512;
inline constexpr std::size_t kMaxStdNotesPerBar = 1024;
inline constexpr int kMaxStdDots = 3;
/** A partly ghost chord gets parentheses around at most this many runs of ghost heads (a whole ghost chord has one pair). */
inline constexpr std::size_t kMaxGhostRuns = 2;
/** A drum beat draws at most this many technique symbols (ride edge, choke dot, up bow, ...; Phase 6c). The rest are left out. */
inline constexpr std::size_t kMaxDrumTechniqueMarks = 2;
/**
 * What the marks of one beat add at most (Phase 4d-1): the parentheses of a ghost note (2), the articulations (4), the slashes of a
 * tremolo picking (3), the arrow of a brush stroke or an arpeggio (2), and the technique symbols of a drum beat (Phase 6c).
 */
inline constexpr std::size_t kMaxStdBeatMarkPrimitives = 2 * kMaxGhostRuns + 4 + 3 + 2 + kMaxDrumTechniqueMarks;
/**
 * The pitch curves of Phase 4d-3 (bends, whammy bar): at most this many notes of a bar get one (the rest are left out), each
 * with a head in parentheses before the main head and kMaxCurveNodes after it; a small head draws the head, its accidental and up
 * to kMaxLedgerLines ledger lines, a line goes from one head to the next, the parentheses are 2 more.
 */
inline constexpr std::size_t kMaxStdCurvesPerBar = 32;
inline constexpr std::size_t kMaxStdCurveHeads = 1 + kMaxCurveNodes;
inline constexpr std::size_t kMaxStdCurvePrimitives = kMaxStdCurveHeads * (2 + kMaxLedgerLines) + 2 + kMaxStdCurveHeads;
/** A note draws its head, its accidental, 3 dots and the two lines of the slides before and after it. */
inline constexpr std::size_t kMaxStdNotePrimitives = 7;
/**
 * Worst case of what the notation of one bar draws: 512 beats of (24 ledger lines + 17 + the marks) and 1024 notes of 7 more
 * (the diamonds of the harmonics are notes too: the bar never has more than kMaxStdNotesPerBar), and the pitch curves.
 */
inline constexpr std::size_t kMaxStdBarNotationPrimitives =
    kMaxStdBeatsPerBar * (2 * kMaxLedgerLines + 17 + kMaxStdBeatMarkPrimitives) + kMaxStdNotePrimitives * kMaxStdNotesPerBar +
    kMaxStdCurvesPerBar * kMaxStdCurvePrimitives;
/** Signs of a clef change and a key change with the cancellation naturals. */
inline constexpr std::size_t kMaxStdChangePrimitives = 1 + 14;
inline constexpr std::size_t kMaxStdBarPrimitives =
    kMaxBarFixedPrimitives + kMaxStdChangePrimitives + kMaxStdBarNotationPrimitives + kMaxBarDecorationPrimitives;
static_assert(kMaxStdBarPrimitives + kMaxSystemFixedPrimitives <= kMaxLayoutSystemPrimitives,
              "a single standard bar must always fit into one system");
/**
 * Both notations (Phase 4c): a bar has both staves. The five-line staff is as above (its decorations are the one budget
 * of the bar, shared with the tab staff). The tab staff adds the bar lines and the time signature of the second staff (the
 * fixed part again), a mark per onset, and a knockout and a text per fret number; the fret numbers of a bar are limited to
 * kMaxStdNotesPerBar as the notes of the five-line staff are, and there is no rhythm and no rest on the tab staff.
 */
inline constexpr std::size_t kMaxBothBarPrimitives = kMaxStdBarPrimitives + kMaxBarFixedPrimitives + kMaxLayoutOnsetsPerBar +
                                                     2 * kMaxStdNotesPerBar + 2 * kMaxBarGraceMarks;
static_assert(kMaxBothBarPrimitives + kMaxSystemFixedPrimitives <= kMaxLayoutSystemPrimitives,
              "a single bar of both staves must always fit into one system");
/**
 * A grand staff (Phase 6a): a bar has up to kMaxLayoutStaves five-line staves. The beats, notes and pitch curves of all of them
 * share the limits of ONE bar above (each staff is measured with what the staves before it left: StdMeasureInput::beatBudget and
 * so on), so the notation of the bar draws no more than kMaxStdBarNotationPrimitives whatever the number of staves. Each staff
 * after the first adds the bar lines and the time signature (the fixed part) and the signs of a clef or key change.
 */
inline constexpr std::size_t kMaxGrandBarPrimitives =
    kMaxStdBarPrimitives + static_cast<std::size_t>(kMaxLayoutStaves - 1) * (kMaxBarFixedPrimitives + kMaxStdChangePrimitives);
static_assert(kMaxGrandBarPrimitives + systemPrimitiveOverhead(static_cast<std::size_t>(kMaxLayoutStaves)) <=
                  kMaxLayoutSystemPrimitives,
              "a single bar of a grand staff must always fit into one system");

/** Half the width and the thickness of the X of a dead slap (u): drawn over the whole height of a staff, in place of a rest. */
inline constexpr double kDeadSlapHalfWidth = 1.1;
inline constexpr double kDeadSlapThickness = 0.3;

/** Draw the letters H and P over the slurs of hammer-ons and pull-offs (as the tab does). To be checked against GP8. */
inline constexpr bool kStdSlurLetters = true;

/** A tie, slur or slide from a note to the next one. */
enum class StdSpanKind : std::uint8_t
{
    Tie,
    HammerPull,
    Slide,
    LegatoSlide
};

struct StdSpan
{
    StdSpanKind kind = StdSpanKind::Tie;
    std::size_t beat = 0;       // origin beat (index into StdBar::beats)
    std::size_t note = 0;       // origin note (index into StdBeat::notes)
    bool destNextBar = false;
    Rational destStart;         // start of the destination beat in its bar
    int voice = 0;
    int destNoteIndex = -1;     // index into the destination model beat's notes
    int originFret = 0;
    int destFret = 0;
    bool down = false;          // the arc curves below the notehead
    double tieRank = 0.0;       // ties of a chord: 0 (the middle) .. 1 (the outermost) bulge more
    /**
     * Phase 4d-3 (labels over one arc, as in the tab). A slide on the note of a hammer-on / pull-off has its "sl." over the arc of
     * the hammer-on / pull-off (`slideOnArc` on the Slide), above its letter (`stackedLabel` on the HammerPull when it has one).
     * A legato slide whose destination (in the same bar) starts a plain hammer-on / pull-off shares one arc with it: the arc runs
     * from the origin of the slide to the destination of the hammer-on / pull-off, with "sl." over the first part and the letter
     * over the second. The LegatoSlide (`mergedHead`) then draws its line only, the HammerPull (`mergedTail`) the arc from
     * the head (`mergedFromBeat`, `mergedFromNote`) of the slide.
     */
    bool slideOnArc = false;
    bool stackedLabel = false;
    bool mergedHead = false;
    bool mergedTail = false;
    std::size_t mergedFromBeat = 0;
    std::size_t mergedFromNote = 0;
};

/** One notehead of a beat. */
struct StdNote
{
    SpelledPitch pitch;
    int position = 0;
    int string = 0;
    int fret = 0;
    AccidentalKind accidental = AccidentalKind::None;
    NoteheadSide side = NoteheadSide::Normal;
    NoteheadStyle style = NoteheadStyle::Normal;
    bool shared = false; // not drawn: the notehead of another voice (a unison) is used
    bool tieDestination = false;
    /**
     * A drum staff (Phase 6c): the head of the note for the note value of its beat, as the drum kit lists it (Unset on every other
     * staff: the head is then NoteheadKind + style), and the articulation it comes from (-1 on every other staff).
     */
    DrumNotehead drumHead = DrumNotehead::Unset;
    int articulation = -1;
    bool ghost = false;          // drawn inside parentheses (see StdBeat::ghost)
    /** A diamond added to the chord for a harmonic (Phase 4d-3): not a note of the model (noteIndex is the note it belongs to). */
    bool extra = false;
    /** A short line before the head (+1: from below, rising; -1: from above, falling) and after it (+1: up, -1: down). */
    std::int8_t slideIn = 0;
    std::int8_t slideOut = 0;
    std::uint16_t noteIndex = 0; // index into the model beat's notes
    /** x of the left edge of the head and its width (u): relative to the onset (grace notes: to their own column). */
    double headLeft = 0.0;
    double headWidth = 0.0;
    /** x of the origin of the accidental glyph, same reference (valid when accidental != None). */
    double accX = 0.0;
};

/** A technique symbol of a drum beat (Phase 6c): a glyph at a fixed place. Positions as ArticSymbol (x relative to the onset, y in staff spaces). */
struct StdTechMark
{
    std::uint32_t codepoint = 0;
    double x = 0.0;         // u: the left end of the glyph
    double yBaseline = 0.0; // staff spaces above the bottom line
    double top = 0.0;       // the ink
    double bottom = 0.0;
    double scale = 1.0;     // the glyph is drawn at this fraction of the notation size
};

/** A beat of one voice (a chord, a rest or a grace note). */
struct StdBeat
{
    std::size_t onset = 0;
    int voice = 0;
    Rational start;
    GraceType grace = GraceType::None;
    bool rest = false;
    int restKind = 0;
    bool wholeBarRest = false;
    /** A rest that is a dead slap (an X over the staff, drawn by the engine): no rest sign, no dots; it needs the room of the X. */
    bool deadSlap = false;
    NoteheadKind head = NoteheadKind::Black;
    int dots = 0;
    int level = 0;       // flags / beams (0 for a quarter note and longer)
    bool hasStem = false;
    StemDirection stem = StemDirection::Down;
    bool beamed = false;
    int beamGroup = -1;
    std::vector<StdNote> notes;
    int lowest = 0;      // positions of the notes
    int highest = 0;
    LedgerLines ledger;
    /** u: shift of the whole chord to the right (a voice that would collide with another). */
    double dx = 0.0;
    /** x of the centre of the stem (u, relative to the onset; grace notes: to their column). */
    double stemX = 0.0;
    /** Steps: the end of the stem when it is not beamed (a beamed stem ends on the beam, see emit). */
    double stemEnd = 0.0;
    /** Grace notes: width of the column of the accidentals and of the heads with the flag (u). */
    double graceAccWidth = 0.0;
    double graceColumnWidth = 0.0;

    // ---- Marks of Phase 4d-1 ----
    /** Union of the articulations of the notes (StdArtic bits). Drawn on the side of the heads that is opposite the stem. */
    std::uint8_t articulations = 0;
    /**
     * The chord is drawn in parentheses from the highest to the lowest ghost note (positions `ghostLow`..`ghostHigh`; all the
     * notes of a chord of ghost notes).
     */
    bool ghost = false;
    int ghostLow = 0;
    int ghostHigh = 0;
    /** Slashes of a tremolo picking across the stem (0..3). Not drawn without a stem. */
    int tremolo = 0;
    /** Brush stroke / arpeggio arrow to the left of the chord (None = no arrow). A brush is only set when the staff draws it. */
    StrokeDirection brush = StrokeDirection::None;
    StrokeDirection arpeggio = StrokeDirection::None;
    /** u: x of the centre of the arrow relative to the onset (negative: left of it); valid when brush or arpeggio is set. */
    double strokeX = 0.0;
    /** A drum staff (Phase 6c): the technique symbols (placed by placeDrumTechniques: above or below the beat, outside the staff). */
    std::array<StdTechMark, kMaxDrumTechniqueMarks> techMarks{};
    std::uint8_t techCount = 0;
};

/** Bits of StdBeat::articulations. */
namespace StdArtic
{
inline constexpr std::uint8_t kStaccato = 1;
inline constexpr std::uint8_t kTenuto = 2;
inline constexpr std::uint8_t kAccent = 4;
inline constexpr std::uint8_t kHeavyAccent = 8;
} // namespace StdArtic

/** A point of a pitch curve after the main head: a small notehead, or the end of the line at the next beat. */
struct StdCurveNode
{
    int position = 0;
    AccidentalKind accidental = AccidentalKind::None;
    bool head = true;
};

/**
 * The small heads that Guitar Pro 8 draws next to a note for a bend or a whammy bar, and the line through them (Phase 4d-3).
 * The line runs from the main head (or from the head in parentheses before it) over a roof to the next head, on the side of the
 * heads opposite the stem; the last head is next to the next beat.
 */
struct StdCurve
{
    std::size_t beat = 0; // index into StdBar::beats
    std::size_t note = 0; // index into StdBeat::notes (the head the line starts at)
    bool above = false;   // the line is above the heads (the stem is down)
    bool hasPre = false;
    int prePosition = 0;
    AccidentalKind preAccidental = AccidentalKind::None;
    /** u, relative to the onset (see StdNote): the head in parentheses, its accidental, the two parentheses, the left end of the ink. */
    double preHeadLeft = 0.0;
    double preAccX = 0.0;
    double preParenLeft = 0.0;
    double preParenRight = 0.0;
    double preInkLeft = 0.0;
    /** u, relative to the onset: the right edge of what the heads after the main head start from (the rightmost head of the chord, its dots). */
    double rightBase = 0.0;
    std::vector<StdCurveNode> nodes;
    /** u: the least room after the main head that the heads need (the right edge of the last head, from the onset). */
    double rightInk = 0.0;
    /** Upper bound of the primitives of the curve. */
    std::size_t primitives = 0;
};

struct StdBeamGroup
{
    std::vector<std::size_t> members; // indices into StdBar::beats, in order
    StemDirection dir = StemDirection::Down;
    int levels = 1;
};

struct StdTuplet
{
    std::vector<std::size_t> members;
    int numerator = 3;
    bool coveredByBeam = false;
};

/** What the notation of an onset needs on the page (u). */
struct StdOnsetExtent
{
    double leftInk = 0.0;  // how far the ink reaches left of the onset x (accidentals, displaced heads)
    double rightInk = 0.0; // and right of it (displaced heads, dots, flags)
    double graceWidth = 0.0;
    /** How far the ink of the onset reaches above the top line (u; 0 = not at all): heads, accidentals, stems, rests, slurs. */
    double topInk = 0.0;
    /**
     * u, relative to the onset (negative: left of it): the left edge of the notes of the onset, over all voices: the heads and every
     * column of accidentals (and the parenthesis of a ghost note). What a slide into a note and the head in parentheses before a bent
     * note keep clear of. 0 for an onset without notes.
     */
    double noteLeft = 0.0;
};

/** A measured bar of the standard staff. */
struct StdBar
{
    Clef clef = Clef::G2;
    int keyCount = 0;
    Clef previousClef = Clef::G2;
    int previousKeyCount = 0;
    bool clefChanged = false;
    bool keyChanged = false;
    bool multiVoice = false;
    /** A drum staff (Phase 6c): the percussion clef, no key signature, no clef or key change. */
    bool percussion = false;
    /** u: room before the time signature for a clef change and a key change (not drawn at the start of a system). */
    double clefChangeWidth = 0.0;
    double keyChangeWidth = 0.0;

    std::vector<StdBeat> beats;
    std::vector<StdBeamGroup> beams;
    std::vector<StdTuplet> tuplets;
    std::vector<StdSpan> spans;
    std::vector<StdCurve> curves;
    std::vector<StdOnsetExtent> onsets; // parallel to the onsets of the bar

    /** u: how far the ink reaches above the top line and below the bottom line (0 = not at all). */
    double inkAbove = 0.0;
    double inkBelow = 0.0;
    /** Upper bound of the primitives of the notation of this bar (without the bar number, lines, decorations). */
    std::size_t primitiveEstimate = 0;
    /** Decoration budget the spans of this bar may use at most. */
    std::size_t spanDecorations = 0;
    bool truncated = false;           // beats or notes were dropped (limits)
    bool decorationsDropped = false;  // spans were left out (budget)
};

/** What measureStdBar needs to know about a bar. */
struct StdMeasureInput
{
    const Track* track = nullptr;
    const Bar* bar = nullptr;          // may be null (no content)
    const Bar* nextBar = nullptr;      // may be null
    const MasterBar* master = nullptr;
    const MasterBar* previousMaster = nullptr; // null for the first bar
    const Bar* previousBar = nullptr;
    /** The staff is the staff of a drum kit (Phase 6c): the positions and the heads come from the articulations of the kit. */
    bool percussion = false;
    Rational barDuration;
    /** Distinct starts of the onsets of the bar (sorted, the first is 0) and their positions in quarter notes. */
    std::span<const Rational> onsetStarts;
    std::span<const double> onsetPpq;
    /** The decoration budget already used by the bar (texts, tempo, ...) when the spans are collected. */
    std::size_t decorationsSoFar = 0;
    /**
     * The staff draws the arrow of a brush stroke (the five-line staff alone does; next to the tab staff only the tab staff
     * does, as Guitar Pro 8 shows it).
     */
    bool brushOnStaff = true;
    /** The staff draws the octave lines of its notes and moves the notes under them (the top staff of a track; Phase 7a). */
    bool octaveLines = true;
    /**
     * What the bar may use of the limits of a bar (kMaxStdBeatsPerBar and so on): all of it for a single staff, what the staves
     * before it left for a staff of a grand staff. Whatever does not fit is cut off (the bar is then marked truncated).
     */
    std::size_t beatBudget = kMaxStdBeatsPerBar;
    std::size_t noteBudget = kMaxStdNotesPerBar;
    std::size_t curveBudget = kMaxStdCurvesPerBar;
    /** The decorations a bar may draw in all (kMaxBarDecorationPrimitives; less when a layout shows several tracks). */
    std::size_t decorationBudget = kMaxBarDecorationPrimitives;
};

/** Measures one bar. Total: bounded by the limits above, no throw (but may run out of memory like everything). */
StdBar measureStdBar(const StdMeasureInput& input);

/**
 * Makes room in `current` for the ends of the ties, slurs and slides that come over the bar line from `previous`
 * (they curve around the destination notes of the first beats). Call once the bar before it is measured.
 */
void stdAddIncomingInk(StdBar& current, const StdBar& previous);

/**
 * Room (u) to add before the first onset of a bar so that its ink clears the number of the bar. The number stands at a fixed
 * height (`rise` above the top line) whatever the notes are; the onsets whose ink reaches up above `rise` and overlaps
 * [x, x + width] horizontally are moved right until their ink starts `gap` right of the number. `onsetX` are the x of the
 * onsets (any origin, the same as `x`). 0 when nothing collides.
 */
double stdBarNumberPad(const StdBar& bar, std::span<const double> onsetX, double x, double width, double rise, double gap);

// ---- Header (clef and key signature at the start of a system, changes inside it) ----

/** Width (u) of the clef region and the key signature at the start of a system, from the left edge of the staff. */
double stdHeaderWidth(Clef clef, int keyCount, bool percussion = false);
double stdClefChangeWidth(Clef clef);
/** Width (u) of the cancellation naturals and the new signature of a key change (0 when nothing is drawn). */
double stdKeyChangeWidth(int previousCount, int newCount);

/** Where on the page the primitives of the standard staff go. */
struct StdTarget
{
    std::vector<Primitive>* out = nullptr;
    double unit = 1.0;      // page units per u
    double staffTop = 0.0;  // u: y of the top line
};

/** The five lines, the line at the start, the clef and the key signature. `staffLeft`/`staffRight` are in u. */
void emitStdStaff(const StdTarget& target, double staffLeft, double staffRight, Clef clef, int keyCount,
                  bool percussion = false);

/** A clef change and a key change before a bar (starting at x, u). */
void emitStdChanges(const StdTarget& target, double x, const StdBar& bar);

/** Where the content of a bar of a system is (u). */
struct StdBarGeometry
{
    double x0 = 0.0;           // left edge of the bar
    double x1 = 0.0;           // right edge of the bar
    double contentLeft = 0.0;  // where the notes may start (after the signs at the start of the bar)
    double contentRight = 0.0; // where they must end (before the right bar line decoration)
    std::vector<double> onsetX;
};

/** Notes, rests, beams, tuplets and grace notes of a bar. */
void emitStdBar(const StdTarget& target, const StdBar& bar, const StdBarGeometry& geometry);

/** The bars of a system, for the ties, slurs and slides that leave a bar. */
struct StdSystemView
{
    std::vector<const StdBar*> bars;
    std::vector<const StdBarGeometry*> geoms;
    const StdBar* previousBar = nullptr; // the bar before the first one of the system (null for the first system)
    double systemEnd = 0.0;
};

/** Takes `cost` primitives from the decoration budget of a bar of the system; false = none left. */
using StdBudget = std::function<bool(std::size_t barInSystem, std::size_t cost)>;

/** The spans that start in bar k of the system (to the end of the system when their destination is not in it). */
void emitStdSpans(const StdTarget& target, const StdSystemView& view, std::size_t k, const StdBudget& budget);
/** The ends of the spans that started in the bar before the system. */
void emitStdIncomingSpans(const StdTarget& target, const StdSystemView& view, const StdBudget& budget);

/** Decoration cost of a span and of the piece of it that continues in the next system. */
std::size_t stdSpanCost(StdSpanKind kind, bool letter) noexcept;
std::size_t stdIncomingSpanCost(StdSpanKind kind) noexcept;
/**
 * What a collected span draws at most: stdSpanCost, but a legato slide that shares its arc draws its line only (1) and the
 * hammer-on / pull-off that draws the shared arc, its two labels (3 or 5): together less than the 4 + 3 they were given.
 */
std::size_t stdDrawnCost(const StdSpan& span, bool letter) noexcept;

} // namespace tss::core
