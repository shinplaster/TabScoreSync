// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/MarkShapes.h"
#include "core/layout/NotationText.h"
#include "core/layout/SmuflMetrics.h"
#include "core/layout/StandardStaff.h"
#include "core/layout/StandardStaffInternal.h"
#include "core/notation/KeySignatures.h"
#include "core/notation/StaffPosition.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <string>

namespace tss::core
{

namespace
{

using namespace stdimpl;

constexpr double kClefPad = 0.6;        // u, left and right of the clef at the start of a system
constexpr double kChangePad = 0.4;      // u, around a clef or key change inside a system
constexpr double kChangeClefScale = 0.8;
constexpr double kSignGapSp = 0.15;     // between the signs of a key signature
constexpr double kKeyEndPad = 0.5;      // after a key signature (u)
constexpr double kTieGap = 0.12;        // u, between a notehead and the end of its tie
constexpr double kLabelFontSize = 0.9;  // u (the "H" and "P" of a slur)
constexpr double kSlideGap = 0.12;      // u
constexpr double kTupletScale = 0.7;    // of the staff-space based em of the digits
constexpr double kStubSp = 1.0;         // length of a beam stub, staff spaces

/** Position (steps) of the line the clef is drawn on. */
int clefLine(Clef clef) noexcept
{
    switch (effectiveClef(clef))
    {
    case Clef::F4:
        return 6;
    case Clef::C3:
        return 4;
    case Clef::C4:
        return 6;
    default:
        break;
    }
    return 2;
}

const smufl::GlyphBox& clefBoxOf(Clef clef) noexcept
{
    switch (effectiveClef(clef))
    {
    case Clef::F4:
        return smufl::kFClefBox;
    case Clef::C3:
    case Clef::C4:
        return smufl::kCClefBox;
    default:
        break;
    }
    return smufl::kGClefBox;
}

std::uint32_t clefCodepoint(Clef clef) noexcept
{
    switch (effectiveClef(clef))
    {
    case Clef::F4:
        return smufl::kFClef;
    case Clef::C3:
    case Clef::C4:
        return smufl::kCClef;
    default:
        break;
    }
    return smufl::kGClef;
}

double signAdvance(AccidentalKind kind) noexcept
{
    return (static_cast<double>(smufl::kAccidentalBoxes[static_cast<std::size_t>(accidentalGlyphIndex(kind))].advance) + kSignGapSp) * kSp;
}

double keyWidth(int count) noexcept
{
    double width = 0.0;
    const AccidentalKind kind = count > 0 ? AccidentalKind::Sharp : AccidentalKind::Flat;
    for (int i = 0; i < std::abs(std::clamp(count, -7, 7)); ++i)
        width += signAdvance(kind);
    return width;
}

/** Writing helper: converts u to page units and keeps the pieces short. */
struct Pen
{
    const StdTarget& target;

