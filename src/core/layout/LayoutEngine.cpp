// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/LayoutEngine.h"

#include "core/layout/BandAllocation.h"
#include "core/layout/BeamGrouping.h"
#include "core/layout/CircleGroups.h"
#include "core/layout/DynamicMarks.h"
#include "core/layout/EffectMarks.h"
#include "core/layout/MarkShapes.h"
#include "core/layout/NotationText.h"
#include "core/layout/PrimitiveBounds.h"
#include "core/layout/SharedColumns.h"
#include "core/layout/SmuflMetrics.h"
#include "core/layout/StaffSlots.h"
#include "core/layout/StandardStaff.h"
#include "core/layout/TrackBudget.h"
#include "core/layout/TrackSelection.h"
#include "core/layout/TripletFeelMark.h"
#include "core/text/ExternalText.h"
#include "core/layout/TechniqueSpans.h"
#include "core/layout/TupletGrouping.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace tss::core
{

namespace
{

// All geometry below is in "staff units" (u): one u is the distance between two tab lines. The
// engine measures and breaks in u and multiplies by u * zoom when it writes a primitive, so the zoom
// scales the output exactly linearly.

// ---- Page ----
constexpr double kPageMargin = 1.5;
constexpr double kTopMargin = 0.8;
constexpr double kBottomMargin = 1.2;
constexpr double kSystemGap = 1.5;

// ---- Rows above the staff (heights; a system only gets the rows it uses) ----
constexpr double kRowSection = 1.9;
// The row of the navigation symbols (Phase 7a, compared with Guitar Pro 8): above the tempo marks. The glyphs (Segno, Coda; a
// Segno Segno is two segni and a Double Coda two codas) are a little larger than the marks of the notes and stand at the start of
// their bar; the texts ("D.S. al Coda", "fine") end at the right end of their bar, also when they reach into the bars before it.
// Glyphs and texts share one baseline. Symbols that would overlap are stacked in lines above it, as Guitar Pro 8 does (two targets
// of one bar: the first one in the lowest line; a text that reaches over the symbols of the bars before it: one line higher).
// The texts are set in a serif italic, as printed music writes them, and the glyphs are about as large as the texts (the owner's
// request after comparing with Guitar Pro 8, whose glyphs are larger: smaller glyphs keep the row low).
constexpr double kRowDirection = 2.2;
constexpr double kDirectionGlyphEm = 1.8;
constexpr double kDirectionFontSize = 1.35;
constexpr double kDirectionBaselineGap = 0.4; // from the bottom of the row up to the baseline (the coda reaches 0.28 u below it)
constexpr double kDirectionEndGap = 0.2;      // from the end of a text to the bar line
constexpr double kDirectionItemGap = 0.5;     // between two symbols of the row
constexpr double kDirectionGlyphPad = 1.1;    // from the start of the bar to the first glyph
constexpr double kDirectionGlyphGap = 0.1;    // between the two glyphs of a Segno Segno or a Double Coda
constexpr double kDirectionLaneHeight = 1.9;  // from one line of the row to the next (a coda clears the segno above it)
constexpr int kMaxDirectionLanes = 4;         // the most lines a bar reserves (a crowd beyond that moves right instead)
// The mark of a triplet feel (Phase 7a, compared with Guitar Pro 8): "(two eighths = the played rhythm)" at the start of the bar,
// in a row of its own above the tempo marks. The small notes are about as large as the note of a tempo mark.
constexpr double kFeelNoteSpace = 0.55; // a staff space of its small notes (u)
constexpr double kFeelRowGap = 0.3;     // air above and below the mark in its row
constexpr double kFeelBarPad = 0.1;     // from the bar line to the "("
constexpr double kFeelFontSize = 1.5;   // "(", "=" and ")": about as tall as the small notes, as in Guitar Pro 8
// The em size of a simile mark (Phase 7a): Guitar Pro 8 draws the sign about 2.4 staff spaces wide on both staves.
constexpr double kSimileEm = 3.1;
// Octave lines (Phase 7a, compared with Guitar Pro 8's ottava.gp): "8va" / "15ma" above the five-line staff, "8vb" / "15mb" below
// it, close to the notes under them, then a dashed line to the end of the last note and a hook towards the staff.
constexpr double kOttavaEm = 2.8;          // the label is about 1.9 staff spaces high, as in Guitar Pro 8
constexpr double kOttavaRoom = 1.8;        // what the line takes above (or below) the ink of the notes (u)
constexpr double kOttavaInkGap = 0.4;      // from the ink of the notes to the line
constexpr double kOttavaHook = 0.6;
constexpr double kOttavaLabelGap = 0.25;   // from the label to the dashes
constexpr double kRowTempo = 1.7;
constexpr double kRowCapo = 1.6; // "Capo 2": one line of text under the tempo marks, at the left edge of the staff
constexpr double kRowEnding = 1.8;
constexpr double kRowText = 1.3;
constexpr double kRowRun = 1.3;
constexpr double kRowHarmonic = 1.2;
constexpr double kRowVibrato = 1.1;
constexpr double kRowMarks = 1.7;    // pick stroke, tap, slap, pop, fermatas (and in the tab alone the articulations)
constexpr double kMarkStackRise = 1.5; // a fermata above the marks of its onset stands this much higher (row grows by it;
                                       // clears the tallest mark, the up bow: 1.98 staff spaces at kMarkEm)
constexpr double kOverlayBase = 1.5; // bar numbers; arcs and bends may need more
// The number of a bar stands at a fixed height; a bar whose ink would reach into it is moved right (stdBarNumberPad).
constexpr double kIncomingLeadHalf = 1.2; // half width of the first onset of a bar that spans arrive in (u)
constexpr double kBarNumberRise = 0.7;   // baseline above the top line (the same in every bar)
constexpr double kBarNumberHeight = 0.8; // from the baseline to the top of the digits, with a little air
constexpr double kBarNumberGap = 0.3;    // air between the number and the ink of the first onset that was moved right

/**
 * The y (u above the top line) of the baseline of an "8va" / "15ma" label over notes whose ink reaches `inkAbove` above the staff:
 * above the ink, and never lower than the bar numbers (which stand at a fixed height at the start of every bar).
 */
double octaveLabelRise(double inkAbove) noexcept
{
    return std::max(inkAbove + kOttavaInkGap, kBarNumberRise + kBarNumberHeight + kBarNumberGap);
}

/** What the five-line staff of a bar needs above its top line: its ink, and an octave line above it. */
double octaveAboveNeed(double inkAbove, bool ottavaAbove) noexcept
{
    return ottavaAbove ? octaveLabelRise(inkAbove) + kOttavaRoom - kOttavaInkGap : inkAbove;
}

// ---- Both notations (Phase 4c): the five-line staff above the tab staff ----
// The distance (u) from the bottom line of the five-line staff to the top line of the tab staff is at least this (Guitar Pro 8:
// about 3.0 u in a system without ink in between), and at least the lowest ink of the five-line staff (ledger lines, stems,
// tuplet brackets) plus kBothInkGap plus what the tab staff needs above its top line (the rows between the staves, bends, arcs,
// letters). Per system (a row: for the whole row), from the ink the system really has.
constexpr double kBothStaffGap = 3.0;
constexpr double kBothInkGap = 1.4;
// The bracket that joins the two staves at the start of a system (Both): the thick line and its hooks.
constexpr double kBracketThickness = 0.38;
constexpr double kBracketOffset = 0.7;  // from the left end of the staves to the centre of the line
constexpr double kBracketHookReach = 0.65; // how far the hooks reach right of the line
constexpr double kBracketHookRise = 0.55;

// ---- A grand staff (Phase 6a): several five-line staves of one track, one under the other (a piano) ----
// The distance (u) from the bottom line of a staff to the top line of the next is at least kGrandStaffGap (Guitar Pro 8: about 5.4
// staff spaces, the same in every system), and at least the lowest ink of the staff above (ledger lines, stems, the dynamics row
// that hangs under the staff) plus the highest ink of the staff below, less kGrandInkOverlap. So the gap only grows where ink would
// really collide. Per system (a row: for the whole row), from the ink the system really has.
constexpr double kGrandStaffGap = 4.3;
// Guitar Pro 8 lets the ink of the two staves overlap vertically by about this much (the stems that point at each other stand at
// different columns): the ink of the staves is added up less this.
constexpr double kGrandInkOverlap = 1.0;
/** The dynamics of a staff of a grand staff hang at least this far (u) below its bottom line (Guitar Pro 8: about 1.5 spaces to the glyph). */
constexpr double kGrandDynamicsDepth = 0.5;
/** One bar line through all the staves of a grand staff, not one per staff. Guitar Pro 8 draws one per staff: false. */
constexpr bool kGrandStaffConnectBarLines = false;
// The brace at the start of every system of a grand staff: a filled shape in the left margin, its right edge a little left of the
// start lines.
constexpr double kBraceWidth = 0.9;
constexpr double kBraceThickness = 0.32;
constexpr double kBraceGap = 0.25;

/**
 * Both notations: the rows above the staff that are placed between the staves (right above the tab staff) instead of above
 * the five-line staff at the top of the system. The rest (section, tempo, endings, text, vibrato and the bar numbers) stay
 * above the five-line staff. Let ring and palm mute are written above the tab staff in Both (Phase 4d-3, as Guitar Pro 8 does;
 * in the other notations they are above the only staff that is shown). To move a row, change it here. (Overlay is the row of
 * the staff itself and is always on its own staff.)
 */
constexpr bool isBetweenStaves(AboveBand band) noexcept
{
    switch (band)
    {
    case AboveBand::LetRing:
    case AboveBand::PalmMute:
    case AboveBand::Harmonic:
    case AboveBand::TabMarks:
        return true;
    case AboveBand::Section:
    case AboveBand::Direction:
    case AboveBand::TripletFeel:
    case AboveBand::Tempo:
    case AboveBand::Ending:
    case AboveBand::FreeText:
    case AboveBand::Vibrato:
    case AboveBand::StdMarks:
    case AboveBand::Dynamics:
    case AboveBand::Overlay:
    case AboveBand::Count:
        break;
    }
    return false;
}

// ---- Marks of Phase 4d-1 ----
constexpr double kMarkEm = 2.8;            // em size of the glyphs of the marks rows (0.7 u per staff space)
constexpr double kMarkGap = 0.3;           // between two marks of one onset
constexpr double kMarkBaselineGap = 0.25;  // the marks stand this far above the bottom of their row
constexpr double kMarkCircleHalf = 0.55;   // half width and half height of the circle of a left-hand tap
constexpr double kTabStrokeGap = 0.25;     // brush stroke / arpeggio: between the arrow and the ink of the chord
constexpr double kTabStrokeWidth = 0.9;    // ... and its width
constexpr double kTabStrokeOverhang = 0.45; // ... how far it reaches above the top note and below the bottom one
constexpr double kTabTremoloWidth = 1.3;   // slashes of a tremolo picking in the tab
constexpr double kTabTremoloThick = 0.28;
constexpr double kTabTremoloRise = 0.4;
constexpr double kTabTremoloPitch = 0.5;
constexpr double kTabTremoloGap = 0.35;    // from the fret number to the top of the slashes
constexpr double kDynamicEm = 4.0 * kStdSpace;       // em size of the dynamics (the size of the five-line staff)
constexpr double kRowDynamics = 2.3;                 // the dynamics row below a staff: air, the letters and their descenders
constexpr double kDynamicAir = 0.3;
// The dynamics above a drum staff (AboveBand::Dynamics): one staff space (0.8 u) of air above the glyphs, to what is in the rows above
// (the tempo mark and its text reach down to the bottom of their row), and a little more than the row under a staff has below
// them, to the ink of the staff (Guitar Pro 8 leaves about a staff space to the beams and to the tempo mark).
constexpr double kDynamicsAboveTopGap = 1.0;
constexpr double kDynamicsAboveAir = 0.8;
constexpr double kRowDynamicsAbove = kRowDynamics - kDynamicAir + kDynamicsAboveAir + kDynamicsAboveTopGap;
constexpr double kFermataEm = 4.0 * kStdSpace;

// ---- Marks of Phase 4d-2 ----
constexpr double kOrnamentEm = 4.0 * kStdSpace;   // "tr", its wiggle and the ornaments: the size of the five-line staff
constexpr double kTrillGap = 0.15;                // between the "tr" and the wiggle after it
constexpr double kTrillEndGap = 0.4;              // the wiggle stops this far before the onset after the run
constexpr double kRunLabelPad = 0.45;             // "w/bar" and "P.S." start this far left of their first onset (as "P.M.")
constexpr double kRunEndPad = 0.6;                // ... and their dashes end this far right of their last onset
constexpr double kRunTick = 0.45;                 // the tick at the end of the dashes
constexpr double kWhammyScale = 0.017;            // u per hundredth of a whole tone
constexpr double kWhammyBottomGap = 0.3;          // the lowest point of the line is this far above the bottom of its row
constexpr double kWhammyTopAir = 0.35;            // above the highest point or label
constexpr double kWhammyEndGap = 0.33;            // the line stops this far before the onset after the run (or the bar line)
constexpr double kWhammyLabelRise = 0.6;          // baseline of the label above its point
constexpr double kWhammyLabelFontSize = 0.95;
constexpr double kHairpinHeight = 1.4;            // opening of a hairpin
constexpr double kHairpinInset = 0.1;
constexpr double kHairpinTop = 0.45;              // from the top of the dynamics row to the top of a hairpin
constexpr double kScrapeAmplitude = 0.16;         // pick scrape: the zigzag
constexpr double kScrapeHalfPeriod = 0.3;
constexpr double kScrapeSlope = 0.5;              // how far its end is below (above) its start
constexpr double kScrapeGap = 0.12;               // between the number or head and the start of the line
constexpr double kScrapeEndGap = 0.15;
constexpr double kTrillFontSize = 0.85;           // the "(7)" after a fret number that trills
constexpr double kTrillLabelGap = 0.1;
constexpr double kStarFontSize = 1.5;             // the "*" of a golpe
constexpr double kStarRaise = 0.7;                // from the baseline to the middle of the asterisk

// ---- Rhythm band below the staff ----
constexpr double kBelowBase = 1.0;     // a system without stems
constexpr double kStemGap = 0.7;       // staff bottom line to the top of a stem
constexpr double kStemLength = 2.6;
constexpr double kShortStemLength = 1.5;
constexpr double kStemThickness = 0.14;
constexpr double kBeamThickness = 0.3;
constexpr double kBeamGap = 0.18;
constexpr double kStubLength = 0.9;
constexpr double kFlagScale = 0.6; // flag glyph size relative to a staff space of 1 u
constexpr double kDotScale = 1.0;
constexpr double kStemDotPad = 0.9;    // room under the stems for dots
constexpr double kTupletRowDepth = 1.8; // room under the stems for tuplet numbers
constexpr double kTupletNumberOffset = 1.45;
constexpr double kTupletScale = 0.62;

// ---- Text ----
constexpr double kFretFontSize = 1.25;
constexpr double kGraceFontSize = 0.95;
constexpr double kBarNumberFontSize = 0.95;
constexpr double kTuningFontSize = 1.0;
constexpr double kBoldWidthFactor = 1.12; // bold text is wider than the regular face that is measured
constexpr double kRepeatCountFontSize = 1.45; // "3x", bold: about 1.5 times as high as a bar number (Guitar Pro 8)
constexpr double kRepeatCountAir = 0.4;       // between the ink of the bar and the repeat count
constexpr double kLabelFontSize = 0.9;
constexpr double kFreeTextFontSize = 1.0;
constexpr double kTempoFontSize = 1.1;
constexpr double kCapoFontSize = 1.1;    // the same size as the tempo mark, in the score and in the pinned header
constexpr double kCapoBaselineGap = 0.3;    // baseline above the bottom of the Capo row
constexpr double kSectionFontSize = 1.0;
constexpr double kEndingFontSize = 0.95;
constexpr double kKnockoutPadX = 0.18;
constexpr double kKnockoutPadY = 0.1;

// ---- Circle around the fret numbers of a half or longer note ----
constexpr double kCircleThickness = 0.1;
constexpr double kCircleHeightPad = 0.05;   // centre line of the stroke this far above / below the digits
constexpr double kCircleSidePad = 0.28;     // ... and this far left / right of the text
constexpr double kCircleKnockoutPad = 0.05; // the knockout reaches this far beyond the outer edge of the stroke
constexpr double kCircleArcLift = 0.12;     // an arc that starts at a circled number is lifted by at least this much
constexpr double kArcClearance = 0.15;      // an arc starts this far above the outer edge of a circle or ellipse
constexpr double kCircleGroupCornerPad = 0.05; // chords: the corners of the number boxes are padded by this much
constexpr double kCircleGroupExtra = 0.12;     // chords: the ellipse reaches this much beyond a single circle at its ends
constexpr double kChordRowLines = 1.5;      // chords: the knockout of a staff line is this many line thicknesses high
constexpr const char* kLegatoSlideLabel = "sl.";

// ---- Ties (side ties, as in Guitar Pro: a shallow arc at the height of the string) ----
constexpr double kTieGap = 0.12;       // between the ink of a number and the end of its tie
constexpr double kTieBulgeMin = 0.28;  // how far the middle of the arc is from the line of the string
constexpr double kTieBulgeMax = 0.45;  // never more: a tie must stay inside the neighbourhood of its string
constexpr double kTieOuterExtra = 0.08; // the outer ties of a chord bulge a little more
constexpr double kTieThickness = 0.16;  // thickness of the crescent in its middle
static_assert(kTieBulgeMax + 0.1 < kStemGap, "the down arc of the lowest string must end above the stems");

// ---- Spacing ----
constexpr double kQuarterSpace = 3.2;    // natural distance after a quarter note
constexpr double kSpacePerOctave = 0.30; // relative change of the distance per doubling of the duration
constexpr double kMinRelativeSpace = 0.35;
constexpr double kOnsetPad = 0.5;
constexpr double kEndPad = 0.6;
constexpr double kLeadPad = 0.6;
constexpr double kMinElementWidth = 0.9;
constexpr double kMinBarFlex = 4.0; // an empty bar is at least this wide (without decorations)
constexpr double kLastSystemFill = 0.75;
constexpr double kGraceGap = 0.2;
constexpr double kGraceColumnPad = 0.15;

// ---- Decorations ----
constexpr double kThin = smufl::kThinBarlineThickness;
constexpr double kThick = smufl::kThickBarlineThickness;
constexpr double kSeparation = smufl::kThinThickBarlineSeparation;
constexpr double kEndingRepeatGap = 0.25; // between the right end of an ending bracket and the closing repeat sign
constexpr double kRepeatDotScale = 0.9;
constexpr double kRepeatDotWidth = smufl::kRepeatDotBox.advance * kRepeatDotScale;
constexpr double kDotGap = 0.3;
constexpr double kRepeatTrailPad = 0.25;
constexpr double kDoubleBarWidth = 0.6;
constexpr double kFinalBarPad = 0.3;
constexpr double kClefPad = 0.6;
constexpr double kNamesPad = 0.8;
constexpr double kTimeSigPad = 0.8;
constexpr double kTimeSigDigitHeight = 0.46; // of the staff height, per digit row
constexpr double kLineThickness = 0.14;      // arrows, brackets, slide lines, dashes
constexpr double kDashOn = 0.4;
constexpr double kDashOff = 0.3;

constexpr std::size_t kMaxBeatsPerBar = 16384;
constexpr std::size_t kMaxTextsPerBar = 64;
constexpr std::size_t kMaxTempoMarksPerBar = 8;
constexpr int kMaxTimeSigDisplay = 99;
constexpr double kMinSignatureStaff = 2.0; // a 1-string staff is 0 high: size the signature as if it were 2 u
constexpr int kMaxFretDisplay = 999;
constexpr int kPollInterval = 32;
constexpr int kMaxDots = 3;

// Flags of an onset (palm mute, let ring and vibrato extend over runs of onsets).
constexpr std::uint32_t kFlagPalmMute = 1;
constexpr std::uint32_t kFlagLetRing = 2;
constexpr std::uint32_t kFlagVibratoSlight = 4;
constexpr std::uint32_t kFlagVibratoWide = 8;
constexpr int kRunKindCount = 4; // bit k of the flags

double clampd(double v, double lo, double hi) noexcept
{
    return v < lo ? lo : (v > hi ? hi : v);
}

/**
 * How far apart the centres of two dynamics in a row (ppp pp p) must be so that they do not run into each other (u); 0 when one
 * of the two is no dynamic. A dynamic alone takes no room: it hangs under its staff in a row of its own. (`a` and `b` are the
 * value of the dynamic + 1 as in OnsetSymbols::dynamic.)
 */
double dynamicPairDistance(std::uint8_t a, std::uint8_t b) noexcept
{
    if (a == 0 || b == 0 || a > smufl::kDynamicBoxes.size() || b > smufl::kDynamicBoxes.size())
        return 0.0;
    const double scale = kDynamicEm / 4.0;
    return 0.5 * static_cast<double>(smufl::kDynamicBoxes[static_cast<std::size_t>(a - 1)].width() +
                                     smufl::kDynamicBoxes[static_cast<std::size_t>(b - 1)].width()) *
               scale +
           kMarkGap;
}

struct NoteMark
{
    int string = 1; // 1 = top line
    int fret = 0;
    std::uint8_t style = 0;     // FretStyle bits
    std::uint8_t slides = 0;    // SlideFlag in/out bits and the pick scrape bits only
    std::uint8_t bendKind = 0;  // BendKind
    std::uint8_t bendQt = 0;    // quarter tones of the largest bend point
    float textWidth = 0.0f;     // width of the fret text (u)
    bool circled = false;       // a circle is drawn around the text (half or longer note)
    float inkHalf = 0.0f;       // half the width of what is drawn for the note, circle included (u)
    std::uint16_t voice = 0;    // the voice of the beat the note belongs to
    int shape = -1;             // index into Onset::circles, -1 = not circled
    int enclosedBy = -1;        // the shape that encloses the number: its own, or the ellipse around it (tie destination in a chord)
    int trillFret = -1;         // the fret of the note that this one trills with (shown as "(7)"); -1 = no trill
    float trillWidth = 0.0f;    // width of that text (u)
};

struct GraceMark
{
    std::size_t onset = 0;
    int column = 0;
    int string = 1;
    int fret = 0;
    float textWidth = 0.0f;
};

enum class SpanKind : std::uint8_t
{
    HammerPull,  // arc and the letter H / P
    Slide,       // shift slide: a diagonal line
    LegatoSlide, // legato slide: the diagonal line, an arc and the label "sl."
    Tie          // an arc (the destination number is in parentheses)
};

/** A hammer-on / pull-off, a slide or a tie from a note to the next note on the same string. */
struct NoteSpan
{
    SpanKind kind = SpanKind::HammerPull;
    std::size_t originOnset = 0;
    int string = 1;
    int originFret = 0;
    int destFret = 0;
    bool destNextBar = false;
    double lift = 0.0;   // u: the arc starts above a circle or ellipse at its origin or destination (set by finishMeasure)
    std::uint16_t voice = 0; // the voice of the origin beat
    bool tieDown = false;    // ties: the arc bulges down (the lower half of a chord of ties)
    double tieRank = 0.0;    // ties: 0 (the middle of a chord, or a single tie) .. 1 (the outermost): the outer ones bulge more
    bool tieAbove = false;   // ties: drawn as an arc above the numbers (as H/P) because something else is on the string between
    Rational destStart;  // start of the destination beat inside its bar
    /**
     * Phase 4d-3 (labels over one arc). A slide on the note of a hammer-on / pull-off has no arc of its own: its "sl." stands
     * above the letter of the arc of the hammer-on / pull-off (`slideOnArc`, on the Slide; `stackedLabel` on the HammerPull when
     * it has a letter). A legato slide whose destination starts a hammer-on / pull-off shares its arc: one arc from the slide's
     * origin to the destination of the hammer-on / pull-off, "sl." over the first part and the letter over the second
     * (`mergedHead` on the LegatoSlide, which then draws its line only; `mergedTail` on the HammerPull, which draws the arc from
     * the onset `mergedFromOnset` of the same bar).
     */
    bool slideOnArc = false;
    bool stackedLabel = false;
    /** On a HammerPull without a letter (same fret): a slide on its note puts its "sl." where the letter would be (the arc needs the room). */
    bool labelledBySlide = false;
    bool mergedHead = false;
    bool mergedTail = false;
    std::size_t mergedFromOnset = 0;
};

/** True for the spans with an arc above the numbers (H/P, legato slide). A tie is a side arc and has its own drawing. */
bool hasArc(SpanKind kind) noexcept
{
    return kind == SpanKind::HammerPull || kind == SpanKind::LegatoSlide;
}

/** True when the span is drawn as an arc above the numbers: H/P, legato slide, and a tie that cannot be a side tie. */
bool aboveArc(const NoteSpan& span) noexcept
{
    return hasArc(span.kind) || (span.kind == SpanKind::Tie && span.tieAbove);
}

bool hasSlideLine(SpanKind kind) noexcept
{
    return kind == SpanKind::Slide || kind == SpanKind::LegatoSlide;
}

/** Primitives (arc, line, label box and text) a span may take from the decoration budget of its bar. */
std::size_t spanCost(SpanKind kind, bool hasLetter) noexcept
{
    switch (kind)
    {
    case SpanKind::HammerPull:
        return hasLetter ? 3 : 1;
    case SpanKind::LegatoSlide:
        return 4;
    case SpanKind::Slide:
        return 3; // the line, the box and the text "sl."
    case SpanKind::Tie:
        break;
    }
    return 1;
}

/**
 * What a collected span draws at most. The arcs that are shared (NoteSpan::mergedHead / mergedTail) draw less than the
 * two spans were given (4 + 3 = 7): the legato slide only its line, the hammer-on / pull-off the one arc with two labels (5).
 */
std::size_t drawnCostOf(const NoteSpan& span, bool hasLetter) noexcept
{
    if (span.mergedHead)
        return 1;
    if (span.mergedTail)
        return (hasLetter ? 3 : 1) + 2;
    return spanCost(span.kind, hasLetter);
}

/** The same for the piece of a span that continues in the next system: no label. */
std::size_t incomingSpanCost(SpanKind kind) noexcept
{
    return kind == SpanKind::LegatoSlide ? 2 : 1;
}

struct RhythmBeat
{
    std::size_t onset = 0;
    StemKind stem = StemKind::None;
    int level = 0; // flags / beams
    int dots = 0;
    bool rest = true; // rests, and beats that draw nothing: no stem
    bool beamed = false;
    Rational noteValue;
    Rational duration;
    int tupletNumerator = 1;
    int tupletDenominator = 1;
};

struct TextItem
{
    std::size_t onset = 0;
    std::string text;
};

struct TempoMark
{
    double ratio = 0.0;
    int bpm = 120; // in the unit of the mark (Phase 7a: "eighth = 140" shows 140, not the quarter-note tempo 70)
    std::uint32_t note = smufl::kMetNoteQuarterUp;
    bool dotted = false;
};

/** The em size of the note of a tempo mark is 4 * kTempoNoteScale (u). */
constexpr double kTempoNoteScale = 0.45;
constexpr double kTempoDotGap = 0.15; // between the note and its dot (u)

/** Width (u) of the note (and its dot) of a tempo mark, without the gap to the value. */
double tempoNoteWidth(const TempoMark& mark) noexcept
{
    const smufl::GlyphBox& box = mark.note == smufl::kMetNote8thUp  ? smufl::kMetNote8thUpBox
                                 : mark.note == smufl::kMetNoteHalfUp ? smufl::kMetNoteHalfUpBox
                                                                      : smufl::kMetNoteQuarterUpBox;
    double width = static_cast<double>(box.advance) * kTempoNoteScale;
    if (mark.dotted)
        width += kTempoDotGap + static_cast<double>(smufl::kMetAugmentationDotBox.advance) * kTempoNoteScale;
    return width;
}

struct BarRun
{
    int kind = 0; // bit index in the onset flags
    RunPiece piece;
    /**
     * The whole run (not only its piece in this bar) covers one onset: a palm mute or let ring on one beat (one note or one
     * chord) is written as its text alone, without the dashed line and the hook (Guitar Pro 8). A run that goes on in the
     * next bar, or that started in the previous one, has two beats at least.
     */
    bool singleBeat = false;
};

/** What the beats of one onset carry that is drawn as a mark (Phase 4d-1). Collected from all voices; the lowest voice wins. */
struct OnsetSymbols
{
    std::uint8_t articulations = 0; // StdArtic bits, the union over the notes
    std::uint8_t pickStroke = 0;    // StrokeDirection
    std::uint8_t brush = 0;         // StrokeDirection
    std::uint8_t arpeggio = 0;      // StrokeDirection
    std::uint8_t tremolo = 0;       // slashes, 0..3 (the largest of the voices)
    std::uint8_t stemTremolo = 0;   // the slashes of the first voice, whose beat the stem of the tab belongs to
    std::uint8_t dynamic = 0;       // 0 = none, else the Dynamic + 1 that this onset shows
    /**
     * A drum staff (Phase 6c): the dynamic of the first voice (0 = none, else the Dynamic + 1) when another voice has a different one at the
     * same onset. It is drawn above the staff, and `dynamic` (the other voices) below it; where the voices agree, or only one of
     * them shows a marking, there is one marking, below the staff as on every other staff.
     */
    std::uint8_t dynamicAbove = 0;
    bool slap = false;
    bool pop = false;
    bool tap = false;
    bool leftTap = false;
    // Phase 4d-2. The lowest voice wins where only one of a kind can be drawn.
    bool trill = false;      // a note of the onset trills
    std::uint8_t ornament = 0;   // Ornament
    std::uint8_t wah = 0;        // WahKind
    bool rasgueado = false;
    std::uint8_t golpe = 0;      // GolpeKind
    std::uint8_t fade = 0;       // FadeKind
    bool deadSlap = false;       // a beat without notes that is an X
    std::uint8_t scrape = 0;     // 1 = pick scrape downwards, 2 = upwards (the first note that has one)
    std::uint16_t scrapeVoice = 0;
    std::uint16_t scrapeNote = 0; // index of that note in its beat
    std::optional<WhammyBar> whammy;

    bool anyStroke() const noexcept
    {
        return brush != 0 || arpeggio != 0;
    }
    /** Marks of the group written on the five-line staff when there is one (the tab staff alone has them in its marks row). */
    bool anyStaffMark() const noexcept
    {
        return ornament != 0 || wah != 0 || rasgueado || golpe == static_cast<std::uint8_t>(GolpeKind::Finger);
    }
};

/** A hairpin over the beats of a voice: from the onset `first` to the onset `end` (kBarEnd: the end of the bar). */
struct HairpinRun
{
    static constexpr std::size_t kBarEnd = static_cast<std::size_t>(-1);
    std::size_t first = 0;
    std::size_t end = kBarEnd;
    HairpinKind kind = HairpinKind::Crescendo;

    bool operator==(const HairpinRun&) const noexcept = default;
};

/** A run of onsets with a whammy bar and the line that Guitar Pro draws for it. */
struct WhammyRun
{
    OnsetRun run;
    WhammyCurve curve;
};

struct FermataMark
{
    double ppq = 0.0; // from the start of the bar, quarter notes
    FermataType type = FermataType::Medium;
    bool stacked = false; // on the beat of an onset with marks in the same row: drawn above them
};

struct Onset
{
    OnsetSymbols sym;
    Rational start;
    double offsetPpq = 0.0;
    double halfLeft = kMinElementWidth * 0.5;  // room left of the centre (u)
    double halfRight = kMinElementWidth * 0.5; // room right of the centre (u)
    double numberHalf = 0.0;                   // half width of the widest fret number incl. padding
    double minSpace = 0.0;                     // distance to the next onset at the very least (u)
    double natSpace = 0.0;
    double graceWidth = 0.0; // room taken by grace notes before the onset
    std::vector<NoteMark> notes; // sorted by string
    int restKind = -1;           // index into smufl::kRest*, -1 = no rest drawn
    std::uint32_t flags = 0;
    std::uint8_t harmonic = 0; // HarmonicType of the first harmonic that needs a label
    int rhythm = -1;           // index into BarMeasure::rhythm
    int text = -1;             // index into BarMeasure::texts
    std::size_t graceFirst = 0;
    std::size_t graceCount = 0;
    int graceColumns = 0;
    std::vector<CircleShape> circles; // the circles (single numbers) and ellipses (chords) of the half and longer notes
};

enum class RightStyle
{
    Normal,
    Double,
    RepeatEnd,
    Final
};

/** The dynamics of one staff of a grand staff under the top one: per onset (0 = none, else the dynamic + 1) and its hairpins. */
struct StaffDynamics
{
    std::vector<std::uint8_t> values;
    std::vector<HairpinRun> hairpins;
    bool any = false; // the staff has a dynamic or a hairpin in this bar: its system gets a dynamics row under that staff
};

struct BarMeasure
{
    int masterBarIndex = 0;
    double lengthPpq = 4.0;
    std::vector<Onset> onsets;
    bool repeatStart = false;
    int repeatEndCount = 0;
    RightStyle right = RightStyle::Normal;
    bool showTimeSig = false;
    int timeNum = 4;
    int timeDen = 4;
    double leftWidth = 0.0;
    double timeSigWidth = 0.0;
    double rightWidth = 0.0;
    /** Standard notation: room for a clef change and a key change before the time signature (not at a system start). */
    double changeWidth = 0.0;
    /**
     * Standard notation: extra room before the first onset of a bar that is the first of a system and that a tie, slur or slide
     * arrives in over the bar line (the piece of it in this system needs room). Only a bar that starts a system has it.
     */
    double startLead = 0.0;
    /**
     * Standard notation: extra room before the first onset (u, part of fixedWidth) so that the ink of the first onsets clears the
     * number of the bar, which stands at a fixed height. 0 for a bar whose ink does not reach the number.
     */
    double numberPad = 0.0;
    /** Standard notation: the clef and the key signature at the start of a system that starts with this bar (u). */
    double headerWidth = 0.0;
    double fixedWidth = 0.0; // everything that does not stretch
    double natFlex = 0.0;
    double minFlex = 0.0;

    // Notation.
    std::vector<RhythmBeat> rhythm; // voice 1, sorted by onset
    std::vector<BeamGroup> beams;
    std::vector<TupletGroup> tuplets;
    std::vector<GraceMark> graces; // sorted by (onset, column)
    std::vector<TextItem> texts;
    std::vector<NoteSpan> spans;
    std::vector<TempoMark> tempos;
    std::vector<BarRun> runs;
    std::vector<FermataMark> fermatas; // inside the bar
    std::vector<OnsetRun> trillRuns;   // consecutive onsets with a trill
    std::vector<WhammyRun> whammyRuns; // consecutive onsets with a whammy bar
    std::vector<OnsetRun> scrapeRuns;  // consecutive onsets with a pick scrape ("P.S.")
    std::vector<HairpinRun> hairpins;
    /** An onset shows a dynamic, a hairpin or a thumb golpe: the system gets a dynamics row (the row under the lowest staff). */
    bool hasDynamics = false;
    std::string sectionLetter;
    std::string sectionText;
    std::uint32_t endingMask = 0;
    /** Phase 7a, top track only: the targets drawn as glyphs (Segno, Segno Segno, Coda, Double Coda), in the order of the file. */
    std::vector<DirectionTarget> directionTargets;
    /** Phase 7a: the lines of the navigation row this bar reserves (1 + the symbols it may have to stack over). */
    int directionLanes = 1;
    /** Phase 7a, top track only: "fine" and the jump instructions, in this order, at the end of the bar. */
    std::vector<std::string> directionTexts;
    /** Phase 7a, top track only: the triplet feel changes here (TripletFeel::None: it ends here). */
    std::optional<TripletFeel> feelMark;
    /** Phase 7a, standard notation: the octave line of each onset (Ottava::None for none); empty when the bar has none. */
    std::vector<Ottava> onsetOttava;
    bool ottavaAbove = false; // an 8va or 15ma line in the bar
    bool ottavaBelow = false; // an 8vb or 15mb line in the bar

    // What the bar asks of its system.
    BandHeights needs{};
    /**
     * Both notations: the rows that are placed between the staves (isBetweenStaves), and in Overlay what the tab staff needs
     * above its top line. In Overlay of `needs` is what the five-line staff needs; the other notations leave this all 0.
     */
    BandHeights needsLower{};
    double tabOverlay = 0.0; // Both: how far the bends, arcs and circles of the tab staff reach above its top line
    double stdBelow = 0.0;   // Both: how far the ink of the five-line staff reaches below its bottom line
    double rhythmDepth = kBelowBase; // distance from the bottom tab line to the lowest ink that is not a stem
    double stemExtent = 0.0;         // how far the stems, dots and tuplet numbers reach below the top of the stems (0 = none)
    double stemGap = kStemGap;       // distance from the bottom tab line to the top of the stems (grows for a low ellipse)
    std::size_t decorCandidates = 0; // primitives the decorations could use
    std::size_t graceMarkCount = 0;

    /** Upper bound of the primitives the bar produces. */
    std::size_t primEstimate = 0;

    /** Standard notation: what the notation of the bar needs (see StandardStaff.h). The top staff. */
    std::optional<StdBar> notation;
    /** A grand staff: the staves after the top one, in order (staff k + 1 is extraStaves[k]). Empty for a single staff. */
    std::vector<StdBar> extraStaves;
    /** A grand staff: the dynamics and hairpins of each staff after the top one (the top staff's are in the onsets and `hairpins`). */
    std::vector<StaffDynamics> extraDynamics;
};

struct Item
{
    const Beat* beat = nullptr;
    int voice = 0;
    std::size_t beatIndex = 0;  // index in the voice
    const std::vector<Beat>* voiceBeats = nullptr;
    std::size_t onsetIndex = 0; // valid when assigned
    bool assigned = false;
    int staff = 0; // index of the staff of the track the beat is on (0 for everything but a grand staff)
};

/** Where the notes of one bar of a system sit. */
struct BarGeom
{
    double x0 = 0.0;
    double x1 = 0.0;
    std::vector<double> onsetX;
};

/** One staff of a system as placed: the slot it draws and where its lines are (u). Top to bottom, like the slots. */
struct StaffRow
{
    StaffKind kind = StaffKind::Tab;
    int trackIndex = 0;
    int staffIndex = 0;
    double top = 0.0;
    double bottom = 0.0;
    double centre = 0.0;
    double height = 0.0;
    bool isFiveLine = false;
};

/** Everything the emission of one system needs to know. */
struct SysCtx
{
    SystemLayout* sys = nullptr;
    std::size_t first = 0;
    std::size_t count = 0;
    double yTop = 0.0;
    /** The staves from top to bottom (placeStaves). The members below are aliases of what it holds. */
    std::vector<StaffRow> staves;
    // The tab staff, or the only staff: staffTop..staffBottom (all the tab drawing uses these).
    double staffTop = 0.0;
    double staffBottom = 0.0;
    double staffCentre = 0.0;
    // The topmost five-line staff (Both: it is above the tab staff).
    double stdTop = 0.0;
    double stdBottom = 0.0;
    /** y of the staff that the rows above the staff sit on: the top line of the five-line staff in Both, else staffTop. */
    double upperAnchor = 0.0;
    /** Both: y of the top of the rows between the staves (they end at the top line of the tab staff). */
    double lowerTop = 0.0;
    BandPlacement bandsLower; // Both: the rows between the staves (Overlay = the room the tab staff needs above itself)
    double stemGap = kStemGap; // staff bottom line to the top of the stems (u)
    double staffLeft = 0.0;
    double startX = 0.0;
    double systemEnd = 0.0;
    double rightEdge = 0.0;
    BandPlacement bands;
    // Horizontal rows only: where the rows above the staff of each bar are. A row is as far above the staff as the rows
    // inside it that this bar (or what the row's items span) needs, not as the whole row does: laneBase = the distance
    // from the staff to the bottom of the row, laneHeight = its height (0 = the bar has no item in the row). Empty
    // for a page, where the rows are the same for the whole system, except the palm mute and let ring rows of the five-line
    // staff alone (Phase 4d-3: planRunLanes: the marks, palm mute and let ring rows), which are the only rows with a lane in a page.
    std::vector<std::array<double, kAboveBandCount>> laneBase;
    std::vector<std::array<double, kAboveBandCount>> laneHeight;
    /** The rows that have a lane per bar (all of them in a row; the marks, palm mute and let ring rows in a standard page). */
    std::array<bool, kAboveBandCount> laneOwn{};
    /** The row that the palm mute runs are written on: its own, or the harmonic row (sharePalmMuteRow). */
    AboveBand pmBand = AboveBand::PalmMute;
    std::vector<BarGeom> geoms;
    // The dynamics row (below the lowest staff of the system): its height (0 = none), the distance from the bottom line of the
    // staff that it hangs under (the five-line staff in Both) to the top of the row, and the right end of the last dynamic.
    double dynamicsRow = 0.0;
    double dynamicsDepth = 0.0;
    double dynamicsRight = -1.0e9;
    double dynamicsAboveRight = -1.0e9; // the same for the dynamics above a drum staff (AboveBand::Dynamics)
    // A grand staff: the same for each staff under the top one (index k = staff k + 1): the row hangs under that staff.
    std::vector<double> extraDynamicsRow;
    std::vector<double> extraDynamicsDepth;
    std::vector<double> extraDynamicsRight;
    std::vector<std::size_t> decorUsed; // per bar of the system
    std::vector<StdBarGeometry> stdGeoms; // standard notation: the same, for StandardStaff
    // What layoutBlock works out and placeTrackStaves and emitBlock use.
    double below = kBelowBase; // from the bottom line of the staves to the bottom of the system: the rows below (u)
    double stdBelow = 0.0;     // Both, a grand staff: the ink of the (top) five-line staff below its bottom line
    // A grand staff: the ink of each staff under the top one above its top line and below its bottom line, over the bars of the
    // system (index k = staff k + 1). The staves keep this much apart.
    std::vector<double> extraAbove;
    std::vector<double> extraBelow;
    // And, per gap between two staves, how far the lower staff's ink reaches above its top line in the columns where the staff above
    // has a dynamic or a hairpin: those two must not meet (index k = the gap above staff k + 1).
    std::vector<double> clash;
    /** x (u) of the left edge of the system's content: the brackets are drawn from here (the page margin, and the column of the track names). */
    double leftEdge = kPageMargin;
    /** Horizontal rows: the strip of the pinned header is at least this wide (u); the tracks of a layout share one width. */
    double pinnedRightMin = 0.0;
    double overlayHeight = 0.0; // the height of the overlay row as first stacked (the cursor rectangle starts there)
    double staffSpan = 0.0;     // from the top of the topmost staff to the bottom of the lowest
    double systemHeight = 0.0;
};

/** The "Capo N" label at the start of the first system: its text and where it starts and how wide it is (u). */
struct CapoLabel
{
    std::string text;
    double x = 0.0;
    double width = 0.0;
};

const char* noteName(int midi) noexcept
{
    static constexpr const char* kNames[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    const int index = ((midi % 12) + 12) % 12;
    return kNames[index];
}

int restKindFor(const Beat& beat, const Rational& barDuration) noexcept
{
    if (beat.duration >= barDuration)
        return 0; // a rest that fills the bar is a whole rest whatever the time signature
    Rational threshold(1, 1);
    for (int kind = 0; kind < smufl::kRestKindCount; ++kind)
    {
        if (beat.noteValue >= threshold)
            return kind;
        threshold = threshold / Rational(2, 1);
    }
    return smufl::kRestKindCount - 1;
}

/** Height of a bend arrow (u) for a number of quarter tones. */
double bendHeight(int quarterTones) noexcept
{
    return clampd(1.2 + 0.25 * std::min(quarterTones, 12), 1.4, 3.2);
}

/** How far above the top tab line the mark of a bend reaches (u), counted from the line of its string. */
double bendReach(int quarterTones) noexcept
{
    return 0.2 + bendHeight(quarterTones) + 0.15 + 0.75;
}

constexpr double kArcBase = 0.6;      // arc starts this far above the number's centre line
constexpr double kArcMaxBulge = 0.8;
double arcBulge(double length) noexcept
{
    return clampd(0.3 + 0.08 * length, 0.35, kArcMaxBulge);
}
constexpr double kArcReachNoLetter = kArcBase + kArcMaxBulge + 0.1;
constexpr double kArcReachLetter = kArcBase + kArcMaxBulge + 0.2 + 0.85;
/** A second label over an arc ("sl." above the letter of a hammer-on on the same note) stands this far above the first. */
constexpr double kArcLabelStep = 1.05;

/** How far above the line of its string an arc (with or without a letter or label, `extraLabels` more above it) reaches (u). */
double arcReachOf(bool letter, double lift, int extraLabels = 0) noexcept
{
    return (letter ? kArcReachLetter : kArcReachNoLetter) + lift + kArcLabelStep * static_cast<double>(extraLabels);
}

/**
 * How far an arc that starts or ends at the number on `string` of the onset must be lifted (u): 0 for a number
 * without a circle; above a circle or the top number of an ellipse, enough to clear its outer edge; for the
 * other numbers of an ellipse the plain lift (their arcs lie inside it anyway).
 */
double markLiftAt(const Onset& onset, int string) noexcept
{
    const auto pos = std::lower_bound(onset.notes.begin(), onset.notes.end(), string,
                                      [](const NoteMark& m, int s) { return m.string < s; });
    if (pos == onset.notes.end() || pos->string != string || pos->shape < 0 ||
        static_cast<std::size_t>(pos->shape) >= onset.circles.size())
        return 0.0;
    const CircleShape& shape = onset.circles[static_cast<std::size_t>(pos->shape)];
    if (shape.count > 1 && string != shape.firstString)
        return kCircleArcLift;
    return std::max(kCircleArcLift, shape.reachBeyondEnds() + 0.5 * kCircleThickness + kArcClearance - kArcBase);
}

/** True when an arc of the span has a letter or label (H, P, sl.) above it. */
bool spanHasLabel(const NoteSpan& span) noexcept
{
    if (span.kind == SpanKind::LegatoSlide || span.mergedTail)
        return true;
    return span.kind == SpanKind::HammerPull && hammerLetterFor(span.originFret, span.destFret) != HammerLetter::None;
}

/**
 * Phase 4d-3: a legato slide whose destination (in the same bar) is the origin of a hammer-on / pull-off of the same string and
 * voice shares one arc with it, as Guitar Pro 8 draws it (5 slide to 7, hammer-on to 9: one arc from 5 to 9, "sl." over the first
 * part and "H" over the second). Only a plain hammer-on / pull-off joins (one that has a slide label of its own on its note does
 * not), and each one at most once. Other chains of hammer-ons and pull-offs keep one arc for each connection.
 */
void mergeLegatoArcs(BarMeasure& bar)
{
    // The arcs that could be the second part, ordered by their origin (onset, string, voice).
    struct Key
    {
        std::size_t onset;
        int string;
        std::uint16_t voice;
        std::size_t span;
        bool operator<(const Key& o) const noexcept
        {
            if (onset != o.onset)
                return onset < o.onset;
            if (string != o.string)
                return string < o.string;
            if (voice != o.voice)
                return voice < o.voice;
            return span < o.span;
        }
    };
    std::vector<Key> tails;
    bool anyHead = false;
    for (std::size_t i = 0; i < bar.spans.size(); ++i)
    {
        const NoteSpan& span = bar.spans[i];
        if (span.kind == SpanKind::HammerPull && !span.stackedLabel)
            tails.push_back({span.originOnset, span.string, span.voice, i});
        anyHead = anyHead || (span.kind == SpanKind::LegatoSlide && !span.destNextBar);
    }
    if (!anyHead || tails.empty())
        return;
    std::sort(tails.begin(), tails.end());
    for (NoteSpan& head : bar.spans)
    {
        if (head.kind != SpanKind::LegatoSlide || head.destNextBar)
            continue;
        const auto onset = std::lower_bound(bar.onsets.begin(), bar.onsets.end(), head.destStart,
                                            [](const Onset& o, const Rational& s) { return o.start < s; });
        if (onset == bar.onsets.end() || !(onset->start == head.destStart))
            continue;
        const Key wanted{static_cast<std::size_t>(onset - bar.onsets.begin()), head.string, head.voice, 0};
        const auto it = std::lower_bound(tails.begin(), tails.end(), wanted);
        if (it == tails.end() || it->onset != wanted.onset || it->string != wanted.string || it->voice != wanted.voice)
            continue;
        NoteSpan& tail = bar.spans[it->span];
        if (tail.mergedTail)
            continue;
        head.mergedHead = true;
        tail.mergedTail = true;
        tail.mergedFromOnset = head.originOnset;
    }
}

/** Side room (u) a number needs for its slide marks and bends: {left, right}. */
std::pair<double, double> sideRoom(const NoteMark& mark) noexcept
{
    double left = 0.0;
    double right = 0.0;
    if ((mark.slides & (SlideFlag::kInFromBelow | SlideFlag::kInFromAbove)) != 0)
        left = 1.0;
    if ((mark.slides & (SlideFlag::kOutDown | SlideFlag::kOutUp)) != 0)
        right = 1.0;
    if (mark.bendQt > 0)
    {
        switch (static_cast<BendKind>(mark.bendKind))
        {
        case BendKind::Bend:
        case BendKind::Custom:
            right = std::max(right, 1.3);
            break;
        case BendKind::BendRelease:
            right = std::max(right, 2.2);
            break;
        case BendKind::PreBend:
            left = std::max(left, 0.8);
            break;
        case BendKind::PreBendRelease:
            left = std::max(left, 0.8);
            right = std::max(right, 2.0);
            break;
        case BendKind::None:
            break;
        }
    }
    return {left, right};
}

/** Length of a stem of a rhythm beat (u). */
double stemLengthOf(const RhythmBeat& beat) noexcept
{
    if (beat.stem == StemKind::Short)
        return kShortStemLength;
    if (beat.beamed || beat.level < 1)
        return kStemLength;
    const auto kind = static_cast<std::size_t>(std::min(beat.level, smufl::kFlagKindCount) - 1);
    return std::max(kStemLength, static_cast<double>(smufl::kFlagBoxes[kind].height()) * kFlagScale + 0.3);
}

/**
 * Which strings have a number (or a grace note) at which onset of a bar: prefix counts, so that "is there anything
 * on this string between two onsets" is answered in constant time. Built only for bars that have ties.
 */
class StringOccupancy
{
public:
    StringOccupancy(const BarMeasure& bar, int strings)
        : count(bar.onsets.size())
        , stride(bar.onsets.size() + 1)
        , rows(static_cast<std::size_t>(std::max(strings, 0)) + 1)
        , notes(rows * stride, 0)
        , graces(rows * stride, 0)
    {
        for (std::size_t o = 0; o < count; ++o)
            for (const NoteMark& mark : bar.onsets[o].notes)
                if (mark.string >= 1 && static_cast<std::size_t>(mark.string) < rows)
                    notes[static_cast<std::size_t>(mark.string) * stride + o + 1] = 1;
        for (const GraceMark& grace : bar.graces)
            if (grace.string >= 1 && static_cast<std::size_t>(grace.string) < rows && grace.onset < count)
                graces[static_cast<std::size_t>(grace.string) * stride + grace.onset + 1] = 1;
        for (std::size_t row = 1; row < rows; ++row)
            for (std::size_t o = 1; o < stride; ++o)
            {
                notes[row * stride + o] += notes[row * stride + o - 1];
                graces[row * stride + o] += graces[row * stride + o - 1];
            }
    }

    /** Numbers on the string at the onsets [from, to). */
    std::size_t notesIn(int string, std::size_t from, std::size_t to) const noexcept
    {
        return between(notes, string, from, to);
    }
    /** Grace notes on the string at the onsets [from, to). */
    std::size_t gracesIn(int string, std::size_t from, std::size_t to) const noexcept
    {
        return between(graces, string, from, to);
    }

private:
    std::size_t between(const std::vector<std::uint32_t>& table, int string, std::size_t from, std::size_t to) const noexcept
    {
        to = std::min(to, count);
        if (string < 1 || static_cast<std::size_t>(string) >= rows || from >= to)
            return 0;
        const std::size_t base = static_cast<std::size_t>(string) * stride;
        return table[base + to] - table[base + from];
    }

    std::size_t count;
    std::size_t stride;
    std::size_t rows;
    std::vector<std::uint32_t> notes;
    std::vector<std::uint32_t> graces;
};

/** A system of bars chosen by TrackEngine::planSystems: the bars [first, first + count) and the upper bound of its primitives. */
struct SystemPlan
{
    std::size_t first = 0;
    std::size_t count = 0;
    std::size_t estimate = 0; // upper bound of the primitives (starts at systemPrimitiveOverhead)
};

/**
 * Phase 2: breaks the bars into systems: one row for a horizontal layout (every bar at its natural width, until a limit is reached;
 * the bars that do not fit are dropped), else as many bars as fit the page, and never more primitives than
 * kMaxLayoutSystemPrimitives. `width(index, firstInSystem)` = the width of a bar (u), `estimateOf(index)` = the upper bound of its
 * primitives, `laterStart(index)` = where the notes of a later system that starts with the bar start. False: cancelled.
 */
template<typename WidthFn, typename EstimateFn, typename LaterStartFn, typename CancelFn>
bool planBarSystems(std::vector<SystemPlan>& plans, std::size_t barCount, bool horizontal, double unit, double firstStart,
                    double rightEdge, std::size_t systemOverhead, bool& truncated, const WidthFn& barWidth,
                    const EstimateFn& estimateOf, const LaterStartFn& laterStart, const CancelFn& isCancelled)
{
    plans.clear();
    if (horizontal)
    {
        // One row: every bar at its natural width, until a limit is reached. The bars that do not fit are dropped.
        SystemPlan plan;
        plan.estimate = systemOverhead;
        double x = firstStart;
        const std::size_t estimateLimit = kMaxLayoutPrimitives - kMaxLayoutSystemPrimitives; // room for the duplicates
        while (plan.count < barCount)
        {
            if (plan.count % kPollInterval == 0 && isCancelled())
                return false;
            const double width = barWidth(plan.count, plan.count == 0);
            if (plan.count > 0 && ((x + width + kPageMargin) * unit > kMaxLayoutRowWidth ||
                                   plan.estimate + estimateOf(plan.count) > estimateLimit))
            {
                truncated = true;
                break;
            }
            x += width;
            plan.estimate += estimateOf(plan.count);
            ++plan.count;
        }
        plans.push_back(plan);
    }
    else
    {
        std::size_t index = 0;
        while (index < barCount)
        {
            if (isCancelled())
                return false;
            const double avail = std::max(1.0, rightEdge - (plans.empty() ? firstStart : laterStart(index)));
            SystemPlan plan;
            plan.first = index;
            plan.estimate = systemOverhead;
            double used = 0.0;
            while (index < barCount)
            {
                const double width = barWidth(index, plan.count == 0);
                if (plan.count > 0 && used + width > avail + 1.0e-6)
                    break;
                // A system never gets more than kMaxLayoutSystemPrimitives: the bar starts the next one.
                if (plan.count > 0 && plan.estimate + estimateOf(index) > kMaxLayoutSystemPrimitives)
                    break;
                used += width;
                plan.estimate += estimateOf(index);
                ++plan.count;
                ++index;
            }
            plans.push_back(plan);
            if (plans.size() >= kMaxLayoutSystems && index < barCount)
            {
                truncated = true;
                break;
            }
        }
    }
    return true;
}

/**
 * What one track of a layout is responsible for. A layout of one track is the whole page: `top` and `drawsBarLayouts` are true and
 * `multiTrack` is false, which is what the default value says. With several tracks the first one is `top` (it alone has the bar
 * numbers and the rows of the tempo, the sections and the endings above it) and the layout as a whole, not each track, records the
 * bars (`drawsBarLayouts`).
 */
struct TrackRole
{
    bool top = true;
    bool drawsBarLayouts = true;
    bool multiTrack = false;
};

/** No line is thinner than one (logical) pixel, whatever the zoom: it would not be drawn at all. */
void enforceMinimumThickness(std::vector<Primitive>& list)
{
    for (Primitive& primitive : list)
    {
        if (auto* line = std::get_if<Line>(&primitive))
            line->thickness = std::max(line->thickness, 1.0f);
        else if (auto* rect = std::get_if<Rect>(&primitive))
        {
            if (rect->role == RectRole::Fill) // beams: no thinner than one pixel either
            {
                rect->rect.h = std::max(rect->rect.h, 1.0f);
                rect->rect.w = std::max(rect->rect.w, 1.0f);
            }
        }
        else if (auto* path = std::get_if<Path>(&primitive))
        {
            if (!path->fill)
                path->thickness = std::max(path->thickness, 1.0f);
        }
        else if (auto* ellipse = std::get_if<Ellipse>(&primitive))
            ellipse->thickness = std::max(ellipse->thickness, 1.0f);
    }
}

class MultiTrackLayout;

/**
 * The layout of ONE track: its measuring, its division into systems and the placement of its staves and content. A single track
 * is laid out by run(); the stages that run() chains (prepare, measureAll, planSystems, and layoutBlock + emitBlock per system) are
 * public so that a layout of several tracks can drive them.
 */
class TrackEngine
{
    friend class MultiTrackLayout;

public:
    TrackEngine(const ScoreModel& scoreRef, const LayoutSettings& requested, const FontMetrics& metrics,
           const CancellationToken* token)
        : score(scoreRef)
        , fm(metrics.sanitized())
        , cancel(token)
    {
        const auto finite = [](double v, double fallback) { return std::isfinite(v) ? v : fallback; };
        settings = requested;
        settings.zoom = clampd(finite(requested.zoom, 1.0), LayoutSettings::kMinZoom, LayoutSettings::kMaxZoom);
        settings.staffSpacing = clampd(finite(requested.staffSpacing, LayoutSettings::kDefaultStaffSpacing),
                                       LayoutSettings::kMinStaffSpacing, LayoutSettings::kMaxStaffSpacing);
        settings.availableWidth = clampd(finite(requested.availableWidth, LayoutSettings::kMinWidth),
                                         LayoutSettings::kMinWidth, LayoutSettings::kMaxWidth);
        unit = settings.staffSpacing * settings.zoom;
        horizontal = settings.mode == LayoutMode::Horizontal;
    }

    /** The whole layout of the track as a page or a row (a track alone: role and budget are the defaults). */
    std::optional<LayoutResult> run();

    // ---- The stages of run() ----
    /**
     * Resolves the track and its staves and what is derived from them (strings, clef, tuning names). Ok, or the status that says why
     * the track cannot be laid out (EmptyScore, InvalidTrack, UnsupportedTrack); nothing else may be called then.
     */
    LayoutStatus prepare(const TrackView& view, const TrackRole& roleToUse, const TrackBudget& budgetToUse);
    /** Phase 1: measures every bar (at most `barLimit`; `truncated` is set when that cut it). False: cancelled. */
    bool measureAll(bool& truncated, std::size_t barLimit = kMaxLayoutBars);
    /** Where the notes of the first system start, from the left edge of the page (u). */
    double firstStartX() const noexcept
    {
        return kPageMargin + namesWidth + headerWidthFor(0);
    }
    /** Where the notes of a later system that starts with bar `index` start (u). */
    double laterStartX(std::size_t index) const noexcept
    {
        return kPageMargin + headerWidthFor(index);
    }
    /** Phase 2: breaks the bars into systems (one row for a horizontal layout). False: cancelled. */
    bool planSystems(std::vector<SystemPlan>& plans, double firstStart, double rightEdge, bool& truncated);
    /**
     * Phase 3, one system: layoutBlock (the vertical structure and the columns), then emitBlock (the primitives); `sys` is the
     * system that `ctx` points to. `staffLeft` = where the staff lines start (u).
     */
    bool layoutBlock(LayoutResult& result, SysCtx& ctx, bool isLast, double yTop, double staffLeft, double startX, double rightEdge);
    bool emitBlock(LayoutResult& result, SysCtx& ctx, bool isFirst);
    /** Horizontal rows: the right end (u) of the strip of the pinned header of this track (clefs of the first bar, a capo label). */
    double pinnedHeaderRight(const SysCtx& ctx) const;
    /**
     * Places the staves of the block from the height of the rows above the top staff and, in Both, of the rows between the staves
     * (they are stacked again for a row, once the rows are stacked bar by bar). Sets the staff rows of `ctx` and its aliases, the
     * height of the block and the staff extents of the system.
     */
    void placeTrackStaves(SysCtx& ctx, double heightAbove, double heightBetween);
    const TrackBudget& trackBudget() const noexcept
    {
        return limits;
    }

private:
    bool cancelled() const noexcept
    {
        return isCancelled(cancel);
    }

    float px(double staffUnits) const noexcept
    {
        return static_cast<float>(staffUnits * unit);
    }

    // Measuring.
    bool measureBar(std::size_t barIndex, BarMeasure& out);
    void measureNotation(std::size_t barIndex, BarMeasure& out);
    /** The notation of staff `staffIndex` of a bar of the standard staff: the top staff, or one of the staves of a grand staff. */
    static const StdBar& stdBarOfStaff(const BarMeasure& bar, int staffIndex) noexcept
    {
        if (staffIndex > 0 && static_cast<std::size_t>(staffIndex) <= bar.extraStaves.size())
            return bar.extraStaves[static_cast<std::size_t>(staffIndex) - 1];
        return *bar.notation; // (a bar of the standard staff always has it)
    }
    /** Standard notation: the same for the five-line staff (the notes themselves are measured by StandardStaff). */
    void measureStandard(std::size_t barIndex, BarMeasure& out, std::size_t ordinal);
    /** True when the band is drawn between the staves (Both only). */
    bool lowerBand(AboveBand band) const noexcept
    {
        return both && isBetweenStaves(band);
    }
    void collectTempos(std::size_t barIndex, BarMeasure& out) const;
    /** The navigation symbols of a master bar (Phase 7a): the targets drawn as glyphs and the texts (BarMeasure::directionTargets / Texts). */
    static void collectDirections(const MasterBar& master, BarMeasure& out);
    /** One navigation symbol of a system as placed: its bar (in the system), its left x, its width, its line and what it is. */
    struct DirectionItem
    {
        std::size_t bar = 0;
        double x = 0.0;
        double width = 0.0;
        std::uint32_t glyph = 0;          // a target glyph (drawn glyphCount times side by side), or 0 for a text
        int glyphCount = 0;
        const std::string* text = nullptr; // the text (glyph == 0)
        int lane = 0;                     // 0 = the line next to the tempo marks, higher lines above it
    };
    /**
     * Places the navigation symbols of a system (the same for planLanes and emitSymbolRows): the glyphs of a target from
     * kDirectionGlyphPad after the start of their bar, the texts of a bar together, ending kDirectionEndGap before its right end
     * (but not left of the system's first bar). From left to right each symbol takes the lowest line, among the lines its bar
     * reserved (BarMeasure::directionLanes), where it does not overlap the symbol before it; when there is none it moves right
     * of the end of the line that ends first, and it is left out when it would then not fit before the right edge.
     */
    void placeDirections(const SysCtx& ctx, std::vector<DirectionItem>& out) const;
    /** The marks of the beats of the bar's onsets, its dynamics and its fermatas (all modes). */
    void collectOnsetSymbols(std::size_t barIndex, BarMeasure& out);
    /**
     * The capo label of a system: written once, in the system that starts with bar 0 (the first system of a page, the row), left-
     * aligned at the left edge of the staff (ctx.staffLeft), above the clefs and the tuning names, below the tempo marks (its row
     * is AboveBand::Capo). The pinned header of a row has the same label at the same place. nullopt for the other systems and for
     * a track without a capo.
     */
    std::optional<CapoLabel> capoLabel(const SysCtx& ctx) const;
    /** The rows above the staff that the bar uses; `overlayNeed` = how far its ink reaches above the staff (u). */
    void fillBandNeeds(BarMeasure& out, double overlayNeed) const;
    void finishMeasure(std::size_t barIndex);
    /**
     * The number of a bar (the top track's) stands at a fixed height: the room before the first onset of a standard bar whose
     * ink would reach into it (from the minimum spaces of its onsets as they are now), and the room above for the repeat count.
     */
    void applyBarNumberSpace(std::size_t barIndex);
    /** Distance (u) from the top line up to the baseline of the repeat count of a bar: above the ink of its onsets. */
    double repeatCountRise(const BarMeasure& bar) const;
    /** The count "3x" of a closing repeat is written for a count above two, and not in a bar with an alternate ending (the endings say it). */
    bool showsRepeatCount(const BarMeasure& bar) const
    {
        const auto index = static_cast<std::size_t>(bar.masterBarIndex);
        const bool ending = index < score.masterBars.size() && score.masterBars[index].alternateEndingsMask != 0;
        return bar.repeatEndCount > 2 && !ending;
    }
    void assignRuns();

    // Placement.
    /** The whole of one system of a track alone: layoutBlock, emitBlock and the bookkeeping of the page. */
    bool emitSystem(LayoutResult& result, std::size_t first, std::size_t count, bool isFirst, bool isLast,
                    double yTop, double startX, double rightEdge, std::size_t estimate);
    /** Horizontal layouts: cuts the one row that emitSystem made into segments (see LayoutResult). */
    bool splitRow(LayoutResult& result, bool& truncated);
    void emitBarContent(SysCtx& ctx, std::size_t i);
    void emitRhythm(SysCtx& ctx, std::size_t i);
    void emitNoteMarks(SysCtx& ctx, std::size_t i);
    void emitSpans(SysCtx& ctx, std::size_t i);
    void emitStandardSystem(SysCtx& ctx);
    /** The octave lines of the top five-line staff of a system (Phase 7a): a label, a dashed line and a hook per run. */
    void emitOttavaLines(SysCtx& ctx, const StaffRow& row);
    void emitSymbolRows(SysCtx& ctx);
    void emitTechniqueRows(SysCtx& ctx);
    /** Fermatas and the marks rows (pick stroke, tap, slap, pop, the articulations of the tab alone). */
    void emitMarkRows(SysCtx& ctx);
    /** The brush strokes and arpeggios of the tab staff and the tremolo slashes under its numbers. */
    void emitOnsetMarks(SysCtx& ctx, std::size_t i);
    /** The dynamics of the bar, under the lowest staff of the system, and its hairpins and thumb golpes (Phase 4d-2). */
    void emitDynamics(SysCtx& ctx, std::size_t i);
    /** One row of dynamics and hairpins under a staff whose bottom line is at `bottomLine`; `rightEnd` is where the last one ended. */
    template<typename ValueAt>
    void emitDynamicsRow(SysCtx& ctx, std::size_t i, double bottomLine, double depth, const ValueAt& valueAt,
                         const std::vector<HairpinRun>& hairpins, double& rightEnd, bool thumbs,
                         double baselineOverride = std::numeric_limits<double>::quiet_NaN());
    /** The X of a dead slap on each staff that is shown, and the pick scrapes of the five-line staff (Phase 4d-2). */
    void emitEffectLines(SysCtx& ctx, std::size_t i);
    /**
     * Horizontal rows: stacks the rows above the staff bar by bar (skyline); gives the height needed above the staff (u)
     * and the number of bars that the linking of spans walked (a diagnostic: it is linear in the bars). False: cancelled.
     */
    bool planLanes(SysCtx& ctx, double& heightAbove, double& heightBetween, std::size_t& walkSteps) const;
    /**
     * A page of the five-line staff alone (Phase 4d-3): the marks row (StdMarks) and the palm mute and let ring rows are placed
     * item by item instead of at one height for the whole system: right above the ink of the bars the item covers (the highest of
     * them for a run over several bars), above the lanes below it and above the rows of the system that those bars use (vibrato,
     * harmonic labels). The other rows stay as the system stacked them (stackBands). `squeezed` = the heights of the rows for a
     * system that is only as high as these lanes need (the same as `ctx.bands.height` for the rows that have no lane); the caller
     * stacks them again. False: cancelled.
     */
    bool planRunLanes(SysCtx& ctx, BandHeights& squeezed) const;
    /**
     * Tab staff alone and Both (Phase 4d-3): the palm mute runs of the system are written on the row of the harmonic labels
     * (Guitar Pro 8), when no run touches a label. Moves the need of the palm mute row into the harmonic row of the bars and
     * sets ctx.pmBand. False (nothing changed): there is no run, or a run overlaps a label (it keeps its own row above).
     */
    bool sharePalmMuteRow(SysCtx& ctx);
    /** True when the row has something in the system (a lane of a bar with an item, else a row of the stack with a height). */
    bool rowInUse(const SysCtx& ctx, AboveBand band) const noexcept
    {
        const auto b = static_cast<std::size_t>(band);
        if (ctx.laneOwn[b])
        {
            for (const auto& height : ctx.laneHeight)
                if (height[b] > 0.0)
                    return true;
            return false;
        }
        return bandHeightOf(ctx, band) > 0.0;
    }
    /** The height of a row (u) over the bars of the system; 0 = no bar uses it. */
    double bandHeightOf(const SysCtx& ctx, AboveBand band) const noexcept
    {
        const auto b = static_cast<std::size_t>(band);
        return lowerBand(band) ? ctx.bandsLower.height[b] : ctx.bands.height[b];
    }
    /** y (u) of the top and of the bottom of a row above the staff at a bar of the system. */
    double rowTopY(const SysCtx& ctx, AboveBand band, std::size_t bar) const noexcept;
    double rowBottomY(const SysCtx& ctx, AboveBand band, std::size_t bar) const noexcept;

    // Primitive helpers (staff units in, primitives out).
    void addText(SystemLayout& sys, std::string text, double x, double y, double size, TextRole role,
                 TextAlign align) const;
    void addLine(SystemLayout& sys, double x1, double y1, double x2, double y2, double thickness) const;
    void addRect(SystemLayout& sys, RectRole role, double x, double y, double w, double h) const;
    void addEllipse(SystemLayout& sys, double cx, double cy, double halfWidth, double halfHeight) const;
    void addGlyph(SystemLayout& sys, std::uint32_t codepoint, double x, double y, double em, std::uint16_t repeat = 1,
                  double step = 0.0) const;
    Path makePath(double thickness, bool fill, double dashOn = 0.0, double dashOff = 0.0) const;
    void moveTo(Path& p, double x, double y) const;
    void lineTo(Path& p, double x, double y) const;
    void quadTo(Path& p, double cx, double cy, double x, double y) const;
    void closePath(Path& p) const;
    void addArrowHead(SystemLayout& sys, double tipX, double tipY, bool pointsUp) const;
    void addLabelBox(SystemLayout& sys, double centreX, double baselineY, double width, double size) const;
    /** Width (u) of a time signature drawn with rows `rowHeight` high (digits `rowHeight / 2` high), with its padding. */
    double timeSigWidthOf(int numerator, int denominator, double rowHeight) const;
    /** The two digits of a time signature in a box `width` wide that starts at `left`, on a staff centred at `centre`. */
    void emitTimeSignature(SystemLayout& sys, double centre, double staffHeightU, bool fiveLine, double left, double width, int numerator, int denominator) const;

    double textWidth(const std::string& text, double size, bool bold = false) const
    {
        return static_cast<double>(fm.textAdvance(text)) * size * (bold ? kBoldWidthFactor : 1.0);
    }
    /** Width (u) of the text of a jump instruction (the serif italic face, kDirectionFontSize). */
    double directionTextWidth(const std::string& text) const
    {
        return static_cast<double>(fm.serifItalicTextAdvance(text)) * kDirectionFontSize;
    }
    double fretTextWidth(const std::string& text) const
    {
        return textWidth(text, kFretFontSize);
    }
    /** Half height of the circle around a fret number (centre line of the stroke): the digits and a little air.
     *  (The parentheses of a tie destination would be taller, but a tie destination is never circled.) */
    double circleHalfHeight() const
    {
        return 0.5 * static_cast<double>(fm.digitHeight) * kFretFontSize + kCircleHeightPad;
    }
    /** Half width of that circle for a text of the given width: an ellipse, never narrower than a circle. */
    double circleHalfWidth(double fretWidth) const
    {
        return std::max(circleHalfHeight() + 0.05, 0.5 * fretWidth + kCircleSidePad);
    }
    double xAtPpq(const BarMeasure& bar, const BarGeom& geom, double ppq) const;
    /** x where the notes of a system that starts with bar `index` start, from the left edge of the staff (u). */
    double headerWidthFor(std::size_t index) const noexcept
    {
        // The header is as wide as the widest staff's: the clef and key of a five-line staff, the TAB clef of a tab staff.
        double width = 0.0;
        for (std::size_t s = 0; s < slots.size(); ++s)
        {
            const double own = slots[s].kind != StaffKind::Tab ? bars[index].headerWidth : clefRegion;
            width = s == 0 ? own : std::max(width, own);
        }
        return width;
    }
    /** Width of the number of a bar (u), about. */
    double barNumberWidth(int masterBarIndex) const noexcept
    {
        const int number = printedBarNumber(score, masterBarIndex);
        return number > 0 ? 0.6 * kBarNumberFontSize * static_cast<double>(std::to_string(number).size()) : 0.0;
    }
    /** Height of a row of the digits of a time signature (u). */
    double timeSigRowHeight() const noexcept
    {
        return timeSigRowHeightOf(hasStandard); // (Both: the time signature is on the five-line staff only)
    }
    /** The same for one staff: the five-line staff (digits 2 spaces high), or the tab staff. */
    double timeSigRowHeightOf(bool fiveLine) const noexcept
    {
        return fiveLine ? 2.0 * kStdSpace : kTimeSigDigitHeight * std::max(staffHeight, kMinSignatureStaff);
    }
    /**
     * Width of a bar in a system (u); the room for the changes at the start of a bar is not needed at a system start (the header
     * shows them), the room for the arrival of a tie is needed only there.
     */
    double barWidth(std::size_t index, bool firstInSystem) const noexcept
    {
        return bars[index].fixedWidth + (firstInSystem ? bars[index].startLead : bars[index].changeWidth) + bars[index].natFlex;
    }
    bool takeDecoration(SysCtx& ctx, std::size_t barInSystem, std::size_t cost);

    const ScoreModel& score;
    FontMetrics fm;
    const CancellationToken* cancel;
    LayoutSettings settings;
    double unit = 11.0;
    bool horizontal = false; // settings.mode == Horizontal
    // The staves of the layout, top to bottom (staffSlotsFor), and what the engine derives from them. The flags are set in run().
    std::vector<StaffSlot> slots;
    bool hasStandard = false; // a five-line staff is drawn
    bool standard = false;    // no tab staff: the five-line staff replaces it (Standard)
    bool both = false;        // a five-line staff above the tab staff (Both): rhythm only on the five-line staff, time signature too
    bool percussion = false;  // the staff is the staff of a drum kit (percussion clef, no key signature)
    bool multiStaff = false;  // more than one staff: the vertical structure (gaps, brackets, bar lines through every staff)
    /** Staves of the track whose beats the layout reads: 1, or the number of staves of a grand staff. */
    std::size_t drawnStaves = 1;

    TrackRole trackRole;
    TrackBudget limits = budgetFor(1);
    std::size_t barCount = 0; // the bars that are laid out (measureAll)
    const Track* track = nullptr;
    int strings = 0;
    double staffHeight = 0.0; // (strings - 1)
    std::vector<BarMeasure> bars;
    std::vector<BarDynamicMarks> dynamicMarks; // which beats show their dynamic (the first staff of the track)
    std::vector<std::vector<BarDynamicMarks>> extraDynamicMarks; // the same for the staves of a grand staff under the first
    std::vector<Item> itemBuffer;
    std::vector<Item> graceBuffer;
    std::vector<double> stemEnds; // scratch of emitRhythm
    double namesWidth = 0.0;
    std::vector<std::string> tuningNames;
    // Clef.
    const smufl::GlyphBox* clefBox = nullptr;
    std::uint32_t clefCodepoint = 0;
    double clefScale = 0.0; // staff spaces of the glyph, in u
    double clefRegion = 0.0;
    std::size_t primitiveCount = 0;
    bool onsetsTruncated = false;
    bool decorationsDropped = false;
    double lastSystemHeight = 0.0; // u
};

// ---------------------------------------------------------------------------------------------
// Primitive helpers
// ---------------------------------------------------------------------------------------------

void TrackEngine::addText(SystemLayout& sys, std::string text, double x, double y, double size, TextRole role,
                     TextAlign align) const
{
    Text t;
    t.utf8 = std::move(text);
    t.x = px(x);
    t.y = px(y);
    t.size = px(size);
    t.role = role;
    t.align = align;
    sys.primitives.emplace_back(std::move(t));
}

void TrackEngine::addLine(SystemLayout& sys, double x1, double y1, double x2, double y2, double thickness) const
{
    thickness = std::max(thickness, 1.0 / std::max(unit, 1.0)); // never thinner than one pixel
    sys.primitives.emplace_back(Line{px(x1), px(y1), px(x2), px(y2), px(thickness)});
}

void TrackEngine::addRect(SystemLayout& sys, RectRole role, double x, double y, double w, double h) const
{
    sys.primitives.emplace_back(Rect{role, {px(x), px(y), px(w), px(h)}});
}

void TrackEngine::addEllipse(SystemLayout& sys, double cx, double cy, double halfWidth, double halfHeight) const
{
    const double thickness = std::max(kCircleThickness, 1.0 / std::max(unit, 1.0)); // never thinner than one pixel
    sys.primitives.emplace_back(
        Ellipse{{px(cx - halfWidth), px(cy - halfHeight), px(2.0 * halfWidth), px(2.0 * halfHeight)}, px(thickness)});
}

void TrackEngine::addGlyph(SystemLayout& sys, std::uint32_t codepoint, double x, double y, double em, std::uint16_t repeat,
                      double step) const
{
    Glyph glyph;
    glyph.codepoint = codepoint;
    glyph.x = px(x);
    glyph.y = px(y);
    glyph.size = px(em);
    glyph.repeat = repeat;
    glyph.step = px(step);
    sys.primitives.emplace_back(glyph);
}

Path TrackEngine::makePath(double thickness, bool fill, double dashOn, double dashOff) const
{
    Path p;
    if (!fill)
        thickness = std::max(thickness, 1.0 / std::max(unit, 1.0)); // never thinner than one pixel
    p.thickness = px(thickness);
    p.fill = fill;
    p.dashOn = px(dashOn);
    p.dashOff = px(dashOff);
    return p;
}

void TrackEngine::moveTo(Path& p, double x, double y) const
{
    PathSegment s;
    s.kind = PathSegmentKind::MoveTo;
    s.x1 = px(x);
    s.y1 = px(y);
    p.segments.push_back(s);
}

void TrackEngine::lineTo(Path& p, double x, double y) const
{
    PathSegment s;
    s.kind = PathSegmentKind::LineTo;
    s.x1 = px(x);
    s.y1 = px(y);
    p.segments.push_back(s);
}

void TrackEngine::quadTo(Path& p, double cx, double cy, double x, double y) const
{
    PathSegment s;
    s.kind = PathSegmentKind::QuadTo;
    s.x1 = px(cx);
    s.y1 = px(cy);
    s.x2 = px(x);
    s.y2 = px(y);
    p.segments.push_back(s);
}

void TrackEngine::closePath(Path& p) const
{
    PathSegment s;
    s.kind = PathSegmentKind::Close;
    p.segments.push_back(s);
}

void TrackEngine::addArrowHead(SystemLayout& sys, double tipX, double tipY, bool pointsUp) const
{
    const double dir = pointsUp ? 1.0 : -1.0;
    Path head = makePath(0.0, true);
    moveTo(head, tipX, tipY);
    lineTo(head, tipX - 0.28, tipY + dir * 0.55);
    lineTo(head, tipX + 0.28, tipY + dir * 0.55);
    closePath(head);
    sys.primitives.emplace_back(std::move(head));
}

void TrackEngine::addLabelBox(SystemLayout& sys, double centreX, double baselineY, double width, double size) const
{
    // Hides the staff lines behind a label that sits on them.
    addRect(sys, RectRole::Knockout, centreX - width * 0.5 - 0.1, baselineY - size * 0.8, width + 0.2, size * 1.0);
}

double TrackEngine::timeSigWidthOf(int numerator, int denominator, double rowHeight) const
{
    const double scale = rowHeight / 2.0; // digits are 2 staff spaces high
    double numWidth = 0.0;
    double denWidth = 0.0;
    for (const char c : std::to_string(numerator))
        numWidth += smufl::kTimeSigBoxes[static_cast<std::size_t>(c - '0')].advance * scale;
    for (const char c : std::to_string(denominator))
        denWidth += smufl::kTimeSigBoxes[static_cast<std::size_t>(c - '0')].advance * scale;
    return std::max(numWidth, denWidth) + kTimeSigPad;
}

void TrackEngine::emitTimeSignature(SystemLayout& sys, double centre, double staffHeightU, bool fiveLine, double left, double width,
                               int numerator, int denominator) const
{
    const double sigHeight = std::max(staffHeightU, kMinSignatureStaff);
    const double rowHeight = timeSigRowHeightOf(fiveLine);
    const double scale = rowHeight / 2.0;
    const double centreX = left + width * 0.5;
    const std::string rows[2] = {std::to_string(numerator), std::to_string(denominator)};
    const double centresY[2] = {centre - sigHeight * 0.25, centre + sigHeight * 0.25};
    for (int row = 0; row < 2; ++row)
    {
        double rowWidth = 0.0;
        for (const char c : rows[row])
            rowWidth += smufl::kTimeSigBoxes[static_cast<std::size_t>(c - '0')].advance * scale;
        double gx = centreX - rowWidth * 0.5;
        for (const char c : rows[row])
        {
            const int digit = c - '0';
            Glyph glyph;
            glyph.codepoint = smufl::kTimeSig0 + static_cast<std::uint32_t>(digit);
            glyph.size = px(4.0 * scale);
            glyph.x = px(gx);
            glyph.y = px(centresY[row]);
            sys.primitives.emplace_back(glyph);
            gx += smufl::kTimeSigBoxes[static_cast<std::size_t>(digit)].advance * scale;
        }
    }
}

double TrackEngine::xAtPpq(const BarMeasure& bar, const BarGeom& geom, double ppq) const
{
    const auto& onsets = bar.onsets;
    if (onsets.empty() || geom.onsetX.size() != onsets.size())
        return geom.x0;
    const auto after = std::upper_bound(onsets.begin(), onsets.end(), ppq,
                                        [](double v, const Onset& onset) { return v < onset.offsetPpq; });
    if (after == onsets.begin())
        return geom.onsetX.front();
    const auto left = static_cast<std::size_t>(after - onsets.begin()) - 1;
    double rightOffset = bar.lengthPpq;
    double rightX = geom.x1;
    if (after != onsets.end())
    {
        rightOffset = after->offsetPpq;
        rightX = geom.onsetX[left + 1];
    }
    const double span = rightOffset - onsets[left].offsetPpq;
    if (!(span > 0.0))
        return geom.onsetX[left];
    const double t = clampd((ppq - onsets[left].offsetPpq) / span, 0.0, 1.0);
    return geom.onsetX[left] + (rightX - geom.onsetX[left]) * t;
}

std::optional<CapoLabel> TrackEngine::capoLabel(const SysCtx& ctx) const
{
    if (ctx.first != 0 || ctx.count == 0 || bars.empty() || track == nullptr || track->capo <= 0)
        return std::nullopt;
    CapoLabel label;
    label.text = "Capo " + std::to_string(track->capo);
    label.width = textWidth(label.text, kCapoFontSize);
    label.x = ctx.staffLeft;
    return label;
}

bool TrackEngine::takeDecoration(SysCtx& ctx, std::size_t barInSystem, std::size_t cost)
{
    std::size_t& used = ctx.decorUsed[barInSystem];
    if (used + cost > limits.decorations)
    {
        decorationsDropped = true;
        return false;
    }
    used += cost;
    return true;
}

// ---------------------------------------------------------------------------------------------
// Measuring
// ---------------------------------------------------------------------------------------------

bool TrackEngine::measureBar(std::size_t barIndex, BarMeasure& out)
{
    const MasterBar& master = score.masterBars[barIndex];
    out.masterBarIndex = static_cast<int>(barIndex);

    const Rational barDuration = master.duration();
    double lengthPpq = barDuration.toDouble() * 4.0;
    if (!std::isfinite(lengthPpq) || lengthPpq <= 0.0)
        lengthPpq = 4.0;
    out.lengthPpq = lengthPpq;
    const double barWhole = lengthPpq / 4.0;

    out.repeatStart = master.repeatStart;
    out.repeatEndCount = master.repeatEndCount > 0 ? master.repeatEndCount : 0;
    out.timeNum = std::clamp(master.timeSig.numerator, 1, kMaxTimeSigDisplay);
    out.timeDen = std::clamp(master.timeSig.denominator, 1, kMaxTimeSigDisplay);
    // The sections, the tempo marks and the alternate endings are written above the top track only.
    out.endingMask = trackRole.top ? master.alternateEndingsMask : 0;
    if (trackRole.top && master.section)
    {
        out.sectionLetter = sanitizeLabel(master.section->letter);
        out.sectionText = sanitizeLabel(master.section->text);
    }
    if (trackRole.top)
    {
        collectDirections(master, out);
        // The lines this bar reserves: one per target (they stack), and for its texts one more for its own targets and for each of
        // the bars just before it that has navigation symbols too (a text may reach back over them).
        if (!out.directionTargets.empty() || !out.directionTexts.empty())
        {
            int run = 0;
            for (std::size_t b = barIndex; b > 0 && barIndex - b < static_cast<std::size_t>(kMaxDirectionLanes - 1); --b)
            {
                const MasterBar& before = score.masterBars[b - 1];
                if (!before.targets.empty() || !before.jumps.empty())
                    ++run;
            }
            const int ownTargets = out.directionTargets.empty() ? 0 : 1;
            const int textLanes = out.directionTexts.empty() ? 1 : 1 + run + ownTargets;
            out.directionLanes = std::clamp(std::max(textLanes, static_cast<int>(out.directionTargets.size())), 1,
                                            kMaxDirectionLanes);
        }
        // Guitar Pro 8 writes the mark where the feel changes, also where it ends (not at the start of a straight score).
        const TripletFeel before = barIndex > 0 ? score.masterBars[barIndex - 1].tripletFeel : TripletFeel::None;
        if (master.tripletFeel != before)
            out.feelMark = master.tripletFeel;
    }

    // Collect the beats of all voices of the staves that are drawn (the first staff, or every staff of a grand staff: the
    // staves share the onsets, so an onset that only the lower staff has is a column of the page like any other).
    itemBuffer.clear();
    graceBuffer.clear();
    bool anyBar = false;
    for (std::size_t st = 0; st < drawnStaves && st < track->staves.size(); ++st)
    {
        if (barIndex >= track->staves[st].bars.size())
            continue;
        const Bar* bar = &track->staves[st].bars[barIndex];
        anyBar = true;
        for (std::size_t v = 0; v < bar->voices.size(); ++v)
        {
            const auto& beats = bar->voices[v].beats;
            for (std::size_t b = 0; b < beats.size(); ++b)
            {
                const Beat& beat = beats[b];
                if (itemBuffer.size() >= kMaxBeatsPerBar)
                {
                    onsetsTruncated = true; // beats are dropped: the bar is not complete
                    break;
                }
                if (beat.start.isNegative() || beat.start.toDouble() >= barWhole)
                    continue;
                if (beat.grace != GraceType::None)
                {
                    // (The grace notes of the tab staff: only the first staff has a tab.)
                    if (st == 0 && graceBuffer.size() < limits.graceMarks)
                        graceBuffer.push_back({&beat, static_cast<int>(v), b, &beats, 0, false, 0});
                    continue;
                }
                itemBuffer.push_back({&beat, static_cast<int>(v), b, &beats, 0, false, static_cast<int>(st)});
            }
        }
    }
    if (anyBar)
    {
        // (Stable: with one staff the order is the one of the voices; with several, the beats of the upper staff come first.)
        std::stable_sort(itemBuffer.begin(), itemBuffer.end(),
                         [](const Item& a, const Item& b) { return a.beat->start < b.beat->start; });
    }

    // Group them into onsets (equal start = one onset).
    auto& onsets = out.onsets;
    onsets.clear();
    for (Item& item : itemBuffer)
    {
        if (onsets.empty() || !(onsets.back().start == item.beat->start))
        {
            if (onsets.size() >= limits.onsetsPerBar)
            {
                onsetsTruncated = true;
                break; // sorted by start: everything that follows is later in the bar
            }
            Onset onset;
            onset.start = item.beat->start;
            onset.offsetPpq = item.beat->start.toDouble() * 4.0;
            onsets.push_back(std::move(onset));
        }
        item.assigned = true;
        item.onsetIndex = onsets.size() - 1;
    }

    // Every bar has an onset at 0 so that the cursor has a place to start from.
    std::size_t shift = 0;
    if (onsets.empty() || !onsets.front().start.isZero())
    {
        Onset first;
        first.start = Rational(0, 1);
        first.offsetPpq = 0.0;
        onsets.insert(onsets.begin(), std::move(first));
        shift = 1;
        // The cap is exact: the inserted onset takes the place of the last one.
        if (onsets.size() > limits.onsetsPerBar)
        {
            onsets.pop_back();
            onsetsTruncated = true;
        }
    }
    if (shift != 0)
        for (Item& item : itemBuffer)
            if (item.assigned)
            {
                ++item.onsetIndex;
                if (item.onsetIndex >= onsets.size())
                    item.assigned = false; // the onset was cut by the cap
            }

    collectOnsetSymbols(barIndex, out);
    if (standard)
    {
        out.extraStaves.assign(drawnStaves - 1, StdBar{});
        for (std::size_t ordinal = 0; ordinal < drawnStaves; ++ordinal)
            measureStandard(barIndex, out, ordinal);
    }
    else
    {
        measureNotation(barIndex, out);
        if (both)
            measureStandard(barIndex, out, 0); // after the tab staff: it adds the five-line staff to what the tab measured
    }
    return true;
}

void TrackEngine::collectOnsetSymbols(std::size_t barIndex, BarMeasure& out)
{
    const MasterBar& master = score.masterBars[barIndex];
    for (const Fermata& fermata : master.fermatas)
    {
        const double ppq = fermata.offsetQuarters.toDouble();
        if (!(ppq >= 0.0) || !(ppq < out.lengthPpq))
            continue; // outside the bar
        out.fermatas.push_back({ppq, fermata.type});
    }
    out.decorCandidates += out.fermatas.size();

    const BarDynamicMarks* dynamics = barIndex < dynamicMarks.size() ? &dynamicMarks[barIndex] : nullptr;
    const auto asByte = [](auto value) { return static_cast<std::uint8_t>(value); };
    // A drum staff: what the first voice and the other voices show at each onset (see OnsetSymbols::dynamicAbove).
    struct DrumDynamic
    {
        std::uint8_t first = 0; // the dynamic + 1 that the first voice shows (0 = none)
        std::uint8_t below = 0; // the same for the first of the other voices that shows one
        int other = -1;         // the dynamic of the first beat (with notes) of another voice at the onset, shown or not; -1 = none
    };
    std::vector<DrumDynamic> drumDynamics(percussion ? out.onsets.size() : 0);
    for (const Item& item : itemBuffer)
    {
        // The marks, the dynamics and the hairpins of a grand staff are those of its top staff (the dynamics are indexed by the
        // voice of the first staff: a voice of another staff would pick up the wrong one).
        if (!item.assigned || item.staff != 0)
            continue;
        const Beat& beat = *item.beat;
        OnsetSymbols& sym = out.onsets[item.onsetIndex].sym;
        const BeatEffects& fx = beat.effects;
        if (item.beat->notes.empty())
        {
            // (a rest carries no marks; only the X of a dead slap, which is a beat without notes, is drawn)
            sym.deadSlap = sym.deadSlap || (fx.deadSlapped && beat.grace == GraceType::None);
            continue;
        }
        if (percussion)
        {
            DrumDynamic& drum = drumDynamics[item.onsetIndex];
            const bool shown = dynamics != nullptr && dynamics->isShown(static_cast<std::size_t>(item.voice), item.beatIndex);
            const int value = static_cast<int>(beat.dynamic);
            if (item.voice == 0)
            {
                if (shown && drum.first == 0)
                    drum.first = static_cast<std::uint8_t>(value + 1);
            }
            else
            {
                if (drum.other < 0)
                    drum.other = value;
                if (shown && drum.below == 0)
                    drum.below = static_cast<std::uint8_t>(value + 1);
            }
        }
        else if (sym.dynamic == 0 && dynamics != nullptr &&
                 dynamics->isShown(static_cast<std::size_t>(item.voice), item.beatIndex))
        {
            sym.dynamic = static_cast<std::uint8_t>(static_cast<int>(beat.dynamic) + 1);
            out.hasDynamics = true;
        }
        for (std::size_t n = 0; n < beat.notes.size(); ++n)
        {
            const Note& note = beat.notes[n];
            if (note.effects.staccato)
                sym.articulations |= StdArtic::kStaccato;
            if (note.effects.tenuto)
                sym.articulations |= StdArtic::kTenuto;
            if (note.effects.accent)
                sym.articulations |= StdArtic::kAccent;
            if (note.effects.heavyAccent)
                sym.articulations |= StdArtic::kHeavyAccent;
            sym.tap = sym.tap || note.effects.tapped;
            sym.leftTap = sym.leftTap || note.effects.leftHandTapped;
            sym.trill = sym.trill || note.effects.trillMidi > 0;
            if (sym.ornament == 0)
                sym.ornament = asByte(note.effects.ornament);
            if (sym.scrape == 0 && (note.effects.slides & SlideFlag::kPickScrape) != 0)
            {
                sym.scrape = (note.effects.slides & SlideFlag::kPickScrapeDown) != 0 ? 1 : 2;
                sym.scrapeVoice = static_cast<std::uint16_t>(std::min(item.voice, 65535));
                sym.scrapeNote = static_cast<std::uint16_t>(std::min<std::size_t>(n, 65535));
            }
        }
        if (sym.pickStroke == 0)
            sym.pickStroke = asByte(fx.pickStroke);
        if (sym.brush == 0)
            sym.brush = asByte(fx.brush);
        if (sym.arpeggio == 0)
            sym.arpeggio = asByte(fx.arpeggio);
        sym.slap = sym.slap || fx.slapped;
        sym.pop = sym.pop || fx.popped;
        const auto slashes = static_cast<std::uint8_t>(std::clamp(fx.tremoloSlashes, 0, 3));
        sym.tremolo = std::max(sym.tremolo, slashes);
        if (item.voice == 0)
            sym.stemTremolo = slashes;
        if (sym.wah == 0)
            sym.wah = asByte(fx.wah);
        sym.rasgueado = sym.rasgueado || fx.rasgueado;
        if (sym.golpe == 0)
            sym.golpe = asByte(fx.golpe);
        if (sym.fade == 0)
            sym.fade = asByte(fx.fade);
        if (!sym.whammy && fx.whammy)
            sym.whammy = fx.whammy;
        if (fx.golpe == GolpeKind::Thumb)
            out.hasDynamics = true; // (the "*" of a thumb golpe is in the row under the staff)
    }

    // A drum staff: where the voices disagree at an onset the first voice's marking goes above the staff and the others' below it (Guitar
    // Pro 8); one marking is below the staff, as on every other staff. The other voice is compared by its value at the onset even when
    // that marking is not shown (it continues from an earlier beat): a first voice that changes away from a continuing second voice still
    // goes above, with nothing below. With three or more voices only the first other voice with a note at the onset is compared.
    for (std::size_t o = 0; o < drumDynamics.size(); ++o)
    {
        const DrumDynamic& drum = drumDynamics[o];
        OnsetSymbols& sym = out.onsets[o].sym;
        if (drum.first != 0 && drum.other >= 0 && drum.other != drum.first - 1)
        {
            sym.dynamicAbove = drum.first;
            sym.dynamic = drum.below != drum.first ? drum.below : std::uint8_t{0};
        }
        else
            sym.dynamic = drum.first != 0 ? drum.first : drum.below;
        if (sym.dynamic != 0)
            out.hasDynamics = true;
    }

    // ---- Runs: trills, whammy bars and pick scrapes over consecutive onsets, hairpins over the beats of a voice ----
    {
        std::vector<std::uint8_t> kinds(out.onsets.size(), 0);
        for (std::size_t o = 0; o < out.onsets.size(); ++o)
            kinds[o] = out.onsets[o].sym.trill ? 1 : 0;
        out.trillRuns = findKindRuns(kinds);
        for (std::size_t o = 0; o < out.onsets.size(); ++o)
            kinds[o] = out.onsets[o].sym.scrape != 0 ? 1 : 0;
        out.scrapeRuns = findKindRuns(kinds);
        for (std::size_t o = 0; o < out.onsets.size(); ++o)
            kinds[o] = out.onsets[o].sym.whammy ? 1 : 0;
        std::vector<WhammyBar> beats;
        for (const OnsetRun& run : findKindRuns(kinds))
        {
            beats.clear();
            for (std::size_t o = run.first; o <= run.last; ++o)
                beats.push_back(*out.onsets[o].sym.whammy);
            out.whammyRuns.push_back({run, buildWhammyCurve(beats)});
        }
    }
    {
        // A hairpin goes from the first beat of a run of beats with the same hairpin in a voice to the next beat of that voice.
        struct Open
        {
            HairpinKind kind = HairpinKind::None;
            std::size_t first = 0;
        };
        std::vector<Open> open;
        for (const Item& item : itemBuffer)
        {
            if (!item.assigned || item.staff != 0)
                continue;
            const auto voice = static_cast<std::size_t>(std::max(item.voice, 0));
            if (voice >= open.size())
                open.resize(voice + 1);
            Open& state = open[voice];
            const HairpinKind kind = item.beat->effects.hairpin;
            if (state.kind != HairpinKind::None && kind == state.kind)
                continue; // the run goes on
            if (state.kind != HairpinKind::None)
                out.hairpins.push_back({state.first, item.onsetIndex, state.kind});
            state = {kind, item.onsetIndex};
        }
        for (const Open& state : open)
            if (state.kind != HairpinKind::None)
                out.hairpins.push_back({state.first, HairpinRun::kBarEnd, state.kind});
        // The same hairpin in several voices is one hairpin.
        std::sort(out.hairpins.begin(), out.hairpins.end(),
                  [](const HairpinRun& a, const HairpinRun& b)
                  {
                      if (a.first != b.first)
                          return a.first < b.first;
                      if (a.end != b.end)
                          return a.end < b.end;
                      return static_cast<int>(a.kind) < static_cast<int>(b.kind);
                  });
        out.hairpins.erase(std::unique(out.hairpins.begin(), out.hairpins.end()), out.hairpins.end());
        if (!out.hairpins.empty())
            out.hasDynamics = true;
    }

    // A grand staff: each staff under the top one has dynamics and hairpins of its own (found in that staff's own voices and beats:
    // the tables of the top staff are not used for them).
    out.extraDynamics.assign(drawnStaves - 1, StaffDynamics{});
    for (std::size_t s = 1; s < drawnStaves; ++s)
    {
        StaffDynamics& own = out.extraDynamics[s - 1];
        own.values.assign(out.onsets.size(), 0);
        const BarDynamicMarks* marks =
            s - 1 < extraDynamicMarks.size() && barIndex < extraDynamicMarks[s - 1].size() ? &extraDynamicMarks[s - 1][barIndex] : nullptr;
        struct OpenRun
        {
            HairpinKind kind = HairpinKind::None;
            std::size_t first = 0;
        };
        std::vector<OpenRun> open;
        for (const Item& item : itemBuffer)
        {
            if (!item.assigned || item.staff != static_cast<int>(s))
                continue;
            if (!item.beat->notes.empty() && own.values[item.onsetIndex] == 0 && marks != nullptr &&
                marks->isShown(static_cast<std::size_t>(item.voice), item.beatIndex))
            {
                own.values[item.onsetIndex] = static_cast<std::uint8_t>(static_cast<int>(item.beat->dynamic) + 1);
                own.any = true;
            }
            const auto voice = static_cast<std::size_t>(std::max(item.voice, 0));
            if (voice >= open.size())
                open.resize(voice + 1);
            OpenRun& state = open[voice];
            const HairpinKind kind = item.beat->effects.hairpin;
            if (state.kind != HairpinKind::None && kind == state.kind)
                continue;
            if (state.kind != HairpinKind::None)
                own.hairpins.push_back({state.first, item.onsetIndex, state.kind});
            state = {kind, item.onsetIndex};
        }
        for (const OpenRun& state : open)
            if (state.kind != HairpinKind::None)
                own.hairpins.push_back({state.first, HairpinRun::kBarEnd, state.kind});
        std::sort(own.hairpins.begin(), own.hairpins.end(),
                  [](const HairpinRun& a, const HairpinRun& b)
                  {
                      if (a.first != b.first)
                          return a.first < b.first;
                      if (a.end != b.end)
                          return a.end < b.end;
                      return static_cast<int>(a.kind) < static_cast<int>(b.kind);
                  });
        own.hairpins.erase(std::unique(own.hairpins.begin(), own.hairpins.end()), own.hairpins.end());
        if (!own.hairpins.empty())
            own.any = true;
        // What the markings may take from the decoration budget of the bar, at most: one each, and two for a hairpin.
        for (const std::uint8_t value : own.values)
            out.decorCandidates += value != 0 ? 1 : 0;
        out.decorCandidates += 2 * own.hairpins.size();
    }

    // What the marks may take from the decoration budget of the bar, at most (whatever the notation shows of them).
    for (const Onset& onset : out.onsets)
    {
        const OnsetSymbols& sym = onset.sym;
        std::size_t cost = (sym.dynamic != 0 ? 1 : 0) + (sym.dynamicAbove != 0 ? 1 : 0);
        for (std::uint8_t bits = sym.articulations; bits != 0; bits = static_cast<std::uint8_t>(bits & (bits - 1)))
            ++cost;
        cost += (sym.pickStroke != 0 ? 1 : 0) + (sym.slap ? 1 : 0) + (sym.pop ? 1 : 0) + (sym.tap ? 1 : 0) + (sym.leftTap ? 2 : 0);
        cost += (sym.anyStroke() ? 2 : 0) + sym.tremolo;
        if (both) // (a tap is on both staves of Both: twice)
            cost += (sym.tap ? 1 : 0) + (sym.leftTap ? 2 : 0);
        // Phase 4d-2: a glyph or a word each (one staff shows them), the X of a dead slap (2 lines on each staff), a scrape (a
        // zigzag on each staff). The "(7)" of a trilled number (a knockout and a text) is counted with the notes.
        cost += (sym.ornament != 0 ? 1 : 0) + (sym.wah != 0 ? 1 : 0) + (sym.rasgueado ? 1 : 0) + (sym.golpe != 0 ? 1 : 0) +
                (sym.fade != 0 ? 1 : 0);
        cost += sym.deadSlap ? 4 : 0; // (the X is drawn on each staff of Both; on the top staff of a grand staff only)
        cost += sym.scrape != 0 ? 1 : 0; // (the tab staff counts a zigzag for each note that has one, with the notes)
        out.decorCandidates += cost;
    }
    // Runs: a "tr" and its wiggle on each staff; "w/bar" (3) and the line with a label for each point; "P.S." (3); a hairpin (2).
    out.decorCandidates += 4 * out.trillRuns.size() + 3 * out.scrapeRuns.size() + 2 * out.hairpins.size();
    for (const WhammyRun& run : out.whammyRuns)
        out.decorCandidates += 4 + run.curve.points.size();
}

void TrackEngine::collectDirections(const MasterBar& master, BarMeasure& out)
{
    for (const DirectionTarget target : master.targets)
    {
        switch (target)
        {
        case DirectionTarget::Segno:
        case DirectionTarget::SegnoSegno:
        case DirectionTarget::Coda:
        case DirectionTarget::DoubleCoda:
            out.directionTargets.push_back(target);
            break;
        case DirectionTarget::Fine:
            out.directionTexts.emplace_back(kFineLabel);
            break;
        }
    }
    for (const DirectionJump jump : master.jumps)
        out.directionTexts.emplace_back(jumpLabel(jump));
}

namespace
{
const smufl::GlyphBox& directionGlyphBox(std::uint32_t glyph) noexcept
{
    return glyph == smufl::kCoda ? smufl::kCodaBox : smufl::kSegnoBox;
}
} // namespace

void TrackEngine::placeDirections(const SysCtx& ctx, std::vector<DirectionItem>& out) const
{
    out.clear();
    if (ctx.count == 0)
        return;
    const double glyphScale = kDirectionGlyphEm / 4.0; // u per staff space of the glyphs
    const double systemLeft = ctx.geoms[0].x0;

    // Where each symbol would stand on its own, in the order of the bars.
    for (std::size_t k = 0; k < ctx.count; ++k)
    {
        const BarMeasure& bar = bars[ctx.first + k];
        const BarGeom& geom = ctx.geoms[k];
        for (const DirectionTarget target : bar.directionTargets)
        {
            const bool coda = target == DirectionTarget::Coda || target == DirectionTarget::DoubleCoda;
            const int count = (target == DirectionTarget::SegnoSegno || target == DirectionTarget::DoubleCoda) ? 2 : 1;
            const std::uint32_t glyph = coda ? smufl::kCoda : smufl::kSegno;
            const double advance = static_cast<double>(directionGlyphBox(glyph).advance) * glyphScale;
            const double width = count * advance + (count - 1) * kDirectionGlyphGap;
            out.push_back({k, geom.x0 + kDirectionGlyphPad, width, glyph, count, nullptr, 0});
        }
        if (!bar.directionTexts.empty())
        {
            double total = kDirectionItemGap * static_cast<double>(bar.directionTexts.size() - 1);
            for (const std::string& text : bar.directionTexts)
                total += directionTextWidth(text);
            double x = std::max(geom.x1 - kDirectionEndGap - total, systemLeft);
            for (const std::string& text : bar.directionTexts)
            {
                const double width = directionTextWidth(text);
                out.push_back({k, x, width, 0, 0, &text, 0});
                x += width + kDirectionItemGap;
            }
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const DirectionItem& a, const DirectionItem& b) { return a.x < b.x; });

    // The lines, from left to right.
    std::array<double, kMaxDirectionLanes> laneEnd;
    laneEnd.fill(-1.0e9);
    std::vector<DirectionItem> placed;
    placed.reserve(out.size());
    for (DirectionItem item : out)
    {
        const int lanes = std::clamp(bars[ctx.first + item.bar].directionLanes, 1, kMaxDirectionLanes);
        int lane = -1;
        for (int l = 0; l < lanes; ++l)
            if (laneEnd[static_cast<std::size_t>(l)] + kDirectionItemGap <= item.x)
            {
                lane = l;
                break;
            }
        if (lane < 0)
        {
            lane = 0;
            for (int l = 1; l < lanes; ++l)
                if (laneEnd[static_cast<std::size_t>(l)] < laneEnd[static_cast<std::size_t>(lane)])
                    lane = l;
            item.x = laneEnd[static_cast<std::size_t>(lane)] + kDirectionItemGap;
        }
        if (item.x + item.width > ctx.rightEdge)
            continue;
        item.lane = lane;
        laneEnd[static_cast<std::size_t>(lane)] = item.x + item.width;
        placed.push_back(item);
    }
    out = std::move(placed);
}

void TrackEngine::collectTempos(std::size_t barIndex, BarMeasure& out) const
{
    if (!trackRole.top)
        return;
    const auto first = std::lower_bound(score.tempos.begin(), score.tempos.end(), static_cast<int>(barIndex),
                                        [](const TempoChange& t, int bar) { return t.barIndex < bar; });
    for (auto it = first; it != score.tempos.end() && it->barIndex == static_cast<int>(barIndex) &&
                          out.tempos.size() < kMaxTempoMarksPerBar;
         ++it)
    {
        if (!it->visible || !std::isfinite(it->bpmQuarter) || it->bpmQuarter < 0.5 || it->bpmQuarter > 999.5)
            continue;
        // The mark is written in the unit of the file (an unknown unit counts as a quarter note, like the tempo itself).
        TempoMark mark;
        mark.ratio = clampd(std::isfinite(it->positionRatio) ? it->positionRatio : 0.0, 0.0, 1.0);
        const double unit = tempoUnitInQuarters(it->referenceUnitRaw).value_or(1.0);
        mark.bpm = static_cast<int>(std::lround(std::clamp(it->bpmQuarter / unit, 0.0, 9999.0)));
        mark.note = unit == 0.5 ? smufl::kMetNote8thUp : unit >= 2.0 ? smufl::kMetNoteHalfUp : smufl::kMetNoteQuarterUp;
        mark.dotted = unit == 1.5 || unit == 3.0;
        out.tempos.push_back(mark);
        out.decorCandidates += mark.dotted ? 3 : 2;
    }
}

void TrackEngine::measureNotation(std::size_t barIndex, BarMeasure& out)
{
    const MasterBar& master = score.masterBars[barIndex];
    const Rational barDuration = master.duration();
    auto& onsets = out.onsets;
    const Staff* staff = track->staves.empty() ? nullptr : &track->staves.front();
    const Bar* nextBar = (staff != nullptr && barIndex + 1 < staff->bars.size()) ? &staff->bars[barIndex + 1] : nullptr;

    double overlayNeed = 0.0;
    std::size_t tabNotes = 0; // Both: the fret numbers of the bar are limited as the notes of the five-line staff are
    double circleBelow = 0.0; // how far the lowest circle or ellipse reaches below the bottom tab line, stroke included

    // ---- Notes, rests, the rhythm of voice 1, texts, and the spans to the next notes ----
    for (const Item& item : itemBuffer)
    {
        if (!item.assigned)
            continue;
        const Beat& beat = *item.beat;
        Onset& onset = onsets[item.onsetIndex];

        bool anyDrawn = false;
        bool destLooked = false; // the destination beat is looked for once per beat, and only when needed
        NextBeat dest;
        std::optional<StringIndex> destIndex;

        for (const Note& note : beat.notes)
        {
            if (note.string < 1 || note.string > strings)
                continue;
            const auto pos = std::lower_bound(onset.notes.begin(), onset.notes.end(), note.string,
                                              [](const NoteMark& m, int s) { return m.string < s; });
            if (pos != onset.notes.end() && pos->string == note.string)
                continue; // the same string at the same onset from another voice: draw once
            if (both && ++tabNotes > limits.stdNotes)
            {
                onsetsTruncated = true; // (keeps the primitives of a bar of both staves within worstBarPrimitives)
                continue;
            }
            anyDrawn = true;

            NoteMark mark;
            mark.string = note.string;
            mark.fret = std::clamp(note.fret, 0, kMaxFretDisplay);
            if (note.tie == TieState::Destination || note.tie == TieState::Both)
                mark.style |= FretStyle::kTieDestination;
            if (note.effects.ghost)
                mark.style |= FretStyle::kGhost;
            if (note.effects.deadNote)
                mark.style |= FretStyle::kDead;
            if (note.effects.harmonic == HarmonicType::Natural)
                mark.style |= FretStyle::kNaturalHarmonic;
            mark.slides = static_cast<std::uint8_t>(
                note.effects.slides & (SlideFlag::kOutDown | SlideFlag::kOutUp | SlideFlag::kInFromBelow |
                                       SlideFlag::kInFromAbove | SlideFlag::kPickScrape));
            if ((mark.slides & SlideFlag::kPickScrape) != 0)
                ++out.decorCandidates; // (the zigzag)
            if (note.effects.trillMidi > 0)
            {
                // The fret of the second note of the trill, written small after the number.
                const int trillFret = note.fret + (note.effects.trillMidi - note.midiPitch);
                if (trillFret >= 0 && trillFret <= kMaxFretDisplay)
                {
                    mark.trillFret = trillFret;
                    mark.trillWidth = static_cast<float>(textWidth("(" + std::to_string(trillFret) + ")", kTrillFontSize));
                    out.decorCandidates += 2; // (a knockout and the text)
                }
            }
            const int qt = bendQuarterTonesOf(note.effects);
            if (qt > 0)
            {
                mark.bendKind = static_cast<std::uint8_t>(note.effects.bendKind);
                mark.bendQt = static_cast<std::uint8_t>(qt);
            }
            mark.textWidth = static_cast<float>(fretTextWidth(fretText(mark.fret, mark.style)));
            // Half notes and longer get a circle (judged by this beat's own base note value; grace beats never
            // get here). It always takes its room; when the budget of the bar is gone it is left out.
            mark.circled = isFretCircled(beat.noteValue) && !isTieDestination(note.tie) && !note.effects.ghost; // "(5)" is never circled
            mark.voice = static_cast<std::uint16_t>(std::min(item.voice, 65535));
            mark.inkHalf = static_cast<float>(
                mark.circled ? circleHalfWidth(static_cast<double>(mark.textWidth)) + 0.5 * kCircleThickness
                             : 0.5 * static_cast<double>(mark.textWidth));
            onset.notes.insert(pos, mark);

            // Per note decorations: slide in / out marks and bends.
            if ((mark.slides & (SlideFlag::kInFromBelow | SlideFlag::kInFromAbove)) != 0)
                ++out.decorCandidates;
            if ((mark.slides & (SlideFlag::kOutDown | SlideFlag::kOutUp)) != 0)
                ++out.decorCandidates;
            if (mark.bendQt > 0)
            {
                const auto kind = static_cast<BendKind>(mark.bendKind);
                out.decorCandidates += (kind == BendKind::BendRelease || kind == BendKind::PreBendRelease) ? 6 : 4;
                overlayNeed = std::max(overlayNeed, bendReach(mark.bendQt) - (note.string - 1));
            }

            // Flags that extend over runs of onsets, and the harmonic label.
            if (note.effects.palmMute)
                onset.flags |= kFlagPalmMute;
            if (note.effects.letRing)
                onset.flags |= kFlagLetRing;
            if (note.effects.vibrato == Vibrato::Wide)
                onset.flags |= kFlagVibratoWide;
            else if (note.effects.vibrato == Vibrato::Slight)
                onset.flags |= kFlagVibratoSlight;
            if (onset.harmonic == 0 && harmonicLabel(note.effects.harmonic)[0] != '\0')
            {
                onset.harmonic = static_cast<std::uint8_t>(note.effects.harmonic);
                ++out.decorCandidates;
            }

            // Hammer-on / pull-off, slides and ties lead to the next note on the same string.
            const bool legato = note.effects.hammerOnOrigin;
            const SlideKind slideKind = slideKindOf(note.effects.slides);
            const bool tieOrigin = isTieOrigin(note.tie);
            if (!legato && slideKind == SlideKind::None && !tieOrigin)
                continue;
            if (!destLooked)
            {
                destLooked = true;
                std::span<const Beat> nextBeats;
                const bool hasNext = nextBar != nullptr && static_cast<std::size_t>(item.voice) < nextBar->voices.size();
                if (hasNext)
                    nextBeats = nextBar->voices[static_cast<std::size_t>(item.voice)].beats;
                dest = findNextBeat(*item.voiceBeats, item.beatIndex, nextBeats, hasNext);
                if (dest.found())
                    destIndex.emplace(*dest.beat);
            }
            if (!destIndex)
                continue;
            const int destNote = destIndex->noteOnString(note.string);
            if (destNote < 0)
                continue;

            NoteSpan span;
            span.originOnset = item.onsetIndex;
            span.string = note.string;
            span.originFret = mark.fret;
            span.voice = mark.voice;
            span.destFret = std::clamp(dest.beat->notes[static_cast<std::size_t>(destNote)].fret, 0, kMaxFretDisplay);
            span.destNextBar = dest.inNextBar;
            span.destStart = dest.beat->start;

            // At most one arc per note and destination, so that arcs and their labels never stack:
            //  - a hammer-on / pull-off wins over everything (its arc and its letter);
            //  - a legato slide next to it is drawn as a shift slide (the line only);
            //  - a legato slide wins over a tie (the tie arc would lie exactly under the slide's arc);
            //  - otherwise a tie gets its arc (and a shift slide its line).
            // Spans stop being collected when the candidates counted so far (the marks, bends and spans of the
            // beats up to here; the circles, texts, tempo and the rest are added after the beats) would pass the
            // budget of the bar: that bounds the number of spans of a bar. What is collected is still checked
            // against the whole budget when drawing (takeDecoration), and the estimate counts min(candidates, budget).
            const auto collect = [&](SpanKind kind, bool letter)
            {
                const std::size_t cost = spanCost(kind, letter);
                if (out.decorCandidates + cost > limits.decorations)
                {
                    decorationsDropped = true;
                    return false;
                }
                span.kind = kind;
                out.decorCandidates += cost;
                out.spans.push_back(span);
                return true;
            };
            // (a slide on the note of a hammer-on / pull-off: its label goes over the arc, above the letter)
            const bool letterOnArc = hammerLetterFor(span.originFret, span.destFret) != HammerLetter::None;
            const bool hammered = legato && collect(SpanKind::HammerPull, letterOnArc);
            if (slideKind == SlideKind::Legato && !legato)
                collect(SpanKind::LegatoSlide, true);
            else if (slideKind != SlideKind::None)
            {
                span.slideOnArc = hammered;
                if (collect(SpanKind::Slide, false) && hammered)
                {
                    // (the hammer-on / pull-off was pushed just before)
                    out.spans[out.spans.size() - 2].stackedLabel = letterOnArc;
                    out.spans[out.spans.size() - 2].labelledBySlide = !letterOnArc;
                }
                span.slideOnArc = false;
            }
            if (tieOrigin && !legato && slideKind != SlideKind::Legato && tieDestinationOf(note, dest, *destIndex) >= 0)
            {
                // A shift slide runs on the same string between the same numbers: the tie goes above the numbers.
                span.tieAbove = slideKind != SlideKind::None;
                collect(SpanKind::Tie, false);
                span.tieAbove = false;
            }
        }

        // Rhythm of the first voice (in Both the rhythm is drawn on the five-line staff only).
        if (!both && item.voice == 0 && onset.rhythm < 0)
        {
            RhythmBeat rhythm;
            rhythm.onset = item.onsetIndex;
            rhythm.noteValue = beat.noteValue;
            rhythm.duration = beat.duration;
            rhythm.dots = (beat.isRest && beat.notes.empty() && beat.effects.deadSlapped) ? 0 : std::clamp(beat.dots, 0, kMaxDots); // (a dead slap is an X: no rest, no dots)
            rhythm.tupletNumerator = beat.tupletNumerator;
            rhythm.tupletDenominator = beat.tupletDenominator;
            if (!beat.isRest && anyDrawn)
            {
                rhythm.rest = false;
                rhythm.stem = stemKindOf(beat.noteValue);
                rhythm.level = beamLevelOf(beat.noteValue);
            }
            onset.rhythm = static_cast<int>(out.rhythm.size());
            out.rhythm.push_back(rhythm);
        }
        if (!both && item.voice == 0 && beat.isRest && beat.notes.empty() && !beat.effects.deadSlapped && onset.restKind < 0)
            onset.restKind = restKindFor(beat, barDuration);

        // Free text above the beat.
        if (!beat.effects.text.empty() && onset.text < 0 && out.texts.size() < kMaxTextsPerBar)
        {
            std::string text = sanitizeLabel(beat.effects.text);
            if (!text.empty())
            {
                onset.text = static_cast<int>(out.texts.size());
                out.texts.push_back({item.onsetIndex, std::move(text)});
                ++out.decorCandidates;
            }
        }
    }

    // ---- Legato slides that lead into a hammer-on / pull-off: one arc over both (Phase 4d-3) ----
    mergeLegatoArcs(out);

    // ---- Tempo marks ----
    collectTempos(barIndex, out);

    // ---- Grace notes ----
    for (const Item& item : graceBuffer)
    {
        if (out.graces.size() >= limits.graceMarks)
            break;
        const auto found = std::lower_bound(onsets.begin(), onsets.end(), item.beat->start,
                                            [](const Onset& o, const Rational& s) { return o.start < s; });
        if (found == onsets.end() || !(found->start == item.beat->start))
            continue; // no beat to attach to (cut off)
        const auto onsetIndex = static_cast<std::size_t>(found - onsets.begin());
        Onset& onset = onsets[onsetIndex];
        if (onset.graceColumns >= 4)
            continue;
        const int column = onset.graceColumns;
        std::uint32_t seen = 0;
        bool any = false;
        for (const Note& note : item.beat->notes)
        {
            if (note.string < 1 || note.string > strings || (seen & (1u << note.string)) != 0)
                continue;
            if (out.graces.size() >= limits.graceMarks)
                break;
            seen |= 1u << note.string;
            GraceMark mark;
            mark.onset = onsetIndex;
            mark.column = column;
            mark.string = note.string;
            mark.fret = std::clamp(note.fret, 0, kMaxFretDisplay);
            mark.textWidth = static_cast<float>(textWidth(fretText(mark.fret, 0), kGraceFontSize));
            out.graces.push_back(mark);
            any = true;
        }
        if (any)
            ++onset.graceColumns;
    }
    if (!out.graces.empty())
    {
        std::stable_sort(out.graces.begin(), out.graces.end(),
                         [](const GraceMark& a, const GraceMark& b) { return a.onset < b.onset; });
        for (std::size_t i = 0; i < out.graces.size();)
        {
            const std::size_t onsetIndex = out.graces[i].onset;
            Onset& onset = onsets[onsetIndex];
            onset.graceFirst = i;
            double width = 0.0;
            int column = -1;
            double columnWidth = 0.0;
            std::size_t j = i;
            for (; j < out.graces.size() && out.graces[j].onset == onsetIndex; ++j)
            {
                if (out.graces[j].column != column)
                {
                    width += columnWidth > 0.0 ? columnWidth + kGraceColumnPad : 0.0;
                    column = out.graces[j].column;
                    columnWidth = 0.0;
                }
                columnWidth = std::max(columnWidth, static_cast<double>(out.graces[j].textWidth) + 2.0 * kKnockoutPadX);
            }
            width += columnWidth + kGraceColumnPad;
            onset.graceCount = j - i;
            onset.graceWidth = width + kGraceGap;
            i = j;
        }
        out.graceMarkCount = out.graces.size();
    }

    // ---- Beams and tuplets of voice 1 ----
    if (!both)
    {
        std::vector<BeamBeat> beamBeats;
        std::vector<TupletBeat> tupletBeats;
        beamBeats.reserve(out.rhythm.size());
        tupletBeats.reserve(out.rhythm.size());
        for (const RhythmBeat& r : out.rhythm)
        {
            beamBeats.push_back({onsets[r.onset].start, !r.rest && r.stem == StemKind::Full && r.level >= 1});
            tupletBeats.push_back({r.noteValue, r.duration, r.tupletNumerator, r.tupletDenominator});
        }
        out.tuplets = groupTuplets(tupletBeats);
        // A tuplet is never cut by a segment of the beam grid: all its beats count as starting where the
        // first one does.
        for (const TupletGroup& group : out.tuplets)
            for (std::size_t k = group.first + 1; k < group.first + group.count; ++k)
                beamBeats[k].start = beamBeats[group.first].start;
        out.beams = groupBeams(beamBeats, BeamBoundaries::forMasterBar(master));
        for (const BeamGroup& group : out.beams)
            for (std::size_t k = group.first; k < group.first + group.count; ++k)
                out.rhythm[k].beamed = true;
    }

    // ---- Circles: the circled numbers of one beat (one voice) share one shape; a chord gets an ellipse ----
    {
        std::vector<CircleInput> inputs;
        for (Onset& onset : onsets)
        {
            const bool any = std::any_of(onset.notes.begin(), onset.notes.end(), [](const NoteMark& m) { return m.circled; });
            if (!any)
                continue;
            inputs.clear();
            for (const NoteMark& m : onset.notes)
            {
                CircleInput input;
                input.voice = m.voice;
                input.string = m.string;
                input.circled = m.circled;
                input.textHalfWidth = 0.5 * static_cast<double>(m.textWidth);
                input.textHalfHeight = circleHalfHeight() - kCircleHeightPad; // the digits
                input.singleHalfWidth = circleHalfWidth(static_cast<double>(m.textWidth));
                input.singleHalfHeight = circleHalfHeight();
                inputs.push_back(input);
            }
            const CircleGroups groups = groupCircles(inputs, {kCircleGroupCornerPad, kCircleGroupExtra});
            onset.circles = groups.shapes;
            for (std::size_t n = 0; n < onset.notes.size(); ++n)
            {
                onset.notes[n].shape = groups.shapeOfNote[n];
                onset.notes[n].enclosedBy = groups.enclosingShapeOfNote[n];
                if (onset.notes[n].shape >= 0)
                    onset.notes[n].inkHalf = static_cast<float>(
                        onset.circles[static_cast<std::size_t>(onset.notes[n].shape)].halfWidth + 0.5 * kCircleThickness);
            }
            out.decorCandidates += onset.circles.size(); // one decoration per shape
            for (const CircleShape& shape : onset.circles)
            {
                const double halfStroke = 0.5 * kCircleThickness;
                circleBelow = std::max(circleBelow, (shape.centreString - 1.0) + shape.halfHeight + halfStroke - staffHeight);
                // Above the top line (the band above the staff is at least kOverlayBase high; room is kept for more).
                overlayNeed = std::max(overlayNeed, shape.halfHeight + halfStroke - (shape.centreString - 1.0));
            }
        }
    }

    // ---- Widths of what is drawn at each onset ----
    bool anyStem = false;
    double maxStem = 0.0;
    double restOverflow = 0.0; // how far a tall rest (128th) reaches beyond the staff, above and below
    for (Onset& onset : onsets)
    {
        double left = kMinElementWidth * 0.5;
        double right = kMinElementWidth * 0.5;
        double numberHalf = 0.0;
        for (const NoteMark& note : onset.notes)
        {
            const double half = static_cast<double>(note.inkHalf) + kKnockoutPadX;
            numberHalf = std::max(numberHalf, half);
            const auto room = sideRoom(note);
            left = std::max(left, half + room.first);
            right = std::max(right, half + room.second);
            if (note.trillFret >= 0) // "(7)" right after the number
                right = std::max(right, half + kTrillLabelGap + static_cast<double>(note.trillWidth) + kKnockoutPadX);
        }
        onset.numberHalf = numberHalf;
        if (onset.sym.deadSlap) // the X of a dead slap
        {
            left = std::max(left, kDeadSlapHalfWidth);
            right = std::max(right, kDeadSlapHalfWidth);
        }
        if (onset.sym.anyStroke() && !onset.notes.empty())
            left = std::max(left, numberHalf + kTabStrokeGap + kTabStrokeWidth); // the arrow of a brush stroke / an arpeggio
        if (onset.notes.empty() && onset.restKind >= 0)
        {
            const smufl::GlyphBox& restBox = smufl::kRestBoxes[static_cast<std::size_t>(onset.restKind)];
            const double half = 0.5 * static_cast<double>(restBox.width());
            left = std::max(left, half);
            right = std::max(right, half);
            // The rest is centred on the staff: on a short staff a tall rest reaches beyond it.
            restOverflow = std::max(restOverflow, 0.5 * (static_cast<double>(restBox.height()) - staffHeight) + 0.2);
        }
        if (onset.rhythm >= 0)
        {
            const RhythmBeat& r = out.rhythm[static_cast<std::size_t>(onset.rhythm)];
            if (r.dots > 0)
            {
                // Dots sit right of the stem (or of the rest glyph).
                const double base = (onset.notes.empty() ? right : 0.45) + 0.2;
                right = std::max(right, base + 0.55 * r.dots + 0.15);
            }
            if (!r.rest && r.stem == StemKind::Full && r.level >= 1 && !r.beamed)
                right = std::max(right, 0.9); // flags
            if (!r.rest && r.stem != StemKind::None)
            {
                anyStem = true;
                maxStem = std::max(maxStem, stemLengthOf(r));
            }
        }
        onset.halfLeft = left;
        onset.halfRight = right;
    }

    // ---- What the bar asks of its system ----
    // The stems start below a circle or ellipse that reaches below the bottom line (a tied "(5)" on the lowest
    // string, a chord to the lowest string): the gap grows so that a shape never touches a stem.
    out.stemGap = std::max(kStemGap, circleBelow);
    out.rhythmDepth = std::max({kBelowBase, restOverflow, circleBelow});
    out.stemExtent = 0.0;
    if (anyStem)
        out.stemExtent = maxStem + kStemDotPad;
    if (!out.tuplets.empty())
        out.stemExtent = std::max(out.stemExtent, std::max(maxStem, 1.0) + kTupletRowDepth);

    if (both)
        out.tabOverlay = overlayNeed; // measureStandard stacks the rows of both staves (fillBandNeeds)
    else
        fillBandNeeds(out, std::max(overlayNeed, restOverflow));
}

void TrackEngine::fillBandNeeds(BarMeasure& out, double overlayNeed) const
{
    const auto& onsets = out.onsets;
    BandHeights& needs = out.needs;
    needs.fill(0.0);
    // Only the top track has the rows of the sections, the tempo and the endings above it.
    if (trackRole.top && (!out.sectionLetter.empty() || !out.sectionText.empty()))
    {
        needs[static_cast<std::size_t>(AboveBand::Section)] = kRowSection;
        out.decorCandidates += 3;
    }
    if (trackRole.top && !out.tempos.empty())
        needs[static_cast<std::size_t>(AboveBand::Tempo)] = kRowTempo;
    if (!out.directionTargets.empty() || !out.directionTexts.empty())
    {
        needs[static_cast<std::size_t>(AboveBand::Direction)] =
            kRowDirection + static_cast<double>(out.directionLanes - 1) * kDirectionLaneHeight;
        out.decorCandidates += 2 * out.directionTargets.size() + out.directionTexts.size();
    }
    if (out.feelMark)
    {
        const FeelMarkShape mark = tripletFeelMark(*out.feelMark, kFeelNoteSpace, kFeelFontSize, fm);
        needs[static_cast<std::size_t>(AboveBand::TripletFeel)] = mark.ascent + mark.descent + 2.0 * kFeelRowGap;
        out.decorCandidates += mark.primitiveCount();
    }
    if (trackRole.top && out.endingMask != 0)
    {
        needs[static_cast<std::size_t>(AboveBand::Ending)] = kRowEnding;
        out.decorCandidates += 2;
    }
    if (!out.texts.empty())
        needs[static_cast<std::size_t>(AboveBand::FreeText)] = kRowText;
    std::uint32_t allFlags = 0;
    bool anyHarmonic = false;
    for (const Onset& onset : onsets)
    {
        allFlags |= onset.flags;
        anyHarmonic = anyHarmonic || onset.harmonic != 0;
    }
    if ((allFlags & kFlagLetRing) != 0)
        needs[static_cast<std::size_t>(AboveBand::LetRing)] = kRowRun;
    if ((allFlags & kFlagPalmMute) != 0)
        needs[static_cast<std::size_t>(AboveBand::PalmMute)] = kRowRun;
    if (anyHarmonic)
        needs[static_cast<std::size_t>(AboveBand::Harmonic)] = kRowHarmonic;
    if ((allFlags & (kFlagVibratoSlight | kFlagVibratoWide)) != 0)
        needs[static_cast<std::size_t>(AboveBand::Vibrato)] = kRowVibrato;
    {
        // The marks: every symbol has a staff it is written on in Both (the tab staff: pick stroke, slap, pop; both: tap);
        // a single staff shows all of them, and the articulations of the tab staff alone are in its marks row.
        // The fermatas share the marks row of the topmost visible staff (the five-line staff, else the tab staff). A fermata
        // on the beat of an onset that draws marks in that row stands above them (FermataMark::stacked).
        bool stdMarks = false;
        bool tabMarks = false;
        bool stacked = false;
        for (const Onset& onset : onsets)
        {
            const OnsetSymbols& sym = onset.sym;
            const bool taps = sym.tap || sym.leftTap;
            const bool others = sym.pickStroke != 0 || sym.slap || sym.pop;
            // Phase 4d-2: the ornaments, wah, rasgueado and golpe are written on the five-line staff when there is one; the fades
            // on the tab staff when there is one.
            const bool staffMarks = sym.anyStaffMark();
            const bool fades = sym.fade != 0;
            bool inTopRow = false; // the onset draws marks in the row of the fermatas
            if (standard)
            {
                inTopRow = taps || others || staffMarks || fades;
                stdMarks = stdMarks || inTopRow;
            }
            else if (both)
            {
                inTopRow = taps || staffMarks;
                stdMarks = stdMarks || inTopRow;
                tabMarks = tabMarks || taps || others || fades;
            }
            else
            {
                inTopRow = taps || others || sym.articulations != 0 || staffMarks || fades;
                tabMarks = tabMarks || inTopRow;
            }
            if (inTopRow)
                for (FermataMark& fermata : out.fermatas)
                    if (std::abs(fermata.ppq - onset.offsetPpq) < 1e-6)
                    {
                        fermata.stacked = true;
                        stacked = true;
                    }
        }
        // The runs: a trill is written on every staff that is shown, "w/bar" on the five-line staff and the line of the whammy bar
        // on the tab staff, "P.S." on the tab staff when there is one.
        const bool stdShown = hasStandard;
        const bool tabShown = !standard;
        double whammyRow = 0.0;
        if (!out.trillRuns.empty())
        {
            stdMarks = stdMarks || stdShown;
            tabMarks = tabMarks || tabShown;
        }
        if (!out.whammyRuns.empty())
        {
            stdMarks = stdMarks || stdShown;
            tabMarks = tabMarks || tabShown;
            if (tabShown)
                for (const WhammyRun& run : out.whammyRuns)
                {
                    // The line itself, and the label of every corner that has one (its baseline above the point, the digits on it).
                    double top = (run.curve.maxDrawn - run.curve.minDrawn) * kWhammyScale + kWhammyTopAir;
                    for (const WhammyPoint& p : run.curve.points)
                        if (!whammyLabel(p.value).empty())
                            top = std::max(top, (p.drawn - run.curve.minDrawn) * kWhammyScale + kWhammyLabelRise +
                                                    static_cast<double>(fm.digitHeight) * kWhammyLabelFontSize + kWhammyTopAir);
                    whammyRow = std::max(whammyRow, kWhammyBottomGap + top);
                }
        }
        if (!out.scrapeRuns.empty())
        {
            stdMarks = stdMarks || !tabShown;
            tabMarks = tabMarks || tabShown;
        }
        const bool anyFermata = !out.fermatas.empty();
        const double marksRow = stacked ? kRowMarks + kMarkStackRise : kRowMarks;
        if (stdMarks || (anyFermata && hasStandard))
            needs[static_cast<std::size_t>(AboveBand::StdMarks)] = marksRow;
        if (tabMarks || (anyFermata && !hasStandard))
            needs[static_cast<std::size_t>(AboveBand::TabMarks)] = std::max(marksRow, whammyRow);
    }
    // A drum staff: the dynamics of its first voice stand above the ink of the staff, between the marks and the bar numbers.
    for (const Onset& onset : onsets)
        if (onset.sym.dynamicAbove != 0)
        {
            needs[static_cast<std::size_t>(AboveBand::Dynamics)] = kRowDynamicsAbove;
            break;
        }
    // (The room for the bar numbers is the top track's: under it a track has what its own ink needs above the staff.)
    needs[static_cast<std::size_t>(AboveBand::Overlay)] = std::max(trackRole.top ? kOverlayBase : 0.0, overlayNeed);

    // Both notations: the rows of the tab staff go between the staves, and its own room above it is separate from the Overlay row.
    out.needsLower.fill(0.0);
    if (both)
    {
        for (std::size_t b = 0; b < kAboveBandCount; ++b)
            if (b != static_cast<std::size_t>(AboveBand::Overlay) && isBetweenStaves(static_cast<AboveBand>(b)))
            {
                out.needsLower[b] = needs[b];
                needs[b] = 0.0;
            }
        out.needsLower[static_cast<std::size_t>(AboveBand::Overlay)] = std::max(0.0, out.tabOverlay);
    }
}

void TrackEngine::measureStandard(std::size_t barIndex, BarMeasure& out, std::size_t ordinal)
{
    // Both: the tab staff was measured first; its texts, tempo marks and run flags are in `out` already. So they are when the
    // staff is not the top staff of a grand staff: `ordinal` is the number of the staff (0 for the top one).
    const bool afterTab = both || ordinal > 0;
    const MasterBar& master = score.masterBars[barIndex];
    auto& onsets = out.onsets;
    const Staff* staff = ordinal < track->staves.size() ? &track->staves[ordinal] : nullptr;
    const auto barAt = [&](std::size_t index) -> const Bar*
    { return staff != nullptr && index < staff->bars.size() ? &staff->bars[index] : nullptr; };

    // The octave lines of the top five-line staff (Phase 7a): the first one of the beats of an onset counts.
    if (ordinal == 0)
    {
        out.onsetOttava.clear();
        out.ottavaAbove = false;
        out.ottavaBelow = false;
        for (const Item& item : itemBuffer)
        {
            if (!item.assigned || item.staff != 0 || item.beat->effects.ottava == Ottava::None)
                continue;
            if (out.onsetOttava.empty())
                out.onsetOttava.assign(onsets.size(), Ottava::None);
            Ottava& slot = out.onsetOttava[item.onsetIndex];
            if (slot == Ottava::None)
                slot = item.beat->effects.ottava;
            (ottavaDrawShift(slot) < 0 ? out.ottavaAbove : out.ottavaBelow) = true;
        }
        // (Each run that starts here: a label and its dashes.)
        Ottava before = Ottava::None;
        for (const Ottava kind : out.onsetOttava)
        {
            if (kind != Ottava::None && kind != before)
                out.decorCandidates += 2;
            before = kind;
        }
    }

    // What does not depend on the notation: the flags of the runs (palm mute, let ring, vibrato) and the text of the beats.
    for (const Item& item : itemBuffer)
    {
        if (!item.assigned || afterTab || item.staff != 0)
            continue;
        const Beat& beat = *item.beat;
        Onset& onset = onsets[item.onsetIndex];
        for (const Note& note : beat.notes)
        {
            if (note.effects.palmMute)
                onset.flags |= kFlagPalmMute;
            if (note.effects.letRing)
                onset.flags |= kFlagLetRing;
            if (note.effects.vibrato == Vibrato::Wide)
                onset.flags |= kFlagVibratoWide;
            else if (note.effects.vibrato == Vibrato::Slight)
                onset.flags |= kFlagVibratoSlight;
        }
        if (!beat.effects.text.empty() && onset.text < 0 && out.texts.size() < kMaxTextsPerBar)
        {
            std::string text = sanitizeLabel(beat.effects.text);
            if (!text.empty())
            {
                onset.text = static_cast<int>(out.texts.size());
                out.texts.push_back({item.onsetIndex, std::move(text)});
                ++out.decorCandidates;
            }
        }
    }
    if (!afterTab)
        collectTempos(barIndex, out);

    // The notation of the bar.
    std::vector<Rational> starts;
    std::vector<double> ppq;
    starts.reserve(onsets.size());
    ppq.reserve(onsets.size());
    for (const Onset& onset : onsets)
    {
        starts.push_back(onset.start);
        ppq.push_back(onset.offsetPpq);
    }
    StdMeasureInput input;
    input.track = track;
    input.bar = barAt(barIndex);
    input.nextBar = barAt(barIndex + 1);
    input.master = &master;
    input.previousMaster = barIndex > 0 ? &score.masterBars[barIndex - 1] : nullptr;
    input.previousBar = barIndex > 0 ? barAt(barIndex - 1) : nullptr;
    input.barDuration = master.duration();
    input.onsetStarts = starts;
    input.onsetPpq = ppq;
    input.decorationsSoFar = out.decorCandidates;
    input.brushOnStaff = !both; // (next to the tab staff only the tab staff shows the arrow of a brush stroke)
    input.percussion = percussion;
    input.octaveLines = ordinal == 0; // (the staves of a grand staff under the top one draw no octave lines: see emitOttavaLines)
    input.decorationBudget = limits.decorations;
    input.beatBudget = limits.stdBeats;
    input.noteBudget = limits.stdNotes;
    input.curveBudget = limits.stdCurves;
    if (ordinal > 0)
    {
        // The staves of a bar share the limits of one bar: this one gets what the staves above it left.
        std::size_t beatsUsed = out.notation ? out.notation->beats.size() : 0;
        std::size_t notesUsed = 0;
        std::size_t curvesUsed = out.notation ? out.notation->curves.size() : 0;
        const auto countNotes = [&](const StdBar& done)
        {
            for (const StdBeat& beat : done.beats)
                notesUsed += beat.notes.size();
        };
        if (out.notation)
            countNotes(*out.notation);
        for (std::size_t k = 0; k + 1 < ordinal && k < out.extraStaves.size(); ++k)
        {
            beatsUsed += out.extraStaves[k].beats.size();
            curvesUsed += out.extraStaves[k].curves.size();
            countNotes(out.extraStaves[k]);
        }
        input.beatBudget = limits.stdBeats - std::min(beatsUsed, limits.stdBeats);
        input.noteBudget = limits.stdNotes - std::min(notesUsed, limits.stdNotes);
        input.curveBudget = limits.stdCurves - std::min(curvesUsed, limits.stdCurves);
    }
    StdBar& notation = ordinal == 0 ? out.notation.emplace(measureStdBar(input))
                                    : (out.extraStaves[ordinal - 1] = measureStdBar(input));
    onsetsTruncated = onsetsTruncated || notation.truncated;
    decorationsDropped = decorationsDropped || notation.decorationsDropped;
    out.decorCandidates += notation.spanDecorations;

    for (std::size_t o = 0; o < onsets.size() && o < notation.onsets.size(); ++o)
    {
        // Both: the two staves share the columns, so an onset is as wide as the wider of what the two draw.
        onsets[o].halfLeft = std::max(afterTab ? onsets[o].halfLeft : kMinElementWidth * 0.5, notation.onsets[o].leftInk);
        onsets[o].halfRight = std::max(afterTab ? onsets[o].halfRight : kMinElementWidth * 0.5, notation.onsets[o].rightInk);
        onsets[o].graceWidth = std::max(afterTab ? onsets[o].graceWidth : 0.0, notation.onsets[o].graceWidth);
    }
    // (A grand staff: a change on any staff makes room on all of them, and the header is as wide as the widest.)
    const double changeWidth = notation.clefChangeWidth + notation.keyChangeWidth;
    const double headerWidth = stdHeaderWidth(notation.clef, notation.keyCount, notation.percussion);
    out.changeWidth = ordinal == 0 ? changeWidth : std::max(out.changeWidth, changeWidth);
    out.headerWidth = ordinal == 0 ? headerWidth : std::max(out.headerWidth, headerWidth);
    const bool lastStaff = ordinal + 1 >= drawnStaves;
    if (ordinal > 0)
    {
        // A staff under the top one: its ink above it is part of the gap between the staves (BarMeasure::extraStaves); what is
        // below the lowest staff is what the system needs under its staves.
        if (lastStaff)
            out.rhythmDepth = std::max(kBelowBase, notation.inkBelow);
        return;
    }
    // (An octave line takes room right above or below the ink of the notes.)
    const double inkBelow = notation.inkBelow + (out.ottavaBelow ? kOttavaRoom : 0.0);
    if (both || multiStaff)
    {
        out.stdBelow = inkBelow; // (rhythmDepth stays what is below the tab staff, or below the lowest staff)
    }
    else
    {
        out.rhythmDepth = std::max(kBelowBase, inkBelow);
        out.stemExtent = 0.0;
    }
    fillBandNeeds(out, octaveAboveNeed(notation.inkAbove, out.ottavaAbove));
}

void TrackEngine::assignRuns()
{
    OnsetFlagGrid grid;
    grid.barStart.reserve(bars.size() + 1);
    for (const BarMeasure& bar : bars)
    {
        grid.barStart.push_back(grid.flags.size());
        for (const Onset& onset : bar.onsets)
            grid.flags.push_back(onset.flags);
    }
    grid.barStart.push_back(grid.flags.size());

    for (int kind = 0; kind < kRunKindCount; ++kind)
    {
        if (cancelled())
            return;
        const auto runs = findFlagRuns(grid, 1u << kind);
        for (const FlagRun& run : runs)
            for (std::size_t b = run.first.bar; b <= run.last.bar && b < bars.size(); ++b)
                bars[b].runs.push_back({kind, pieceOfRunInBar(run, b, bars[b].onsets.size() - 1), run.first == run.last});
    }
}

void TrackEngine::finishMeasure(std::size_t barIndex)
{
    BarMeasure& bar = bars[barIndex];
    auto& onsets = bar.onsets;
    const std::size_t count = onsets.size();
    bar.natFlex = 0.0;
    bar.minFlex = 0.0;
    for (std::size_t i = 0; i < count; ++i)
    {
        Onset& onset = onsets[i];
        double minSpace = 0.0;
        double duration = 0.0; // in quarter notes
        if (i + 1 < count)
        {
            minSpace = onset.halfRight + onsets[i + 1].halfLeft + kOnsetPad + onsets[i + 1].graceWidth;
            duration = onsets[i + 1].offsetPpq - onset.offsetPpq;
            // Two dynamics in a row (ppp pp p) must not run into each other. A dynamic alone takes no room: it hangs under
            // its staff in a row of its own.
            minSpace = std::max(minSpace, dynamicPairDistance(onset.sym.dynamic, onsets[i + 1].sym.dynamic));
            minSpace = std::max(minSpace, dynamicPairDistance(onset.sym.dynamicAbove, onsets[i + 1].sym.dynamicAbove)); // (a drum staff)
            // The same for the dynamics of each staff under the top one (a grand staff).
            for (const StaffDynamics& own : bar.extraDynamics)
            {
                if (i + 1 >= own.values.size())
                    continue;
                minSpace = std::max(minSpace, dynamicPairDistance(own.values[i], own.values[i + 1]));
            }
        }
        else
        {
            minSpace = onset.halfRight + kEndPad;
            duration = bar.lengthPpq - onset.offsetPpq;
        }
        duration = clampd(duration, 1.0 / 32.0, 16.0);
        const double relative = std::max(kMinRelativeSpace, 1.0 + kSpacePerOctave * approxLog2(duration));
        onset.minSpace = minSpace;
        onset.natSpace = std::max(minSpace, kQuarterSpace * relative);
        bar.natFlex += onset.natSpace;
        bar.minFlex += onset.minSpace;
    }
    if (bar.natFlex < kMinBarFlex && count > 0)
    {
        onsets.back().natSpace += kMinBarFlex - bar.natFlex;
        bar.natFlex = kMinBarFlex;
    }

    // A tie is a side tie at the height of its string. If another number lies on that string between its two ends
    // (a note of another voice, or a grace note), the side tie would run through it: such a tie is drawn as an arc
    // above the numbers instead (as H/P). Decided over the whole span, so both pieces of a cut tie look alike.
    {
        std::optional<StringOccupancy> own;
        std::optional<StringOccupancy> next;
        for (NoteSpan& span : bar.spans)
        {
            if (span.kind != SpanKind::Tie || span.tieAbove)
                continue;
            const std::size_t destBar = barIndex + (span.destNextBar ? 1 : 0);
            if (destBar >= bars.size() || span.originOnset >= onsets.size())
                continue;
            const auto& target = bars[destBar].onsets;
            const auto it = std::lower_bound(target.begin(), target.end(), span.destStart,
                                             [](const Onset& o, const Rational& s) { return o.start < s; });
            if (it == target.end() || !(it->start == span.destStart))
                continue;
            const auto destOnset = static_cast<std::size_t>(it - target.begin());
            if (!own)
                own.emplace(bar, strings);
            std::size_t busy = 0;
            if (!span.destNextBar)
            {
                busy = own->notesIn(span.string, span.originOnset + 1, destOnset) +
                       own->gracesIn(span.string, span.originOnset + 1, destOnset + 1);
            }
            else
            {
                busy = own->notesIn(span.string, span.originOnset + 1, onsets.size()) +
                       own->gracesIn(span.string, span.originOnset + 1, onsets.size());
                if (!next)
                    next.emplace(bars[destBar], strings);
                busy += next->notesIn(span.string, 0, destOnset) + next->gracesIn(span.string, 0, destOnset + 1);
            }
            span.tieAbove = busy > 0;
        }
    }

    // Side ties: the ties of one beat (one voice) form a chord of ties. Its upper half bulges up, its lower half
    // down (with an odd number the middle one up); the outer ones bulge more. A single tie bulges up.
    {
        std::vector<std::size_t> ties;
        for (std::size_t i = 0; i < bar.spans.size(); ++i)
            if (bar.spans[i].kind == SpanKind::Tie && !bar.spans[i].tieAbove)
                ties.push_back(i);
        std::sort(ties.begin(), ties.end(),
                  [&](std::size_t a, std::size_t b)
                  {
                      const NoteSpan& x = bar.spans[a];
                      const NoteSpan& y = bar.spans[b];
                      if (x.originOnset != y.originOnset)
                          return x.originOnset < y.originOnset;
                      if (x.voice != y.voice)
                          return x.voice < y.voice;
                      if (x.string != y.string)
                          return x.string < y.string;
                      return a < b; // a total order, whatever the input
                  });
        for (std::size_t begin = 0; begin < ties.size();)
        {
            std::size_t end = begin + 1;
            while (end < ties.size() && bar.spans[ties[end]].originOnset == bar.spans[ties[begin]].originOnset &&
                   bar.spans[ties[end]].voice == bar.spans[ties[begin]].voice)
                ++end;
            const std::size_t n = end - begin;
            for (std::size_t k = 0; k < n; ++k)
            {
                NoteSpan& tie = bar.spans[ties[begin + k]];
                tie.tieDown = k >= (n + 1) / 2;
                const double middle = 0.5 * static_cast<double>(n - 1);
                tie.tieRank = n > 1 ? std::abs(static_cast<double>(k) - middle) / middle : 0.0;
            }
            begin = end;
        }
    }
    // The arcs of the spans of this bar: lifted clear of circles and ellipses at their ends, and the room they need.
    double spanNeed = 0.0;
    for (NoteSpan& span : bar.spans)
    {
        const bool labelOnly = span.kind == SpanKind::Slide && span.slideOnArc; // its label stands over the arc of the same note
        if (!aboveArc(span) && !labelOnly)
            continue; // a side tie, a slide: nothing above the numbers
        double lift = span.originOnset < onsets.size() ? markLiftAt(onsets[span.originOnset], span.string) : 0.0;
        const std::size_t destBar = barIndex + (span.destNextBar ? 1 : 0);
        if (destBar < bars.size())
        {
            const auto& target = bars[destBar].onsets;
            const auto it = std::lower_bound(target.begin(), target.end(), span.destStart,
                                             [](const Onset& o, const Rational& s) { return o.start < s; });
            if (it != target.end() && it->start == span.destStart)
                lift = std::max(lift, markLiftAt(*it, span.string));
        }
        if (span.mergedTail && span.mergedFromOnset < onsets.size())
            lift = std::max(lift, markLiftAt(onsets[span.mergedFromOnset], span.string)); // (the arc starts at the legato slide)
        span.lift = lift;
        if (!labelOnly)
            spanNeed = std::max(spanNeed, arcReachOf(spanHasLabel(span) || span.labelledBySlide, lift, span.stackedLabel ? 1 : 0) - (span.string - 1));
    }

    // Decorations that continue from the bar before (an arc that crosses the bar line).
    std::size_t incoming = 0;
    double incomingNeed = 0.0;
    if (barIndex > 0)
    {
        for (const NoteSpan& span : bars[barIndex - 1].spans)
            if (span.destNextBar)
            {
                incoming += incomingSpanCost(span.kind);
                if (aboveArc(span))
                    incomingNeed = std::max(incomingNeed, arcReachOf(false, span.lift) - (span.string - 1));
            }
        if (bar.notation && bars[barIndex - 1].notation)
        {
            for (const StdSpan& span : bars[barIndex - 1].notation->spans)
                if (span.destNextBar)
                    incoming += stdIncomingSpanCost(span.kind);
            stdAddIncomingInk(*bar.notation, *bars[barIndex - 1].notation);
            const double octaveAbove = bar.ottavaAbove ? kOttavaRoom : 0.0;
            const double octaveBelow = bar.ottavaBelow ? kOttavaRoom : 0.0;
            bar.needs[static_cast<std::size_t>(AboveBand::Overlay)] = std::max(
                bar.needs[static_cast<std::size_t>(AboveBand::Overlay)], octaveAboveNeed(bar.notation->inkAbove, bar.ottavaAbove));
            if (multiStaff) // (the ink of the five-line staff reaches down towards the staff under it)
                bar.stdBelow = std::max(bar.stdBelow, bar.notation->inkBelow + octaveBelow);
            else
                bar.rhythmDepth = std::max(bar.rhythmDepth, bar.notation->inkBelow + octaveBelow);
            // The staves of a grand staff under the top one: the same for each (the room goes to the gap above it, or, for the
            // lowest staff, to what is below the system).
            for (std::size_t k = 0; k < bar.extraStaves.size() && k < bars[barIndex - 1].extraStaves.size(); ++k)
            {
                for (const StdSpan& span : bars[barIndex - 1].extraStaves[k].spans)
                    if (span.destNextBar)
                        incoming += stdIncomingSpanCost(span.kind);
                stdAddIncomingInk(bar.extraStaves[k], bars[barIndex - 1].extraStaves[k]);
                if (k + 1 == bar.extraStaves.size())
                    bar.rhythmDepth = std::max(bar.rhythmDepth, bar.extraStaves[k].inkBelow);
            }
        }
    }
    // (The arcs of the tab staff reach above the tab staff: in Both that is the room between the staves.)
    auto& upperOverlayRow = bar.needs[static_cast<std::size_t>(AboveBand::Overlay)];
    auto& arcRow = both ? bar.needsLower[static_cast<std::size_t>(AboveBand::Overlay)] : upperOverlayRow;
    arcRow = std::max({arcRow, incomingNeed, spanNeed});

    // Upper bound of the primitives (see kMaxLayoutBarPrimitives).
    std::size_t estimate = kMaxBarFixedPrimitives;
    if (bar.notation)
    {
        estimate += kMaxStdChangePrimitives + bar.notation->primitiveEstimate;
    }
    // A grand staff: the notation of the staves under the top one, and the signs of their clef and key changes.
    for (const StdBar& extra : bar.extraStaves)
        estimate += kMaxStdChangePrimitives + extra.primitiveEstimate;
    // The bar lines and the time signature of each staff after the first.
    estimate += (slots.size() - 1) * kMaxBarFixedPrimitives;
    if (!standard)
    {
        // (In Both the tab staff has no rhythm: bar.rhythm is empty and the rests are not drawn.)
        for (const Onset& onset : onsets)
            estimate += 1 + 2 * onset.notes.size();
        estimate += kMaxRhythmPrimitivesPerOnset * bar.rhythm.size();
        estimate += 2 * bar.graces.size();
    }
    const std::size_t decorations = bar.decorCandidates + 3 * bar.runs.size() + incoming;
    estimate += std::min(decorations, limits.decorations);
    bar.primEstimate = estimate;
    bar.decorCandidates = decorations;

    // Decorations that take room.
    bar.leftWidth = bar.repeatStart ? kThick + kSeparation + kThin + kDotGap + kRepeatDotWidth + kRepeatTrailPad : 0.0;
    switch (bar.right)
    {
    case RightStyle::Normal:
        bar.rightWidth = 0.0;
        break;
    case RightStyle::Double:
        bar.rightWidth = kDoubleBarWidth;
        break;
    case RightStyle::RepeatEnd:
        bar.rightWidth = kThick + kSeparation + kThin + kDotGap + kRepeatDotWidth + kRepeatTrailPad;
        break;
    case RightStyle::Final:
        bar.rightWidth = kThick + kSeparation + kThin + kFinalBarPad;
        break;
    }

    bar.timeSigWidth = 0.0;
    if (bar.showTimeSig)
    {
        bar.timeSigWidth = timeSigWidthOf(bar.timeNum, bar.timeDen, timeSigRowHeight());
    }

    // A tie, slur or slide that comes over the bar line needs room before the first onset to arrive in, where the system break
    // cuts it: at the start of a system (BarMeasure::startLead; in the middle of a system it is drawn across the bar line).
    bar.startLead = bar.notation && incoming > 0 ? std::max(0.0, kIncomingLeadHalf - onsets.front().halfLeft) : 0.0;

    bar.fixedWidth = bar.leftWidth + bar.timeSigWidth + kLeadPad + onsets.front().graceWidth + onsets.front().halfLeft +
                     bar.rightWidth;

    applyBarNumberSpace(barIndex);
}

void TrackEngine::applyBarNumberSpace(std::size_t barIndex)
{
    BarMeasure& bar = bars[barIndex];
    const auto& onsets = bar.onsets;
    if (bar.notation && trackRole.top) // (the bar number is the top track's)
    {
        // The number of the bar stands at a fixed height; the ink that would reach into it is moved right. Before the
        // justification the onsets are at least as far left as here (every space is at least its minimum). A clef or key
        // change at the start moves the number and the onsets right by the same changeWidth, so it is left out of both.
        // (At the start of a system the onsets also move right by startLead, so the pad may over-allow by that: more room only,
        // never an overlap.)
        bar.numberPad = 0.0;
        std::vector<double> xs;
        xs.reserve(onsets.size());
        double x = bar.leftWidth + bar.timeSigWidth + kLeadPad + onsets.front().graceWidth + onsets.front().halfLeft;
        for (const Onset& onset : onsets)
        {
            xs.push_back(x);
            x += onset.minSpace;
        }
        const double pad = stdBarNumberPad(*bar.notation, xs, 0.25, barNumberWidth(bar.masterBarIndex),
                                           kBarNumberRise, kBarNumberGap);
        bar.numberPad = pad;
        bar.fixedWidth += pad;
        bar.needs[static_cast<std::size_t>(AboveBand::Overlay)] =
            std::max(bar.needs[static_cast<std::size_t>(AboveBand::Overlay)], kBarNumberRise + kBarNumberHeight);
    }
    if (trackRole.top && bar.right == RightStyle::RepeatEnd && showsRepeatCount(bar))
    {
        bar.needs[static_cast<std::size_t>(AboveBand::Overlay)] =
            std::max(bar.needs[static_cast<std::size_t>(AboveBand::Overlay)],
                     repeatCountRise(bar) + static_cast<double>(fm.digitHeight) * kRepeatCountFontSize + 0.1);
    }
}

double TrackEngine::repeatCountRise(const BarMeasure& bar) const
{
    // (All the onsets count, wherever they end up after the justification: the same in the measure and in the emission.)
    double rise = kBarNumberRise;
    if (bar.notation)
        for (const StdOnsetExtent& extent : bar.notation->onsets)
            if (extent.topInk > 0.0)
                rise = std::max(rise, extent.topInk + kRepeatCountAir);
    return rise;
}

LayoutStatus TrackEngine::prepare(const TrackView& view, const TrackRole& roleToUse, const TrackBudget& budgetToUse)
{
    trackRole = roleToUse;
    limits = budgetToUse;
    if (score.masterBars.empty() || score.tracks.empty())
        return LayoutStatus::EmptyScore;
    if (view.trackIndex < 0 || static_cast<std::size_t>(view.trackIndex) >= score.tracks.size())
        return LayoutStatus::InvalidTrack;

    track = &score.tracks[static_cast<std::size_t>(view.trackIndex)];
    // The staves to draw (nothing for a drum kit and a track without staves).
    slots = staffSlotsForTrack(score, view);
    if (slots.empty())
    {
        return LayoutStatus::UnsupportedTrack;
    }
    // The strings count only where there is a tab staff to draw them on: a track that cannot show tablature (a piano, or a grand
    // staff) has none, whatever tuning it holds.
    strings = canShowTab(*track) ? std::min(track->stringCount(), kMaxLayoutStrings) : 0;
    drawnStaves = static_cast<std::size_t>(slots.back().staffIndex) + 1;
    bool hasTab = false;
    hasStandard = false;
    for (const StaffSlot& slot : slots)
    {
        hasTab = hasTab || slot.kind == StaffKind::Tab;
        hasStandard = hasStandard || slot.kind != StaffKind::Tab; // (a percussion staff is a five-line staff too)
    }
    percussion = slots.front().kind == StaffKind::Percussion;
    standard = !hasTab;
    both = hasStandard && hasTab;
    multiStaff = slots.size() > 1;
    dynamicMarks = findShownDynamics(*track);
    extraDynamicMarks.clear();
    for (std::size_t s = 1; s < drawnStaves; ++s)
        extraDynamicMarks.push_back(findShownDynamics(*track, s));
    staffHeight = standard ? kStdStaffHeight : static_cast<double>(strings - 1);

    // Clef and tuning names (prefix of a system). The standard staff has neither names nor a fixed clef region: the
    // header of a system is the clef and the key signature of its first bar (BarMeasure::headerWidth).
    namesWidth = 0.0;
    tuningNames.clear();
    if (!standard)
    {
        clefBox = strings <= 4 ? &smufl::kTab4StringClefBox : &smufl::kTab6StringClefBox;
        clefCodepoint = strings <= 4 ? smufl::kTab4StringClef : smufl::kTab6StringClef;
        const double clefTarget = std::max(staffHeight, 2.0);
        clefScale = clefTarget / static_cast<double>(clefBox->height());
        clefRegion = kClefPad + static_cast<double>(clefBox->advance) * clefScale + kClefPad;

        for (int s = 0; s < strings; ++s)
        {
            tuningNames.emplace_back(noteName(track->tuningMidi[static_cast<std::size_t>(s)]));
            namesWidth = std::max(namesWidth, fm.textAdvance(tuningNames.back()) * kTuningFontSize * kBoldWidthFactor);
        }
        namesWidth += kNamesPad;
    }
    return LayoutStatus::Ok;
}

bool TrackEngine::measureAll(bool& truncated, std::size_t barLimit)
{
    // ---- Phase 1: measure every bar ----
    barCount = score.masterBars.size();
    if (barCount > barLimit)
    {
        barCount = barLimit;
        truncated = true;
    }
    bars.clear();
    bars.resize(barCount);
    for (std::size_t b = 0; b < barCount; ++b)
    {
        if (b % kPollInterval == 0 && cancelled())
            return false;

        BarMeasure& bar = bars[b];
        measureBar(b, bar);
        if (b == 0 && track->capo > 0)
        {
            // The capo label at the start of the first system needs a row of its own (below the tempo marks, see AboveBand::Capo).
            bar.needs[static_cast<std::size_t>(AboveBand::Capo)] = kRowCapo;
            ++bar.decorCandidates; // (the label takes one of bar 0's decoration slots, see takeDecoration in emitSymbolRows)
        }

        const MasterBar& master = score.masterBars[b];
        bar.showTimeSig = b == 0 || master.timeSig.numerator != score.masterBars[b - 1].timeSig.numerator ||
                          master.timeSig.denominator != score.masterBars[b - 1].timeSig.denominator;
        if (master.repeatEndCount > 0)
            bar.right = RightStyle::RepeatEnd;
        else if (b + 1 == score.masterBars.size())
            bar.right = RightStyle::Final;
        else if (master.doubleBar)
            bar.right = RightStyle::Double;
        else if (b + 1 < score.masterBars.size() &&
                 (score.masterBars[b + 1].timeSig.numerator != master.timeSig.numerator ||
                  score.masterBars[b + 1].timeSig.denominator != master.timeSig.denominator ||
                  score.masterBars[b + 1].section.has_value()))
            bar.right = RightStyle::Double;
        else
            bar.right = RightStyle::Normal;
    }

    // Runs of palm mute, let ring and vibrato continue across bar lines: they need every bar measured.
    assignRuns();
    for (std::size_t b = 0; b < barCount; ++b)
    {
        if (b % kPollInterval == 0 && cancelled())
            return false;
        finishMeasure(b);
    }
    return true;
}

bool TrackEngine::planSystems(std::vector<SystemPlan>& plans, double firstStart, double rightEdge, bool& truncated)
{
    // ---- Phase 2: break into systems ----
    return planBarSystems(
        plans, barCount, horizontal, unit, firstStart, rightEdge, systemPrimitiveOverhead(slots.size()), truncated,
        [this](std::size_t index, bool firstInSystem) { return barWidth(index, firstInSystem); },
        [this](std::size_t index) { return bars[index].primEstimate; },
        [this](std::size_t index) { return laterStartX(index); }, [this] { return cancelled(); });
}

std::optional<LayoutResult> TrackEngine::run()
{
    LayoutResult result;
    result.trackIndex = settings.trackIndex;
    result.zoom = settings.zoom;
    result.mode = settings.mode;
    result.pageWidth = settings.availableWidth;
    result.totalWidth = settings.availableWidth;

    const LayoutStatus status = prepare({settings.trackIndex, settings.notation}, TrackRole{}, budgetFor(1));
    if (status != LayoutStatus::Ok)
    {
        result.status = status;
        return result;
    }
    result.stringCount = strings;
    result.shownTracks = {settings.trackIndex};

    bool truncated = false;
    if (!measureAll(truncated))
        return std::nullopt;

    // ---- Phase 2: break into systems ----
    const double pageU = settings.availableWidth / unit;
    const double rightEdge = pageU - kPageMargin;
    const double firstStart = firstStartX();
    std::vector<SystemPlan> plans;
    if (!planSystems(plans, firstStart, rightEdge, truncated))
        return std::nullopt;

    // ---- Phase 3: place ----
    result.systems.reserve(plans.size());
    double y = kTopMargin;
    result.headerWidth = px(firstStart);
    if (horizontal)
    {
        if (!emitSystem(result, 0, plans[0].count, true, true, y, firstStart, rightEdge, plans[0].estimate))
            return std::nullopt;
        y += lastSystemHeight + kSystemGap;
        if (!splitRow(result, truncated))
            return std::nullopt;
        plans.clear(); // nothing left to place
    }
    for (std::size_t s = 0; s < plans.size(); ++s)
    {
        if (cancelled())
            return std::nullopt;
        if (primitiveCount + plans[s].estimate > kMaxLayoutPrimitives)
        {
            truncated = true;
            break;
        }
        // The page is cut where it gets taller than kMaxLayoutPageHeight (the coordinates are floats: past that the
        // sub-pixel precision is gone). The system that starts below the limit is not drawn.
        if (s > 0 && y * unit > kMaxLayoutPageHeight)
        {
            truncated = true;
            break;
        }
        const bool isFirst = s == 0;
        const bool isLast = s + 1 == plans.size() && !truncated;
        if (!emitSystem(result, plans[s].first, plans[s].count, isFirst, isLast, y,
                        isFirst ? firstStart : laterStartX(plans[s].first), rightEdge, plans[s].estimate))
            return std::nullopt;
        y += lastSystemHeight + kSystemGap;
    }

    result.truncated = truncated || onsetsTruncated;
    result.decorationsDropped = decorationsDropped;
    result.totalHeight = px(y - kSystemGap + kBottomMargin);
    return result;
}

// The vertical placement of the staves (see the declaration). The layout of the staves of a block:
//
// Both: [rows above] / five-line staff / [stdBelow, kBothStaffGap, rows between, room above the tab staff] / tab staff /
// [below]. The tab drawing uses ctx.staffTop and so on; the five-line staff is ctx.stdTop. ctx.staves holds all of them.
// A grand staff: [rows above] / staff / [stdBelow, the dynamics row, kGrandStaffGap, the ink of the next staff above it] /
// staff / ... / [below].
void TrackEngine::placeTrackStaves(SysCtx& ctx, double heightAbove, double heightBetween)
{
    ctx.staves.clear();
    for (std::size_t s = 0; s < slots.size(); ++s)
    {
        const StaffSlot& slot = slots[s];
        StaffRow row;
        row.kind = slot.kind;
        row.trackIndex = slot.trackIndex;
        row.staffIndex = slot.staffIndex;
        row.isFiveLine = slot.kind != StaffKind::Tab;
        row.height = row.isFiveLine ? kStdStaffHeight : staffHeight;
        if (s == 0)
            row.top = ctx.yTop + heightAbove;
        else if (ctx.staves.back().isFiveLine && !row.isFiveLine)
            row.top = ctx.staves.back().bottom + std::max(kBothStaffGap, std::max(ctx.stdBelow, 0.0) + kBothInkGap + heightBetween);
        else if (ctx.staves.back().isFiveLine && row.isFiveLine && s - 1 < ctx.extraAbove.size())
        {
            // The next staff of a grand staff: clear of the ink of the staff above (for the first, with the dynamics row
            // that hangs between them) and of its own ink above.
            // (The ink of the staff above, and its dynamics against the ink of the lower staff in the same columns.)
            const double inkOfUpper = s == 1 ? std::max(ctx.stdBelow, 0.0) : ctx.extraBelow[s - 2];
            const double dynBottom = kDynamicAir + static_cast<double>(smufl::kDynamicTop - smufl::kDynamicBottom) * kStdSpace; // (below the depth: the lowest ink of the glyphs)
            const double dynReach = s == 1 ? (ctx.dynamicsRow > 0.0 ? ctx.dynamicsDepth + dynBottom : 0.0)
                                           : (ctx.extraDynamicsRow[s - 2] > 0.0 ? ctx.extraDynamicsDepth[s - 2] + dynBottom : 0.0);
            row.top = ctx.staves.back().bottom +
                      std::max({kGrandStaffGap, inkOfUpper - kGrandInkOverlap + ctx.extraAbove[s - 1],
                                dynReach - kGrandInkOverlap + ctx.clash[s - 1]});
        }
        else
            row.top = ctx.staves.back().bottom + kBothStaffGap; // (no other arrangement is laid out yet)
        row.bottom = row.top + row.height;
        row.centre = row.top + row.height * 0.5;
        ctx.staves.push_back(row);
    }
    const StaffRow& topRow = ctx.staves.front();
    const StaffRow& bottomRow = ctx.staves.back();
    // (One staff: its height as it is; the difference of two sums could differ from it in the last bit.)
    ctx.staffSpan = multiStaff ? bottomRow.bottom - topRow.top : staffHeight;
    // The aliases: the tab staff (else the only staff), and the topmost five-line staff.
    const StaffRow* tab = &topRow;
    const StaffRow* five = nullptr;
    for (const StaffRow& row : ctx.staves)
    {
        if (row.kind == StaffKind::Tab)
            tab = &row;
        else if (five == nullptr)
            five = &row;
    }
    ctx.stdTop = five != nullptr ? five->top : topRow.top;
    ctx.stdBottom = five != nullptr ? five->bottom : topRow.top + kStdStaffHeight;
    ctx.staffTop = tab->top;
    ctx.staffBottom = tab->bottom;
    ctx.staffCentre = tab->centre;
    ctx.upperAnchor = topRow.top;
    ctx.lowerTop = ctx.staffTop - heightBetween;
    ctx.systemHeight = heightAbove + ctx.staffSpan + ctx.below;
    lastSystemHeight = ctx.systemHeight;
    ctx.sys->staffTop = px(topRow.top);
    ctx.sys->staffBottom = px(bottomRow.bottom);
}

bool TrackEngine::layoutBlock(LayoutResult& result, SysCtx& ctx, bool isLast, double yTop, double staffLeft, double startX,
                              double rightEdge)
{
    // ---- Rows above the staff and the rhythm band below: only what the bars of this system use ----
    SystemLayout& sys = *ctx.sys;
    const std::size_t first = ctx.first;
    const std::size_t count = ctx.count;
    ctx.yTop = yTop;
    ctx.startX = startX;
    ctx.rightEdge = rightEdge;
    ctx.staffLeft = staffLeft;
    BandHeights needs{};
    BandHeights needsLower{}; // Both: the rows between the staves
    ctx.below = kBelowBase;
    ctx.stdBelow = 0.0;
    ctx.extraAbove.assign(drawnStaves - 1, 0.0);
    ctx.extraBelow.assign(drawnStaves - 1, 0.0);
    ctx.clash.assign(drawnStaves - 1, 0.0);
    double& below = ctx.below;
    double& stdBelow = ctx.stdBelow;
    std::vector<double>& extraAbove = ctx.extraAbove;
    std::vector<double>& extraBelow = ctx.extraBelow;
    std::vector<double>& clash = ctx.clash;
    double stemGap = kStemGap; // one gap for the whole system: the stems of all its bars start at the same height
    for (std::size_t i = first; i < first + count; ++i)
        stemGap = std::max(stemGap, bars[i].stemGap);
    ctx.stemGap = stemGap;
    for (std::size_t i = first; i < first + count; ++i)
    {
        mergeBandHeights(needs, bars[i].needs);
        mergeBandHeights(needsLower, bars[i].needsLower);
        below = std::max(below, bars[i].rhythmDepth);
        stdBelow = std::max(stdBelow, bars[i].stdBelow);
        for (std::size_t k = 0; k < extraAbove.size() && k < bars[i].extraStaves.size(); ++k)
        {
            extraAbove[k] = std::max(extraAbove[k], bars[i].extraStaves[k].inkAbove);
            extraBelow[k] = std::max(extraBelow[k], bars[i].extraStaves[k].inkBelow);
            const BarMeasure& bar = bars[i];
            const StdBar& lower = bar.extraStaves[k];
            const std::size_t n = std::min(bar.onsets.size(), lower.onsets.size());
            std::vector<char> covered(n, 0);
            const auto cover = [&](const std::vector<HairpinRun>& hairpins)
            {
                for (const HairpinRun& h : hairpins)
                    for (std::size_t o = h.first; o < (h.end == HairpinRun::kBarEnd ? n : std::min(h.end, n)); ++o)
                        covered[o] = 1;
            };
            if (k == 0)
            {
                for (std::size_t o = 0; o < n; ++o)
                    covered[o] = bar.onsets[o].sym.dynamic != 0 ? 1 : 0;
                cover(bar.hairpins);
            }
            else if (k - 1 < bar.extraDynamics.size())
            {
                const StaffDynamics& above = bar.extraDynamics[k - 1];
                for (std::size_t o = 0; o < n && o < above.values.size(); ++o)
                    covered[o] = above.values[o] != 0 ? 1 : 0;
                cover(above.hairpins);
            }
            for (std::size_t o = 0; o < n; ++o)
                if (covered[o] != 0)
                    clash[k] = std::max(clash[k], lower.onsets[o].topInk);
        }
        if (bars[i].stemExtent > 0.0)
            below = std::max(below, stemGap + bars[i].stemExtent);
    }
    // The dynamics row hangs under the lowest ink of the staff it belongs to (the five-line staff when there is one, else the only
    // staff): the stems of the tab, the ink of the five-line staff. It adds to that ink, which is also what the staves keep apart in Both.
    for (std::size_t i = first; i < first + count; ++i)
        if (bars[i].hasDynamics)
            ctx.dynamicsRow = kRowDynamics;
    if (multiStaff && !both)
    {
        // A grand staff: the dynamics of each staff hang under that staff (the top staff's in the gap to the next one, the lowest
        // staff's below the system). A row only takes room where the system has a dynamic or a hairpin under that staff.
        // (The ink of each staff stays what it is: placeTrackStaves weighs the rows against the ink of the staff under them.)
        ctx.dynamicsDepth = std::max(stdBelow - kGrandInkOverlap, kGrandDynamicsDepth);
        ctx.extraDynamicsRow.assign(extraAbove.size(), 0.0);
        ctx.extraDynamicsDepth.assign(extraAbove.size(), 0.0);
        ctx.extraDynamicsRight.assign(extraAbove.size(), -1.0e9);
        for (std::size_t s = 0; s < extraAbove.size(); ++s)
        {
            bool any = false;
            for (std::size_t i = first; i < first + count; ++i)
                any = any || (s < bars[i].extraDynamics.size() && bars[i].extraDynamics[s].any);
            if (!any)
                continue;
            ctx.extraDynamicsRow[s] = kRowDynamics;
            ctx.extraDynamicsDepth[s] = std::max(extraBelow[s] - kGrandInkOverlap, kGrandDynamicsDepth);
            if (s + 1 == extraAbove.size())
                below = std::max(below, ctx.extraDynamicsDepth[s] + kRowDynamics); // (the lowest staff: the system gets taller)
        }
    }
    else
    {
        ctx.dynamicsDepth = multiStaff ? std::max(stdBelow, 0.0) : below;
        if (multiStaff)
            stdBelow = std::max(stdBelow, 0.0) + ctx.dynamicsRow;
        else
            below += ctx.dynamicsRow;
    }
    ctx.bands = stackBands(needs);
    ctx.bandsLower = stackBands(needsLower);
    ctx.overlayHeight = ctx.bands.height[static_cast<std::size_t>(AboveBand::Overlay)];

    ctx.staffSpan = staffHeight;
    placeTrackStaves(ctx, ctx.bands.total, ctx.bandsLower.total);
    // (A horizontal row is as wide as its content: its width is set below, once the bars are placed.)
    sys.bounds = {0.0f, px(yTop), static_cast<float>(settings.availableWidth), px(ctx.systemHeight)};

    // ---- Justification ----
    double sumFixed = 0.0;
    double sumNat = 0.0;
    double sumMin = 0.0;
    for (std::size_t i = first; i < first + count; ++i)
    {
        sumFixed += bars[i].fixedWidth + (i == first ? bars[i].startLead : bars[i].changeWidth);
        sumNat += bars[i].natFlex;
        sumMin += bars[i].minFlex;
    }
    const double avail = std::max(1.0, rightEdge - startX);
    const double natural = sumFixed + sumNat;
    bool shrink = false;
    double stretch = 1.0; // factor on the natural spaces
    double shrinkT = 1.0; // 0 = minimum spaces, 1 = natural spaces
    if (horizontal)
    {
        // The row has no right edge to justify to: every bar keeps its natural width.
    }
    else if (natural > avail)
    {
        shrink = true; // only a single bar that is wider than the page gets here
        const double room = sumNat - sumMin;
        shrinkT = room > 1.0e-9 ? clampd((avail - sumFixed - sumMin) / room, 0.0, 1.0) : 1.0;
    }
    else if (!(isLast && natural < kLastSystemFill * avail))
    {
        stretch = 1.0 + (avail - natural) / sumNat;
    }

    // Spaces after each onset.
    const auto spaceOf = [&](const Onset& onset)
    {
        if (shrink)
            return onset.minSpace + shrinkT * (onset.natSpace - onset.minSpace);
        return onset.natSpace * stretch;
    };

    // ---- Where everything is: bars and onsets ----
    ctx.geoms.assign(count, BarGeom{});
    ctx.decorUsed.assign(count, 0);
    {
        double x = startX;
        for (std::size_t k = 0; k < count; ++k)
        {
            const BarMeasure& bar = bars[first + k];
            BarGeom& g = ctx.geoms[k];
            g.x0 = x;
            double flex = 0.0;
            for (const Onset& onset : bar.onsets)
                flex += spaceOf(onset);
            // standard notation: the clef and key changes before the bar, or at a system start the room for an arriving tie
            const double changes = k == 0 ? bar.startLead : bar.changeWidth;
            g.x1 = x + bar.fixedWidth + changes + flex;

            double ox = x + bar.leftWidth + changes + bar.timeSigWidth + kLeadPad + bar.numberPad +
                        bar.onsets.front().graceWidth + bar.onsets.front().halfLeft;
            g.onsetX.reserve(bar.onsets.size());
            for (const Onset& onset : bar.onsets)
            {
                g.onsetX.push_back(ox);
                ox += spaceOf(onset);
            }
            x = g.x1;
        }
        // The staff stops at the last bar line (a short last system is not stretched, and a single bar
        // that is wider than the page overflows it).
        ctx.systemEnd = x;
        // The palm mute runs on the row of the harmonic labels (the tab staff; a row stacks bar by bar below).
        const bool sharedPalmMute = !standard && sharePalmMuteRow(ctx);
        if (horizontal)
        {
            // The text rows end where the row ends; the row is as wide as its bars plus the margin.
            ctx.rightEdge = x;
            sys.bounds.w = px(x + kPageMargin);

            // The rows above the staff are stacked bar by bar. The staff is as low as the highest of those stacks, the
            // same for every bar (and so for every segment of the row).
            double heightBetween = 0.0;
            if (!planLanes(ctx, ctx.bands.total, heightBetween, result.laneWalkSteps))
                return false;
            ctx.bandsLower.total = heightBetween;
            placeTrackStaves(ctx, ctx.bands.total, heightBetween);
            sys.bounds.h = px(ctx.systemHeight);
        }
        else if (standard)
        {
            // The marks row and the two run rows are placed bar by bar (inside the room the stack gave them). The room they really
            // need is the highest of their items: the rows above them (and the system) are only as high as that, not as the
            // highest bar.
            BandHeights squeezed{};
            if (!planRunLanes(ctx, squeezed))
                return false;
            if (squeezed != ctx.bands.height)
            {
                ctx.bands = stackBands(squeezed);
                placeTrackStaves(ctx, ctx.bands.total, ctx.bandsLower.total);
                sys.bounds.h = px(ctx.systemHeight);
            }
        }
        else if (sharedPalmMute)
        {
            // The palm mute runs moved into the harmonic row: stack the rows again.
            needs = {};
            needsLower = {};
            for (std::size_t i = first; i < first + count; ++i)
            {
                mergeBandHeights(needs, bars[i].needs);
                mergeBandHeights(needsLower, bars[i].needsLower);
            }
            ctx.bands = stackBands(needs);
            ctx.bandsLower = stackBands(needsLower);
            placeTrackStaves(ctx, ctx.bands.total, ctx.bandsLower.total);
            sys.bounds.h = px(ctx.systemHeight);
        }
    }
    return true;
}

double TrackEngine::pinnedHeaderRight(const SysCtx& ctx) const
{
    double clefs = 0.0; // the widest clef of the staves
    for (const StaffRow& row : ctx.staves)
    {
        const StdBar* headerBar = row.isFiveLine ? &stdBarOfStaff(bars[ctx.first], row.staffIndex) : nullptr;
        const double own = headerBar != nullptr ? stdHeaderWidth(headerBar->clef, 0, headerBar->percussion) : clefRegion;
        clefs = &row == &ctx.staves.front() ? own : std::max(clefs, own);
    }
    double right = ctx.staffLeft + clefs;
    const auto capo = capoLabel(ctx);
    if (capo)
        right = std::max(right, capo->x + capo->width + kClefPad); // (the strip covers the label of the score completely)
    return right;
}

bool TrackEngine::emitBlock(LayoutResult& result, SysCtx& ctx, bool isFirst)
{
    SystemLayout& sys = *ctx.sys;
    const std::size_t first = ctx.first;
    const std::size_t count = ctx.count;
    const double staffLeft = ctx.staffLeft;
    const double overlayHeight = ctx.overlayHeight;
    const double staffSpan = ctx.staffSpan;
    const double below = ctx.below;

    auto& prims = sys.primitives;
    prims.reserve(std::min<std::size_t>(count * 40 + 64, kMaxLayoutSystemPrimitives));
    // The staves from top to bottom; sys.staffTop / staffBottom are their union.
    for (const StaffRow& row : ctx.staves)
        sys.staves.push_back({row.kind, px(row.top), px(row.bottom), row.trackIndex, row.staffIndex});

    // ---- Staff lines, start line, clef, names ----
    const double lineThickness = std::max(static_cast<double>(smufl::kStaffLineThickness), 1.0 / std::max(unit, 1.0));
    // What the start of a system is made of (also what the pinned header of a row draws, with `keyCount` = 0): the staff lines up
    // to `right` (u), the line at the start, the clef of the five-line staff and the number of accidentals of its key signature
    // (`keyCount`), the TAB clef, the bracket of Both and the tuning names.
    // (Each five-line staff has the clef and the key of its own first bar: the staves of a grand staff may differ. `pinned`: no key.)
    const auto emitHeaderPrims = [&](SystemLayout& target, double right, bool pinned)
    {
        auto& out = target.primitives;
        for (const StaffRow& row : ctx.staves)
        {
            if (row.isFiveLine)
            {
                const StdBar& own = stdBarOfStaff(bars[first], row.staffIndex);
                emitStdStaff(StdTarget{&out, unit, row.top}, staffLeft, right, own.clef, pinned ? 0 : own.keyCount, own.percussion);
                continue;
            }
            for (int k = 0; k < strings; ++k)
            {
                const float ly = px(row.top + k);
                out.emplace_back(Line{px(staffLeft), ly, px(right), ly, px(lineThickness)});
            }
            out.emplace_back(Line{px(staffLeft + kThin * 0.5), px(row.top), px(staffLeft + kThin * 0.5), px(row.bottom),
                                  px(kThin)});

            Glyph clef;
            clef.codepoint = clefCodepoint;
            clef.size = px(4.0 * clefScale);
            clef.x = px(staffLeft + kClefPad - static_cast<double>(clefBox->swX) * clefScale);
            clef.y = px(row.centre + static_cast<double>(clefBox->centreY()) * clefScale);
            out.emplace_back(clef);
        }
        if (multiStaff && !both)
        {
            // The brace that joins the staves of a grand staff, left of the start lines.
            appendBrace(out, unit, staffLeft - kBraceGap, ctx.staves.front().top, ctx.staves.back().bottom, kBraceWidth,
                        kBraceThickness);
            // And one line at the left edge of the staves, from the top line of the top staff to the bottom line of the lowest.
            out.emplace_back(Line{px(staffLeft + kThin * 0.5), px(ctx.staves.front().top), px(staffLeft + kThin * 0.5),
                                  px(ctx.staves.back().bottom), px(kThin)});
        }
        else if (multiStaff)
        {
            // The bracket that joins the staves: a thick line left of the start lines, with a hook at each end that curves
            // towards the staff.
            const double bx = ctx.leftEdge - kBracketOffset; // (left of the tuning names of the first system)
            const double top = ctx.staves.front().top - 0.1;
            const double bottom = ctx.staves.back().bottom + 0.1;
            out.emplace_back(Line{px(bx), px(top), px(bx), px(bottom), px(kBracketThickness)});
            for (const double outward : {-1.0, 1.0}) // -1: the top hook (up), 1: the bottom hook (down)
            {
                const double base = outward < 0 ? top : bottom;
                const double tip = base + outward * kBracketHookRise;
                const double half = 0.5 * kBracketThickness;
                Path hook = makePath(0.0, true);
                moveTo(hook, bx - half, base);
                quadTo(hook, bx - half, tip, bx + kBracketHookReach, tip);
                quadTo(hook, bx + half + 0.1, tip - outward * 0.3, bx + half, base);
                closePath(hook);
                out.emplace_back(std::move(hook));
            }
            // And one line at the left edge of the staves, from the top line of the top staff to the bottom line of the lowest
            // (the staves' own start lines stop at their own lines).
            out.emplace_back(Line{px(staffLeft + kThin * 0.5), px(ctx.staves.front().top), px(staffLeft + kThin * 0.5),
                                  px(ctx.staves.back().bottom), px(kThin)});
        }

        if (isFirst && !standard)
        {
            const double fontSize = kTuningFontSize;
            const double halfDigit = fm.digitHeight * fontSize * 0.5;
            for (int k = 0; k < strings; ++k)
                addText(target, tuningNames[static_cast<std::size_t>(k)], staffLeft - 0.3, ctx.staffTop + k + halfDigit,
                        fontSize, TextRole::TuningName, TextAlign::Right);
        }
    };
    emitHeaderPrims(sys, ctx.systemEnd, false);

    // ---- Rows above the staff with the symbols (first: see emitSymbolRows) ----
    emitSymbolRows(ctx);

    // ---- Bars ----
    for (std::size_t k = 0; k < count; ++k)
    {
        if ((first + k) % kPollInterval == 0 && cancelled())
            return false;

        const BarMeasure& bar = bars[first + k];
        const BarGeom& g = ctx.geoms[k];

        BarLayout layout;
        layout.masterBarIndex = bar.masterBarIndex;
        layout.lengthPpq = bar.lengthPpq;
        // (Both: from the room above the five-line staff to the bottom of the tab staff: the cursor and the hit test cover both.)
        layout.rect = {px(g.x0), px(ctx.upperAnchor - overlayHeight), px(g.x1 - g.x0),
                       px(overlayHeight + staffSpan + below)};
        layout.endX = px(g.x1);
        layout.beats.reserve(bar.onsets.size());
        for (std::size_t o = 0; o < bar.onsets.size(); ++o)
            layout.beats.push_back({bar.onsets[o].offsetPpq, px(g.onsetX[o])});
        if (trackRole.drawsBarLayouts)
            sys.bars.push_back(std::move(layout));

        emitBarContent(ctx, k);
        if (!standard)
        {
            if (!both)
                emitRhythm(ctx, k); // (Both: the rhythm is on the five-line staff only)
            emitNoteMarks(ctx, k);
            emitOnsetMarks(ctx, k);
        }
        emitDynamics(ctx, k);
        emitEffectLines(ctx, k);
    }
    if (hasStandard)
        emitStandardSystem(ctx);
    if (!standard)
        for (std::size_t k = 0; k < count; ++k)
            emitSpans(ctx, k);
    emitTechniqueRows(ctx);

    // ---- The pinned header of a row ----
    // A row scrolls under its header: one strip (the same at every scroll position, so its width never changes) with what the
    // start of the row is made of, less what belongs to the first bar: the clef of each staff (that of the first bar), the
    // bracket of Both and the tuning names, but no key signature and no time signature. A capo is written above the top staff,
    // where the score has it.
    if (horizontal && isFirst)
    {
        const double right = std::max(pinnedHeaderRight(ctx), ctx.pinnedRightMin);
        const auto capo = capoLabel(ctx);
        SystemLayout strip;
        strip.bounds = {0.0f, sys.bounds.y, px(right), sys.bounds.h};
        strip.staffTop = sys.staffTop;
        strip.staffBottom = sys.staffBottom;
        strip.staves = sys.staves;
        emitHeaderPrims(strip, right, true);
        if (capo)
            // Exactly where and as big as the label of the score, so that nothing moves when the header takes over.
            addText(strip, capo->text, capo->x, rowBottomY(ctx, AboveBand::Capo, 0) - kCapoBaselineGap, kCapoFontSize,
                    TextRole::Capo, TextAlign::Left);
        strip.primitiveEstimate = strip.primitives.size();
        enforceMinimumThickness(strip.primitives);
        result.pinnedHeaderWidth = px(right);
        result.pinnedHeader = std::move(strip);
    }

    return true;
}

bool TrackEngine::emitSystem(LayoutResult& result, std::size_t first, std::size_t count, bool isFirst, bool isLast,
                             double yTop, double startX, double rightEdge, std::size_t estimate)
{
    SystemLayout sys;
    sys.primitiveEstimate = estimate;
    SysCtx ctx;
    ctx.sys = &sys;
    ctx.first = first;
    ctx.count = count;
    if (!layoutBlock(result, ctx, isLast, yTop, isFirst ? kPageMargin + namesWidth : kPageMargin, startX, rightEdge))
        return false;
    if (!emitBlock(result, ctx, isFirst))
        return false;
    sys.tracks.push_back({settings.trackIndex, px(yTop), px(yTop + ctx.systemHeight)});

    enforceMinimumThickness(sys.primitives);

    primitiveCount += sys.primitives.size();
    result.systems.push_back(std::move(sys));
    return true;
}

bool TrackEngine::splitRow(LayoutResult& result, bool& truncated)
{
    // The row was laid out as ONE system, so every span, run, bracket and text saw the whole row and nothing is cut or
    // resumed at a segment edge. Here the row is only cut into pieces for the image cache: a primitive goes to every
    // segment that its ink box reaches (the renderer clips it to the image), so the segments join without a seam.
    SystemLayout row = std::move(result.systems.front());
    result.systems.clear();
    if (row.bars.empty())
    {
        result.systems.push_back(std::move(row));
        return true;
    }

    // The row is never wider than kMaxLayoutRowWidth, except for its first bar alone (the planner keeps to that; this
    // is the same rule once more on the placed bars, so that the invariant does not depend on the two agreeing).
    float rowWidth = row.bounds.w;
    bool rowCut = false; // the row ends before the bars that were laid out: what is drawn past the last bar must go
    {
        std::size_t limit = row.bars.size();
        while (limit > 1 && static_cast<double>(row.bars[limit - 1].endX) + static_cast<double>(px(kPageMargin)) > kMaxLayoutRowWidth)
            --limit;
        if (limit < row.bars.size())
        {
            row.bars.resize(limit);
            rowWidth = row.bars.back().endX + px(kPageMargin);
            truncated = true;
            rowCut = true;
        }
    }
    const std::size_t barTotal = row.bars.size();

    std::vector<float> barX;
    barX.reserve(barTotal);
    for (const BarLayout& bar : row.bars)
        barX.push_back(bar.rect.x);

    // The bars a primitive reaches: from the last bar that starts at or before the left end of its ink box to the
    // one at its right end (the clef and names belong to the first bar, what lies beyond the last bar to the last).
    // The box is grown by the rounding that the image of a segment may reach beyond its bounds: one device pixel, which is
    // 1 / scale logical pixels. The canvas never asks for less than a scale of 0.5 (2 px), but the renderer lowers the scale
    // of a big segment (image side of at most 16384 px, 6 million pixels: ScoreRenderer), and only a single bar wider than
    // the target can be big. So the margin is 2 px plus twice the logical size of a device pixel at the lowest scale the
    // renderer can pick for the widest segment of this row.
    float widest = static_cast<float>(kRowSegmentTargetWidth);
    for (const BarLayout& bar : row.bars)
        widest = std::max(widest, bar.rect.w);
    const double segmentHeight = static_cast<double>(row.bounds.h) + 2.0;
    const double lowestScaleInverse =
        std::max(static_cast<double>(widest) / 16382.0, std::sqrt(static_cast<double>(widest) * segmentHeight / 6.0e6));
    const float edgeMargin = static_cast<float>(2.0 + 2.0 * std::max(lowestScaleInverse, 0.0));
    const auto barOf = [&](float x) -> std::size_t
    {
        const auto it = std::upper_bound(barX.begin(), barX.end(), x);
        return it == barX.begin() ? 0 : static_cast<std::size_t>(it - barX.begin()) - 1;
    };
    const auto rangeOf = [&](const Primitive& primitive) -> std::pair<std::size_t, std::size_t>
    {
        const RectF box = primitiveInkBounds(primitive);
        return {barOf(box.x - edgeMargin), barOf(box.right() + edgeMargin)};
    };
    // What a cut row must not keep: the staff lines end at the last bar line that is kept, and a primitive that starts
    // beyond the row (it belonged to the bars that were cut off) is dropped. Both are no-ops for a row that was not cut.
    const auto trimToRow = [&](Primitive& primitive)
    {
        if (!rowCut)
            return;
        if (auto* line = std::get_if<Line>(&primitive))
            if (line->y1 == line->y2 && line->y1 >= row.staffTop - 0.5f && line->y1 <= row.staffBottom + 0.5f)
                line->x2 = std::min(line->x2, row.bars.back().endX);
    };
    const auto beyondRow = [&](const Primitive& primitive)
    { return rowCut && primitiveInkBounds(primitive).x - edgeMargin >= rowWidth; };

    // Pass 1: how many primitives start in each bar, and how many reach into it from the bars before.
    std::vector<std::size_t> startCount(barTotal, 0);
    std::vector<std::int64_t> crossDiff(barTotal + 1, 0);
    for (std::size_t i = 0; i < row.primitives.size(); ++i)
    {
        if (i % 4096 == 0 && cancelled())
            return false;
        trimToRow(row.primitives[i]);
        if (beyondRow(row.primitives[i]))
            continue;
        const auto [lo, hi] = rangeOf(row.primitives[i]);
        ++startCount[lo];
        if (hi > lo)
        {
            ++crossDiff[lo + 1];
            --crossDiff[hi + 1];
        }
    }
    std::vector<std::size_t> crossIn(barTotal, 0);
    {
        std::int64_t running = 0;
        for (std::size_t b = 0; b < barTotal; ++b)
        {
            running += crossDiff[b];
            crossIn[b] = static_cast<std::size_t>(running);
        }
    }

    // Plan the segments: whole bars, up to the target width and to the primitive limit of a system (the primitives
    // that reach into a segment from the bars before count against it); the limit of all primitives cuts the row.
    struct Segment
    {
        std::size_t first = 0;
        std::size_t last = 0;
        std::size_t count = 0;
    };
    std::vector<Segment> segments;
    const auto leftOf = [&](std::size_t bar) { return bar == 0 ? 0.0f : barX[bar]; };
    const auto rightOf = [&](std::size_t bar) { return bar + 1 == barTotal ? rowWidth : barX[bar + 1]; };
    std::size_t total = 0;
    std::size_t a = 0;
    while (a < barTotal)
    {
        std::size_t b = a;
        std::size_t count = crossIn[a] + startCount[a];
        // A segment never holds more than a system may, and all together never more than the global cap, whatever
        // reaches into the bar from the bars before it. The row ends before a bar that does not fit; the first bar
        // always does (a bar and the header are within kMaxLayoutSystemPrimitives, see kMaxLayoutBarPrimitives).
        if (a > 0 && (count > kMaxLayoutSystemPrimitives || total + count > kMaxLayoutPrimitives))
        {
            truncated = true;
            break;
        }
        while (b + 1 < barTotal)
        {
            const std::size_t next = count + startCount[b + 1];
            if (static_cast<double>(rightOf(b + 1) - leftOf(a)) > kRowSegmentTargetWidth ||
                next > kMaxLayoutSystemPrimitives || total + next > kMaxLayoutPrimitives)
                break;
            ++b;
            count = next;
        }
        segments.push_back({a, b, count});
        total += count;
        a = b + 1;
        if (segments.size() >= kMaxLayoutSystems && a < barTotal)
        {
            truncated = true;
            break;
        }
    }
    const std::size_t keptBars = a;
    if (keptBars < barTotal)
    {
        row.bars.resize(keptBars);
        rowWidth = row.bars.back().endX + px(kPageMargin);
        rowCut = true;
    }

    std::vector<std::size_t> segmentOf(keptBars, 0);
    for (std::size_t k = 0; k < segments.size(); ++k)
        for (std::size_t b = segments[k].first; b <= segments[k].last; ++b)
            segmentOf[b] = k;

    // Pass 2: the segments, with their bars and primitives (in drawing order).
    result.systems.resize(segments.size());
    for (std::size_t k = 0; k < segments.size(); ++k)
    {
        SystemLayout& sys = result.systems[k];
        const float left = leftOf(segments[k].first);
        const float right = segments[k].last + 1 == keptBars ? rowWidth : barX[segments[k].last + 1];
        sys.bounds = {left, row.bounds.y, right - left, row.bounds.h};
        sys.staffTop = row.staffTop;
        sys.staffBottom = row.staffBottom;
        sys.staves = row.staves;
        sys.tracks = row.tracks;
        sys.bars.assign(std::make_move_iterator(row.bars.begin() + static_cast<std::ptrdiff_t>(segments[k].first)),
                        std::make_move_iterator(row.bars.begin() + static_cast<std::ptrdiff_t>(segments[k].last) + 1));
        sys.primitives.reserve(segments[k].count);
    }
    for (std::size_t i = 0; i < row.primitives.size(); ++i)
    {
        if (i % 4096 == 0 && cancelled())
            return false;
        if (rowCut)
        {
            trimToRow(row.primitives[i]); // (again: not applied twice, it is idempotent)
            if (beyondRow(row.primitives[i]))
                continue;
        }
        auto [lo, hi] = rangeOf(row.primitives[i]);
        if (lo >= keptBars)
            continue; // reaches only bars that were cut off
        hi = std::min(hi, keptBars - 1);
        const std::size_t firstSegment = segmentOf[lo];
        const std::size_t lastSegment = segmentOf[hi];
        for (std::size_t k = firstSegment; k < lastSegment; ++k)
            result.systems[k].primitives.push_back(row.primitives[i]);
        result.systems[lastSegment].primitives.push_back(std::move(row.primitives[i]));
    }

    // The big buffer of the row goes now (its elements were moved out or copied; what is left is storage only), and so do
    // the counting arrays: nothing that is only needed for the cut stays alive past it.
    std::vector<Primitive>().swap(row.primitives);
    std::vector<std::size_t>().swap(startCount);
    std::vector<std::size_t>().swap(crossIn);
    std::vector<std::int64_t>().swap(crossDiff);

    std::size_t written = 0;
    for (SystemLayout& sys : result.systems)
    {
        sys.primitiveEstimate = sys.primitives.size(); // truthful, duplicates included
        written += sys.primitives.size();
    }
    primitiveCount = written;
    result.totalWidth = static_cast<double>(rowWidth);
    result.pageWidth = result.totalWidth;
    return true;
}

void TrackEngine::emitBarContent(SysCtx& ctx, std::size_t k)
{
    SystemLayout& sys = *ctx.sys;
    const BarMeasure& bar = bars[ctx.first + k];
    const BarGeom& g = ctx.geoms[k];
    // The tab staff (the staff* of the context; all the tab drawing below uses them).
    const double staffTop = ctx.staffTop;
    const double staffCentre = ctx.staffCentre;
    auto& prims = sys.primitives;
    const double x0 = g.x0;
    const double x1 = g.x1;
    const double fretSize = kFretFontSize;
    const double halfDigit = fm.digitHeight * fretSize * 0.5;
    const bool fiveLine = hasStandard; // the bar has a five-line staff

    // The staves the bar lines, the repeat signs and the time signature are drawn on: all of them, top to bottom.
    const std::vector<StaffRow>& boxes = ctx.staves;
    // The bar lines of a grand staff are one line through all of its staves (Both: one per staff, as Guitar Pro draws them).
    const bool connect = kGrandStaffConnectBarLines && multiStaff && !both;
    const auto barLine = [&](const StaffRow& box, std::size_t s, double x, double thickness)
    {
        if (connect && s != 0)
            return; // (drawn once, from the top line of the top staff to the bottom line of the lowest)
        const double top = connect ? boxes.front().top : box.top;
        const double bottom = connect ? boxes.back().bottom : box.bottom;
        prims.emplace_back(Line{px(x), px(top), px(x), px(bottom), px(thickness)});
    };

    // Simile marks (Phase 7a, as Guitar Pro 8 draws them in simile.gp): the one-bar sign in the middle of its (empty) bar, the
    // two-bar sign on the bar line between its two bars; on every staff of the track that has the mark, centred on the staff.
    for (const StaffRow& box : boxes)
    {
        const auto staffIndex = static_cast<std::size_t>(std::max(box.staffIndex, 0));
        const auto barIndex = static_cast<std::size_t>(bar.masterBarIndex);
        if (staffIndex >= track->staves.size() || barIndex >= track->staves[staffIndex].bars.size())
            continue;
        const SimileMark mark = track->staves[staffIndex].bars[barIndex].simile;
        if (mark != SimileMark::Simple && mark != SimileMark::FirstOfDouble)
            continue;
        const bool one = mark == SimileMark::Simple;
        const smufl::GlyphBox& box2 = one ? smufl::kRepeat1BarBox : smufl::kRepeat2BarsBox;
        const double scale = kSimileEm / 4.0;
        // (The two-bar sign of the last bar of a system stays inside the system.)
        const double halfWidth = 0.5 * static_cast<double>(box2.width()) * scale;
        const double centreX = one ? 0.5 * (x0 + x1) : std::min(x1, ctx.systemEnd - halfWidth);
        Glyph sign;
        sign.codepoint = one ? smufl::kRepeat1Bar : smufl::kRepeat2Bars;
        sign.size = px(kSimileEm);
        sign.x = px(centreX - static_cast<double>(box2.centreX()) * scale);
        sign.y = px(box.centre + static_cast<double>(box2.centreY()) * scale);
        prims.emplace_back(sign);
    }

    // Bar number (the top track's).
    // (The number stands at a fixed height, right of the clef and the key signature that a change puts at its start; the ink of
    // the bar that would reach into it was moved right when the bar was measured (numberPad). In Both it is above the five-line
    // staff.)
    // (Guitar Pro 8 numbers the first full bar after a pickup 1 and gives the pickup no number.)
    const int printedNumber = printedBarNumber(score, bar.masterBarIndex);
    if (trackRole.top && printedNumber > 0)
    {
        const double numberX = x0 + 0.25 + (fiveLine && k > 0 ? bar.changeWidth : 0.0);
        addText(sys, std::to_string(printedNumber), numberX, ctx.upperAnchor - kBarNumberRise, kBarNumberFontSize,
                TextRole::BarNumber, TextAlign::Left);
    }

    // Standard notation: a clef change and a key change before the time signature (the header shows them at a system start).
    const bool hasChange = fiveLine && k > 0 && bar.notation && bar.changeWidth > 0.0;
    for (std::size_t s = 0; s < boxes.size(); ++s)
    {
        const StaffRow& box = boxes[s];
        // Left decoration: repeat start (thick, thin, dots).
        if (bar.repeatStart)
        {
            barLine(box, s, x0 + kThick * 0.5, kThick);
            const double thinX = x0 + kThick + kSeparation + kThin * 0.5;
            barLine(box, s, thinX, kThin);
            const double dotOffset = box.isFiveLine ? 0.5 * kStdSpace : 1.0; // (2nd and 3rd space of the five-line staff)
            for (const double offset : {-dotOffset, dotOffset})
            {
                Glyph dot;
                dot.codepoint = smufl::kRepeatDot;
                dot.size = px(4.0 * kRepeatDotScale);
                dot.x = px(x0 + kThick + kSeparation + kThin + kDotGap);
                dot.y = px(box.centre + offset);
                prims.emplace_back(dot);
            }
        }

        double cursorX = x0 + bar.leftWidth;
        if (hasChange)
        {
            // (Both: only the five-line staff shows the changes; the tab staff leaves the room empty.)
            if (box.isFiveLine)
                emitStdChanges(StdTarget{&prims, unit, box.top}, cursorX, stdBarOfStaff(bar, box.staffIndex));
            cursorX += bar.changeWidth;
        }

        // Time signature (Both: on the five-line staff only, as Guitar Pro does).
        if (bar.showTimeSig && (!both || box.isFiveLine))
        {
            emitTimeSignature(sys, box.centre, box.height, box.isFiveLine, cursorX, bar.timeSigWidth, bar.timeNum, bar.timeDen);
        }
    }

    // Onsets: fret numbers, rests, grace notes (the notes of the standard staff are drawn by emitStandardSystem).
    for (std::size_t o = 0; o < (standard ? 0 : bar.onsets.size()); ++o)
    {
        const Onset& onset = bar.onsets[o];
        const double ox = g.onsetX[o];

        if (!onset.notes.empty())
        {
            // All knockouts first, then the circles and the numbers: the knockout of one note must never erase
            // the number or the circle of another string. A shape (a circle, or the ellipse of a chord) takes
            // one decoration of the bar's budget: it is drawn whole or not at all, and then its notes are
            // drawn plain with their plain knockouts.
            std::array<bool, kMaxLayoutStrings> drawn{};
            for (std::size_t c = 0; c < onset.circles.size() && c < drawn.size(); ++c)
                drawn[c] = takeDecoration(ctx, k, 1);
            const double plainHeight = fm.digitHeight * fretSize + 2.0 * kKnockoutPadY;
            const double lineThickness = std::max(static_cast<double>(smufl::kStaffLineThickness), 1.0 / std::max(unit, 1.0));
            for (const NoteMark& note : onset.notes)
            {
                const double ly = staffTop + (note.string - 1);
                // The shape around the number: its own, or the ellipse of a chord that encloses it (a tie destination
                // between the circled numbers gets the knockout row of an enclosed number as well).
                const bool inShape = note.enclosedBy >= 0 && static_cast<std::size_t>(note.enclosedBy) < drawn.size() &&
                                     drawn[static_cast<std::size_t>(note.enclosedBy)];
                const CircleShape* shape = inShape ? &onset.circles[static_cast<std::size_t>(note.enclosedBy)] : nullptr;
                if (shape != nullptr && shape->count > 1)
                {
                    // A chord: knock the staff line of this string out across the inside of the ellipse, so that
                    // no line runs between the number and the edge. Strings of the ellipse without a number keep
                    // their line.
                    // Only about the height of the line, as wide as the inside of the ellipse is at the CENTRE of
                    // the line, plus half the stroke (which is drawn on top): no stub of the line stays between the
                    // knockout and the stroke, however narrow the ellipse is further up or down.
                    const double rowHalf = kChordRowLines * lineThickness;
                    const double half = chordRowHalfWidth(*shape, static_cast<double>(note.string) - shape->centreString, 0.0) +
                                        0.5 * kCircleThickness;
                    addRect(sys, RectRole::Knockout, ox - half, ly - rowHalf, 2.0 * half, 2.0 * rowHalf);
                    continue;
                }
                double width = static_cast<double>(note.textWidth) + 2.0 * kKnockoutPadX;
                double height = plainHeight;
                if (shape != nullptr && note.shape >= 0)
                {
                    width = std::max(width, 2.0 * static_cast<double>(note.inkHalf) + 2.0 * kCircleKnockoutPad);
                    height = std::max(height, 2.0 * (circleHalfHeight() + 0.5 * kCircleThickness + kCircleKnockoutPad));
                }
                addRect(sys, RectRole::Knockout, ox - width * 0.5, ly - height * 0.5, width, height);
            }
            for (std::size_t c = 0; c < onset.circles.size() && c < drawn.size(); ++c)
                if (drawn[c])
                {
                    const CircleShape& shape = onset.circles[c];
                    addEllipse(sys, ox, staffTop + (shape.centreString - 1.0), shape.halfWidth, shape.halfHeight);
                }
            for (const NoteMark& note : onset.notes)
                addText(sys, fretText(note.fret, note.style), ox, staffTop + (note.string - 1) + halfDigit, fretSize,
                        TextRole::FretNumber, TextAlign::Centre);
            // The fret of the second note of a trill, small, right after the number: "5 (7)".
            for (const NoteMark& note : onset.notes)
            {
                if (note.trillFret < 0 || !takeDecoration(ctx, k, 2))
                    continue;
                const double ly = staffTop + (note.string - 1);
                const double width = static_cast<double>(note.trillWidth);
                const double left = ox + static_cast<double>(note.inkHalf) + kTrillLabelGap;
                const double digits = fm.digitHeight * kTrillFontSize;
                addRect(sys, RectRole::Knockout, left - kKnockoutPadX * 0.5, ly - 0.5 * digits - kKnockoutPadY, width + kKnockoutPadX,
                        digits + 2.0 * kKnockoutPadY);
                addText(sys, "(" + std::to_string(note.trillFret) + ")", left + 0.5 * width, ly + 0.5 * digits, kTrillFontSize,
                        TextRole::FretNumber, TextAlign::Centre);
            }
        }
        else if (onset.restKind >= 0)
        {
            const auto kind = static_cast<std::size_t>(onset.restKind);
            const smufl::GlyphBox& box = smufl::kRestBoxes[kind];
            Glyph rest;
            rest.codepoint = smufl::kRestCodepoints[kind];
            rest.size = px(4.0);
            rest.x = px(ox - static_cast<double>(box.centreX()));
            rest.y = px(staffCentre + static_cast<double>(box.centreY()));
            double dotY = staffCentre - 0.5;
            // The whole rest hangs from a line and the half rest sits on a line (as in engraving: the glyph origin is on the line).
            // The half rest sits on the middle line (the lower of the two middle lines of an even number of strings), the
            // whole rest hangs from the line above it.
            if (kind <= 1)
            {
                const int halfLine = std::min(std::max(strings / 2, 1), std::max(strings - 1, 0));
                const int line = kind == 0 ? std::max(halfLine - 1, 0) : halfLine;
                rest.y = px(staffTop + static_cast<double>(line));
                // The dots go in the space next to the rest: above the line of a half rest, below the line of a whole rest.
                dotY = staffTop + static_cast<double>(line) + (kind == 0 ? 0.5 : -0.5);
            }
            prims.emplace_back(rest);

            // Dots of a dotted rest.
            if (onset.rhythm >= 0)
            {
                const RhythmBeat& r = bar.rhythm[static_cast<std::size_t>(onset.rhythm)];
                const double half = 0.5 * static_cast<double>(box.width());
                for (int d = 0; d < r.dots; ++d)
                    addGlyph(sys, smufl::kAugmentationDot, ox + half + 0.35 + 0.5 * d - 0.2, dotY, 4.0 * kDotScale);
            }
        }

        // Grace notes: small numbers left of the main notes, last one nearest, no stems.
        if (onset.graceCount > 0)
        {
            std::array<double, 4> columnWidth{};
            for (std::size_t m = onset.graceFirst; m < onset.graceFirst + onset.graceCount; ++m)
            {
                const GraceMark& mark = bar.graces[m];
                const auto c = static_cast<std::size_t>(std::min(mark.column, 3));
                columnWidth[c] = std::max(columnWidth[c], static_cast<double>(mark.textWidth) + 2.0 * kKnockoutPadX);
            }
            double edge = ox - std::max(onset.numberHalf, 0.3); // touches the knockout of the main number
            const double graceHalfDigit = fm.digitHeight * kGraceFontSize * 0.5;
            for (int c = onset.graceColumns - 1; c >= 0; --c)
            {
                const double width = columnWidth[static_cast<std::size_t>(c)];
                if (width <= 0.0)
                    continue;
                const double centre = edge - width * 0.5;
                for (std::size_t m = onset.graceFirst; m < onset.graceFirst + onset.graceCount; ++m)
                {
                    const GraceMark& mark = bar.graces[m];
                    if (mark.column != c)
                        continue;
                    const double height = fm.digitHeight * kGraceFontSize + 2.0 * kKnockoutPadY;
                    const double ly = staffTop + (mark.string - 1);
                    addRect(sys, RectRole::Knockout, centre - width * 0.5, ly - height * 0.5, width, height);
                    addText(sys, fretText(mark.fret, 0), centre, ly + graceHalfDigit, kGraceFontSize, TextRole::GraceFret,
                            TextAlign::Centre);
                }
                edge -= width + kGraceColumnPad;
            }
        }
    }

    // Right decoration.
    for (std::size_t s = 0; s < boxes.size(); ++s)
    {
        const StaffRow& box = boxes[s];
        const double thinInside = x1 - kThin * 0.5;
        switch (bar.right)
        {
        case RightStyle::Normal:
            barLine(box, s, thinInside, kThin);
            break;
        case RightStyle::Double:
            barLine(box, s, thinInside, kThin);
            barLine(box, s, thinInside - kSeparation - kThin, kThin);
            break;
        case RightStyle::Final:
            barLine(box, s, x1 - kThick * 0.5, kThick);
            barLine(box, s, x1 - kThick - kSeparation - kThin * 0.5, kThin);
            break;
        case RightStyle::RepeatEnd:
        {
            barLine(box, s, x1 - kThick * 0.5, kThick);
            const double thinX = x1 - kThick - kSeparation - kThin * 0.5;
            barLine(box, s, thinX, kThin);
            const double dotOffset = box.isFiveLine ? 0.5 * kStdSpace : 1.0; // (2nd and 3rd space of the five-line staff)
            for (const double offset : {-dotOffset, dotOffset})
            {
                Glyph dot;
                dot.codepoint = smufl::kRepeatDot;
                dot.size = px(4.0 * kRepeatDotScale);
                dot.x = px(x1 - kThick - kSeparation - kThin - kDotGap - kRepeatDotWidth);
                dot.y = px(box.centre + offset);
                prims.emplace_back(dot);
            }
            if (showsRepeatCount(bar) && s == 0 && trackRole.top)
            {
                const std::string count = std::to_string(bar.repeatEndCount) + "x";
                const double rise = repeatCountRise(bar);
                // In a narrow bar the count must not run left across the number of the bar (dropped when it does not fit; it
                // can only meet the number when it stands as low as the number does).
                const double numberRight = x0 + 0.25 + (fiveLine && k > 0 ? bar.changeWidth : 0.0) + barNumberWidth(bar.masterBarIndex);
                const double countLeft = x1 - 0.2 - textWidth(count, kRepeatCountFontSize, true);
                if (rise >= kBarNumberRise + kBarNumberHeight || countLeft > numberRight + 0.3)
                    addText(sys, count, x1 - 0.2, ctx.upperAnchor - rise, kRepeatCountFontSize, TextRole::RepeatCount,
                            TextAlign::Right);
            }
            break;
        }
        }
    }
}

void TrackEngine::emitRhythm(SysCtx& ctx, std::size_t k)
{
    SystemLayout& sys = *ctx.sys;
    const BarMeasure& bar = bars[ctx.first + k];
    const BarGeom& g = ctx.geoms[k];
    const auto& rhythm = bar.rhythm;
    if (rhythm.empty())
        return;

    const double stemTop = ctx.staffBottom + ctx.stemGap;
    const double stemThickness = std::max(kStemThickness, 1.0 / std::max(unit, 1.0));
    stemEnds.assign(rhythm.size(), stemTop + 0.3);

    const auto beatX = [&](std::size_t r) { return g.onsetX[rhythm[r].onset]; };

    // Stems, flags and dots.
    for (std::size_t r = 0; r < rhythm.size(); ++r)
    {
        const RhythmBeat& beat = rhythm[r];
        if (beat.rest)
            continue; // the dots of a rest are drawn with the rest
        const double x = beatX(r);
        if (beat.stem == StemKind::None)
        {
            for (int d = 0; d < beat.dots; ++d)
                addGlyph(sys, smufl::kAugmentationDot, x + 0.55 + 0.5 * d - 0.2, stemTop + 0.15, 4.0 * kDotScale);
            continue;
        }
        const double end = stemTop + stemLengthOf(beat);
        stemEnds[r] = end;
        addLine(sys, x, stemTop, x, end, stemThickness);
        if (const int slashes = bar.onsets[beat.onset].sym.stemTremolo; slashes > 0 && takeDecoration(ctx, k, static_cast<std::size_t>(slashes)))
            appendTremoloSlashes(sys.primitives, unit, slashes, x, stemTop + 0.55 * (end - stemTop), kTabTremoloWidth, kTabTremoloRise,
                                 kTabTremoloThick, kTabTremoloPitch);
        for (int d = 0; d < beat.dots; ++d)
            addGlyph(sys, smufl::kAugmentationDot, x + 0.55 + 0.5 * d - 0.2, end + 0.45, 4.0 * kDotScale);
        if (!beat.beamed && beat.stem == StemKind::Full && beat.level >= 1)
        {
            const auto kind = static_cast<std::size_t>(std::min(beat.level, smufl::kFlagKindCount) - 1);
            addGlyph(sys, smufl::kFlagCodepoints[kind], x - stemThickness * 0.5,
                     end + static_cast<double>(smufl::kFlagStemDownAnchorY[kind]) * kFlagScale, 4.0 * kFlagScale);
        }
    }

    // Beams: the primary beam covers the group; the secondary beams cover runs of the shorter notes, and
    // a note that is alone at its level gets a stub (to the right at the start of the group, otherwise
    // to the left).
    for (const BeamGroup& group : bar.beams)
    {
        const std::size_t last = group.first + group.count - 1;
        int maxLevel = 1;
        for (std::size_t m = group.first; m <= last; ++m)
            maxLevel = std::max(maxLevel, rhythm[m].level);
        const double bottom = stemEnds[group.first];
        for (int level = 1; level <= maxLevel; ++level)
        {
            const double top = bottom - kBeamThickness - (level - 1) * (kBeamThickness + kBeamGap);
            std::size_t m = group.first;
            while (m <= last)
            {
                if (rhythm[m].level < level)
                {
                    ++m;
                    continue;
                }
                std::size_t runEnd = m;
                while (runEnd + 1 <= last && rhythm[runEnd + 1].level >= level)
                    ++runEnd;
                if (runEnd > m)
                {
                    addRect(sys, RectRole::Fill, beatX(m) - stemThickness * 0.5, top,
                            beatX(runEnd) - beatX(m) + stemThickness, kBeamThickness);
                }
                else
                {
                    const bool toRight = m == group.first;
                    const double neighbour = toRight ? beatX(m + 1) : beatX(m - 1);
                    const double length = std::min(kStubLength, 0.5 * std::abs(neighbour - beatX(m)));
                    const double x = beatX(m);
                    if (toRight)
                        addRect(sys, RectRole::Fill, x - stemThickness * 0.5, top, length + stemThickness * 0.5, kBeamThickness);
                    else
                        addRect(sys, RectRole::Fill, x - length, top, length + stemThickness * 0.5, kBeamThickness);
                }
                m = runEnd + 1;
            }
        }
    }

    // Tuplets: the number under the stems, with a bracket (always, whether or not one beam covers the group: as on the
    // five-line staff).
    for (const TupletGroup& group : bar.tuplets)
    {
        const std::size_t last = group.first + group.count - 1;
        const double xFirst = beatX(group.first);
        const double xLast = beatX(last);
        double maxEnd = stemTop + 0.3;
        for (std::size_t m = group.first; m <= last; ++m)
            maxEnd = std::max(maxEnd, stemEnds[m]);
        const double baseline = maxEnd + kTupletNumberOffset;

        const std::string digits = std::to_string(group.numerator);
        double width = 0.0;
        for (const char c : digits)
            width += smufl::kTupletDigitBoxes[static_cast<std::size_t>(c - '0')].advance * kTupletScale;
        const double centre = 0.5 * (xFirst + xLast);
        double gx = centre - 0.5 * width;
        for (const char c : digits)
        {
            const auto digit = static_cast<std::size_t>(c - '0');
            addGlyph(sys, smufl::kTuplet0 + static_cast<std::uint32_t>(digit), gx, baseline, 4.0 * kTupletScale);
            gx += smufl::kTupletDigitBoxes[digit].advance * kTupletScale;
        }

        {
            const double yLine = baseline - 0.47;
            const double left = xFirst - 0.25;
            const double right = xLast + 0.25;
            const double gap = 0.5 * width + 0.25;
            if (centre - gap > left && centre + gap < right)
            {
                addLine(sys, left, yLine - 0.45, left, yLine, kLineThickness);
                addLine(sys, left, yLine, centre - gap, yLine, kLineThickness);
                addLine(sys, centre + gap, yLine, right, yLine, kLineThickness);
                addLine(sys, right, yLine - 0.45, right, yLine, kLineThickness);
            }
        }
    }
}

void TrackEngine::emitNoteMarks(SysCtx& ctx, std::size_t k)
{
    SystemLayout& sys = *ctx.sys;
    const BarMeasure& bar = bars[ctx.first + k];
    const BarGeom& g = ctx.geoms[k];

    for (std::size_t o = 0; o < bar.onsets.size(); ++o)
    {
        const Onset& onset = bar.onsets[o];
        const double ox = g.onsetX[o];
        for (const NoteMark& note : onset.notes)
        {
            const bool slideIn = (note.slides & (SlideFlag::kInFromBelow | SlideFlag::kInFromAbove)) != 0;
            const bool slideOut = (note.slides & (SlideFlag::kOutDown | SlideFlag::kOutUp)) != 0;
            const bool scrape = (note.slides & SlideFlag::kPickScrape) != 0;
            if (!slideIn && !slideOut && !scrape && note.bendQt == 0)
                continue;

            const double y = ctx.staffTop + (note.string - 1);
            const double hw = static_cast<double>(note.inkHalf);

            // Pick scrape: a zigzag along the string to the next number.
            if (scrape)
            {
                const double xs = ox + hw + kScrapeGap;
                const double xe = (o + 1 < bar.onsets.size() ? g.onsetX[o + 1] - bar.onsets[o + 1].numberHalf : g.x1 - 0.4) - kScrapeEndGap;
                const bool down = (note.slides & SlideFlag::kPickScrapeDown) != 0;
                if (xe > xs + 0.4 && takeDecoration(ctx, k, 1))
                    appendZigzag(sys.primitives, unit, xs, y, xe, y + (down ? kScrapeSlope : -kScrapeSlope), kScrapeAmplitude,
                                 kScrapeHalfPeriod, kLineThickness);
            }
            if (!slideIn && !slideOut && note.bendQt == 0)
                continue;

            // Slides into and out of the note: a short diagonal before / after the number.
            if (slideIn && takeDecoration(ctx, k, 1))
            {
                if ((note.slides & SlideFlag::kInFromBelow) != 0)
                    addLine(sys, ox - hw - 1.0, y + 0.5, ox - hw - 0.08, y - 0.25, kLineThickness);
                else
                    addLine(sys, ox - hw - 1.0, y - 0.5, ox - hw - 0.08, y + 0.25, kLineThickness);
            }
            if (slideOut && takeDecoration(ctx, k, 1))
            {
                if ((note.slides & SlideFlag::kOutDown) != 0)
                    addLine(sys, ox + hw + 0.08, y - 0.25, ox + hw + 1.0, y + 0.5, kLineThickness);
                else
                    addLine(sys, ox + hw + 0.08, y + 0.25, ox + hw + 1.0, y - 0.5, kLineThickness);
            }

            if (note.bendQt == 0)
                continue;

            // Bends: arrows with the amount above them (a simplification of the real curve).
            const auto kind = static_cast<BendKind>(note.bendKind);
            const bool release = kind == BendKind::BendRelease || kind == BendKind::PreBendRelease;
            if (!takeDecoration(ctx, k, release ? 6 : 4))
                continue;

            const double height = bendHeight(note.bendQt);
            const std::string label = bendLabel(note.bendQt);
            double labelX = 0.0;
            double labelY = 0.0;
            if (kind == BendKind::Bend || kind == BendKind::BendRelease || kind == BendKind::Custom)
            {
                const double p0x = ox + hw + 0.12;
                const double p0y = y - 0.1;
                const double tx = p0x + 0.9;
                const double ty = p0y - height;
                Path shaft = makePath(kLineThickness, false);
                moveTo(shaft, p0x, p0y);
                quadTo(shaft, tx, p0y, tx, ty + 0.55);
                sys.primitives.emplace_back(std::move(shaft));
                addArrowHead(sys, tx, ty, true);
                labelX = tx;
                labelY = ty - 0.15;
                if (kind == BendKind::BendRelease)
                {
                    Path back = makePath(kLineThickness, false);
                    moveTo(back, tx + 0.15, ty + 0.75);
                    quadTo(back, tx + 1.0, ty + 0.75, tx + 1.0, p0y - 0.6);
                    sys.primitives.emplace_back(std::move(back));
                    addArrowHead(sys, tx + 1.0, p0y - 0.05, false);
                }
            }
            else
            {
                const double ax = ox - hw - 0.55;
                const double ty = y - height;
                Path shaft = makePath(kLineThickness, false);
                moveTo(shaft, ax, y - 0.05);
                lineTo(shaft, ax, ty + 0.55);
                sys.primitives.emplace_back(std::move(shaft));
                addArrowHead(sys, ax, ty, true);
                labelX = ax;
                labelY = ty - 0.15;
                if (kind == BendKind::PreBendRelease)
                {
                    const double ex = ox + hw + 0.9;
                    Path back = makePath(kLineThickness, false);
                    moveTo(back, ax + 0.2, ty + 0.9);
                    quadTo(back, ex, ty + 0.9, ex, y - 0.6);
                    sys.primitives.emplace_back(std::move(back));
                    addArrowHead(sys, ex, y - 0.05, false);
                }
            }
            addLabelBox(sys, labelX, labelY, textWidth(label, kLabelFontSize), kLabelFontSize);
            addText(sys, label, labelX, labelY, kLabelFontSize, TextRole::TechniqueLabel, TextAlign::Centre);
        }
    }
}

void TrackEngine::emitStandardSystem(SysCtx& ctx)
{
    SystemLayout& sys = *ctx.sys;

    ctx.stdGeoms.assign(ctx.count, StdBarGeometry{});
    for (std::size_t k = 0; k < ctx.count; ++k)
    {
        const BarMeasure& bar = bars[ctx.first + k];
        const BarGeom& g = ctx.geoms[k];
        StdBarGeometry& sg = ctx.stdGeoms[k];
        sg.x0 = g.x0;
        sg.x1 = g.x1;
        sg.contentLeft = g.x0 + bar.leftWidth + (k == 0 ? 0.0 : bar.changeWidth) + bar.timeSigWidth;
        sg.contentRight = g.x1 - bar.rightWidth;
        sg.onsetX = g.onsetX;
    }
    for (std::size_t k = 0; k < ctx.count; ++k)
        if (!bars[ctx.first + k].notation)
            return; // (never: every bar is measured in standard mode)

    // Each five-line staff of the system from the top (the staves of a grand staff share the columns, so the same geometry, and the
    // decoration budget of a bar: the spans of the upper staves take theirs first).
    const StdBudget budget = [&](std::size_t k, std::size_t cost) { return takeDecoration(ctx, k, cost); };
    for (const StaffRow& row : ctx.staves)
    {
        if (!row.isFiveLine)
            continue;
        const StdTarget target{&sys.primitives, unit, row.top};
        StdSystemView view;
        view.systemEnd = ctx.systemEnd;
        view.previousBar = ctx.first > 0 && bars[ctx.first - 1].notation ? &stdBarOfStaff(bars[ctx.first - 1], row.staffIndex) : nullptr;
        for (std::size_t k = 0; k < ctx.count; ++k)
        {
            view.bars.push_back(&stdBarOfStaff(bars[ctx.first + k], row.staffIndex));
            view.geoms.push_back(&ctx.stdGeoms[k]);
        }

        for (std::size_t k = 0; k < ctx.count; ++k)
        {
            if ((ctx.first + k) % kPollInterval == 0 && cancelled())
                return;
            emitStdBar(target, *view.bars[k], ctx.stdGeoms[k]);
        }
        if (view.previousBar != nullptr)
            emitStdIncomingSpans(target, view, budget);
        for (std::size_t k = 0; k < ctx.count; ++k)
            emitStdSpans(target, view, k, budget);
        if (row.staffIndex == 0)
            emitOttavaLines(ctx, row);
    }
}

void TrackEngine::emitOttavaLines(SysCtx& ctx, const StaffRow& row)
{
    SystemLayout& sys = *ctx.sys;
    const auto ottavaAt = [&](std::size_t bar, std::size_t onset)
    {
        const BarMeasure& measure = bars[ctx.first + bar];
        return onset < measure.onsetOttava.size() ? measure.onsetOttava[onset] : Ottava::None;
    };
    // The onsets of the system one after the other (across bar lines).
    const auto advance = [&](std::size_t& bar, std::size_t& onset)
    {
        if (++onset >= ctx.geoms[bar].onsetX.size())
        {
            onset = 0;
            ++bar;
        }
    };
    std::size_t k = 0;
    std::size_t o = 0;
    while (k < ctx.count)
    {
        if (ctx.geoms[k].onsetX.empty())
        {
            ++k;
            o = 0;
            continue;
        }
        const Ottava kind = ottavaAt(k, o);
        if (kind == Ottava::None)
        {
            advance(k, o);
            continue;
        }
        // A run: consecutive onsets with the same line.
        const std::size_t firstBar = k;
        const double startX = ctx.geoms[k].onsetX[o] - 0.6;
        std::size_t lastBar = k;
        std::size_t lastOnset = o;
        while (k < ctx.count && !ctx.geoms[k].onsetX.empty() && ottavaAt(k, o) == kind)
        {
            lastBar = k;
            lastOnset = o;
            advance(k, o);
        }
        double inkAbove = 0.0;
        double inkBelow = 0.0;
        for (std::size_t b = firstBar; b <= lastBar; ++b)
            if (const auto& notation = bars[ctx.first + b].notation)
            {
                inkAbove = std::max(inkAbove, notation->inkAbove);
                inkBelow = std::max(inkBelow, notation->inkBelow);
            }
        // A run that goes on in the next system has no hook here (the next system starts it again with its label).
        const bool continues = k >= ctx.count && ctx.first + ctx.count < bars.size() &&
                               !bars[ctx.first + ctx.count].onsetOttava.empty() &&
                               bars[ctx.first + ctx.count].onsetOttava.front() == kind;
        const double endX = continues ? ctx.systemEnd : ctx.geoms[lastBar].onsetX[lastOnset] + 0.7;
        // A non-finite position (a hostile file that overflowed the layout) must not reach the loop that cuts the line
        // into pieces: it would not end.
        if (!std::isfinite(startX) || !std::isfinite(endX))
            continue;
        if (!takeDecoration(ctx, firstBar, 2))
            continue;

        const bool above = ottavaDrawShift(kind) < 0;
        std::uint32_t glyph = smufl::kOttavaAlta;
        const smufl::GlyphBox* box = &smufl::kOttavaAltaBox;
        if (kind == Ottava::Alta15)
        {
            glyph = smufl::kQuindicesimaAlta;
            box = &smufl::kQuindicesimaAltaBox;
        }
        else if (kind == Ottava::Bassa8)
        {
            glyph = smufl::kOttavaBassaVb;
            box = &smufl::kOttavaBassaVbBox;
        }
        else if (kind == Ottava::Bassa15)
        {
            glyph = smufl::kQuindicesimaBassaMb;
            box = &smufl::kQuindicesimaBassaMbBox;
        }
        const double scale = kOttavaEm / 4.0;
        const double labelHeight = static_cast<double>(box->neY) * scale;
        // The baseline of the label: right above the ink of the notes (8va), or under it (8vb).
        const double baseline =
            above ? row.top - octaveLabelRise(inkAbove) : row.bottom + inkBelow + kOttavaInkGap + labelHeight;
        addGlyph(sys, glyph, startX, baseline, kOttavaEm);
        const double lineY = baseline - 0.5 * labelHeight;
        const double dashStart = startX + static_cast<double>(box->advance) * scale + kOttavaLabelGap;
        if (endX > dashStart)
        {
            // A long run is drawn in pieces of a whole number of dash periods (the pattern continues without a seam), so that
            // cutting a row into segments copies each piece into the segments it touches, not one line over the whole row into
            // every segment. A run shorter than a piece (every normal score) is one path as before.
            constexpr double kPieceLength = 512.0 * (kDashOn + kDashOff);
            for (std::size_t piece = 0;; ++piece)
            {
                const double from = dashStart + static_cast<double>(piece) * kPieceLength;
                const bool last = endX - from <= kPieceLength;
                const double to = last ? endX : from + kPieceLength;
                Path dashes = makePath(kLineThickness, false, kDashOn, kDashOff);
                moveTo(dashes, from, lineY);
                lineTo(dashes, to, lineY);
                if (last && !continues)
                    lineTo(dashes, endX, above ? lineY + kOttavaHook : lineY - kOttavaHook);
                sys.primitives.emplace_back(std::move(dashes));
                if (last)
                    break;
            }
        }
    }
}

void TrackEngine::emitSpans(SysCtx& ctx, std::size_t k)
{
    SystemLayout& sys = *ctx.sys;
    const BarMeasure& bar = bars[ctx.first + k];
    const BarGeom& g = ctx.geoms[k];

    // Half the width of the fret text of a string at an onset.
    const auto halfWidthOf = [](const Onset& onset, int string)
    {
        const auto pos = std::lower_bound(onset.notes.begin(), onset.notes.end(), string,
                                          [](const NoteMark& m, int s) { return m.string < s; });
        return (pos != onset.notes.end() && pos->string == string) ? static_cast<double>(pos->inkHalf) : 0.4;
    };
    const auto findOnset = [](const BarMeasure& target, const Rational& start) -> std::optional<std::size_t>
    {
        const auto it = std::lower_bound(target.onsets.begin(), target.onsets.end(), start,
                                         [](const Onset& o, const Rational& s) { return o.start < s; });
        if (it == target.onsets.end() || !(it->start == start))
            return std::nullopt;
        return static_cast<std::size_t>(it - target.onsets.begin());
    };

    // The label of a span ("H", "P", "sl."): above the middle of its arc. Empty = none (same fret, tie).
    const auto labelOf = [](const NoteSpan& span) -> std::string
    {
        if (span.kind == SpanKind::LegatoSlide)
            return kLegatoSlideLabel;
        if (span.kind == SpanKind::HammerPull)
        {
            const HammerLetter letter = hammerLetterFor(span.originFret, span.destFret);
            if (letter != HammerLetter::None)
                return letter == HammerLetter::H ? "H" : "P";
        }
        return {};
    };

    // The baseline of the first label over an arc from xa to xb over the number at line y (lifted when it starts at a circle).
    const auto arcLabelBaseline = [&](double xa, double xb, double y, double lift)
    { return y - kArcBase - lift - arcBulge(xb - xa) - 0.2; };
    const auto drawLabel = [&](double x, double baseline, const std::string& label)
    {
        addLabelBox(sys, x, baseline, textWidth(label, kLabelFontSize), kLabelFontSize);
        addText(sys, label, x, baseline, kLabelFontSize, techniqueRoleFor(label), TextAlign::Centre);
    };
    // A crescent shaped arc from xa to xb over the number at line y (lifted when it starts at a circle).
    const auto drawArc = [&](double xa, double xb, double y, double lift, const std::string& label)
    {
        const double baseY = y - kArcBase - lift;
        const double h = arcBulge(xb - xa);
        const double mid = 0.5 * (xa + xb);
        Path arc = makePath(0.0, true);
        moveTo(arc, xa, baseY);
        quadTo(arc, mid, baseY - 2.0 * h, xb, baseY);
        quadTo(arc, mid, baseY - 2.0 * (h - 0.18), xa, baseY);
        closePath(arc);
        sys.primitives.emplace_back(std::move(arc));
        if (!label.empty())
            drawLabel(mid, arcLabelBaseline(xa, xb, y, lift), label);
    };
    // One arc from xa over xm to xb: a legato slide ("sl." over xa..xm) and a hammer-on / pull-off (its letter over xm..xb).
    const auto drawMergedArc = [&](double xa, double xm, double xb, double y, double lift, const std::string& letter)
    {
        drawArc(xa, xb, y, lift, {});
        const double baseline = arcLabelBaseline(xa, xb, y, lift);
        drawLabel(0.5 * (xa + xm), baseline, kLegatoSlideLabel);
        if (!letter.empty())
            drawLabel(0.5 * (xm + xb), baseline, letter);
    };
    // The "sl." of a slide on the note of a hammer-on / pull-off: over its arc (from ox to xb), above the letter if there is one.
    const auto drawStackedSlideLabel = [&](double ox, double xb, double y, const NoteSpan& span)
    {
        const bool letter = hammerLetterFor(span.originFret, span.destFret) != HammerLetter::None;
        const double baseline = arcLabelBaseline(ox, xb, y, span.lift) - (letter ? kArcLabelStep : 0.0);
        drawLabel(0.5 * (ox + xb), baseline, kLegatoSlideLabel);
    };
    const auto drawSlide = [&](double xa, double xb, double y, int fromFret, int toFret, bool withLabel)
    {
        double ya = y;
        double yb = y;
        if (toFret > fromFret)
        {
            ya = y + 0.3;
            yb = y - 0.3;
        }
        else if (toFret < fromFret)
        {
            ya = y - 0.3;
            yb = y + 0.3;
        }
        addLine(sys, xa, ya, xb, yb, kLineThickness);
        if (withLabel)
        {
            // A shift slide is labelled "sl." over its line too (as on the five-line staff); a legato slide has the label on
            // its arc.
            const double baseline = std::min(ya, yb) - 0.3;
            const double mid = 0.5 * (xa + xb);
            addLabelBox(sys, mid, baseline, textWidth(kLegatoSlideLabel, kLabelFontSize), kLabelFontSize);
            addText(sys, kLegatoSlideLabel, mid, baseline, kLabelFontSize, techniqueRoleFor(kLegatoSlideLabel), TextAlign::Centre);
        }
    };
    // A side tie: a shallow crescent at the height of the string from xa to xb, up or down.
    const auto drawTie = [&](double xa, double xb, double y, const NoteSpan& span)
    {
        const double length = xb - xa;
        const double bulge = clampd(0.22 + 0.03 * length, kTieBulgeMin, kTieBulgeMax - kTieOuterExtra) + kTieOuterExtra * span.tieRank;
        const double sign = span.tieDown ? 1.0 : -1.0; // y grows downwards
        const double mid = 0.5 * (xa + xb);
        Path arc = makePath(0.0, true);
        moveTo(arc, xa, y);
        quadTo(arc, mid, y + sign * 2.0 * bulge, xb, y);
        quadTo(arc, mid, y + sign * 2.0 * (bulge - kTieThickness), xa, y);
        closePath(arc);
        sys.primitives.emplace_back(std::move(arc));
    };
    // The ink of the number of a string at its line, to either side: half its text, or the edge of the circle or ellipse
    // around it at that height (also for a tie destination inside the ellipse of a chord).
    const auto inkRightAt = [](const Onset& onset, int string)
    {
        const auto pos = std::lower_bound(onset.notes.begin(), onset.notes.end(), string,
                                          [](const NoteMark& m, int s) { return m.string < s; });
        if (pos == onset.notes.end() || pos->string != string)
            return 0.4;
        if (pos->enclosedBy >= 0 && static_cast<std::size_t>(pos->enclosedBy) < onset.circles.size())
        {
            const CircleShape& shape = onset.circles[static_cast<std::size_t>(pos->enclosedBy)];
            if (shape.count > 1)
                return chordRowHalfWidth(shape, static_cast<double>(string) - shape.centreString, 0.0) + 0.5 * kCircleThickness;
        }
        return static_cast<double>(pos->inkHalf);
    };

    // The numbers that have a tie arc above them: their shift slide has no "sl." (it would sit inside the arc). A slide on the
    // note of a hammer-on / pull-off puts its label above the letter of the arc instead (NoteSpan::slideOnArc).
    std::vector<std::pair<std::size_t, int>> arcNotes;
    for (const NoteSpan& span : bar.spans)
        if (span.kind == SpanKind::Tie && span.tieAbove)
            arcNotes.emplace_back(span.originOnset, span.string);
    std::sort(arcNotes.begin(), arcNotes.end());

    for (const NoteSpan& span : bar.spans)
    {
        if (span.originOnset >= g.onsetX.size())
            continue;
        const double ox = g.onsetX[span.originOnset];
        const double y = ctx.staffTop + (span.string - 1);
        const double originHalf = halfWidthOf(bar.onsets[span.originOnset], span.string);
        const std::string label = labelOf(span);
        const std::size_t cost = drawnCostOf(span, !label.empty() && span.kind == SpanKind::HammerPull);
        // The "sl." over a shift slide would sit in the arc of a tie above the same number: leave it out then. On the note of a
        // hammer-on / pull-off it stands over the arc, above its letter.
        const bool slideLabel = span.kind == SpanKind::Slide && !span.slideOnArc &&
                                !std::binary_search(arcNotes.begin(), arcNotes.end(), std::make_pair(span.originOnset, span.string));

        const std::size_t destBar = k + (span.destNextBar ? 1 : 0);
        if (destBar < ctx.count)
        {
            // The destination is in this system: draw the whole span, across bar lines.
            const auto destOnset = findOnset(bars[ctx.first + destBar], span.destStart);
            if (!destOnset)
                continue;
            const double dx = ctx.geoms[destBar].onsetX[*destOnset];
            const double destHalf = halfWidthOf(bars[ctx.first + destBar].onsets[*destOnset], span.string);
            if (!takeDecoration(ctx, k, cost))
                continue;
            if (aboveArc(span) && !span.mergedHead && dx - ox > 0.4)
            {
                if (span.mergedTail && span.mergedFromOnset < g.onsetX.size() && g.onsetX[span.mergedFromOnset] < ox)
                    drawMergedArc(g.onsetX[span.mergedFromOnset], ox, dx, y, span.lift, label);
                else
                    drawArc(ox, dx, y, span.lift, label);
            }
            if (span.kind == SpanKind::Slide && span.slideOnArc)
                drawStackedSlideLabel(ox, dx, y, span);
            if (span.kind == SpanKind::Tie && !span.tieAbove)
            {
                const double xa = ox + inkRightAt(bar.onsets[span.originOnset], span.string) + kTieGap;
                const double xb = dx - inkRightAt(bars[ctx.first + destBar].onsets[*destOnset], span.string) - kTieGap;
                if (xb - xa > 0.4)
                    drawTie(xa, xb, y, span);
            }
            if (hasSlideLine(span.kind))
            {
                const double xa = ox + originHalf + 0.15;
                const double xb = dx - destHalf - 0.15;
                if (xb - xa > 0.3)
                    drawSlide(xa, xb, y, span.originFret, span.destFret, slideLabel);
            }
        }
        else if (span.destNextBar && ctx.first + destBar < bars.size())
        {
            // The destination is in a later system: draw up to the right edge of this one. The label stays on
            // this side (the part that starts the span), as the letter of a hammer-on does.
            if (!takeDecoration(ctx, k, cost))
                continue;
            if (aboveArc(span) && !span.mergedHead)
            {
                const double xb = ctx.systemEnd - 0.2;
                if (xb - ox > 0.4)
                {
                    if (span.mergedTail && span.mergedFromOnset < g.onsetX.size() && g.onsetX[span.mergedFromOnset] < ox)
                        drawMergedArc(g.onsetX[span.mergedFromOnset], ox, xb, y, span.lift, label);
                    else
                        drawArc(ox, xb, y, span.lift, label);
                }
            }
            if (span.kind == SpanKind::Slide && span.slideOnArc && ctx.systemEnd - 0.2 - ox > 0.4)
                drawStackedSlideLabel(ox, ctx.systemEnd - 0.2, y, span);
            if (span.kind == SpanKind::Tie && !span.tieAbove)
            {
                const double xa = ox + inkRightAt(bar.onsets[span.originOnset], span.string) + kTieGap;
                const double xb = ctx.systemEnd - 0.2;
                if (xb - xa > 0.4)
                    drawTie(xa, xb, y, span);
            }
            if (hasSlideLine(span.kind))
            {
                const double xa = ox + originHalf + 0.15;
                const double xb = std::min(ctx.systemEnd - 0.2, xa + 1.6);
                if (xb - xa > 0.3)
                    drawSlide(xa, xb, y, span.originFret, span.destFret, slideLabel);
            }
        }
    }

    // The ends of spans that began in the system before (no label: it is on the other side).
    if (k == 0 && ctx.first > 0)
    {
        for (const NoteSpan& span : bars[ctx.first - 1].spans)
        {
            if (!span.destNextBar)
                continue;
            const auto destOnset = findOnset(bar, span.destStart);
            if (!destOnset)
                continue;
            const double dx = g.onsetX[*destOnset];
            const double destHalf = halfWidthOf(bar.onsets[*destOnset], span.string);
            const double y = ctx.staffTop + (span.string - 1);
            if (!takeDecoration(ctx, 0, incomingSpanCost(span.kind)))
                continue;
            if (aboveArc(span))
            {
                const double xa = g.x0 + 0.1;
                if (dx - xa > 0.4)
                    drawArc(xa, dx, y, span.lift, {});
            }
            if (span.kind == SpanKind::Tie && !span.tieAbove)
            {
                const double xa = g.x0 + 0.1;
                const double xb = dx - inkRightAt(bar.onsets[*destOnset], span.string) - kTieGap;
                if (xb - xa > 0.4)
                    drawTie(xa, xb, y, span);
            }
            if (hasSlideLine(span.kind))
            {
                const double xb = dx - destHalf - 0.15;
                const double xa = std::max(xb - 1.6, g.x0 + 0.1);
                if (xb - xa > 0.3)
                    drawSlide(xa, xb, y, span.originFret, span.destFret, false);
            }
        }
    }
}

double TrackEngine::rowTopY(const SysCtx& ctx, AboveBand band, std::size_t bar) const noexcept
{
    const auto b = static_cast<std::size_t>(band);
    const double anchor = lowerBand(band) ? ctx.staffTop : ctx.upperAnchor; // the staff the row sits on
    if (ctx.laneOwn[b] && bar < ctx.laneBase.size())
        return anchor - ctx.laneBase[bar][b] - ctx.laneHeight[bar][b];
    return lowerBand(band) ? ctx.lowerTop + ctx.bandsLower.top[b] : ctx.yTop + ctx.bands.top[b];
}

double TrackEngine::rowBottomY(const SysCtx& ctx, AboveBand band, std::size_t bar) const noexcept
{
    const auto b = static_cast<std::size_t>(band);
    if (ctx.laneOwn[b] && bar < ctx.laneBase.size())
        return (lowerBand(band) ? ctx.staffTop : ctx.upperAnchor) - ctx.laneBase[bar][b];
    return rowTopY(ctx, band, bar) + (lowerBand(band) ? ctx.bandsLower.height[b] : ctx.bands.height[b]);
}

bool TrackEngine::planLanes(SysCtx& ctx, double& heightAbove, double& heightBetween, std::size_t& walkSteps) const
{
    // The rows above the staff, from the staff outward: Overlay, Dynamics (a drum staff only), Vibrato, Harmonic, PalmMute, LetRing, FreeText,
    // Ending, Capo, Tempo, Section. In a page every bar of a system gets the same stack (the rows that any of them uses). In a
    // row that would push the symbols of every bar outward because of the one bar that uses many rows, so here each bar
    // stacks only the rows that it uses itself, like a skyline.
    // An item that spans bars (a run of palm mute, let ring or vibrato, an ending bracket, a text, a section name or a
    // tempo mark that reaches over a bar line) has to be at one height over its whole span, so the bars that it covers
    // are LINKED in its row: the row has the same distance from the staff in all of them (the highest that any of them
    // needs), and what is outside of it is stacked above that.
    constexpr std::size_t kLanes = kAboveBandCount;
    const std::size_t n = ctx.count;
    std::vector<std::array<bool, kLanes>> occupied(n);
    std::vector<std::array<bool, kLanes>> linked(n); // the row continues from this bar into the next one
    const auto lane = [](AboveBand b) { return static_cast<std::size_t>(b); };
    // What a bar asks of a row: in Both a row is either above the five-line staff (needs) or between the staves (needsLower).
    const auto needOf = [&](std::size_t bar, std::size_t b) { return std::max(bars[bar].needs[b], bars[bar].needsLower[b]); };
    for (std::size_t k = 0; k < n; ++k)
        for (std::size_t b = 0; b < kLanes; ++b)
            occupied[k][b] = needOf(ctx.first + k, b) > 0.0;

    // The item in `band` that starts in bar k and ends at x `xEnd` covers the bars it reaches into. The items of a row are
    // given in the order of their bars, so what an earlier item linked at or after bar k is linked already: the walk starts
    // where the furthest earlier one stopped (a tempo mark that was pushed far right of its bar by the ones before it would
    // otherwise walk the same bars again and again: quadratic in the bars).
    std::array<std::size_t, kLanes> walkedTo{};
    walkSteps = 0;
    const auto spanTo = [&](AboveBand band, std::size_t k, double xEnd)
    {
        std::size_t j = std::max(k, walkedTo[lane(band)]);
        while (j + 1 < n && ctx.geoms[j + 1].x0 < xEnd - 0.05)
        {
            linked[j][lane(band)] = true;
            occupied[j + 1][lane(band)] = true;
            ++j;
            ++walkSteps;
        }
        walkedTo[lane(band)] = j;
    };

    // Section names: the box from the start of the bar to the end of its (fitted) text.
    for (std::size_t k = 0; k < n; ++k)
    {
        if (k % kPollInterval == 0 && cancelled())
            return false;
        const BarMeasure& bar = bars[ctx.first + k];
        if (bar.sectionLetter.empty() && bar.sectionText.empty())
            continue;
        const double x = ctx.geoms[k].x0 + 0.1;
        double limit = ctx.rightEdge;
        for (std::size_t m = k + 1; m < n; ++m)
            if (!bars[ctx.first + m].sectionLetter.empty() || !bars[ctx.first + m].sectionText.empty())
            {
                limit = ctx.geoms[m].x0;
                break;
            }
        // The same measure as emitSymbolRows.
        constexpr double kPad = 0.35;
        const double inner = std::max(0.0, std::max(0.0, limit - x - 0.3) - 2.0 * kPad);
        const std::string letter =
            fitText(bar.sectionLetter, std::min(inner, 0.5 * inner) / kBoldWidthFactor, kSectionFontSize, fm);
        const double letterWidth = textWidth(letter, kSectionFontSize, true);
        const double gap = (!letter.empty() && !bar.sectionText.empty()) ? 0.5 : 0.0;
        const std::string text = fitText(bar.sectionText, inner - letterWidth - gap, kSectionFontSize, fm);
        if (letter.empty() && text.empty())
            continue;
        spanTo(AboveBand::Section, k, x + 2.0 * kPad + letterWidth + (text.empty() ? 0.0 : gap) + textWidth(text, kSectionFontSize));
    }

    // Navigation symbols: a text that ends at the right end of its bar may start in an earlier bar; the row is linked from the bar
    // in which a symbol starts to the bar in which it ends.
    {
        std::vector<DirectionItem> items;
        placeDirections(ctx, items);
        // (The items are not in the order of the bars they start in once one moved right, so each is linked on its own instead of
        // through spanTo, which relies on that order.)
        // Each item marks a contiguous range of bars. The ranges are found by binary search over the bar starts (which
        // never decrease) and applied through a difference array afterwards, so a crowd of items that drifted far right of
        // their bars costs the bars once, not once per item (quadratic in a row with thousands of bars).
        const std::size_t row = lane(AboveBand::Direction);
        std::vector<std::int64_t> linkDelta(n + 1, 0);
        std::vector<std::int64_t> occupyDelta(n + 1, 0);
        // The first bar in [lo, n) whose start is not before `x` (n when there is none).
        const auto firstStartNotBefore = [&](std::size_t lo, double x)
        {
            std::size_t hi = n;
            while (lo < hi)
            {
                const std::size_t mid = lo + (hi - lo) / 2;
                if (ctx.geoms[mid].x0 < x)
                    lo = mid + 1;
                else
                    hi = mid;
            }
            return lo;
        };
        std::size_t itemIndex = 0;
        for (const DirectionItem& item : items)
        {
            if (++itemIndex % 4096 == 0 && cancelled())
                return false;
            // The bar in which the symbol starts: the last one that begins at or before it (at most the bar of the item).
            std::size_t from = item.bar;
            {
                std::size_t lo = 0;
                std::size_t hi = item.bar + 1;
                const double limitX = item.x + 0.05;
                while (lo < hi)
                {
                    const std::size_t mid = lo + (hi - lo) / 2;
                    if (ctx.geoms[mid].x0 > limitX)
                        hi = mid;
                    else
                        lo = mid + 1;
                }
                from = lo > 0 ? lo - 1 : 0;
            }
            occupied[from][row] = true;
            // Bars from+1 .. end-1 start inside the symbol: the row is linked from `from` up to the one before the last.
            const std::size_t end = firstStartNotBefore(from + 1, item.x + item.width - 0.05);
            if (end > from + 1)
            {
                ++linkDelta[from];
                --linkDelta[end - 1];
                ++occupyDelta[from + 1];
                --occupyDelta[end];
            }
        }
        std::int64_t linkRun = 0;
        std::int64_t occupyRun = 0;
        for (std::size_t j = 0; j < n; ++j)
        {
            linkRun += linkDelta[j];
            occupyRun += occupyDelta[j];
            if (linkRun > 0 && !linked[j][row])
            {
                linked[j][row] = true;
                ++walkSteps;
            }
            if (occupyRun > 0)
                occupied[j][row] = true;
        }
    }

    // Triplet feel marks: from the start of the bar to the end of the mark (a later one moves right of an earlier one).
    {
        double nextFree = -1.0e9;
        for (std::size_t k = 0; k < n; ++k)
        {
            const BarMeasure& bar = bars[ctx.first + k];
            if (!bar.feelMark)
                continue;
            const double width = tripletFeelMark(*bar.feelMark, kFeelNoteSpace, kFeelFontSize, fm).width;
            const double x = std::max(ctx.geoms[k].x0 + kFeelBarPad, nextFree);
            if (x + width > ctx.rightEdge)
                continue;
            nextFree = x + width + kDirectionItemGap;
            spanTo(AboveBand::TripletFeel, k, x + width);
        }
    }

    // Tempo marks: the note and the value at the position of the change.
    {
        constexpr double kNoteScale = 0.45;
        double nextFree = -1.0e9;
        for (std::size_t k = 0; k < n; ++k)
        {
            if (k % kPollInterval == 0 && cancelled())
                return false;
            const BarMeasure& bar = bars[ctx.first + k];
            for (const TempoMark& mark : bar.tempos)
            {
                const std::string value = "= " + std::to_string(mark.bpm);
                const double noteAdvance = tempoNoteWidth(mark);
                const double markWidth = noteAdvance + 0.2 + textWidth(value, kTempoFontSize);
                double x = std::max(xAtPpq(bar, ctx.geoms[k], mark.ratio * bar.lengthPpq), nextFree);
                if (x + markWidth > ctx.rightEdge)
                {
                    x = ctx.rightEdge - markWidth;
                    if (x < nextFree || x < ctx.geoms[k].x0)
                        continue;
                }
                nextFree = x + markWidth + 0.4;
                spanTo(AboveBand::Tempo, k, x + markWidth);
            }
        }
    }

    // The capo label (only in the system of the first bar): like a tempo mark, it may reach over the bar line.
    if (const auto capo = capoLabel(ctx))
        spanTo(AboveBand::Capo, 0, capo->x + capo->width);

    // Alternate endings: one bracket over the bars that share the ending.
    for (std::size_t k = 0; k + 1 < n; ++k)
    {
        const std::uint32_t mask = bars[ctx.first + k].endingMask;
        if (mask != 0 && bars[ctx.first + k + 1].endingMask != 0) // (consecutive endings share one height, whatever their numbers)
        {
            linked[k][lane(AboveBand::Ending)] = true;
            occupied[k + 1][lane(AboveBand::Ending)] = true;
        }
    }

    // The text of the beats: from its start to the end of the fitted text.
    {
        struct Placed
        {
            std::size_t bar;
            const std::string* text;
            double x;
        };
        std::vector<Placed> placed;
        for (std::size_t k = 0; k < n; ++k)
            for (const TextItem& item : bars[ctx.first + k].texts)
                placed.push_back({k, &item.text, ctx.geoms[k].onsetX[item.onset] - 0.45});
        for (std::size_t m = 0; m < placed.size(); ++m)
        {
            if (m % kPollInterval == 0 && cancelled())
                return false;
            const double limit = m + 1 < placed.size() ? placed[m + 1].x - 0.4 : ctx.rightEdge;
            const std::string fitted = fitText(*placed[m].text, limit - placed[m].x, kFreeTextFontSize, fm);
            if (!fitted.empty())
                spanTo(AboveBand::FreeText, placed[m].bar, placed[m].x + textWidth(fitted, kFreeTextFontSize));
        }
    }

    // Palm mute, let ring and vibrato: a run that does not end in a bar goes on in the next one.
    for (std::size_t k = 0; k < n; ++k)
    {
        if (k % kPollInterval == 0 && cancelled())
            return false;
        for (const BarRun& run : bars[ctx.first + k].runs)
        {
            const std::uint32_t flag = 1u << run.kind;
            const AboveBand band = flag == kFlagPalmMute  ? ctx.pmBand
                                   : flag == kFlagLetRing ? AboveBand::LetRing
                                                          : AboveBand::Vibrato;
            occupied[k][lane(band)] = true;
            if (!run.piece.endsHere && k + 1 < n)
            {
                linked[k][lane(band)] = true;
                occupied[k + 1][lane(band)] = true;
            }
            // The label of a run that starts here ("P.M.", "let ring") is drawn from its first onset to the right: a run
            // that starts at the last onset of the bar can have it reach over the bar line.
            const BarGeom& g = ctx.geoms[k];
            if (run.piece.startsHere && flag != kFlagVibratoSlight && flag != kFlagVibratoWide &&
                run.piece.firstOnset < g.onsetX.size())
                spanTo(band, k, g.onsetX[run.piece.firstOnset] - 0.45 + textWidth(flag == kFlagPalmMute ? "P.M." : "let ring", kLabelFontSize));
        }
    }

    // The skyline, from the staff outward.
    if (cancelled())
        return false;
    std::vector<double> topUpper(n, 0.0); // distance from the staff to the top of what is stacked so far
    std::vector<double> topLower(n, 0.0); // Both: the same for the rows between the staves, from the tab staff
    ctx.laneBase.assign(n, std::array<double, kLanes>{});
    ctx.laneHeight.assign(n, std::array<double, kLanes>{});
    ctx.laneOwn.fill(true);
    for (std::size_t b = kLanes; b-- > 0;)
    {
        if (b == lane(AboveBand::Overlay))
        {
            // Right above the staff; its items are placed relative to the staff, not to the row.
            for (std::size_t k = 0; k < n; ++k)
            {
                ctx.laneHeight[k][b] = bars[ctx.first + k].needs[b];
                topUpper[k] = bars[ctx.first + k].needs[b] > 0.0 ? bars[ctx.first + k].needs[b] : 0.0;
                topLower[k] = bars[ctx.first + k].needsLower[b] > 0.0 ? bars[ctx.first + k].needsLower[b] : 0.0;
            }
            continue;
        }
        std::vector<double>& top = lowerBand(static_cast<AboveBand>(b)) ? topLower : topUpper;
        for (std::size_t k = 0; k < n;)
        {
            if (!occupied[k][b])
            {
                ++k;
                continue;
            }
            std::size_t last = k;
            while (last + 1 < n && linked[last][b])
                ++last;
            double base = 0.0;
            double height = 0.0;
            for (std::size_t j = k; j <= last; ++j)
            {
                base = std::max(base, top[j]);
                height = std::max(height, needOf(ctx.first + j, b));
            }
            for (std::size_t j = k; j <= last; ++j)
            {
                ctx.laneBase[j][b] = base;
                ctx.laneHeight[j][b] = height;
                top[j] = base + height;
            }
            k = last + 1;
        }
    }
    double highest = 0.0;
    for (const double t : topUpper)
        highest = std::max(highest, t);
    heightAbove = highest;
    double highestLower = 0.0;
    for (const double t : topLower)
        highestLower = std::max(highestLower, t);
    heightBetween = highestLower;
    return true;
}

bool TrackEngine::planRunLanes(SysCtx& ctx, BandHeights& squeezed) const
{
    // The rows that have a lane per bar, from the staff outward: the marks row, then (after the rows the system stacked: vibrato
    // and harmonic labels) palm mute and let ring.
    constexpr std::size_t kLaneCount = 3;
    constexpr std::array<AboveBand, kLaneCount> kLaneBands{AboveBand::StdMarks, AboveBand::PalmMute, AboveBand::LetRing};
    const auto lane = [](AboveBand b) { return static_cast<std::size_t>(b); };
    const std::size_t n = ctx.count;
    std::array<std::vector<bool>, kLaneCount> occupied;
    std::array<std::vector<bool>, kLaneCount> linked; // the item continues from this bar into the next one
    for (std::size_t r = 0; r < kLaneCount; ++r)
    {
        occupied[r].assign(n, false);
        linked[r].assign(n, false);
    }
    const auto indexOf = [&](std::uint32_t flag) -> int { return flag == kFlagPalmMute ? 1 : (flag == kFlagLetRing ? 2 : -1); };

    // The bars that an item covers in this system: the ones it has a piece in, and the ones its label reaches over (a run that
    // starts at the last onset of a bar can have its label reach over the bar line: the same walk as planLanes).
    std::array<std::size_t, kLaneCount> walkedTo{};
    const auto reachOver = [&](std::size_t r, std::size_t k, double xEnd)
    {
        std::size_t j = std::max(k, walkedTo[r]);
        while (j + 1 < n && ctx.geoms[j + 1].x0 < xEnd - 0.05)
        {
            linked[r][j] = true;
            occupied[r][j + 1] = true;
            ++j;
        }
        walkedTo[r] = j;
    };
    for (std::size_t k = 0; k < n; ++k)
    {
        if (k % kPollInterval == 0 && cancelled())
            return false;
        const BarMeasure& bar = bars[ctx.first + k];
        const BarGeom& g = ctx.geoms[k];
        occupied[0][k] = bar.needs[lane(AboveBand::StdMarks)] > 0.0;
        // The labels of the dashed runs of the marks row ("w/bar", "P.S.") are written from the first onset to the right.
        const auto labelReach = [&](const OnsetRun& run, const char* label)
        {
            if (run.first < g.onsetX.size())
                reachOver(0, k, g.onsetX[run.first] - kRunLabelPad + textWidth(label, kLabelFontSize));
        };
        for (const WhammyRun& run : bar.whammyRuns)
            labelReach(run.run, "w/bar");
        for (const OnsetRun& run : bar.scrapeRuns)
            labelReach(run, "P.S.");
        for (const BarRun& run : bar.runs)
        {
            const std::uint32_t flag = 1u << run.kind;
            const int r = indexOf(flag);
            if (r < 0)
                continue;
            const auto ri = static_cast<std::size_t>(r);
            occupied[ri][k] = true;
            if (!run.piece.endsHere && k + 1 < n)
            {
                linked[ri][k] = true;
                occupied[ri][k + 1] = true;
            }
            if (run.piece.startsHere && run.piece.firstOnset < g.onsetX.size())
                reachOver(ri, k, g.onsetX[run.piece.firstOnset] - 0.45 + textWidth(flag == kFlagPalmMute ? "P.M." : "let ring", kLabelFontSize));
        }
    }

    // What each bar has below a row: the ink of its own staff (Overlay of the bar, not of the whole system), the lanes already
    // placed, and the rows of the system's stack that the bar uses (vibrato and harmonic labels: they stay where the system put
    // them, above the room that the marks row needs).
    std::vector<double> top(n, 0.0);
    for (std::size_t k = 0; k < n; ++k)
        top[k] = std::max(0.0, bars[ctx.first + k].needs[lane(AboveBand::Overlay)]);
    // A bar that has dynamics above a drum staff: they stand in the row of the system (above its highest ink), so what the bar stacks
    // above its ink starts above that row.
    const double dynamicsReach = std::max(0.0, ctx.bands.height[lane(AboveBand::Overlay)]) +
                                 std::max(0.0, ctx.bands.height[lane(AboveBand::TabMarks)]) +
                                 std::max(0.0, ctx.bands.height[lane(AboveBand::Dynamics)]);
    if (ctx.bands.height[lane(AboveBand::Dynamics)] > 0.0)
        for (std::size_t k = 0; k < n; ++k)
            if (bars[ctx.first + k].needs[lane(AboveBand::Dynamics)] > 0.0)
                top[k] = std::max(top[k], dynamicsReach);

    ctx.laneBase.assign(n, std::array<double, kAboveBandCount>{});
    ctx.laneHeight.assign(n, std::array<double, kAboveBandCount>{});
    const auto placeLane = [&](std::size_t r)
    {
        const std::size_t b = lane(kLaneBands[r]);
        ctx.laneOwn[b] = true;
        double reach = 0.0;
        for (std::size_t k = 0; k < n;)
        {
            if (!occupied[r][k])
            {
                ++k;
                continue;
            }
            std::size_t last = k;
            while (last + 1 < n && linked[r][last])
                ++last;
            // One height over the whole run: above the highest of the bars it covers.
            double base = 0.0;
            double height = 0.0;
            for (std::size_t j = k; j <= last; ++j)
            {
                base = std::max(base, top[j]);
                height = std::max(height, bars[ctx.first + j].needs[b]);
            }
            for (std::size_t j = k; j <= last; ++j)
            {
                ctx.laneBase[j][b] = base;
                ctx.laneHeight[j][b] = height;
                top[j] = base + height;
            }
            reach = std::max(reach, base + height);
            k = last + 1;
        }
        return reach;
    };

    squeezed = ctx.bands.height;
    // The room that the rows of the system give, from the staff outward: the ink (the highest bar) first.
    double stacked = dynamicsReach;
    if (ctx.bands.height[lane(AboveBand::StdMarks)] > 0.0)
    {
        const double reach = placeLane(0);
        // The marks row is only as high as the highest of its lanes (above the ink of the system, when it gets there).
        squeezed[lane(AboveBand::StdMarks)] = std::max(0.0, reach - stacked);
        stacked += squeezed[lane(AboveBand::StdMarks)];
    }
    for (const AboveBand fixedRow : {AboveBand::Vibrato, AboveBand::Harmonic})
    {
        const std::size_t b = lane(fixedRow);
        const double height = ctx.bands.height[b];
        if (height <= 0.0)
            continue;
        stacked += height;
        for (std::size_t k = 0; k < n; ++k)
            if (bars[ctx.first + k].needs[b] > 0.0)
                top[k] = std::max(top[k], stacked);
    }
    if (ctx.bands.height[lane(AboveBand::PalmMute)] > 0.0 || ctx.bands.height[lane(AboveBand::LetRing)] > 0.0)
    {
        const double reachPalm = placeLane(1); // (palm mute first: let ring stands above it)
        const double reach = std::max(reachPalm, placeLane(2));
        squeezed[lane(AboveBand::PalmMute)] = 0.0;
        squeezed[lane(AboveBand::LetRing)] = std::max(0.0, reach - stacked);
    }
    return true;
}

bool TrackEngine::sharePalmMuteRow(SysCtx& ctx)
{
    struct Extent
    {
        double from;
        double to;
    };
    std::vector<Extent> labels; // the harmonic labels, centred on their onsets
    std::vector<Extent> runs;   // the palm mute runs: their text, dashed line and hook
    for (std::size_t k = 0; k < ctx.count; ++k)
    {
        if (k % kPollInterval == 0 && cancelled())
            return false;
        const BarMeasure& bar = bars[ctx.first + k];
        const BarGeom& g = ctx.geoms[k];
        for (std::size_t o = 0; o < bar.onsets.size() && o < g.onsetX.size(); ++o)
            if (bar.onsets[o].harmonic != 0)
            {
                const std::string label = harmonicLabel(static_cast<HarmonicType>(bar.onsets[o].harmonic));
                if (!label.empty())
                {
                    const double half = 0.5 * textWidth(label, kLabelFontSize);
                    labels.push_back({g.onsetX[o] - half, g.onsetX[o] + half});
                }
            }
        for (const BarRun& run : bar.runs)
        {
            if ((1u << run.kind) != kFlagPalmMute)
                continue;
            const RunPiece& piece = run.piece;
            if (piece.firstOnset >= g.onsetX.size() || piece.lastOnset >= g.onsetX.size())
                continue;
            const double xs = piece.startsHere ? g.onsetX[piece.firstOnset] - 0.45 : g.x0 + 0.05;
            double xe = g.x1 - 0.05;
            if (piece.endsHere)
                xe = piece.lastOnset + 1 < g.onsetX.size() ? g.onsetX[piece.lastOnset + 1] - 0.3 : g.x1 - 0.3;
            if (run.singleBeat)
                xe = xs + textWidth("P.M.", kLabelFontSize); // (the text alone)
            else if (piece.startsHere)
                xe = std::max(xe, xs + textWidth("P.M.", kLabelFontSize));
            runs.push_back({xs, xe});
        }
    }
    if (runs.empty())
        return false;
    // A run that touches a label (the same beat, or a line over it) cannot share the row: the whole system keeps the palm mute row
    // above the harmonic row (one rule for the system keeps the rows straight; a finer one would mix both rows in one system).
    constexpr double kLabelClearance = 0.3;
    for (const Extent& run : runs)
        for (const Extent& label : labels)
            if (run.from < label.to + kLabelClearance && label.from < run.to + kLabelClearance)
                return false;
    const auto pm = static_cast<std::size_t>(AboveBand::PalmMute);
    const auto harmonic = static_cast<std::size_t>(AboveBand::Harmonic);
    for (std::size_t k = 0; k < ctx.count; ++k)
    {
        // (Both: both rows are between the staves, else both are above the staff; a bar has the need in one of the two arrays.)
        BarMeasure& bar = bars[ctx.first + k];
        BandHeights& heights = lowerBand(AboveBand::Harmonic) ? bar.needsLower : bar.needs;
        heights[harmonic] = std::max(heights[harmonic], heights[pm]);
        heights[pm] = 0.0;
    }
    ctx.pmBand = AboveBand::Harmonic;
    return true;
}

/**
 * The rows with the symbols of the score: section names, tempo marks, alternate endings and the text of
 * the beats. They are emitted BEFORE the decorations of the notes, so that the budget of decorations of a bar
 * (kMaxBarDecorationPrimitives) cannot be used up by arcs and bends first and leave these rows empty.
 */
void TrackEngine::emitSymbolRows(SysCtx& ctx)
{
    SystemLayout& sys = *ctx.sys;
    const auto band = [&](AboveBand b) { return static_cast<std::size_t>(b); };
    const auto rowTop = [&](AboveBand b, std::size_t bar) { return rowTopY(ctx, b, bar); };
    const auto rowBottom = [&](AboveBand b, std::size_t bar) { return rowBottomY(ctx, b, bar); };

    // ---- Section names: a box with the letter and the text at the start of the bar ----
    if (bandHeightOf(ctx, AboveBand::Section) > 0.0)
    {
        for (std::size_t k = 0; k < ctx.count; ++k)
        {
            const BarMeasure& bar = bars[ctx.first + k];
            if (bar.sectionLetter.empty() && bar.sectionText.empty())
                continue;
            if (!takeDecoration(ctx, k, 3))
                continue;

            const double x = ctx.geoms[k].x0 + 0.1;
            // Until the next section name, or the right edge.
            double limit = ctx.rightEdge;
            for (std::size_t n = k + 1; n < ctx.count; ++n)
                if (!bars[ctx.first + n].sectionLetter.empty() || !bars[ctx.first + n].sectionText.empty())
                {
                    limit = ctx.geoms[n].x0;
                    break;
                }
            const double maxWidth = std::max(0.0, limit - x - 0.3);
            constexpr double kPad = 0.35;
            // The letter and the text are both fitted (in the measure of the bold face for the letter), so
            // the box, which is made from the measured widths, always encloses what is drawn.
            const double inner = std::max(0.0, maxWidth - 2.0 * kPad);
            const std::string letter =
                fitText(bar.sectionLetter, std::min(inner, 0.5 * inner) / kBoldWidthFactor, kSectionFontSize, fm);
            const double letterWidth = textWidth(letter, kSectionFontSize, true);
            const double gap = (!letter.empty() && !bar.sectionText.empty()) ? 0.5 : 0.0;
            const std::string text = fitText(bar.sectionText, inner - letterWidth - gap, kSectionFontSize, fm);
            if (letter.empty() && text.empty())
                continue;
            const double textW = textWidth(text, kSectionFontSize);
            const double total = 2.0 * kPad + letterWidth + (text.empty() ? 0.0 : gap) + textW;

            const double top = rowTop(AboveBand::Section, k);
            Path box = makePath(kLineThickness, false);
            moveTo(box, x, top + 0.15);
            lineTo(box, x + total, top + 0.15);
            lineTo(box, x + total, top + 1.65);
            lineTo(box, x, top + 1.65);
            closePath(box);
            sys.primitives.emplace_back(std::move(box));
            if (!letter.empty())
                addText(sys, letter, x + kPad, top + 1.2, kSectionFontSize, TextRole::SectionLetter, TextAlign::Left);
            if (!text.empty())
                addText(sys, text, x + kPad + letterWidth + gap, top + 1.2, kSectionFontSize, TextRole::SectionText,
                        TextAlign::Left);
        }
    }

    // ---- Navigation symbols: the target glyphs over the first beat, the texts at the end of the bar ----
    if (bandHeightOf(ctx, AboveBand::Direction) > 0.0)
    {
        std::vector<DirectionItem> items;
        placeDirections(ctx, items);
        for (const DirectionItem& item : items)
        {
            if (!takeDecoration(ctx, item.bar, item.glyph != 0 ? static_cast<std::size_t>(item.glyphCount) : 1))
                continue;
            // On the baseline of its line in the row of its bar (the row is linked over the bars it covers).
            const double baseline = rowBottom(AboveBand::Direction, item.bar) - kDirectionBaselineGap -
                                    static_cast<double>(item.lane) * kDirectionLaneHeight;
            if (item.glyph != 0)
            {
                const double advance = static_cast<double>(directionGlyphBox(item.glyph).advance) * kDirectionGlyphEm / 4.0;
                for (int g = 0; g < item.glyphCount; ++g)
                    addGlyph(sys, item.glyph, item.x + g * (advance + kDirectionGlyphGap), baseline, kDirectionGlyphEm);
            }
            else if (item.text != nullptr)
                addText(sys, *item.text, item.x, baseline, kDirectionFontSize, TextRole::Direction, TextAlign::Left);
        }
    }

    // ---- Triplet feel marks: at the start of the bar ----
    if (bandHeightOf(ctx, AboveBand::TripletFeel) > 0.0)
    {
        double nextFree = -1.0e9; // (the same placement as planLanes)
        for (std::size_t k = 0; k < ctx.count; ++k)
        {
            const BarMeasure& bar = bars[ctx.first + k];
            if (!bar.feelMark)
                continue;
            const FeelMarkShape mark = tripletFeelMark(*bar.feelMark, kFeelNoteSpace, kFeelFontSize, fm);
            const double x = std::max(ctx.geoms[k].x0 + kFeelBarPad, nextFree);
            if (x + mark.width > ctx.rightEdge)
                continue;
            nextFree = x + mark.width + kDirectionItemGap;
            if (!takeDecoration(ctx, k, mark.primitiveCount()))
                continue;
            const double baseline = rowBottom(AboveBand::TripletFeel, k) - kFeelRowGap - mark.descent;
            for (const auto& g : mark.glyphs)
                addGlyph(sys, g.codepoint, x + g.x, baseline + g.y, g.em);
            for (const auto& l : mark.lines)
                addLine(sys, x + l.x1, baseline + l.y1, x + l.x2, baseline + l.y2, l.thickness);
            for (const auto& r : mark.rects)
                addRect(sys, RectRole::Fill, x + r.x, baseline + r.y, r.w, r.h);
            for (const auto& t : mark.texts)
                addText(sys, t.text, x + t.x, baseline + t.y, t.size, TextRole::TripletFeel, TextAlign::Left);
        }
    }

    // ---- Tempo marks: a quarter note and the value, at the position of the change ----
    if (bandHeightOf(ctx, AboveBand::Tempo) > 0.0)
    {
        constexpr double kNoteScale = 0.45;
        double nextFree = -1.0e9; // x from which the next mark may start (marks never overlap)
        for (std::size_t k = 0; k < ctx.count; ++k)
        {
            const BarMeasure& bar = bars[ctx.first + k];
            for (const TempoMark& mark : bar.tempos)
            {
                const std::string value = "= " + std::to_string(mark.bpm);
                const double noteAdvance = tempoNoteWidth(mark);
                const double markWidth = noteAdvance + 0.2 + textWidth(value, kTempoFontSize);
                // At the position of the change. A mark that would overlap the one before it moves right of it;
                // one that would then leave the page moves left to stay inside, and when it would overlap the
                // one before it there too, it is not drawn (a fixed rule: the first mark of a crowd wins).
                double x = std::max(xAtPpq(bar, ctx.geoms[k], mark.ratio * bar.lengthPpq), nextFree);
                if (x + markWidth > ctx.rightEdge)
                {
                    x = ctx.rightEdge - markWidth;
                    if (x < nextFree || x < ctx.geoms[k].x0)
                        continue;
                }
                if (!takeDecoration(ctx, k, mark.dotted ? 3 : 2))
                    continue;
                nextFree = x + markWidth + 0.4;
                const double baseline = rowBottom(AboveBand::Tempo, k) - 0.4;
                addGlyph(sys, mark.note, x, baseline, 4.0 * kNoteScale);
                if (mark.dotted)
                    addGlyph(sys, smufl::kMetAugmentationDot, x + noteAdvance -
                                 static_cast<double>(smufl::kMetAugmentationDotBox.advance) * kNoteScale,
                             baseline, 4.0 * kNoteScale);
                addText(sys, value, x + noteAdvance + 0.2, baseline + 0.4, kTempoFontSize, TextRole::TempoValue,
                        TextAlign::Left);
            }
        }
    }

    // ---- The capo, under the tempo marks ----
    // (It takes one of the decoration slots of bar 0, like a tempo mark; measureBar reserved it in decorCandidates.)
    if (const auto capo = capoLabel(ctx); capo && bandHeightOf(ctx, AboveBand::Capo) > 0.0 && takeDecoration(ctx, 0, 1))
        addText(sys, capo->text, capo->x, rowBottom(AboveBand::Capo, 0) - kCapoBaselineGap, kCapoFontSize, TextRole::Capo,
                TextAlign::Left);

    // ---- Alternate endings: one bracket over bars that share the same ending ----
    if (bandHeightOf(ctx, AboveBand::Ending) > 0.0)
    {
        for (std::size_t k = 0; k < ctx.count;)
        {
            const std::uint32_t mask = bars[ctx.first + k].endingMask;
            if (mask == 0)
            {
                ++k;
                continue;
            }
            std::size_t e = k;
            while (e + 1 < ctx.count && bars[ctx.first + e + 1].endingMask == mask)
                ++e;
            const bool startsHere = k > 0 || ctx.first == 0 || bars[ctx.first - 1].endingMask != mask;
            const bool endsHere = e + 1 < ctx.count || ctx.first + e + 1 >= bars.size() ||
                                  bars[ctx.first + e + 1].endingMask != mask;
            if (takeDecoration(ctx, k, 2))
            {
                const double xl = ctx.geoms[k].x0 + 0.15;
                // The right end stops before a closing repeat sign (not at the bar line). It is closed (hooked) after a closing repeat and on
                // the last bar of the score; an ending that is not closed by either, and one that goes on in the next system, stays open.
                const bool repeatEnds = bars[ctx.first + e].right == RightStyle::RepeatEnd;
                const bool lastOfScore = ctx.first + e + 1 >= bars.size();
                // (A score cut by the bar limit of the layout closes its last drawn bracket: cosmetic.)
                const double repeatSignWidth = kThick + kSeparation + kThin + kDotGap + kRepeatDotWidth;
                const double xr = ctx.geoms[e].x1 - (endsHere && repeatEnds ? repeatSignWidth + kEndingRepeatGap : 0.15);
                const bool closed = endsHere && (repeatEnds || lastOfScore);
                const double top = rowTop(AboveBand::Ending, k);
                const double yLine = top + 0.35;
                const double yHook = top + 1.35;
                Path bracket = makePath(kLineThickness, false);
                if (startsHere)
                {
                    moveTo(bracket, xl, yHook);
                    lineTo(bracket, xl, yLine);
                }
                else
                {
                    moveTo(bracket, xl, yLine);
                }
                lineTo(bracket, xr, yLine);
                if (closed)
                    lineTo(bracket, xr, yHook);
                sys.primitives.emplace_back(std::move(bracket));
                addText(sys, endingLabel(mask), xl + 0.4, yLine + 1.0, kEndingFontSize, TextRole::EndingLabel,
                        TextAlign::Left);
            }
            k = e + 1;
        }
    }

    // ---- Free text of the beats ----
    if (bandHeightOf(ctx, AboveBand::FreeText) > 0.0)
    {
        struct Placed
        {
            std::size_t bar;
            const std::string* text;
            double x;
        };
        std::vector<Placed> placed;
        for (std::size_t k = 0; k < ctx.count; ++k)
        {
            const BarMeasure& bar = bars[ctx.first + k];
            for (const TextItem& item : bar.texts)
                placed.push_back({k, &item.text, ctx.geoms[k].onsetX[item.onset] - 0.45});
        }
        for (std::size_t n = 0; n < placed.size(); ++n)
        {
            // A long text is cut (with "...") before the next text or the right edge of the page.
            const double limit = n + 1 < placed.size() ? placed[n + 1].x - 0.4 : ctx.rightEdge;
            const std::string fitted = fitText(*placed[n].text, limit - placed[n].x, kFreeTextFontSize, fm);
            if (fitted.empty() || !takeDecoration(ctx, placed[n].bar, 1))
                continue;
            addText(sys, fitted, placed[n].x, rowBottom(AboveBand::FreeText, placed[n].bar) - 0.3, kFreeTextFontSize, TextRole::FreeText,
                    TextAlign::Left);
        }
    }

}

/** The rows with the techniques of the notes: harmonic labels, palm mute, let ring and vibrato. */
void TrackEngine::emitTechniqueRows(SysCtx& ctx)
{
    SystemLayout& sys = *ctx.sys;
    const auto band = [&](AboveBand b) { return static_cast<std::size_t>(b); };
    const auto rowBottom = [&](AboveBand b, std::size_t bar) { return rowBottomY(ctx, b, bar); };
    emitMarkRows(ctx);

    // ---- Harmonic labels ----
    if (bandHeightOf(ctx, AboveBand::Harmonic) > 0.0)
    {
        for (std::size_t k = 0; k < ctx.count; ++k)
        {
            const BarMeasure& bar = bars[ctx.first + k];
            for (std::size_t o = 0; o < bar.onsets.size(); ++o)
            {
                if (bar.onsets[o].harmonic == 0)
                    continue;
                const char* label = harmonicLabel(static_cast<HarmonicType>(bar.onsets[o].harmonic));
                if (!takeDecoration(ctx, k, 1))
                    continue;
                addText(sys, label, ctx.geoms[k].onsetX[o], rowBottom(AboveBand::Harmonic, k) - 0.25, kLabelFontSize,
                        TextRole::TechniqueLabel, TextAlign::Centre);
            }
        }
    }

    // ---- Palm mute, let ring and vibrato: the part of each run that lies in a bar ----
    for (std::size_t k = 0; k < ctx.count; ++k)
    {
        const BarMeasure& bar = bars[ctx.first + k];
        const BarGeom& g = ctx.geoms[k];
        for (const BarRun& run : bar.runs)
        {
            if (!takeDecoration(ctx, k, 3))
                continue;
            const RunPiece& piece = run.piece;
            if (piece.firstOnset >= g.onsetX.size() || piece.lastOnset >= g.onsetX.size())
                continue;
            const double xs = piece.startsHere ? g.onsetX[piece.firstOnset] - 0.45 : g.x0 + 0.05;
            double xe = g.x1 - 0.05;
            if (piece.endsHere)
                xe = piece.lastOnset + 1 < g.onsetX.size() ? g.onsetX[piece.lastOnset + 1] - 0.3 : g.x1 - 0.3;
            const std::uint32_t flag = 1u << run.kind;
            const bool palmOrLet = flag == kFlagPalmMute || flag == kFlagLetRing;
            // A palm mute or let ring on one beat is its text alone (no line, no hook): nothing to measure.
            if (!(xe > xs + 0.2) && !(palmOrLet && run.singleBeat))
                continue;

            if (palmOrLet)
            {
                const AboveBand which = flag == kFlagPalmMute ? ctx.pmBand : AboveBand::LetRing;
                const double baseline = rowBottom(which, k) - 0.25;
                double lineStart = xs;
                if (piece.startsHere)
                {
                    const std::string label = flag == kFlagPalmMute ? "P.M." : "let ring";
                    addText(sys, label, xs, baseline, kLabelFontSize, techniqueRoleFor(label), TextAlign::Left);
                    lineStart = xs + textWidth(label, kLabelFontSize) + 0.25;
                }
                if (run.singleBeat)
                    continue;
                const double yLine = baseline - 0.28;
                if (xe > lineStart + 0.2)
                {
                    Path dashes = makePath(kLineThickness, false, kDashOn, kDashOff);
                    moveTo(dashes, lineStart, yLine);
                    lineTo(dashes, xe, yLine);
                    sys.primitives.emplace_back(std::move(dashes));
                }
                if (piece.endsHere)
                    addLine(sys, xe, yLine, xe, yLine + 0.45, kLineThickness);
            }
            else
            {
                const bool wide = flag == kFlagVibratoWide;
                const smufl::GlyphBox& box = wide ? smufl::kGuitarWideVibratoStrokeBox : smufl::kGuitarVibratoStrokeBox;
                const double step = static_cast<double>(box.advance);
                const double count = std::ceil((xe - xs) / step);
                const auto repeat = static_cast<std::uint16_t>(clampd(count, 1.0, 4096.0));
                addGlyph(sys, wide ? smufl::kGuitarWideVibratoStroke : smufl::kGuitarVibratoStroke,
                         xs - static_cast<double>(box.swX), rowBottom(AboveBand::Vibrato, k) - 0.2, 4.0, repeat, step);
            }
        }
    }
}

void TrackEngine::emitMarkRows(SysCtx& ctx)
{
    SystemLayout& sys = *ctx.sys;
    const auto rowBottom = [&](AboveBand b, std::size_t bar) { return rowBottomY(ctx, b, bar); };

    // ---- Fermatas: in the marks row of the topmost visible staff, at the position of the beat they are on ----
    const AboveBand fermataBand = hasStandard ? AboveBand::StdMarks : AboveBand::TabMarks;
    if (rowInUse(ctx, fermataBand))
    {
        for (std::size_t k = 0; k < ctx.count; ++k)
        {
            const BarMeasure& bar = bars[ctx.first + k];
            for (const FermataMark& fermata : bar.fermatas)
            {
                if (!takeDecoration(ctx, k, 1))
                    continue;
                std::uint32_t codepoint = smufl::kFermataAbove;
                const smufl::GlyphBox* box = &smufl::kFermataAboveBox;
                if (fermata.type == FermataType::Short)
                {
                    codepoint = smufl::kFermataShortAbove;
                    box = &smufl::kFermataShortAboveBox;
                }
                else if (fermata.type == FermataType::Long)
                {
                    codepoint = smufl::kFermataLongAbove;
                    box = &smufl::kFermataLongAboveBox;
                }
                const double x = xAtPpq(bar, ctx.geoms[k], fermata.ppq);
                const double scale = kFermataEm / 4.0;
                const double baseline = rowBottom(fermataBand, k) - kMarkBaselineGap - (fermata.stacked ? kMarkStackRise : 0.0);
                addGlyph(sys, codepoint, x - static_cast<double>(box->centreX()) * scale, baseline, kFermataEm);
            }
        }
    }

    // ---- The marks rows: pick stroke, tap, left-hand tap, slap, pop (and the articulations of the tab alone) ----
    struct Mark
    {
        enum class Kind
        {
            Glyph,
            Letter,
            CircledLetter,
            Star,  // the "*" of a golpe
            Italic // the word "rasg."
        };
        Kind kind = Kind::Glyph;
        std::uint32_t codepoint = 0;
        const smufl::GlyphBox* box = nullptr;
        const char* letter = "";
        bool centred = false; // glyph centred in the height of the row (small signs) instead of standing on its bottom
        double em = kMarkEm;
    };
    std::vector<Mark> marks;
    const auto addGlyphMark = [&](std::uint32_t codepoint, const smufl::GlyphBox& box, bool centred, double em = kMarkEm)
    {
        Mark m;
        m.codepoint = codepoint;
        m.box = &box;
        m.centred = centred;
        m.em = em;
        marks.push_back(m);
    };
    const auto addLetterMark = [&](const char* letter, bool circled)
    {
        Mark m;
        m.kind = circled ? Mark::Kind::CircledLetter : Mark::Kind::Letter;
        m.letter = letter;
        marks.push_back(m);
    };
    const auto addWordMark = [&](Mark::Kind kind, const char* text)
    {
        Mark m;
        m.kind = kind;
        m.letter = text;
        marks.push_back(m);
    };
    const auto markWidth = [&](const Mark& m)
    {
        if (m.kind == Mark::Kind::Glyph)
            return static_cast<double>(m.box->advance) * m.em / 4.0;
        const double w = textWidth(m.letter, m.kind == Mark::Kind::Star ? kStarFontSize : kLabelFontSize);
        return m.kind == Mark::Kind::CircledLetter ? std::max(w, 2.0 * kMarkCircleHalf) : w;
    };
    // Draws the marks of one onset side by side, centred on its x, standing on the bottom of the row.
    const auto drawMarks = [&](AboveBand band, std::size_t k, double centreX)
    {
        double total = -kMarkGap;
        for (const Mark& m : marks)
            total += markWidth(m) + kMarkGap;
        double x = centreX - 0.5 * total;
        const double baseline = rowBottom(band, k) - kMarkBaselineGap;
        for (const Mark& m : marks)
        {
            const double w = markWidth(m);
            if (m.kind == Mark::Kind::Glyph)
            {
                if (takeDecoration(ctx, k, 1))
                {
                    const double scale = m.em / 4.0;
                    double y = baseline;
                    if (m.centred)
                        y = baseline - 0.45 + 0.5 * static_cast<double>(m.box->height()) * scale; // (the centre of the ink, 0.45 up)
                    addGlyph(sys, m.codepoint, x - static_cast<double>(m.box->swX) * scale, y, m.em);
                }
            }
            else if (m.kind == Mark::Kind::Star || m.kind == Mark::Kind::Italic)
            {
                if (takeDecoration(ctx, k, 1))
                    addText(sys, m.letter, x + 0.5 * w, baseline, m.kind == Mark::Kind::Star ? kStarFontSize : kLabelFontSize,
                            m.kind == Mark::Kind::Star ? TextRole::TechniqueLabel : TextRole::TechniqueItalic, TextAlign::Centre);
            }
            else if (takeDecoration(ctx, k, m.kind == Mark::Kind::CircledLetter ? 2 : 1))
            {
                addText(sys, m.letter, x + 0.5 * w, baseline, kLabelFontSize, TextRole::TechniqueLabel, TextAlign::Centre);
                if (m.kind == Mark::Kind::CircledLetter)
                    addEllipse(sys, x + 0.5 * w, baseline - 0.5 * fm.digitHeight * kLabelFontSize, kMarkCircleHalf, kMarkCircleHalf);
            }
            x += w + kMarkGap;
        }
    };
    const auto addArticulations = [&](std::uint8_t bits)
    {
        if ((bits & StdArtic::kStaccato) != 0)
            addGlyphMark(smufl::kArticStaccatoAbove, smufl::kArticStaccatoAboveBox, true);
        if ((bits & StdArtic::kTenuto) != 0)
            addGlyphMark(smufl::kArticTenutoAbove, smufl::kArticTenutoAboveBox, true);
        if ((bits & StdArtic::kAccent) != 0)
            addGlyphMark(smufl::kArticAccentAbove, smufl::kArticAccentAboveBox, true);
        if ((bits & StdArtic::kHeavyAccent) != 0)
            addGlyphMark(smufl::kArticMarcatoAbove, smufl::kArticMarcatoAboveBox, true);
    };
    const auto addPlucking = [&](const OnsetSymbols& sym)
    {
        if (sym.pickStroke == static_cast<std::uint8_t>(StrokeDirection::Up))
            addGlyphMark(smufl::kStringsUpBow, smufl::kStringsUpBowBox, false);
        else if (sym.pickStroke == static_cast<std::uint8_t>(StrokeDirection::Down))
            addGlyphMark(smufl::kStringsDownBow, smufl::kStringsDownBowBox, false);
        if (sym.slap)
            addLetterMark("S", false);
        if (sym.pop)
            addLetterMark("P", false);
    };
    const auto addTaps = [&](const OnsetSymbols& sym)
    {
        if (sym.tap)
            addLetterMark("T", false);
        if (sym.leftTap)
            addLetterMark("T", true);
    };
    // The ornaments, the wah, "rasg." and the golpe of a finger (Phase 4d-2).
    const auto addStaffMarks = [&](const OnsetSymbols& sym)
    {
        switch (static_cast<Ornament>(sym.ornament))
        {
        case Ornament::Turn:
            addGlyphMark(smufl::kOrnamentTurn, smufl::kOrnamentTurnBox, false, kOrnamentEm);
            break;
        case Ornament::InvertedTurn:
            addGlyphMark(smufl::kOrnamentTurnInverted, smufl::kOrnamentTurnInvertedBox, false, kOrnamentEm);
            break;
        case Ornament::UpperMordent:
            addGlyphMark(smufl::kOrnamentShortTrill, smufl::kOrnamentShortTrillBox, false, kOrnamentEm);
            break;
        case Ornament::LowerMordent:
            addGlyphMark(smufl::kOrnamentMordent, smufl::kOrnamentMordentBox, false, kOrnamentEm);
            break;
        case Ornament::None:
            break;
        }
        if (sym.wah == static_cast<std::uint8_t>(WahKind::Open))
            addGlyphMark(smufl::kBrassMuteOpen, smufl::kBrassMuteOpenBox, false);
        else if (sym.wah == static_cast<std::uint8_t>(WahKind::Closed))
            addGlyphMark(smufl::kBrassMuteClosed, smufl::kBrassMuteClosedBox, false);
        if (sym.rasgueado)
            addWordMark(Mark::Kind::Italic, "rasg.");
        if (sym.golpe == static_cast<std::uint8_t>(GolpeKind::Finger))
            addWordMark(Mark::Kind::Star, "*");
    };
    // The fade in, the fade out and the swell.
    const auto addFades = [&](const OnsetSymbols& sym)
    {
        switch (static_cast<FadeKind>(sym.fade))
        {
        case FadeKind::FadeIn:
            addGlyphMark(smufl::kGuitarFadeIn, smufl::kGuitarFadeInBox, false);
            break;
        case FadeKind::FadeOut:
            addGlyphMark(smufl::kGuitarFadeOut, smufl::kGuitarFadeOutBox, false);
            break;
        case FadeKind::VolumeSwell:
            addGlyphMark(smufl::kGuitarVolumeSwell, smufl::kGuitarVolumeSwellBox, false);
            break;
        case FadeKind::None:
            break;
        }
    };

    // A run of onsets with a label and a dashed line that ends in a tick ("w/bar", "P.S."), as the line of a palm mute.
    const auto drawDashedRun = [&](AboveBand band, std::size_t k, const OnsetRun& run, const char* label)
    {
        const BarGeom& g = ctx.geoms[k];
        if (run.first >= g.onsetX.size() || run.last >= g.onsetX.size() || !takeDecoration(ctx, k, 3))
            return;
        const double xs = g.onsetX[run.first] - kRunLabelPad;
        const double xe = std::min(g.onsetX[run.last] + kRunEndPad, g.x1 - 0.1);
        const double baseline = rowBottom(band, k) - 0.25;
        addText(sys, label, xs, baseline, kLabelFontSize, TextRole::TechniqueLabel, TextAlign::Left);
        const double lineStart = xs + textWidth(label, kLabelFontSize) + 0.25;
        const double yLine = baseline - 0.28;
        if (xe > lineStart + 0.2)
        {
            Path dashes = makePath(kLineThickness, false, kDashOn, kDashOff);
            moveTo(dashes, lineStart, yLine);
            lineTo(dashes, xe, yLine);
            sys.primitives.emplace_back(std::move(dashes));
        }
        addLine(sys, xe, yLine, xe, yLine + kRunTick, kLineThickness);
    };
    // "tr" and the wavy line to the onset after the run.
    const auto drawTrill = [&](AboveBand band, std::size_t k, const OnsetRun& run)
    {
        const BarGeom& g = ctx.geoms[k];
        if (run.first >= g.onsetX.size() || run.last >= g.onsetX.size() || !takeDecoration(ctx, k, 2))
            return;
        const double scale = kOrnamentEm / 4.0;
        const smufl::GlyphBox& box = smufl::kOrnamentTrillBox;
        const double x0 = g.onsetX[run.first];
        const double baseline = rowBottom(band, k) - kMarkBaselineGap;
        addGlyph(sys, smufl::kOrnamentTrill, x0 - static_cast<double>(box.centreX()) * scale, baseline, kOrnamentEm);
        const double xs = x0 + static_cast<double>(box.neX - box.centreX()) * scale + kTrillGap;
        const double xe = (run.last + 1 < g.onsetX.size() ? g.onsetX[run.last + 1] : g.x1) - kTrillEndGap;
        if (xe > xs + 0.2)
        {
            const smufl::GlyphBox& wiggle = smufl::kWiggleTrillBox;
            const double step = static_cast<double>(wiggle.advance) * scale;
            // As many segments as fit: the ink of the last one stops at xe (at least one).
            const double first = xs - static_cast<double>(wiggle.swX) * scale;
            const double count = std::floor((xe - first - static_cast<double>(wiggle.neX) * scale) / step) + 1.0;
            addGlyph(sys, smufl::kWiggleTrill, first, baseline, kOrnamentEm, static_cast<std::uint16_t>(clampd(count, 1.0, 4096.0)),
                     step);
        }
    };
    // The line of the whammy bar over the tab staff, with the amount at its corners.
    const auto drawWhammy = [&](std::size_t k, const WhammyRun& whammy)
    {
        const BarGeom& g = ctx.geoms[k];
        const WhammyCurve& curve = whammy.curve;
        const std::size_t beats = whammy.run.last - whammy.run.first + 1;
        if (curve.points.size() < 2 || whammy.run.last >= g.onsetX.size())
            return;
        std::size_t labels = 0;
        for (const WhammyPoint& p : curve.points)
            labels += whammyLabel(p.value).empty() ? 0 : 1;
        if (!takeDecoration(ctx, k, 1 + labels))
            return;
        const double bottom = rowBottom(AboveBand::TabMarks, k) - kWhammyBottomGap;
        const auto yOf = [&](double drawn) { return bottom - (drawn - curve.minDrawn) * kWhammyScale; };
        const auto xOf = [&](double pos)
        {
            const double clamped = clampd(pos, 0.0, static_cast<double>(beats));
            const auto i = std::min(static_cast<std::size_t>(clamped), beats - 1);
            const std::size_t onset = whammy.run.first + i;
            const double left = g.onsetX[onset];
            const double right = onset + 1 < g.onsetX.size() ? g.onsetX[onset + 1] : g.x1;
            const double x = left + (clamped - static_cast<double>(i)) * (right - left);
            return pos >= static_cast<double>(beats) ? x - kWhammyEndGap : x;
        };
        Path line = makePath(0.1, false);
        for (std::size_t i = 0; i < curve.points.size(); ++i)
        {
            const double x = xOf(curve.points[i].pos);
            const double y = yOf(curve.points[i].drawn);
            if (i == 0)
                moveTo(line, x, y);
            else
                lineTo(line, x, y);
        }
        sys.primitives.emplace_back(std::move(line));
        for (const WhammyPoint& p : curve.points)
        {
            const std::string label = whammyLabel(p.value);
            if (!label.empty())
                addText(sys, label, xOf(p.pos), yOf(p.drawn) - kWhammyLabelRise, kWhammyLabelFontSize, TextRole::TechniqueLabel,
                        TextAlign::Centre);
        }
    };

    const bool stdRow = rowInUse(ctx, AboveBand::StdMarks);
    const bool tabRow = rowInUse(ctx, AboveBand::TabMarks);
    if (!stdRow && !tabRow)
        return;
    for (std::size_t k = 0; k < ctx.count; ++k)
    {
        const BarMeasure& bar = bars[ctx.first + k];
        for (std::size_t o = 0; o < bar.onsets.size(); ++o)
        {
            const OnsetSymbols& sym = bar.onsets[o].sym;
            const double x = ctx.geoms[k].onsetX[o];
            if (stdRow && hasStandard)
            {
                marks.clear();
                if (standard)
                    addPlucking(sym);
                addTaps(sym);
                addStaffMarks(sym);
                if (standard)
                    addFades(sym);
                if (!marks.empty())
                    drawMarks(AboveBand::StdMarks, k, x);
            }
            if (tabRow && !standard)
            {
                marks.clear();
                if (!both)
                {
                    addArticulations(sym.articulations);
                    addStaffMarks(sym);
                }
                addPlucking(sym);
                addTaps(sym);
                addFades(sym);
                if (!marks.empty())
                    drawMarks(AboveBand::TabMarks, k, x);
            }
        }
        // The runs of the bar: where each of them is written depends on the staves that are shown (see fillBandNeeds).
        if (stdRow && hasStandard)
        {
            for (const OnsetRun& run : bar.trillRuns)
                drawTrill(AboveBand::StdMarks, k, run);
            for (const WhammyRun& run : bar.whammyRuns)
                drawDashedRun(AboveBand::StdMarks, k, run.run, "w/bar");
            if (standard)
                for (const OnsetRun& run : bar.scrapeRuns)
                    drawDashedRun(AboveBand::StdMarks, k, run, "P.S.");
        }
        if (tabRow && !standard)
        {
            for (const OnsetRun& run : bar.trillRuns)
                drawTrill(AboveBand::TabMarks, k, run);
            for (const WhammyRun& run : bar.whammyRuns)
                drawWhammy(k, run);
            for (const OnsetRun& run : bar.scrapeRuns)
                drawDashedRun(AboveBand::TabMarks, k, run, "P.S.");
        }
    }
}

void TrackEngine::emitOnsetMarks(SysCtx& ctx, std::size_t k)
{
    SystemLayout& sys = *ctx.sys;
    const BarMeasure& bar = bars[ctx.first + k];
    const BarGeom& g = ctx.geoms[k];
    for (std::size_t o = 0; o < bar.onsets.size(); ++o)
    {
        const Onset& onset = bar.onsets[o];
        const OnsetSymbols& sym = onset.sym;
        if (onset.notes.empty() || (!sym.anyStroke() && sym.tremolo == 0))
            continue;
        const double ox = g.onsetX[o];
        const int topString = onset.notes.front().string;
        const int bottomString = onset.notes.back().string;

        // Brush stroke or arpeggio: an arrow left of the numbers, over the strings of the chord. GPIF "Up" points down.
        if (sym.anyStroke() && takeDecoration(ctx, k, 2))
        {
            const bool arpeggio = sym.arpeggio != 0;
            StrokeStyle style;
            style.thickness = kLineThickness;
            style.headLength = 0.75;
            style.headHalfWidth = 0.33;
            style.amplitude = 0.17;
            style.halfPeriod = 0.4;
            const bool up = (arpeggio ? sym.arpeggio : sym.brush) == static_cast<std::uint8_t>(StrokeDirection::Up);
            appendStrokeMark(sys.primitives, unit, arpeggio ? StrokeKind::Arpeggio : StrokeKind::Brush,
                             ox - onset.numberHalf - kTabStrokeGap - 0.5 * kTabStrokeWidth,
                             ctx.staffTop + static_cast<double>(topString - 1) - kTabStrokeOverhang,
                             ctx.staffTop + static_cast<double>(bottomString - 1) + kTabStrokeOverhang, up, style);
        }

        // Tremolo picking: slashes under the lowest number (the tab alone draws them across the stem of a beat that has one).
        if (sym.tremolo > 0)
        {
            bool onStem = false;
            if (!both && onset.rhythm >= 0)
            {
                const RhythmBeat& r = bar.rhythm[static_cast<std::size_t>(onset.rhythm)];
                onStem = !r.rest && r.stem != StemKind::None;
            }
            // (On a stem only the first voice's slashes go across it; the tremolo of another voice stays under the number.)
            const int count = onStem ? (sym.stemTremolo == 0 ? sym.tremolo : 0) : sym.tremolo;
            if (count > 0 && takeDecoration(ctx, k, static_cast<std::size_t>(count)))
            {
                const double halfHeight = 0.5 * (static_cast<double>(count - 1) * kTabTremoloPitch + kTabTremoloThick);
                const double cy = ctx.staffTop + static_cast<double>(bottomString - 1) + 0.5 * fm.digitHeight * kFretFontSize +
                                  kTabTremoloGap + halfHeight;
                appendTremoloSlashes(sys.primitives, unit, count, ox, cy, kTabTremoloWidth, kTabTremoloRise, kTabTremoloThick,
                                     kTabTremoloPitch);
            }
        }
    }
}

void TrackEngine::emitDynamics(SysCtx& ctx, std::size_t k)
{
    const BarMeasure& bar = bars[ctx.first + k];
    // A drum staff: the dynamics of its first voice, in the row above the ink of the staff (the hairpins stay with the dynamics
    // below the staff: one row for them, whatever voice they are in). The glyphs stand on the bottom of the row, kDynamicsAboveAir above it.
    if (rowInUse(ctx, AboveBand::Dynamics))
    {
        const double rowBottom = rowBottomY(ctx, AboveBand::Dynamics, k);
        const double baseline = rowBottom - kDynamicsAboveAir + static_cast<double>(smufl::kDynamicBottom) * kStdSpace;
        static const std::vector<HairpinRun> kNoHairpins;
        emitDynamicsRow(
            ctx, k, 0.0, 0.0, [&](std::size_t o) { return bar.onsets[o].sym.dynamicAbove; }, kNoHairpins, ctx.dynamicsAboveRight, false,
            baseline);
    }
    // The top staff (or the only staff): its dynamics, hairpins and thumb golpes hang under it.
    if (ctx.dynamicsRow > 0.0)
        emitDynamicsRow(
            ctx, k, ctx.staves.front().bottom, ctx.dynamicsDepth, [&](std::size_t o) { return bar.onsets[o].sym.dynamic; },
            bar.hairpins, ctx.dynamicsRight, true);
    // A grand staff: each staff under the top one has its own, under that staff.
    for (std::size_t s = 0; s < ctx.extraDynamicsRow.size() && s + 1 < ctx.staves.size(); ++s)
        if (ctx.extraDynamicsRow[s] > 0.0 && s < bar.extraDynamics.size())
        {
            const StaffDynamics& own = bar.extraDynamics[s];
            emitDynamicsRow(
                ctx, k, ctx.staves[s + 1].bottom, ctx.extraDynamicsDepth[s],
                [&](std::size_t o) { return o < own.values.size() ? own.values[o] : std::uint8_t{0}; }, own.hairpins,
                ctx.extraDynamicsRight[s], false);
        }
}

template<typename ValueAt>
void TrackEngine::emitDynamicsRow(SysCtx& ctx, std::size_t k, double bottomLine, double depth, const ValueAt& valueAt,
                             const std::vector<HairpinRun>& hairpins, double& rightEnd, bool thumbs, double baselineOverride)
{
    SystemLayout& sys = *ctx.sys;
    const BarMeasure& bar = bars[ctx.first + k];
    const double baseline = std::isnan(baselineOverride)
                                ? bottomLine + depth + kDynamicAir + static_cast<double>(smufl::kDynamicTop) * kStdSpace
                                : baselineOverride;
    const double scale = kDynamicEm / 4.0;
    for (std::size_t o = 0; o < bar.onsets.size(); ++o)
    {
        const std::uint8_t value = valueAt(o);
        if (value == 0 || value > smufl::kDynamicCodepoints.size())
            continue;
        const auto index = static_cast<std::size_t>(value - 1);
        const smufl::GlyphBox& box = smufl::kDynamicBoxes[index];
        const double centre = ctx.geoms[k].onsetX[o];
        const double left = centre - 0.5 * static_cast<double>(box.width()) * scale;
        // A marking that would run into the one before it is left out (the first one of a crowd wins).
        if (left < rightEnd + 0.1 || !takeDecoration(ctx, k, 1))
            continue;
        rightEnd = left + static_cast<double>(box.width()) * scale;
        addGlyph(sys, smufl::kDynamicCodepoints[index], centre - static_cast<double>(box.centreX()) * scale, baseline, kDynamicEm);
    }

    // Hairpins (from the first beat to the beat after the run) and the "*" of a thumb golpe, in the same row.
    const BarGeom& g = ctx.geoms[k];
    const double rowTop = bottomLine + depth;
    for (const HairpinRun& hairpin : hairpins)
    {
        if (hairpin.first >= g.onsetX.size())
            continue;
        const double xa = g.onsetX[hairpin.first] + kHairpinInset;
        const double xb = (hairpin.end < g.onsetX.size() ? g.onsetX[hairpin.end] : g.x1 - 0.3) - kHairpinInset;
        if (!(xb > xa + 0.5) || !takeDecoration(ctx, k, 2))
            continue;
        const double top = rowTop + kHairpinTop;
        const double middle = top + 0.5 * kHairpinHeight;
        const double bottom = top + kHairpinHeight;
        if (hairpin.kind == HairpinKind::Crescendo)
        {
            addLine(sys, xa, middle, xb, top, kLineThickness);
            addLine(sys, xa, middle, xb, bottom, kLineThickness);
        }
        else
        {
            addLine(sys, xa, top, xb, middle, kLineThickness);
            addLine(sys, xa, bottom, xb, middle, kLineThickness);
        }
    }
    for (std::size_t o = 0; o < (thumbs ? bar.onsets.size() : 0); ++o)
        if (bar.onsets[o].sym.golpe == static_cast<std::uint8_t>(GolpeKind::Thumb) && takeDecoration(ctx, k, 1))
            addText(sys, "*", g.onsetX[o], rowTop + kHairpinTop + 0.5 * kHairpinHeight + kStarRaise, kStarFontSize,
                    TextRole::TechniqueLabel, TextAlign::Centre);
}

void TrackEngine::emitEffectLines(SysCtx& ctx, std::size_t k)
{
    SystemLayout& sys = *ctx.sys;
    const BarMeasure& bar = bars[ctx.first + k];
    const BarGeom& g = ctx.geoms[k];
    for (std::size_t o = 0; o < bar.onsets.size(); ++o)
    {
        const OnsetSymbols& sym = bar.onsets[o].sym;
        const double x = g.onsetX[o];

        // The X of a dead slap over the whole height of each staff that is shown.
        if (sym.deadSlap)
        {
            const auto drawX = [&](double top, double bottom)
            {
                if (!takeDecoration(ctx, k, 2))
                    return;
                addLine(sys, x - kDeadSlapHalfWidth, top, x + kDeadSlapHalfWidth, bottom, kDeadSlapThickness);
                addLine(sys, x - kDeadSlapHalfWidth, bottom, x + kDeadSlapHalfWidth, top, kDeadSlapThickness);
            };
            // (Both: on each staff. A grand staff: on the top staff, whose beat the X belongs to.)
            for (const StaffRow& row : ctx.staves)
            {
                drawX(row.top, row.bottom);
                if (!both)
                    break;
            }
        }

        // The pick scrape on the five-line staff: a zigzag from the head to the next onset (the tab staff draws its own).
        if (sym.scrape != 0 && hasStandard && bar.notation)
        {
            const StdBar& notation = *bar.notation;
            for (const StdBeat& beat : notation.beats)
            {
                if (beat.onset != o || beat.voice != static_cast<int>(sym.scrapeVoice) || beat.rest || beat.grace != GraceType::None)
                    continue;
                const StdNote* head = nullptr;
                for (const StdNote& n : beat.notes)
                    if (n.noteIndex == sym.scrapeNote && !n.shared && !n.extra)
                        head = &n;
                if (head == nullptr)
                    break;
                const double xs = x + head->headLeft + head->headWidth + kScrapeGap;
                const double nextLeft = o + 1 < notation.onsets.size() ? std::max(0.5, notation.onsets[o + 1].leftInk) : 0.0;
                const double xe = (o + 1 < g.onsetX.size() ? g.onsetX[o + 1] - nextLeft : g.x1 - 0.4) - kScrapeEndGap;
                const double y = ctx.stdBottom - static_cast<double>(head->position) * 0.5 * kStdSpace;
                if (xe > xs + 0.4 && takeDecoration(ctx, k, 1))
                    appendZigzag(sys.primitives, unit, xs, y, xe, y + (sym.scrape == 1 ? kScrapeSlope : -kScrapeSlope),
                                 kScrapeAmplitude, kScrapeHalfPeriod, kLineThickness);
                break;
            }
        }
    }
}

// ---------------------------------------------------------------------------------------------
// Several tracks (Phase 6b)
// ---------------------------------------------------------------------------------------------

// The least distance (u) from the bottom line of a track to the top line of the next. Guitar Pro 8 at 100%: about 29 px with tab
// lines 10.5 px apart, i.e. about 2.75 u, a little less than the gap between the two staves of one track (kBothStaffGap).
constexpr double kTrackStaffGap = 2.8;
constexpr double kTrackInkGap = 0.6;        // air between what hangs under a track and what stands above the next (u)
constexpr double kTrackNameFontSize = 1.0;
constexpr double kTrackNameGap = 0.35;      // between a track name and the bracket, the brace or the system line (u)
constexpr double kMaxTrackNameWidth = 8.0;  // the widest a track name is written (u); longer ones get an ellipsis
constexpr int kMaxLayoutTrackNameCodePoints = 24;

/**
 * The layout of several tracks: one TrackEngine per track measures and places its own staves; this class makes them agree.
 *  - Measuring: the tracks share the columns of every bar (SharedColumns) so that a beat has one x in all of them and a bar one
 *    width; the bars are broken into systems once, for all tracks.
 *  - Placing: each track lays out its block (the rows above its staves, its staves, the rows below) at the top of the system, the
 *    blocks are stacked, and the primitives of the tracks are put into one system together with the line that joins the staves, the
 *    names of the tracks and the BarLayouts (one per bar, covering all the tracks).
 * A track is a TrackEngine with `TrackRole{top, no bar layouts, multiTrack}`: it works on a SystemLayout of its own, which is
 * merged here.
 */
class MultiTrackLayout
{
public:
    MultiTrackLayout(const ScoreModel& scoreRef, const LayoutSettings& requested, const FontMetrics& metrics,
                     const CancellationToken* token, std::vector<TrackView> viewsToDraw)
        : score(scoreRef)
        , requestedSettings(requested)
        , fontMetrics(metrics)
        , cancel(token)
        , views(std::move(viewsToDraw))
    {
    }

    std::optional<LayoutResult> run();

private:
    /** What one bar says about the columns of all the tracks: where each column of the union comes from. */
    struct BarShare
    {
        std::vector<double> offsetPpq;            // per column
        std::vector<std::uint32_t> sourceTrack;   // per column: the first track that has an onset there
        std::vector<std::uint32_t> sourceOnset;   // per column: its onset
    };

    /** One track while a system is laid out. */
    struct TrackRun
    {
        SysCtx ctx;
        SystemLayout sys;
        LayoutResult scratch;
    };

    bool cancelled() const noexcept
    {
        return isCancelled(cancel);
    }
    TrackEngine& first() const noexcept
    {
        return *engines.front();
    }
    float px(double u) const noexcept
    {
        return first().px(u);
    }
    void harmonizeBar(std::size_t b);
    void prepareNames();
    bool emitSystem(LayoutResult& result, const SystemPlan& plan, bool isFirst, bool isLast, double yTop, double startX,
                    double rightEdge);
    /** The x (u) the right end of every track name is at (the right edge of the column of the names). */
    double nameRightEdge() const noexcept;
    void addNames(SystemLayout& target, const std::vector<TrackRun>& runs) const;
    void addSystemLine(SystemLayout& target, const std::vector<TrackRun>& runs, double staffLeft) const;

    const ScoreModel& score;
    LayoutSettings requestedSettings;
    FontMetrics fontMetrics;
    const CancellationToken* cancel;
    std::vector<TrackView> views;
    std::vector<std::unique_ptr<TrackEngine>> engines;
    std::vector<BarShare> shares;
    std::vector<std::string> names;
    std::vector<double> nameWidths;
    double leftEdge = kPageMargin;
    double firstStaffLeft = kPageMargin;
    std::size_t primitiveTotal = 0;
    double lastSystemHeightValue = 0.0; // the height of the system that was emitted last (u)
};

void MultiTrackLayout::harmonizeBar(std::size_t b)
{
    const std::size_t trackCount = engines.size();
    std::vector<TrackColumnsInput> inputs(trackCount);
    double leftWidth = 0.0;
    double rightWidth = 0.0;
    double timeSigWidth = 0.0;
    double changeWidth = 0.0;
    double startLead = 0.0;
    double lead = 0.0; // the room before the first onset: its grace notes and its left half
    for (std::size_t t = 0; t < trackCount; ++t)
    {
        const BarMeasure& bar = engines[t]->bars[b];
        TrackColumnsInput& input = inputs[t];
        input.onsets.reserve(bar.onsets.size());
        for (const Onset& onset : bar.onsets)
            input.onsets.push_back({onset.start, onset.offsetPpq, onset.halfLeft, onset.halfRight, onset.graceWidth});
        for (std::size_t i = 0; i + 1 < bar.onsets.size(); ++i)
        {
            double distance = std::max(dynamicPairDistance(bar.onsets[i].sym.dynamic, bar.onsets[i + 1].sym.dynamic),
                                       dynamicPairDistance(bar.onsets[i].sym.dynamicAbove, bar.onsets[i + 1].sym.dynamicAbove));
            for (const StaffDynamics& own : bar.extraDynamics)
                if (i + 1 < own.values.size())
                    distance = std::max(distance, dynamicPairDistance(own.values[i], own.values[i + 1]));
            if (distance > 0.0)
                input.pairs.push_back({i, i + 1, distance});
        }
        leftWidth = std::max(leftWidth, bar.leftWidth);
        rightWidth = std::max(rightWidth, bar.rightWidth);
        timeSigWidth = std::max(timeSigWidth, bar.timeSigWidth);
        changeWidth = std::max(changeWidth, bar.changeWidth);
        startLead = std::max(startLead, bar.startLead);
        lead = std::max(lead, bar.onsets.front().graceWidth + bar.onsets.front().halfLeft);
    }

    SpacingParams params;
    params.onsetPad = kOnsetPad;
    params.endPad = kEndPad;
    params.quarterSpace = kQuarterSpace;
    params.spacePerOctave = kSpacePerOctave;
    params.minRelativeSpace = kMinRelativeSpace;
    params.minBarFlex = kMinBarFlex;
    const SharedColumns columns = buildSharedColumns(inputs, engines.front()->bars[b].lengthPpq, params);
    const double fixedWidth = leftWidth + timeSigWidth + kLeadPad + lead + rightWidth;

    for (std::size_t t = 0; t < trackCount; ++t)
    {
        BarMeasure& bar = engines[t]->bars[b];
        bar.leftWidth = leftWidth;
        bar.rightWidth = rightWidth;
        bar.timeSigWidth = timeSigWidth;
        bar.changeWidth = changeWidth;
        bar.startLead = startLead;
        bar.fixedWidth = fixedWidth;
        bar.natFlex = columns.natFlex;
        bar.minFlex = columns.minFlex;
        // The first onset of every track is where the shared first column is: its room left of the centre makes up the difference.
        bar.onsets.front().halfLeft = lead - bar.onsets.front().graceWidth;
        const std::vector<std::size_t>& columnOf = columns.columnOf[t];
        for (std::size_t o = 0; o < bar.onsets.size(); ++o)
        {
            const std::size_t to = o + 1 < bar.onsets.size() ? columnOf[o + 1] : columns.columns.size();
            double minSpace = 0.0;
            double natSpace = 0.0;
            for (std::size_t c = columnOf[o]; c < to; ++c)
            {
                minSpace += columns.columns[c].minSpace;
                natSpace += columns.columns[c].natSpace;
            }
            bar.onsets[o].minSpace = minSpace;
            bar.onsets[o].natSpace = natSpace;
        }
    }
    // (The number of the bar is the top track's: its ink at the columns as they are now decides how far the bar is moved.)
    // (Its room is shared: every track's first onset stands where the shared first column is.)
    engines.front()->applyBarNumberSpace(b);
    for (std::size_t t = 1; t < trackCount; ++t)
    {
        BarMeasure& bar = engines[t]->bars[b];
        bar.numberPad = engines.front()->bars[b].numberPad;
        bar.fixedWidth += bar.numberPad;
    }

    BarShare& share = shares[b];
    const std::size_t columnCount = columns.columns.size();
    share.offsetPpq.resize(columnCount);
    share.sourceTrack.assign(columnCount, static_cast<std::uint32_t>(trackCount));
    share.sourceOnset.assign(columnCount, 0);
    for (std::size_t c = 0; c < columnCount; ++c)
        share.offsetPpq[c] = columns.columns[c].offsetPpq;
    for (std::size_t t = trackCount; t-- > 0;)
        for (std::size_t o = 0; o < columns.columnOf[t].size(); ++o)
        {
            const std::size_t c = columns.columnOf[t][o];
            share.sourceTrack[c] = static_cast<std::uint32_t>(t); // (the lowest track number wins: written last)
            share.sourceOnset[c] = static_cast<std::uint32_t>(o);
        }
}

void MultiTrackLayout::prepareNames()
{
    const std::size_t trackCount = engines.size();
    names.assign(trackCount, std::string());
    nameWidths.assign(trackCount, 0.0);
    double widest = 0.0;
    TrackEngine& e0 = first();
    for (std::size_t t = 0; t < trackCount; ++t)
    {
        const Track& track = *engines[t]->track;
        std::string text = safeExternalTextUtf8(track.shortName, kMaxLayoutTrackNameCodePoints);
        if (text.empty())
            text = safeExternalTextUtf8(track.name, kMaxLayoutTrackNameCodePoints);
        names[t] = fitText(text, kMaxTrackNameWidth, kTrackNameFontSize, e0.fm);
        nameWidths[t] = names[t].empty() ? 0.0 : e0.textWidth(names[t], kTrackNameFontSize);
        widest = std::max(widest, nameWidths[t]);
    }
    // The column of the names, left of the brackets: the widest name, its gap, and the room of a bracket or a brace.
    double column = 0.0;
    if (widest > 0.0)
        column = widest + kTrackNameGap + std::max(kBracketOffset + 0.5 * kBracketThickness, kBraceGap + kBraceWidth);
    leftEdge = kPageMargin + column;
    double tuningNames = 0.0;
    for (const auto& engine : engines)
        tuningNames = std::max(tuningNames, engine->namesWidth);
    firstStaffLeft = leftEdge + tuningNames;
}

double MultiTrackLayout::nameRightEdge() const noexcept
{
    // The names are right-aligned at the right edge of their column, the same x for every track on every system: left of the room
    // of a bracket or a brace (and so left of the tuning names, which are right of the column), whatever the track draws.
    return leftEdge - std::max(kBracketOffset + 0.5 * kBracketThickness, kBraceGap + kBraceWidth) - kTrackNameGap;
}

void MultiTrackLayout::addNames(SystemLayout& target, const std::vector<TrackRun>& runs) const
{
    TrackEngine& e0 = first();
    for (std::size_t t = 0; t < runs.size(); ++t)
    {
        if (names[t].empty() || runs[t].ctx.staves.empty())
            continue;
        const double top = runs[t].ctx.staves.front().top;
        const double bottom = runs[t].ctx.staves.back().bottom;
        const double halfDigit = e0.fm.digitHeight * kTrackNameFontSize * 0.5;
        e0.addText(target, names[t], nameRightEdge(), 0.5 * (top + bottom) + halfDigit, kTrackNameFontSize,
                   TextRole::TrackName, TextAlign::Right);
    }
}

void MultiTrackLayout::addSystemLine(SystemLayout& target, const std::vector<TrackRun>& runs, double staffLeft) const
{
    // One thin line at the left edge of the staves, from the top of the first staff of the first track to the bottom of the last
    // staff of the last track.
    const double x = staffLeft + kThin * 0.5;
    target.primitives.emplace_back(Line{px(x), px(runs.front().ctx.staves.front().top), px(x),
                                        px(runs.back().ctx.staves.back().bottom), px(kThin)});
}

bool MultiTrackLayout::emitSystem(LayoutResult& result, const SystemPlan& plan, bool isFirst, bool isLast, double yTop,
                                  double startX, double rightEdge)
{
    const std::size_t trackCount = engines.size();
    const bool horizontal = first().horizontal;
    const double staffLeft = isFirst ? firstStaffLeft : leftEdge;
    std::vector<TrackRun> runs(trackCount);

    // ---- Each track measures its block (at the top of the page: they are stacked below) ----
    for (std::size_t t = 0; t < trackCount; ++t)
    {
        TrackRun& run = runs[t];
        run.ctx.sys = &run.sys;
        run.ctx.first = plan.first;
        run.ctx.count = plan.count;
        run.ctx.leftEdge = leftEdge;
        run.sys.primitiveEstimate = plan.estimate;
        if (!engines[t]->layoutBlock(run.scratch, run.ctx, isLast, 0.0, staffLeft, startX, rightEdge))
            return false;
        result.laneWalkSteps += run.scratch.laneWalkSteps;
    }

    // ---- Stack the blocks ----
    // The staff of a track is a gap below the staff of the one above it: at least kTrackStaffGap, and far enough for what hangs
    // under the one above and what stands above the one below, with a little air between.
    double previousStaffBottom = 0.0;
    double previousBelow = 0.0;
    for (std::size_t t = 0; t < trackCount; ++t)
    {
        TrackRun& run = runs[t];
        const double above = run.ctx.staves.front().top; // (it was laid out with yTop = 0)
        double blockTop = yTop;
        if (t > 0)
        {
            const double staffTop = previousStaffBottom + std::max(kTrackStaffGap, previousBelow + kTrackInkGap + above);
            blockTop = staffTop - above;
        }
        run.ctx.yTop = blockTop;
        engines[t]->placeTrackStaves(run.ctx, run.ctx.bands.total, run.ctx.bandsLower.total);
        run.sys.bounds.y = px(blockTop);
        run.sys.bounds.h = px(run.ctx.systemHeight);
        previousStaffBottom = run.ctx.staves.back().bottom;
        previousBelow = run.ctx.below;
    }
    TrackRun& lastRun = runs.back();
    const double bottom = lastRun.ctx.yTop + lastRun.ctx.systemHeight;
    const double totalHeight = bottom - yTop;
    lastSystemHeightValue = totalHeight;

    // ---- Each track emits its primitives ----
    double pinnedRight = 0.0;
    if (horizontal && isFirst)
        for (std::size_t t = 0; t < trackCount; ++t)
            pinnedRight = std::max(pinnedRight, engines[t]->pinnedHeaderRight(runs[t].ctx));
    for (std::size_t t = 0; t < trackCount; ++t)
    {
        runs[t].ctx.pinnedRightMin = pinnedRight;
        if (!engines[t]->emitBlock(runs[t].scratch, runs[t].ctx, isFirst))
            return false;
    }

    // ---- One system ----
    SystemLayout sys;
    sys.primitiveEstimate = plan.estimate;
    float width = static_cast<float>(first().settings.availableWidth);
    if (horizontal)
    {
        width = 0.0f;
        for (const TrackRun& run : runs)
            width = std::max(width, run.sys.bounds.w);
    }
    sys.bounds = {0.0f, px(yTop), width, px(totalHeight)};
    sys.staffTop = runs.front().sys.staffTop;
    sys.staffBottom = lastRun.sys.staffBottom;
    for (std::size_t t = 0; t < trackCount; ++t)
    {
        const TrackRun& run = runs[t];
        sys.staves.insert(sys.staves.end(), run.sys.staves.begin(), run.sys.staves.end());
        sys.tracks.push_back({views[t].trackIndex, px(run.ctx.yTop), px(run.ctx.yTop + run.ctx.systemHeight)});
    }

    // The bars, once for all the tracks: from the room above the first track to the bottom of the last, at the columns of the union.
    const TrackRun& topRun = runs.front();
    sys.bars.reserve(plan.count);
    for (std::size_t k = 0; k < plan.count; ++k)
    {
        const std::size_t b = plan.first + k;
        const BarMeasure& bar = engines.front()->bars[b];
        const BarGeom& g = topRun.ctx.geoms[k];
        BarLayout layout;
        layout.masterBarIndex = bar.masterBarIndex;
        layout.lengthPpq = bar.lengthPpq;
        const double rectTop = topRun.ctx.upperAnchor - topRun.ctx.overlayHeight;
        const double rectBottom = lastRun.ctx.upperAnchor + lastRun.ctx.staffSpan + lastRun.ctx.below;
        layout.rect = {px(g.x0), px(rectTop), px(g.x1 - g.x0), px(rectBottom - rectTop)};
        layout.endX = px(g.x1);
        const BarShare& share = shares[b];
        layout.beats.reserve(share.offsetPpq.size());
        for (std::size_t c = 0; c < share.offsetPpq.size(); ++c)
        {
            const std::size_t t = share.sourceTrack[c];
            layout.beats.push_back({share.offsetPpq[c], px(runs[t].ctx.geoms[k].onsetX[share.sourceOnset[c]])});
        }
        sys.bars.push_back(std::move(layout));
    }

    std::size_t total = 1 + trackCount; // (the line and the names, see the estimate)
    for (const TrackRun& run : runs)
        total += run.sys.primitives.size();
    sys.primitives.reserve(total);
    for (TrackRun& run : runs)
        sys.primitives.insert(sys.primitives.end(), std::make_move_iterator(run.sys.primitives.begin()),
                              std::make_move_iterator(run.sys.primitives.end()));
    addSystemLine(sys, runs, staffLeft);
    addNames(sys, runs);
    enforceMinimumThickness(sys.primitives);

    // ---- The pinned header of a row: the strips of the tracks, one line, the names ----
    if (horizontal && isFirst)
    {
        SystemLayout strip;
        strip.bounds = {0.0f, sys.bounds.y, px(pinnedRight), sys.bounds.h};
        strip.staffTop = sys.staffTop;
        strip.staffBottom = sys.staffBottom;
        strip.staves = sys.staves;
        strip.tracks = sys.tracks;
        for (TrackRun& run : runs)
            if (run.scratch.pinnedHeader)
                strip.primitives.insert(strip.primitives.end(),
                                        std::make_move_iterator(run.scratch.pinnedHeader->primitives.begin()),
                                        std::make_move_iterator(run.scratch.pinnedHeader->primitives.end()));
        addSystemLine(strip, runs, staffLeft);
        addNames(strip, runs);
        strip.primitiveEstimate = strip.primitives.size();
        enforceMinimumThickness(strip.primitives);
        result.pinnedHeaderWidth = px(pinnedRight);
        result.pinnedHeader = std::move(strip);
    }

    primitiveTotal += sys.primitives.size();
    result.systems.push_back(std::move(sys));
    return true;
}

std::optional<LayoutResult> MultiTrackLayout::run()
{
    const std::size_t trackCount = views.size();
    LayoutSettings engineSettings = requestedSettings;
    engineSettings.tracks = TrackViewList{};
    engineSettings.trackIndex = views.front().trackIndex;
    engineSettings.notation = views.front().notation;

    engines.reserve(trackCount);
    for (std::size_t t = 0; t < trackCount; ++t)
        engines.push_back(std::make_unique<TrackEngine>(score, engineSettings, fontMetrics, cancel));
    TrackEngine& e0 = first();

    LayoutResult result;
    result.trackIndex = views.front().trackIndex;
    result.zoom = e0.settings.zoom;
    result.mode = e0.settings.mode;
    result.pageWidth = e0.settings.availableWidth;
    result.totalWidth = e0.settings.availableWidth;

    const TrackBudget budget = budgetFor(trackCount);
    for (std::size_t t = 0; t < trackCount; ++t)
    {
        TrackRole role;
        role.top = t == 0;
        role.drawsBarLayouts = false;
        role.multiTrack = true;
        const LayoutStatus status = engines[t]->prepare(views[t], role, budget);
        if (status != LayoutStatus::Ok)
        {
            result.status = status;
            return result;
        }
        result.shownTracks.push_back(views[t].trackIndex);
    }
    result.stringCount = e0.strings;

    // ---- Phase 1: measure every bar of every track, then make the tracks agree ----
    bool truncated = false;
    for (std::size_t t = 0; t < trackCount; ++t)
    {
        bool cut = false;
        if (!engines[t]->measureAll(cut, maxLayoutBarsFor(trackCount)))
            return std::nullopt;
        truncated = truncated || cut;
    }
    const std::size_t barCount = e0.barCount;
    shares.assign(barCount, BarShare{});
    for (std::size_t b = 0; b < barCount; ++b)
    {
        if (b % kPollInterval == 0 && cancelled())
            return std::nullopt;
        harmonizeBar(b);
    }
    prepareNames();

    // ---- Phase 2: break into systems (the bars have one width in every track) ----
    const double unit = e0.unit;
    const bool horizontal = e0.horizontal;
    const double pageU = e0.settings.availableWidth / unit;
    const double rightEdge = pageU - kPageMargin;
    const auto headerWidthOf = [&](std::size_t index)
    {
        double width = 0.0;
        for (const auto& engine : engines)
            width = std::max(width, engine->headerWidthFor(index));
        return width;
    };
    const double firstStart = firstStaffLeft + headerWidthOf(0);
    const auto laterStartOf = [&](std::size_t index) { return leftEdge + headerWidthOf(index); };
    std::size_t systemOverhead = 1 + trackCount; // (the line that joins the staves, the names)
    for (const auto& engine : engines)
        systemOverhead += systemPrimitiveOverhead(engine->slots.size());
    std::vector<SystemPlan> plans;
    if (!planBarSystems(
            plans, barCount, horizontal, unit, firstStart, rightEdge, systemOverhead, truncated,
            [&](std::size_t index, bool firstInSystem) { return e0.barWidth(index, firstInSystem); },
            [&](std::size_t index)
            {
                std::size_t estimate = 0;
                for (const auto& engine : engines)
                    estimate += engine->bars[index].primEstimate;
                return estimate;
            },
            laterStartOf, [this] { return cancelled(); }))
        return std::nullopt;

    // ---- Phase 3: place ----
    result.systems.reserve(plans.size());
    double y = kTopMargin;
    result.headerWidth = px(firstStart);
    if (horizontal)
    {
        if (!emitSystem(result, plans[0], true, true, y, firstStart, rightEdge))
            return std::nullopt;
        y += lastSystemHeightValue + kSystemGap;
        if (!e0.splitRow(result, truncated))
            return std::nullopt;
        plans.clear(); // nothing left to place
    }
    for (std::size_t s = 0; s < plans.size(); ++s)
    {
        if (cancelled())
            return std::nullopt;
        if (primitiveTotal + plans[s].estimate > kMaxLayoutPrimitives)
        {
            truncated = true;
            break;
        }
        if (s > 0 && y * unit > kMaxLayoutPageHeight)
        {
            truncated = true;
            break;
        }
        const bool isFirst = s == 0;
        const bool isLast = s + 1 == plans.size() && !truncated;
        if (!emitSystem(result, plans[s], isFirst, isLast, y, isFirst ? firstStart : laterStartOf(plans[s].first), rightEdge))
            return std::nullopt;
        y += lastSystemHeightValue + kSystemGap;
    }

    bool onsetsTruncated = false;
    bool decorationsDropped = false;
    for (const auto& engine : engines)
    {
        onsetsTruncated = onsetsTruncated || engine->onsetsTruncated;
        decorationsDropped = decorationsDropped || engine->decorationsDropped;
    }
    result.truncated = truncated || onsetsTruncated;
    result.decorationsDropped = decorationsDropped;
    result.totalHeight = px(y - kSystemGap + kBottomMargin);
    return result;
}

} // namespace

int firstTabTrackIndex(const ScoreModel& score) noexcept
{
    for (std::size_t i = 0; i < score.tracks.size(); ++i)
        if (isTabTrack(score.tracks[i]))
            return static_cast<int>(i);
    // Then a drawable track that is not a drum kit (a piano, say): a drum kit is the default only when nothing else can be shown.
    for (std::size_t i = 0; i < score.tracks.size(); ++i)
        if (isDrawableTrack(score.tracks[i]) && score.tracks[i].instrument != InstrumentKind::Drums)
            return static_cast<int>(i);
    for (std::size_t i = 0; i < score.tracks.size(); ++i)
        if (isDrawableTrack(score.tracks[i]))
            return static_cast<int>(i);
    return 0;
}

std::optional<LayoutResult> layoutScore(const ScoreModel& score, const LayoutSettings& settings,
                                        const FontMetrics& fontMetrics, const CancellationToken* cancel)
{
    try
    {
        // One track: the engine of a track, with the request as it is (the legacy form `trackIndex` + `notation`, or a list of
        // one, which is the same request).
        LayoutSettings single = settings;
        if (!settings.tracks.empty())
        {
            TrackDropReport dropped;
            const std::vector<TrackView> views = normalizedTrackViews(score, settings, &dropped);
            single.tracks = TrackViewList{};
            if (views.empty())
            {
                // Nothing to draw: an index that is no track makes it InvalidTrack, else every entry was undrawable.
                single.trackIndex = dropped.invalid > 0 ? -1 : settings.tracks.items[0].trackIndex;
            }
            else
            {
                single.trackIndex = views.front().trackIndex;
                single.notation = views.front().notation;
                if (views.size() >= 2)
                {
                    // Two or more tracks: one layout for all of them.
                    MultiTrackLayout multi(score, single, fontMetrics, cancel, views);
                    return multi.run();
                }
            }
        }
        TrackEngine engine(score, single, fontMetrics, cancel);
        return engine.run();
    }
    catch (...) // std::bad_alloc and anything else: the public API does not throw
    {
        return std::nullopt;
    }
}

} // namespace tss::core