    float px(double u) const noexcept
    {
        return static_cast<float>(u * target.unit);
    }
    /** Page y (u) of a position in steps. */
    double y(double steps) const noexcept
    {
        return target.staffTop + (8.0 - steps) * 0.5 * kSp;
    }
    void line(double x1, double y1, double x2, double y2, double thickness) const
    {
        target.out->emplace_back(Line{px(x1), px(y1), px(x2), px(y2), px(thickness)});
    }
    void glyph(std::uint32_t codepoint, double x, double yBaseline, double em) const
    {
        Glyph g;
        g.codepoint = codepoint;
        g.x = px(x);
        g.y = px(yBaseline);
        g.size = px(em);
        target.out->emplace_back(g);
    }
    void knockout(double x, double yTop, double w, double h) const
    {
        target.out->emplace_back(Rect{RectRole::Knockout, {px(x), px(yTop), px(w), px(h)}});
    }
    void text(const std::string& s, double x, double yBaseline, double size, TextRole role, TextAlign align) const
    {
        Text t;
        t.utf8 = s;
        t.x = px(x);
        t.y = px(yBaseline);
        t.size = px(size);
        t.role = role;
        t.align = align;
        target.out->emplace_back(std::move(t));
    }
    Path fillPath() const
    {
        Path p;
        p.fill = true;
        p.thickness = 0.0f;
        return p;
    }
    void moveTo(Path& p, double x, double yy) const
    {
        PathSegment s;
        s.kind = PathSegmentKind::MoveTo;
        s.x1 = px(x);
        s.y1 = px(yy);
        p.segments.push_back(s);
    }
    void lineTo(Path& p, double x, double yy) const
    {
        PathSegment s;
        s.kind = PathSegmentKind::LineTo;
        s.x1 = px(x);
        s.y1 = px(yy);
        p.segments.push_back(s);
    }
    void quadTo(Path& p, double cx, double cy, double x, double yy) const
    {
        PathSegment s;
        s.kind = PathSegmentKind::QuadTo;
        s.x1 = px(cx);
        s.y1 = px(cy);
        s.x2 = px(x);
        s.y2 = px(yy);
        p.segments.push_back(s);
    }
    void close(Path& p) const
    {
        PathSegment s;
        s.kind = PathSegmentKind::Close;
        p.segments.push_back(s);
    }
    /** A crescent from xa to xb at height ya: its middle is `bulge` above (up) or below (down) and `thick` thick. */
    void crescent(double xa, double xb, double ya, double bulge, double thick, bool down) const
    {
        const double sign = down ? 1.0 : -1.0; // page y grows downwards
        const double mid = 0.5 * (xa + xb);
        Path arc = fillPath();
        moveTo(arc, xa, ya);
        quadTo(arc, mid, ya + sign * 2.0 * bulge, xb, ya);
        quadTo(arc, mid, ya + sign * 2.0 * std::max(bulge - thick, 0.02), xa, ya);
        close(arc);
        target.out->emplace_back(std::move(arc));
    }
    /**
     * A crescent from (xa, ya) to (xb, yb) that bulges `bulge` away from the chord on the up side (or the down side): a tie that
     * ends at another height (a clef change between its notes). With ya == yb it is the crescent above.
     */
    void crescentBetween(double xa, double ya, double xb, double yb, double bulge, double thick, bool down) const
    {
        if (std::abs(yb - ya) < 1.0e-9)
        {
            crescent(xa, xb, ya, bulge, thick, down);
            return;
        }
        const double dx = xb - xa;
        const double dy = yb - ya;
        const double length = std::hypot(dx, dy);
        if (!(length > 1.0e-9))
            return;
        const double sign = down ? -1.0 : 1.0; // the normal (dy, -dx) / length points up
        const double nx = sign * dy / length;
        const double ny = sign * -dx / length;
        const double mx = 0.5 * (xa + xb);
        const double my = 0.5 * (ya + yb);
        Path arc = fillPath();
        moveTo(arc, xa, ya);
        quadTo(arc, mx + nx * 2.0 * bulge, my + ny * 2.0 * bulge, xb, yb);
        const double inner = std::max(bulge - thick, 0.02);
        quadTo(arc, mx + nx * 2.0 * inner, my + ny * 2.0 * inner, xa, ya);
        close(arc);
        target.out->emplace_back(std::move(arc));
    }
};

/** The head the stem of a beat starts at (the lowest note for an up stem, the highest for a down stem). */
const StdNote& stemBaseNote(const StdBeat& beat, bool up) noexcept
{
    std::size_t base = 0;
    for (std::size_t k = 1; k < beat.notes.size(); ++k)
        if (up ? beat.notes[k].position < beat.notes[base].position : beat.notes[k].position > beat.notes[base].position)
            base = k;
    return beat.notes[base];
}

/** A chord, or a grace chord (scale < 1), with its ledger lines, stem, heads, accidentals, dots and flag. */
void emitChord(const Pen& pen, const StdBeat& beat, double ox, double endSteps, bool drawFlag)
{
    const bool grace = beat.grace != GraceType::None;
    const double scale = grace ? kGraceScale : 1.0;
    const bool up = grace || beat.stem == StemDirection::Up;
    const double em = 4.0 * kSp * scale;
    const double thick = kStemThick * scale;

    double left = 1.0e9;
    double right = -1.0e9;
    for (const StdNote& n : beat.notes)
    {
        left = std::min(left, n.headLeft);
        right = std::max(right, n.headLeft + n.headWidth);
    }

    // Ledger lines.
    const double ledgerThick = static_cast<double>(smufl::kLegerLineThickness) * kSp;
    const double extension = static_cast<double>(smufl::kLegerLineExtension) * kSp * scale;
    for (int k = 1; k <= beat.ledger.above; ++k)
    {
        const double y = pen.y(kTopLinePosition + 2 * k);
        pen.line(ox + left - extension, y, ox + right + extension, y, ledgerThick);
    }
    for (int k = 1; k <= beat.ledger.below; ++k)
    {
        const double y = pen.y(kBottomLinePosition - 2 * k);
        pen.line(ox + left - extension, y, ox + right + extension, y, ledgerThick);
    }

    // Stem.
    const double yEnd = pen.y(endSteps);
    if (beat.hasStem)
    {
        const StdNote& base = stemBaseNote(beat, up);
        const smufl::NoteheadMetrics& m = noteheadMetricsOf(beat.head, base);
        const double anchor = up ? static_cast<double>(m.stemUpY) : static_cast<double>(m.stemDownY);
        pen.line(ox + beat.stemX, pen.y(base.position) - anchor * kSp * scale, ox + beat.stemX, yEnd, thick);
    }

    // Heads and accidentals.
    for (const StdNote& n : beat.notes)
    {
        if (n.shared || noteheadIsBlank(n))
            continue;
        pen.glyph(noteheadMetricsOf(beat.head, n).codepoint, ox + n.headLeft, pen.y(n.position), em);
    }
    for (const StdNote& n : beat.notes)
    {
        if (n.shared || n.accidental == AccidentalKind::None)
            continue;
        pen.glyph(smufl::kAccidentalCodepoints[static_cast<std::size_t>(accidentalGlyphIndex(n.accidental))], ox + n.accX,
                  pen.y(n.position), em);
    }

    // Dots: in the space of a note that is on a line (the one above), one per distinct place.
    if (beat.dots > 0)
    {
        std::set<int> places;
        for (const StdNote& n : beat.notes)
            places.insert(n.position % 2 == 0 ? n.position + 1 : n.position);
        const double x0 = ox + right + kDotGapSp * kSp * scale + (beat.ghost ? kGhostReach : 0.0);
        for (const int place : places)
            for (int d = 0; d < beat.dots; ++d)
                pen.glyph(smufl::kAugmentationDot, x0 + static_cast<double>(d) * kDotStepSp * kSp * scale, pen.y(place), em);
    }

    // Flag of a note that is not beamed.
    if (beat.hasStem && beat.level >= 1 && drawFlag)
    {
        const std::size_t index = flagIndex(beat.level);
        const double x = ox + beat.stemX - thick * 0.5;
        if (up)
            pen.glyph(smufl::kFlagUpCodepoints[index], x, yEnd + static_cast<double>(smufl::kFlagStemUpAnchorY[index]) * kSp * scale, em);
        else
            pen.glyph(smufl::kFlagCodepoints[index], x, yEnd + static_cast<double>(smufl::kFlagStemDownAnchorY[index]) * kSp * scale, em);
    }

    // The slash of an acciaccatura.
    if (beat.grace == GraceType::BeforeBeat && beat.hasStem)
    {
        const double sx = ox + beat.stemX;
        pen.line(sx - 0.6 * kSp, yEnd + 1.7 * kSp * scale, sx + 0.9 * kSp, yEnd + 0.4 * kSp * scale, 0.1 * kSp);
    }
}

/**
 * The marks of a beat that are not part of the chord itself: the parentheses of a ghost note, the articulations, the arrow of a
 * brush stroke or an arpeggio. `ox` = x of the onset (u).
 */
void emitBeatMarks(const Pen& pen, const StdTarget& target, const StdBeat& beat, double ox, bool percussion, double stemEnd)
{
    if (beat.notes.empty())
        return;
    GhostRun runs[kMaxGhostRuns];
    const std::size_t runCount = ghostRuns(beat, runs);
    for (std::size_t r = 0; r < runCount; ++r)
    {
        const double yTop = pen.y(static_cast<double>(runs[r].high)) - (0.5 + kGhostPadSp) * kSp;
        const double yBottom = pen.y(static_cast<double>(runs[r].low)) + (0.5 + kGhostPadSp) * kSp;
        appendParentheses(*target.out, target.unit, ox + runs[r].left - kGhostGapSp * kSp, ox + runs[r].right + kGhostGapSp * kSp,
                          yTop, yBottom, kGhostBulgeSp * kSp, kGhostThickSp * kSp);
    }

    ArticSymbol symbols[4];
    const std::size_t symbolCount = articulationSymbols(beat, symbols, percussion, stemEnd);
    for (std::size_t k = 0; k < symbolCount; ++k)
        pen.glyph(symbols[k].codepoint, ox + symbols[k].x, pen.y(2.0 * symbols[k].yBaseline), 4.0 * kSp);
    for (std::size_t k = 0; k < beat.techCount; ++k)
        pen.glyph(beat.techMarks[k].codepoint, ox + beat.techMarks[k].x, pen.y(2.0 * beat.techMarks[k].yBaseline),
                  4.0 * kSp * beat.techMarks[k].scale);

    const bool arpeggio = beat.arpeggio != StrokeDirection::None;
    if (arpeggio || beat.brush != StrokeDirection::None)
    {
        double yTop = 0.0;
        double yBottom = 0.0;
        strokeSpan(beat, yTop, yBottom);
        StrokeStyle style;
        style.thickness = 0.12 * kSp;
        style.headLength = 0.9 * kSp;
        style.headHalfWidth = 0.4 * kSp;
        style.amplitude = 0.17 * kSp;
        style.halfPeriod = 0.45 * kSp;
        const StrokeDirection direction = arpeggio ? beat.arpeggio : beat.brush;
        // (page y grows downwards: the top of the span is the smaller y)
        appendStrokeMark(*target.out, target.unit, arpeggio ? StrokeKind::Arpeggio : StrokeKind::Brush, ox + beat.strokeX,
                         pen.y(2.0 * yTop), pen.y(2.0 * yBottom), direction == StrokeDirection::Up, style);
    }
}

/** The slashes of a tremolo picking across the stem of a beat; `yEnd` = page y (u) of the end of the stem. */
void emitTremolo(const StdTarget& target, const StdBeat& beat, double ox, double yEnd)
{
    if (beat.tremolo <= 0 || !beat.hasStem || beat.grace != GraceType::None)
        return;
    const double pitch = kTremoloPitchSp * kSp;
    const double thick = kTremoloThickSp * kSp;
    const double halfHeight = 0.5 * (static_cast<double>(beat.tremolo - 1) * pitch + thick);
    double offset = 1.0 * kSp + halfHeight; // from the end of the stem towards the heads
    if (beat.beamed)
        offset += static_cast<double>(beat.level) * kBeamPitch;
    else if (beat.level >= 1)
        offset += 1.0 * kSp; // the flag
    const double toward = beat.stem == StemDirection::Up ? 1.0 : -1.0; // page y grows downwards
    appendTremoloSlashes(*target.out, target.unit, beat.tremolo, ox + beat.stemX, yEnd + toward * offset,
                         kTremoloWidthSp * kSp, kTremoloRiseSp * kSp, thick, pitch);
}

/** The short lines before and after the heads of the notes of a beat that slide in or out (Phase 4d-3). */
void emitNoteSlides(const Pen& pen, const StdBeat& beat, double ox, double noteLeft)
{
    if (beat.rest || beat.grace != GraceType::None)
        return;
    const double dotsWidth = dotsWidthOf(beat.dots);
    const double halfHeight = 0.5 * kSlideHeightSp * kSp;
    for (const StdNote& n : beat.notes)
    {
        if (n.extra || n.shared || (n.slideIn == 0 && n.slideOut == 0))
            continue;
        const double y = pen.y(n.position);
        if (n.slideIn != 0)
        {
            const double edge = std::min(n.headLeft, noteLeft); // (clear of every note of the onset and its accidentals)
            const double xEnd = ox + edge - kSlideGapInSp * kSp;
            const double xStart = xEnd - kSlideWidthSp * kSp;
            // From below the line rises to the head, from above it falls (page y grows downwards).
            pen.line(xStart, y + (n.slideIn > 0 ? halfHeight : -halfHeight), xEnd, y + (n.slideIn > 0 ? -halfHeight : halfHeight),
                     kSlideLineThick);
        }
        if (n.slideOut != 0)
        {
            const double xStart = ox + n.headLeft + n.headWidth + dotsWidth + kSlideGapOutSp * kSp;
            const double xEnd = xStart + kSlideWidthSp * kSp;
            pen.line(xStart, y + (n.slideOut > 0 ? halfHeight : -halfHeight), xEnd, y + (n.slideOut > 0 ? -halfHeight : halfHeight),
                     kSlideLineThick);
        }
    }
}

/** A small head (a grace-sized black head) with its accidental and ledger lines; `left` = x of its left edge (u). */
void emitSmallHead(const Pen& pen, double left, int position, AccidentalKind accidental)
{
    const double scale = kCurveHeadScale;
    const double w = curveHeadWidth();
    const double em = 4.0 * kSp * scale;
    const LedgerLines ledger = ledgerLinesFor(position);
    const double ledgerThick = static_cast<double>(smufl::kLegerLineThickness) * kSp;
    const double extension = static_cast<double>(smufl::kLegerLineExtension) * kSp * scale;
    for (int k = 1; k <= ledger.above; ++k)
        pen.line(left - extension, pen.y(kTopLinePosition + 2 * k), left + w + extension, pen.y(kTopLinePosition + 2 * k), ledgerThick);
    for (int k = 1; k <= ledger.below; ++k)
        pen.line(left - extension, pen.y(kBottomLinePosition - 2 * k), left + w + extension, pen.y(kBottomLinePosition - 2 * k),
                 ledgerThick);
    pen.glyph(noteheadMetrics(NoteheadKind::Black, NoteheadStyle::Normal).codepoint, left, pen.y(position), em);
    if (accidental != AccidentalKind::None)
    {
        const auto& box = smufl::kAccidentalBoxes[static_cast<std::size_t>(accidentalGlyphIndex(accidental))];
        const double accX = left - (static_cast<double>(kAccidentalNoteGap) + static_cast<double>(box.neX)) * kSp * scale;
        pen.glyph(smufl::kAccidentalCodepoints[static_cast<std::size_t>(accidentalGlyphIndex(accidental))], accX, pen.y(position), em);
    }
}

/** The small heads and the line of the pitch curves (bends, whammy bar) of a bar (Phase 4d-3). */
void emitCurves(const Pen& pen, const StdTarget& target, const StdBar& bar, const StdBarGeometry& g)
{
    const double w = curveHeadWidth();
    const double extension = static_cast<double>(smufl::kLegerLineExtension) * kSp * kCurveHeadScale;
    struct Point
    {
        double x = 0.0;
        int position = 0;
    };
    std::vector<Point> chain;
    for (const StdCurve& c : bar.curves)
    {
        if (c.beat >= bar.beats.size() || c.note >= bar.beats[c.beat].notes.size())
            continue;
        const StdBeat& beat = bar.beats[c.beat];
        if (beat.onset >= g.onsetX.size())
            continue;
        const StdNote& main = beat.notes[c.note];
        const double ox = g.onsetX[beat.onset];
        const double sideSign = c.above ? -1.0 : 1.0; // (page y grows downwards)

        // What follows: the last small head is next to the ink of the next beat (or the bar line).
        const std::size_t o = beat.onset;
        double nextX = 0.0;
        double limit = 0.0;
        if (o + 1 < g.onsetX.size())
        {
            nextX = g.onsetX[o + 1];
            const double ink = o + 1 < bar.onsets.size() ? bar.onsets[o + 1].leftInk + bar.onsets[o + 1].graceWidth : 0.0;
            limit = nextX - ink - kCurveEndGapSp * kSp;
        }
        else
        {
            nextX = g.contentRight > g.contentLeft ? g.contentRight : g.x1;
            limit = nextX - kCurveBarGapSp * kSp;
        }
        std::size_t heads = 0;
        for (const StdCurveNode& node : c.nodes)
            heads += node.head ? 1 : 0;

        chain.clear();
        if (c.hasPre)
        {
            chain.push_back({ox + c.preHeadLeft + 0.5 * w, c.prePosition});
            emitSmallHead(pen, ox + c.preHeadLeft, c.prePosition, c.preAccidental);
            const double yTop = pen.y(c.prePosition) - (0.5 + kGhostPadSp) * kSp;
            const double yBottom = pen.y(c.prePosition) + (0.5 + kGhostPadSp) * kSp;
            appendParentheses(*target.out, target.unit, ox + c.preParenLeft, ox + c.preParenRight, yTop, yBottom,
                              kPreParenBulgeSp * kSp, kPreParenThickSp * kSp);
        }
        chain.push_back({ox + main.headLeft + 0.5 * main.headWidth, main.position});
        std::size_t head = 0;
        for (const StdCurveNode& node : c.nodes)
        {
            if (!node.head)
            {
                chain.push_back({nextX, node.position});
                continue;
            }
            const double minCentre = ox + curveHeadMinCentre(c.rightBase, head);
            const double fromEnd = limit - 0.5 * w - extension - static_cast<double>(heads - 1 - head) * kCurveStepSp * kSp;
            const double centre = std::max(minCentre, fromEnd);
            emitSmallHead(pen, centre - 0.5 * w, node.position, node.accidental);
            chain.push_back({centre, node.position});
            ++head;
        }

        // The line: from each head over a roof to the next one, on the side opposite the stem.
        for (std::size_t k = 0; k + 1 < chain.size(); ++k)
        {
            const Point& a = chain[k];
            const Point& b = chain[k + 1];
            const double ya = pen.y(a.position);
            const double yb = pen.y(b.position);
            const double startX = a.x + kCurveStartDxSp * kSp;
            const double startY = ya + sideSign * kCurveStartOffSp * kSp;
            const double endX = std::max(b.x + kCurveEndDxSp * kSp, startX + 0.3 * kSp);
            const double endY = yb + sideSign * kCurveEndOffSp * kSp;
            const double lengthSp = (endX - startX) / kSp;
            const double apexSp = curveApexSp(spOf(a.position), spOf(b.position), c.above, lengthSp);
            const bool toward = c.above ? b.position > a.position : b.position < a.position;
            const double apexX = startX + (toward ? 0.5 : 0.4) * (endX - startX);
            Path line;
            line.thickness = static_cast<float>(kCurveLineThick * target.unit);
            pen.moveTo(line, startX, startY);
            pen.lineTo(line, apexX, pen.y(2.0 * apexSp));
            pen.lineTo(line, endX, endY);
            target.out->emplace_back(std::move(line));
        }
    }
}

} // namespace

// ---------------------------------------------------------------------------------------------
// Header
// ---------------------------------------------------------------------------------------------

double stdHeaderWidth(Clef clef, int keyCount, bool percussion)
{
    if (percussion) // (the percussion clef, no key signature)
        return kClefPad + static_cast<double>(smufl::kUnpitchedPercussionClef1Box.advance) * kSp + kClefPad;
    double width = kClefPad + static_cast<double>(clefBoxOf(clef).advance) * kSp + kClefPad;
    if (keyCount != 0)
        width += keyWidth(keyCount) + kKeyEndPad - kClefPad * 0.5;
    return width;
}

double stdClefChangeWidth(Clef clef)
{
    return static_cast<double>(clefBoxOf(clef).advance) * kSp * kChangeClefScale + 2.0 * kChangePad;
}

double stdKeyChangeWidth(int previousCount, int newCount)
{
    const int count = std::abs(std::clamp(newCount, -7, 7));
    const std::size_t naturals = keyCancellationNaturals(previousCount, newCount, Clef::G2).size();
    if (count == 0 && naturals == 0)
        return 0.0;
    return static_cast<double>(naturals) * signAdvance(AccidentalKind::Natural) + keyWidth(newCount) + 2.0 * kChangePad;
}

void emitStdStaff(const StdTarget& target, double staffLeft, double staffRight, Clef clef, int keyCount, bool percussion)
{
    const Pen pen{target};
    const double thickness = static_cast<double>(smufl::kStaffLineThickness) * kSp;
    for (int k = 0; k < kStaffLineCount; ++k)
    {
        const double y = target.staffTop + static_cast<double>(k) * kSp;
        pen.line(staffLeft, y, staffRight, y, thickness);
    }
    const double thin = smufl::kThinBarlineThickness;
    pen.line(staffLeft + thin * 0.5, target.staffTop, staffLeft + thin * 0.5, target.staffTop + kStdStaffHeight, thin);

    if (percussion)
    {
        // The percussion clef is centred on the middle line; a drum staff has no key signature.
        const smufl::GlyphBox& clefBox = smufl::kUnpitchedPercussionClef1Box;
        pen.glyph(smufl::kUnpitchedPercussionClef1, staffLeft + kClefPad - static_cast<double>(clefBox.swX) * kSp,
                  pen.y(static_cast<double>(kMiddleLinePosition)), 4.0 * kSp);
        return;
    }

    // The clef.
    const smufl::GlyphBox& box = clefBoxOf(clef);
    pen.glyph(clefCodepoint(clef), staffLeft + kClefPad - static_cast<double>(box.swX) * kSp, pen.y(clefLine(clef)), 4.0 * kSp);

    // The key signature.
    double x = staffLeft + kClefPad + static_cast<double>(box.advance) * kSp + kClefPad * 0.5;
    for (const KeyAccidental& a : keySignatureAccidentals(keyCount, clef))
    {
        pen.glyph(smufl::kAccidentalCodepoints[static_cast<std::size_t>(accidentalGlyphIndex(a.kind))], x, pen.y(a.position), 4.0 * kSp);
        x += signAdvance(a.kind);
    }
}

void emitStdChanges(const StdTarget& target, double x, const StdBar& bar)
{
    const Pen pen{target};
    double cursor = x;
    if (bar.clefChanged)
    {
        const smufl::GlyphBox& box = clefBoxOf(bar.clef);
        pen.glyph(clefCodepoint(bar.clef), cursor + kChangePad - static_cast<double>(box.swX) * kSp * kChangeClefScale,
                  pen.y(clefLine(bar.clef)), 4.0 * kSp * kChangeClefScale);
        cursor += stdClefChangeWidth(bar.clef);
    }
    if (bar.keyChanged && bar.keyChangeWidth > 0.0)
    {
        cursor += kChangePad;
        for (const KeyAccidental& a : keyCancellationNaturals(bar.previousKeyCount, bar.keyCount, bar.clef))
        {
            pen.glyph(smufl::kAccidentalCodepoints[static_cast<std::size_t>(accidentalGlyphIndex(a.kind))], cursor, pen.y(a.position), 4.0 * kSp);
            cursor += signAdvance(a.kind);
        }
        for (const KeyAccidental& a : keySignatureAccidentals(bar.keyCount, bar.clef))
        {
            pen.glyph(smufl::kAccidentalCodepoints[static_cast<std::size_t>(accidentalGlyphIndex(a.kind))], cursor, pen.y(a.position), 4.0 * kSp);
            cursor += signAdvance(a.kind);
        }
    }
}

// ---------------------------------------------------------------------------------------------
// Notes
// ---------------------------------------------------------------------------------------------

void emitStdBar(const StdTarget& target, const StdBar& bar, const StdBarGeometry& g)
{
    const Pen pen{target};
    const auto onsetX = [&](const StdBeat& beat) -> double
    { return beat.onset < g.onsetX.size() ? g.onsetX[beat.onset] : g.x0; };

    // Stem ends: the beams of a group are lines over the real x positions.
    std::vector<double> ends(bar.beats.size(), 0.0);
    for (std::size_t i = 0; i < bar.beats.size(); ++i)
        ends[i] = bar.beats[i].stemEnd;
    {
        std::vector<double> xs;
        std::vector<int> lows;
        std::vector<int> highs;
        for (const StdBeamGroup& group : bar.beams)
        {
            xs.clear();
            lows.clear();
            highs.clear();
            for (const std::size_t m : group.members)
            {
                xs.push_back(onsetX(bar.beats[m]) + bar.beats[m].stemX);
                lows.push_back(bar.beats[m].lowest);
                highs.push_back(bar.beats[m].highest);
            }
            const auto e = beamStemEnds(group.dir, group.levels, xs, lows, highs, bar.percussion);
            for (std::size_t k = 0; k < group.members.size(); ++k)
                ends[group.members[k]] = e[k];
        }
    }

    // Chords and rests.
    for (std::size_t i = 0; i < bar.beats.size(); ++i)
    {
        const StdBeat& beat = bar.beats[i];
        if (beat.grace != GraceType::None || beat.onset >= g.onsetX.size())
            continue;
        const double ox = g.onsetX[beat.onset];
        if (beat.rest)
        {
            if (restHidden(bar, beat))
                continue;
            const auto& box = smufl::kRestBoxes[static_cast<std::size_t>(beat.restKind)];
            double cx = ox;
            if (beat.wholeBarRest && g.contentRight > g.contentLeft)
                cx = 0.5 * (g.contentLeft + g.contentRight); // a rest of the whole bar is centred in it
            pen.glyph(smufl::kRestCodepoints[static_cast<std::size_t>(beat.restKind)], cx - static_cast<double>(box.centreX()) * kSp,
                      pen.y(restBaseline(bar, beat)), 4.0 * kSp);
            const double half = 0.5 * static_cast<double>(box.width()) * kSp;
            for (int d = 0; d < beat.dots; ++d)
                pen.glyph(smufl::kAugmentationDot, cx + half + (kDotGapSp + kDotStepSp * static_cast<double>(d)) * kSp,
                          pen.y(restDotPosition(bar, beat)), 4.0 * kSp);
            continue;
        }
        emitChord(pen, beat, ox, ends[i], !beat.beamed);
        emitBeatMarks(pen, target, beat, ox, bar.percussion, ends[i]);
        emitTremolo(target, beat, ox, pen.y(ends[i]));
        emitNoteSlides(pen, beat, ox, beat.onset < bar.onsets.size() ? bar.onsets[beat.onset].noteLeft : 0.0);
    }
    emitCurves(pen, target, bar, g);

    // Grace notes: columns left of the main notes, the last grace note nearest.
    {
        std::vector<std::size_t> graces;
        for (std::size_t i = 0; i < bar.beats.size(); ++i)
            if (bar.beats[i].grace != GraceType::None && !bar.beats[i].rest && bar.beats[i].onset < g.onsetX.size())
                graces.push_back(i);
        std::stable_sort(graces.begin(), graces.end(),
                         [&](std::size_t a, std::size_t b) { return bar.beats[a].onset < bar.beats[b].onset; });
        for (std::size_t begin = 0; begin < graces.size();)
        {
            const std::size_t o = bar.beats[graces[begin]].onset;
            std::size_t end = begin;
            while (end < graces.size() && bar.beats[graces[end]].onset == o)
                ++end;
            double edge = g.onsetX[o] - (o < bar.onsets.size() ? bar.onsets[o].leftInk : 0.0) - kGraceGap;
            for (std::size_t k = end; k-- > begin;)
            {
                const StdBeat& beat = bar.beats[graces[k]];
                const double columnLeft = edge - beat.graceColumnWidth;
                emitChord(pen, beat, columnLeft + beat.graceAccWidth, beat.stemEnd, true);
                edge = columnLeft;
            }
            begin = end;
        }
    }

    // Beams.
    for (const StdBeamGroup& group : bar.beams)
    {
        if (group.members.size() < 2)
            continue;
        const bool up = group.dir == StemDirection::Up;
        std::vector<double> xs;
        for (const std::size_t m : group.members)
            xs.push_back(onsetX(bar.beats[m]) + bar.beats[m].stemX);
        const double yFirst = pen.y(ends[group.members.front()]);
        const double yLast = pen.y(ends[group.members.back()]);
        const double xFirst = xs.front();
        const double xLast = xs.back();
        const auto outer = [&](double x)
        { return xLast > xFirst ? yFirst + (yLast - yFirst) * (x - xFirst) / (xLast - xFirst) : yFirst; };
        const auto bar4 = [&](double xa, double xb, int level)
        {
            const double offset = static_cast<double>(level - 1) * kBeamPitch;
            const auto topAt = [&](double x) { return up ? outer(x) + offset : outer(x) - offset - kBeamThick; };
            Path p = pen.fillPath();
            pen.moveTo(p, xa, topAt(xa));
            pen.lineTo(p, xb, topAt(xb));
            pen.lineTo(p, xb, topAt(xb) + kBeamThick);
            pen.lineTo(p, xa, topAt(xa) + kBeamThick);
            pen.close(p);
            target.out->emplace_back(std::move(p));
        };
        const std::size_t count = group.members.size();
        for (int level = 1; level <= group.levels; ++level)
        {
            std::size_t m = 0;
            while (m < count)
            {
                if (bar.beats[group.members[m]].level < level)
                {
                    ++m;
                    continue;
                }
                std::size_t runEnd = m;
                while (runEnd + 1 < count && bar.beats[group.members[runEnd + 1]].level >= level)
                    ++runEnd;
                if (runEnd > m)
                    bar4(xs[m] - kStemThick * 0.5, xs[runEnd] + kStemThick * 0.5, level);
                else
                {
                    const bool toRight = m == 0;
                    const double neighbour = toRight ? xs[m + 1] : xs[m - 1];
                    const double length = std::min(kStubSp * kSp, 0.5 * std::abs(neighbour - xs[m]));
                    if (toRight)
                        bar4(xs[m] - kStemThick * 0.5, xs[m] + length, level);
                    else
                        bar4(xs[m] - length, xs[m] + kStemThick * 0.5, level);
                }
                m = runEnd + 1;
            }
        }
    }

    // Tuplets: a number on the side of the stems, with a bracket unless one beam covers exactly the group.
    for (const StdTuplet& tuplet : bar.tuplets)
    {
        if (tuplet.members.empty())
            continue;
        const StemDirection side = tupletSide(bar, tuplet);
        const bool up = side == StemDirection::Up;
        const double extreme = pen.y(tupletExtreme(bar, tuplet, side, ends));
        const double em = 4.0 * kSp * kTupletScale;
        const std::string digits = std::to_string(tuplet.numerator);
        double width = 0.0;
        double height = 0.0;
        for (const char c : digits)
        {
            const auto& box = smufl::kTupletDigitBoxes[static_cast<std::size_t>(c - '0')];
            width += static_cast<double>(box.advance) * kSp * kTupletScale;
            height = std::max(height, static_cast<double>(box.neY) * kSp * kTupletScale);
        }
        const double xFirst = onsetX(bar.beats[tuplet.members.front()]);
        const double xLast = onsetX(bar.beats[tuplet.members.back()]);
        const double centre = 0.5 * (xFirst + xLast);
        const double baseline = up ? extreme - 0.6 * kSp : extreme + 0.6 * kSp + height;
        double gx = centre - 0.5 * width;
        for (const char c : digits)
        {
            const auto digit = static_cast<std::size_t>(c - '0');
            pen.glyph(smufl::kTuplet0 + static_cast<std::uint32_t>(digit), gx, baseline, em);
            gx += static_cast<double>(smufl::kTupletDigitBoxes[digit].advance) * kSp * kTupletScale;
        }
        // GP8 draws the bracket with the number even when one beam covers the group.
        {
            const double yLine = baseline - 0.5 * height;
            const double left = xFirst - 0.25;
            const double right = xLast + 0.25;
            const double gap = 0.5 * width + 0.25;
            const double hook = up ? 0.5 * kSp : -0.5 * kSp; // towards the notes
            const double thick = static_cast<double>(smufl::kTupletBracketThickness) * kSp;
            if (centre - gap > left && centre + gap < right)
            {
                pen.line(left, yLine + hook, left, yLine, thick);
                pen.line(left, yLine, centre - gap, yLine, thick);
                pen.line(centre + gap, yLine, right, yLine, thick);
                pen.line(right, yLine + hook, right, yLine, thick);
            }
        }
    }
}

// ---------------------------------------------------------------------------------------------
// Ties, slurs and slides
// ---------------------------------------------------------------------------------------------

std::size_t stdSpanCost(StdSpanKind kind, bool letter) noexcept
{
    switch (kind)
    {
    case StdSpanKind::HammerPull:
        return letter ? 3 : 1;
    case StdSpanKind::LegatoSlide:
        return 4; // line, slur and the label "sl." (box and text)
    case StdSpanKind::Slide:
        return 3; // line and the label
    case StdSpanKind::Tie:
        break;
    }
    return 1;
}

std::size_t stdIncomingSpanCost(StdSpanKind kind) noexcept
{
    return kind == StdSpanKind::LegatoSlide ? 2 : 1;
}

std::size_t stdDrawnCost(const StdSpan& span, bool letter) noexcept
{
    if (span.mergedHead)
        return 1; // the line of the slide
    if (span.mergedTail)
        return stdSpanCost(StdSpanKind::HammerPull, letter) + 2; // the arc, the letter, and the label "sl." (box and text)
    return stdSpanCost(span.kind, letter);
}

namespace
{

struct HeadBox
{
    double left = 0.0;
    double right = 0.0;
    double y = 0.0; // page y (u) of the centre
    bool ok = false;
};

HeadBox headOf(const Pen& pen, const StdBar& bar, const StdBarGeometry& g, const StdBeat& beat, std::size_t note)
{
    if (beat.onset >= g.onsetX.size() || note >= beat.notes.size())
        return {};
    const StdNote& n = beat.notes[note];
    const double ox = g.onsetX[beat.onset];
    (void) bar;
    return {ox + n.headLeft, ox + n.headLeft + n.headWidth, pen.y(n.position), true};
}

constexpr double kSlurClearance = 0.4;  // u, between the top of a slur and the letter over it

/** The bulge (u) of the slur of a hammer-on, a pull-off or a legato slide over a distance of `length` u. */
double slurBulge(double length) noexcept
{
    return std::clamp(0.35 * kSp + 0.03 * length, 0.35 * kSp, 0.9 * kSp);
}

/**
 * `mergedFrom`: the head of the legato slide whose arc the hammer-on / pull-off draws (StdSpan::mergedTail), when it is in view.
 * `originBar` gives the heads that the arc has to clear (spanArcHeadSp).
 */
void drawSpan(const Pen& pen, const StdSpan& span, const StdBar& originBar, const StdBeat& originBeat, const HeadBox& from,
              const HeadBox* to, double xStart, double xEnd, bool pieceStart, bool pieceEnd, const HeadBox* mergedFrom = nullptr)
{
    const bool down = span.down;
    const double sign = down ? 1.0 : -1.0;
    double slurApex = 1.0e9; // page y (u) of the top of the slur above the heads, when there is one
    const double yFrom = from.ok ? from.y : 0.0;
    const double yTo = to != nullptr && to->ok ? to->y : yFrom;
    (void) originBeat;

    const auto arc = [&](double xa, double xb, double yBase, double minBulge, double maxBulge, double perLength)
    {
        const double length = xb - xa;
        const double bulge = std::clamp(minBulge + perLength * length, minBulge, maxBulge);
        pen.crescent(xa, xb, yBase, bulge, 0.22 * kSp, down);
        return bulge;
    };
    const auto labelAt = [&](const std::string& s, double x, double baseline, double boxWidth)
    {
        pen.knockout(x - 0.5 * boxWidth, baseline - 0.75 * kLabelFontSize, boxWidth, 0.85 * kLabelFontSize);
        pen.text(s, x, baseline, kLabelFontSize, techniqueRoleFor(s), TextAlign::Centre);
    };

    switch (span.kind)
    {
    case StdSpanKind::Tie:
    {
        const double xa = xStart;
        const double xb = xEnd;
        if (xb - xa <= 0.15)
            return; // (a tie is never shorter in practice: the engine keeps room for it)
        const double yBase = yFrom + sign * 0.35 * kSp;
        // A tie whose notes are at different heights (the clef changed between them: the same pitch is written elsewhere on the
        // staff) runs from the first head to the second one as it is written, over the clef.
        const double yBaseTo = yTo + sign * 0.35 * kSp;
        const double length = std::hypot(xb - xa, yBaseTo - yBase);
        const double bulge = std::clamp(0.3 * kSp + 0.025 * length + 0.1 * kSp * span.tieRank, 0.35 * kSp, 0.8 * kSp);
        pen.crescentBetween(xa, yBase, xb, yBaseTo, bulge, 0.22 * kSp, down);
        break;
    }
    case StdSpanKind::HammerPull:
    case StdSpanKind::LegatoSlide:
    {
        // The arc of a legato slide that a hammer-on / pull-off continues is drawn by the hammer-on / pull-off.
        if (span.mergedHead)
            break;
        // A slur between the noteheads, on the side of the arc: starts and ends over the middle of the heads.
        const bool joined = span.mergedTail && pieceStart && mergedFrom != nullptr && mergedFrom->ok && from.ok;
        const double xa = joined ? 0.5 * (mergedFrom->left + mergedFrom->right)
                                 : (pieceStart && from.ok ? 0.5 * (from.left + from.right) : xStart);
        const double xb = pieceEnd && to != nullptr && to->ok ? 0.5 * (to->left + to->right) : xEnd;
        if (xb - xa <= 0.4)
            break;
        // The arc over a slide and a hammer-on clears the highest head of the three (the one over which it passes).
        const double yHeads = joined ? pen.y(2.0 * spanArcHeadSp(originBar, span, !down)) : yFrom;
        const double yBase = yHeads + sign * (0.5 + 0.3) * kSp;
        const double bulge = arc(xa, xb, yBase, 0.35 * kSp, 0.9 * kSp, 0.03);
        if (!down)
            slurApex = yBase - bulge;
        const bool letter = span.kind == StdSpanKind::HammerPull && kStdSlurLetters && pieceStart && span.originFret != span.destFret;
        // Both labels of a shared arc stand over their parts of it, at one height.
        const double xMiddle = joined ? 0.5 * (from.left + from.right) : 0.0;
        if (letter)
        {
            const std::string text = span.destFret > span.originFret ? "H" : "P";
            const double mid = joined ? 0.5 * (xMiddle + xb) : 0.5 * (xa + xb);
            // The letter clears the apex of the slur by 0.4 u.
            const double baseline = down ? yBase + bulge + kSlurClearance + 0.7 * kLabelFontSize : yBase - bulge - kSlurClearance;
            labelAt(text, mid, baseline, 0.8);
        }
        if (joined)
        {
            const double heads = pen.y(2.0 * spanArcHeadSp(originBar, span, true)); // (the highest head: "sl." is above the heads)
            const double baseline = (down ? heads - 0.5 * kSp : slurApex) - kSlurClearance;
            labelAt("sl.", 0.5 * (xa + xMiddle), baseline, 1.1);
        }
        break;
    }
    case StdSpanKind::Slide:
        break;
    }

    if (span.kind == StdSpanKind::Slide || span.kind == StdSpanKind::LegatoSlide)
    {
        const double xa = from.ok && pieceStart ? from.right + kSlideGap : xStart;
        const double xb = to != nullptr && to->ok && pieceEnd ? to->left - kSlideGap : xEnd;
        if (xb - xa <= 0.3)
            return;
        double ya = yFrom;
        double yb = yTo;
        if (to == nullptr || !to->ok || std::abs(yTo - yFrom) < 1.0e-6)
        {
            // Same place or the end is not in this system: slope by the fret, like the tab.
            ya = yFrom;
            yb = yFrom;
            if (span.destFret > span.originFret)
            {
                ya = yFrom + 0.3 * kSp;
                yb = yFrom - 0.3 * kSp;
            }
            else if (span.destFret < span.originFret)
            {
                ya = yFrom - 0.3 * kSp;
                yb = yFrom + 0.3 * kSp;
            }
        }
        pen.line(xa, ya, xb, yb, 0.14);
        if (pieceStart && span.slideOnArc && !down)
        {
            // On the note of a hammer-on / pull-off: over its slur, above the letter if it has one.
            const double slurA = from.ok ? 0.5 * (from.left + from.right) : xStart;
            const double slurB = to != nullptr && to->ok && pieceEnd ? 0.5 * (to->left + to->right) : xEnd;
            const double apex = yFrom - (0.5 + 0.3) * kSp - slurBulge(slurB - slurA);
            const bool letter = kStdSlurLetters && span.originFret != span.destFret;
            const double baseline = apex - kSlurClearance - (letter ? kLabelStepSp * kSp : 0.0);
            labelAt("sl.", 0.5 * (slurA + slurB), baseline, 1.1);
        }
        else if (pieceStart && !span.mergedHead)
        {
            // The label "sl." above the heads (and above the slur of a legato slide).
            const double above = std::min(slurApex, std::min(yFrom, yTo) - 0.5 * kSp);
            labelAt("sl.", 0.5 * (xa + xb), above - 0.4, 1.1);
        }
    }
}

} // namespace

void emitStdSpans(const StdTarget& target, const StdSystemView& view, std::size_t k, const StdBudget& budget)
{
    const Pen pen{target};
    const StdBar& bar = *view.bars[k];
    const StdBarGeometry& g = *view.geoms[k];
    for (const StdSpan& span : bar.spans)
    {
        if (span.beat >= bar.beats.size())
            continue;
        const StdBeat& beat = bar.beats[span.beat];
        const HeadBox from = headOf(pen, bar, g, beat, span.note);
        if (!from.ok)
            continue;
        const std::size_t destBar = k + (span.destNextBar ? 1 : 0);
        const bool letter = span.kind == StdSpanKind::HammerPull && kStdSlurLetters && span.originFret != span.destFret;
        const std::size_t cost = stdDrawnCost(span, letter);
        // The head of the legato slide that shares the arc (it is in this bar, before this beat).
        HeadBox joinedFrom;
        if (span.mergedTail)
            joinedFrom = span.mergedFromBeat < bar.beats.size() ? headOf(pen, bar, g, bar.beats[span.mergedFromBeat], span.mergedFromNote)
                                                                : HeadBox{};
        if (destBar < view.bars.size())
        {
            const StdBeat* destBeat = findStdBeat(*view.bars[destBar], span.voice, span.destStart);
            if (destBeat == nullptr || span.destNoteIndex < 0 || static_cast<std::size_t>(span.destNoteIndex) >= destBeat->notes.size())
                continue;
            const HeadBox to = headOf(pen, *view.bars[destBar], *view.geoms[destBar], *destBeat, static_cast<std::size_t>(span.destNoteIndex));
            if (!to.ok || !budget(k, cost))
                continue;
            drawSpan(pen, span, bar, beat, from, &to, from.right + kTieGap, to.left - kTieGap, true, true, &joinedFrom);
        }
        else if (span.destNextBar)
        {
            // The destination is in a later system: draw up to the right edge of this one.
            if (!budget(k, cost))
                continue;
            drawSpan(pen, span, bar, beat, from, nullptr, from.right + kTieGap, view.systemEnd - 0.2, true, false, &joinedFrom);
        }
    }
}

void emitStdIncomingSpans(const StdTarget& target, const StdSystemView& view, const StdBudget& budget)
{
    if (view.previousBar == nullptr || view.bars.empty())
        return;
    const Pen pen{target};
    const StdBar& first = *view.bars.front();
    const StdBarGeometry& g = *view.geoms.front();
    for (const StdSpan& span : view.previousBar->spans)
    {
        if (!span.destNextBar)
            continue;
        const StdBeat* destBeat = findStdBeat(first, span.voice, span.destStart);
        if (destBeat == nullptr || span.destNoteIndex < 0 || static_cast<std::size_t>(span.destNoteIndex) >= destBeat->notes.size())
            continue;
        const HeadBox to = headOf(pen, first, g, *destBeat, static_cast<std::size_t>(span.destNoteIndex));
        if (!to.ok || !budget(0, stdIncomingSpanCost(span.kind)))
            continue;
        // The piece before the break has the same side; its y is that of the destination head.
        const StdBeat& originBeat = view.previousBar->beats[std::min(span.beat, view.previousBar->beats.size() - 1)];
        // The piece starts after the header and the time signature (the engine keeps room for it before the first onset).
        constexpr double kMinPiece = 0.8;
        const double xEnd = to.left - kTieGap;
        const double xStart = std::max(g.x0 + 0.1, std::min(g.contentLeft + 0.1, xEnd - kMinPiece));
        HeadBox from = to;
        from.left = from.right = xStart;
        StdSpan piece = span;
        drawSpan(pen, piece, *view.previousBar, originBeat, from, &to, xStart, xEnd, false, true);
    }
}

} // namespace tss::core
