// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/BeamGrouping.h"
#include "core/layout/SmuflMetrics.h"
#include "core/layout/StandardStaff.h"
#include "core/layout/StandardStaffInternal.h"
#include "core/layout/TechniqueSpans.h"
#include "core/layout/TupletGrouping.h"
#include "core/notation/PercussionStaff.h"
#include "core/notation/StaffBarAnalysis.h"
#include "core/notation/StaffPosition.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numeric>
#include <optional>

namespace tss::core
{

namespace stdimpl
{

std::vector<double> beamStemEnds(StemDirection dir, int levels, std::span<const double> t, std::span<const int> lows,
                                 std::span<const int> highs, bool flat)
{
    const std::size_t n = t.size();
    std::vector<double> ends(n, static_cast<double>(kMiddleLinePosition));
    if (n == 0 || lows.size() != n || highs.size() != n)
        return ends;
    const bool up = dir == StemDirection::Up;
    const double length = kStemSteps + kExtraFlagSteps * static_cast<double>(std::max(0, levels - 2));
    // The stem ends the standard length from the head; the middle line is a limit that only moves the whole beam (so that
    // far ledger notes still give a slanted beam that follows the interval).
    std::vector<double> raw(n);
    std::vector<double> natural(n);
    for (std::size_t i = 0; i < n; ++i)
    {
        raw[i] = up ? static_cast<double>(highs[i]) + length : static_cast<double>(lows[i]) - length;
        natural[i] = up ? std::max(raw[i], static_cast<double>(kMiddleLinePosition))
                        : std::min(raw[i], static_cast<double>(kMiddleLinePosition));
    }

    const double span = t[n - 1] - t[0];
    const auto fraction = [&](std::size_t i) { return span > 1.0e-9 ? std::clamp((t[i] - t[0]) / span, 0.0, 1.0) : 0.0; };
    const double cap = std::min(kMaxBeamRiseSteps, kBeamRisePerGap * static_cast<double>(n - 1));
    // The slope follows the interval from the first to the last note; a group whose inner notes are more extreme than
    // both ends (concave) is flat.
    double rise = flat ? 0.0 : std::clamp(raw[n - 1] - raw[0], -cap, cap);
    for (std::size_t i = 1; i + 1 < n; ++i)
    {
        const bool beyond = up ? highs[i] > std::max(highs[0], highs[n - 1]) : lows[i] < std::min(lows[0], lows[n - 1]);
        if (beyond)
            rise = 0.0;
    }

    double origin = natural[0] - rise * fraction(0);
    for (std::size_t i = 0; i < n; ++i)
    {
        const double needed = natural[i] - rise * fraction(i);
        origin = up ? std::max(origin, needed) : std::min(origin, needed);
    }
    for (std::size_t i = 0; i < n; ++i)
        ends[i] = origin + rise * fraction(i);
    return ends;
}

StemDirection tupletSide(const StdBar& bar, const StdTuplet& tuplet) noexcept
{
    for (const std::size_t m : tuplet.members)
        if (m < bar.beats.size() && bar.beats[m].hasStem)
            return bar.beats[m].stem;
    return StemDirection::Up;
}

double tupletExtreme(const StdBar& bar, const StdTuplet& tuplet, StemDirection side, std::span<const double> ends) noexcept
{
    const bool up = side == StemDirection::Up;
    double extreme = up ? 8.0 : 0.0; // the staff itself
    for (const std::size_t m : tuplet.members)
    {
        if (m >= bar.beats.size())
            continue;
        const StdBeat& beat = bar.beats[m];
        double value = 0.0;
        if (beat.rest)
        {
            const int base = restBaseline(bar, beat);
            const auto& box = smufl::kRestBoxes[static_cast<std::size_t>(beat.restKind)];
            value = up ? static_cast<double>(base) + 2.0 * static_cast<double>(box.neY)
                       : static_cast<double>(base) + 2.0 * static_cast<double>(box.swY);
        }
        else
        {
            value = up ? static_cast<double>(beat.highest) + 1.0 : static_cast<double>(beat.lowest) - 1.0;
            if (beat.hasStem && m < ends.size())
                value = up ? std::max(value, ends[m]) : std::min(value, ends[m]);
            if (bar.percussion)
            {
                // The accents and the technique symbols of a drum staff stand beyond the stems: the number and the bracket clear them.
                ArticSymbol symbols[4];
                const std::size_t symbolCount = articulationSymbols(beat, symbols, true, m < ends.size() ? ends[m] : std::numeric_limits<double>::quiet_NaN());
                for (std::size_t k = 0; k < symbolCount; ++k)
                    value = up ? std::max(value, 2.0 * symbols[k].top) : std::min(value, 2.0 * symbols[k].bottom);
                // ... and so do the technique symbols on the side of the bracket.
                for (std::size_t k = 0; k < beat.techCount; ++k)
                {
                    const StdTechMark& mark = beat.techMarks[k];
                    if (up && mark.bottom >= 4.0)
                        value = std::max(value, 2.0 * mark.top);
                    else if (!up && mark.top <= 0.0)
                        value = std::min(value, 2.0 * mark.bottom);
                }
            }
        }
        extreme = up ? std::max(extreme, value) : std::min(extreme, value);
    }
    return extreme;
}

const StdBeat* findStdBeat(const StdBar& bar, int voice, const Rational& start) noexcept
{
    const auto it = std::lower_bound(bar.beats.begin(), bar.beats.end(), std::pair<int, Rational>(voice, start),
                                     [](const StdBeat& b, const std::pair<int, Rational>& key)
                                     { return b.voice != key.first ? b.voice < key.first : b.start < key.second; });
    for (auto p = it; p != bar.beats.end() && p->voice == voice && p->start == start; ++p)
        if (p->grace == GraceType::None)
            return &*p;
    return nullptr;
}

int restBaseline(const StdBar& bar, const StdBeat& beat) noexcept
{
    // (a rest's stem is the direction of its voice; a drum staff keeps the rests of its first voice where a single voice has them)
    return restBaselinePosition(beat.restKind, beat.stem, bar.multiVoice && !bar.percussion);
}

std::size_t ghostRuns(const StdBeat& beat, GhostRun (&out)[kMaxGhostRuns])
{
    if (!beat.ghost || beat.notes.empty())
        return 0;
    const bool all = std::all_of(beat.notes.begin(), beat.notes.end(), [](const StdNote& n) { return n.ghost; });
    if (all)
    {
        GhostRun run;
        run.low = beat.ghostLow;
        run.high = beat.ghostHigh;
        run.left = 1.0e9;
        run.right = -1.0e9;
        for (const StdNote& n : beat.notes)
        {
            run.left = std::min(run.left, n.headLeft);
            run.right = std::max(run.right, n.headLeft + n.headWidth);
        }
        if (beat.hasStem)
        {
            run.left = std::min(run.left, beat.stemX - kStemThick * 0.5);
            run.right = std::max(run.right, beat.stemX + kStemThick * 0.5);
        }
        out[0] = run;
        return 1;
    }
    std::vector<const StdNote*> order;
    order.reserve(beat.notes.size());
    for (const StdNote& n : beat.notes)
        order.push_back(&n);
    std::stable_sort(order.begin(), order.end(), [](const StdNote* a, const StdNote* b) { return a->position > b->position; });
    std::size_t count = 0;
    for (std::size_t i = 0; i < order.size() && count < kMaxGhostRuns; ++i)
    {
        if (!order[i]->ghost)
            continue;
        GhostRun run;
        run.high = run.low = order[i]->position;
        run.left = order[i]->headLeft;
        run.right = order[i]->headLeft + order[i]->headWidth;
        for (; i + 1 < order.size() && order[i + 1]->ghost; ++i)
        {
            run.low = order[i + 1]->position;
            run.left = std::min(run.left, order[i + 1]->headLeft);
            run.right = std::max(run.right, order[i + 1]->headLeft + order[i + 1]->headWidth);
        }
        out[count++] = run;
    }
    return count;
}

double curveHeadWidth() noexcept
{
    return static_cast<double>(noteheadMetrics(NoteheadKind::Black, NoteheadStyle::Normal).box.width()) * kSp * kCurveHeadScale;
}

double curveApexSp(double yA, double yB, bool above, double lengthSp) noexcept
{
    const double toward = above ? 1.0 : -1.0;
    const bool goesToward = above ? yB > yA + 1.0e-9 : yB < yA - 1.0e-9;
    if (goesToward)
        return yB + toward * kCurveTowardSp;
    const double away = std::clamp(0.8 + 0.08 * (std::isfinite(lengthSp) ? lengthSp : 0.0), kCurveAwayMinSp, kCurveAwayMaxSp);
    return yA + toward * away;
}

double curveHeadMinCentre(double mainRight, std::size_t index) noexcept
{
    return mainRight + kCurveFirstGapSp * kSp + 0.5 * curveHeadWidth() + static_cast<double>(index) * kCurveStepSp * kSp;
}

std::size_t articulationSymbols(const StdBeat& beat, ArticSymbol (&out)[4], bool percussion, double stemEnd) noexcept
{
    if (beat.articulations == 0 || beat.rest || beat.notes.empty() || beat.grace != GraceType::None)
        return 0;
    const bool above = beat.stem == StemDirection::Down; // opposite the stem
    // The extreme head on a side (the highest when `up`) is what the symbols of that side are centred over.
    const auto outerOf = [&](bool up)
    {
        const StdNote* outer = &beat.notes.front();
        for (const StdNote& n : beat.notes)
            if (up ? n.position > outer->position : n.position < outer->position)
                outer = &n;
        return outer;
    };
    const StdNote* outer = outerOf(above);
    const double centre = outer->headLeft + 0.5 * outer->headWidth;
    double edge = spOf(outer->position) + (above ? 0.5 + kArticGapSp : -0.5 - kArticGapSp); // staff spaces above the bottom line
    // A drum staff with a stem: the accent and the marcato are beyond the end of the stem, on the side the stem points to.
    const bool onStemSide = percussion && beat.hasStem;
    const bool stemUp = beat.stem == StemDirection::Up;
    const StdNote* stemOuter = onStemSide ? outerOf(stemUp) : outer;
    const double stemCentre = stemOuter->headLeft + 0.5 * stemOuter->headWidth;
    double stemEdge = spOf(std::isnan(stemEnd) ? beat.stemEnd : stemEnd) + (stemUp ? kStemAccentGapSp : -kStemAccentGapSp);

    struct Entry
    {
        std::uint8_t bit;
        bool outside; // accents lie outside the staff
        std::uint32_t codeAbove;
        std::uint32_t codeBelow;
        const smufl::GlyphBox* boxAbove;
        const smufl::GlyphBox* boxBelow;
    };
    static const Entry kEntries[4] = {
        {StdArtic::kStaccato, false, smufl::kArticStaccatoAbove, smufl::kArticStaccatoBelow, &smufl::kArticStaccatoAboveBox,
         &smufl::kArticStaccatoBelowBox},
        {StdArtic::kTenuto, false, smufl::kArticTenutoAbove, smufl::kArticTenutoBelow, &smufl::kArticTenutoAboveBox,
         &smufl::kArticTenutoBelowBox},
        {StdArtic::kAccent, true, smufl::kArticAccentAbove, smufl::kArticAccentBelow, &smufl::kArticAccentAboveBox,
         &smufl::kArticAccentBelowBox},
        {StdArtic::kHeavyAccent, true, smufl::kArticMarcatoAbove, smufl::kArticMarcatoBelow, &smufl::kArticMarcatoAboveBox,
         &smufl::kArticMarcatoBelowBox}};
    std::size_t count = 0;
    for (const Entry& e : kEntries)
    {
        if ((beat.articulations & e.bit) == 0)
            continue;
        ArticSymbol& symbol = out[count++];
        if (onStemSide && e.outside)
        {
            // (accents are the entries that lie outside the staff: kAccent, kHeavyAccent)
            const smufl::GlyphBox& stemBox = stemUp ? *e.boxAbove : *e.boxBelow;
            symbol.codepoint = stemUp ? e.codeAbove : e.codeBelow;
            symbol.x = stemCentre - 0.5 * static_cast<double>(stemBox.advance) * kSp;
            symbol.yBaseline = stemEdge;
            symbol.top = stemEdge + static_cast<double>(stemBox.neY);
            symbol.bottom = stemEdge + static_cast<double>(stemBox.swY);
            stemEdge = stemUp ? symbol.top + kArticStepSp : symbol.bottom - kArticStepSp;
            continue;
        }
        const smufl::GlyphBox& box = above ? *e.boxAbove : *e.boxBelow;
        symbol.codepoint = above ? e.codeAbove : e.codeBelow;
        symbol.x = centre - 0.5 * static_cast<double>(box.advance) * kSp;
        if (above)
        {
            const double base = e.outside ? std::max(edge + 0.1, kArticOutsideSp + 4.0) : edge; // 4.0: the top line
            symbol.yBaseline = base;
            symbol.bottom = base + static_cast<double>(box.swY);
            symbol.top = base + static_cast<double>(box.neY);
            edge = symbol.top + kArticStepSp;
        }
        else
        {
            const double base = e.outside ? std::min(edge - 0.1, -kArticOutsideSp) : edge; // 0.0: the bottom line
            symbol.yBaseline = base;
            symbol.top = base + static_cast<double>(box.neY);
            symbol.bottom = base + static_cast<double>(box.swY);
            edge = symbol.bottom - kArticStepSp;
        }
    }
    return count;
}

void placeDrumTechniques(StdBar& bar, const Track& track)
{
    if (!bar.percussion)
        return;
    // The ink of every onset on both sides (staff spaces above the bottom line): what a mark has to clear.
    struct Reach
    {
        double top = 4.0 + kTechniqueStaffGapSp;
        double bottom = -kTechniqueStaffGapSp;
    };
    std::vector<Reach> reach(bar.onsets.size());
    for (const StdBeat& beat : bar.beats)
    {
        if (beat.rest || beat.notes.empty() || beat.grace != GraceType::None || beat.onset >= reach.size())
            continue;
        Reach& r = reach[beat.onset];
        for (const StdNote& n : beat.notes)
        {
            r.top = std::max(r.top, spOf(n.position) + 0.5 + kTechniqueHeadGapSp);
            r.bottom = std::min(r.bottom, spOf(n.position) - 0.5 - kTechniqueHeadGapSp);
        }
        if (beat.hasStem)
        {
            if (beat.stem == StemDirection::Up)
                r.top = std::max(r.top, spOf(beat.stemEnd) + kTechniqueStemGapSp);
            else
                r.bottom = std::min(r.bottom, spOf(beat.stemEnd) - kTechniqueStemGapSp);
        }
        ArticSymbol symbols[4];
        const std::size_t symbolCount = articulationSymbols(beat, symbols, true);
        for (std::size_t k = 0; k < symbolCount; ++k)
        {
            r.top = std::max(r.top, symbols[k].top + kTechniqueStepSp);
            r.bottom = std::min(r.bottom, symbols[k].bottom - kTechniqueStepSp);
        }
    }

    struct Candidate
    {
        int articulation = 0;
        std::size_t note = 0;
        DrumTechniqueSymbol symbol = DrumTechniqueSymbol::None;
        bool above = false;
    };
    for (StdBeat& beat : bar.beats)
    {
        beat.techCount = 0;
        if (beat.rest || beat.notes.empty() || beat.grace != GraceType::None || beat.onset >= reach.size())
            continue;
        std::vector<Candidate> found;
        for (std::size_t i = 0; i < beat.notes.size(); ++i)
        {
            const StdNote& n = beat.notes[i];
            if (n.extra || n.shared || n.articulation < 0 || static_cast<std::size_t>(n.articulation) >= track.drumKit.size())
                continue;
            const DrumArticulation& art = track.drumKit[static_cast<std::size_t>(n.articulation)];
            if (art.technique == DrumTechniqueSymbol::None || art.technique == DrumTechniqueSymbol::Parenthesis)
                continue;
            Candidate c;
            c.articulation = n.articulation;
            c.note = i;
            c.symbol = art.technique;
            if (art.placement == DrumTechniquePlacement::Above)
                c.above = true;
            else if (art.placement == DrumTechniquePlacement::Below)
                c.above = false;
            else
                c.above = beat.stem == StemDirection::Down; // opposite the stem
            found.push_back(c);
        }
        std::stable_sort(found.begin(), found.end(), [](const Candidate& a, const Candidate& b) { return a.articulation < b.articulation; });
        // (the heads and stem of the beat itself are in the reach of its onset; the marks of the voices before it too: the beats
        // are in the order of the voices, and a later voice stacks beyond the marks of an earlier one at the same onset)
        double& above = reach[beat.onset].top;
        double& below = reach[beat.onset].bottom;
        std::vector<Candidate> kept;
        for (const Candidate& c : found)
        {
            if (kept.size() >= kMaxDrumTechniqueMarks)
                break;
            const bool duplicate = std::any_of(kept.begin(), kept.end(),
                                               [&](const Candidate& k) { return k.symbol == c.symbol && k.above == c.above; });
            if (!duplicate)
                kept.push_back(c);
        }
        for (const Candidate& c : kept)
        {
            std::uint32_t code = 0;
            const smufl::GlyphBox* box = nullptr;
            switch (c.symbol)
            {
                case DrumTechniqueSymbol::EdgeOfCymbal:
                    code = smufl::kPictEdgeOfCymbal;
                    box = &smufl::kPictEdgeOfCymbalBox;
                    break;
                case DrumTechniqueSymbol::StaccatoAbove:
                    code = c.above ? smufl::kArticStaccatoAbove : smufl::kArticStaccatoBelow;
                    box = c.above ? &smufl::kArticStaccatoAboveBox : &smufl::kArticStaccatoBelowBox;
                    break;
                case DrumTechniqueSymbol::Golpe:
                    code = smufl::kGuitarGolpe;
                    box = &smufl::kGuitarGolpeBox;
                    break;
                case DrumTechniqueSymbol::UpBow:
                    code = smufl::kStringsUpBow;
                    box = &smufl::kStringsUpBowBox;
                    break;
                case DrumTechniqueSymbol::DownBow:
                    code = smufl::kStringsDownBow;
                    box = &smufl::kStringsDownBowBox;
                    break;
                case DrumTechniqueSymbol::None:
                case DrumTechniqueSymbol::Parenthesis:
                    break;
            }
            if (box == nullptr)
                continue;
            const StdNote& n = beat.notes[c.note];
            const double s = kTechniqueScale;
            StdTechMark& mark = beat.techMarks[beat.techCount++];
            mark.codepoint = code;
            mark.scale = s;
            mark.x = n.headLeft + 0.5 * n.headWidth - 0.5 * static_cast<double>(box->advance) * s * kSp;
            if (c.above)
            {
                mark.yBaseline = above - static_cast<double>(box->swY) * s;
                mark.bottom = above;
                mark.top = above + static_cast<double>(box->neY - box->swY) * s;
                above = mark.top + kTechniqueStepSp;
            }
            else
            {
                mark.yBaseline = below - static_cast<double>(box->neY) * s;
                mark.top = below;
                mark.bottom = below - static_cast<double>(box->neY - box->swY) * s;
                below = mark.bottom - kTechniqueStepSp;
            }
        }
    }
}

void strokeSpan(const StdBeat& beat, double& yTop, double& yBottom) noexcept
{
    yTop = spOf(beat.highest) + 0.5 + 0.3;
    yBottom = spOf(beat.lowest) - 0.5 - 0.3;
    const double minimum = 2.4; // room for the arrow head and a piece of the line
    if (yTop - yBottom < minimum)
    {
        const double middle = 0.5 * (yTop + yBottom);
        yTop = middle + 0.5 * minimum;
        yBottom = middle - 0.5 * minimum;
    }
}

double spanArcHeadSp(const StdBar& bar, const StdSpan& span, bool up) noexcept
{
    double best = up ? -1.0e9 : 1.0e9;
    bool any = false;
    const auto pick = [&](std::size_t beat, std::size_t note)
    {
        if (beat >= bar.beats.size() || note >= bar.beats[beat].notes.size())
            return;
        const double y = spOf(bar.beats[beat].notes[note].position);
        best = up ? std::max(best, y) : std::min(best, y);
        any = true;
    };
    pick(span.beat, span.note);
    if (span.mergedTail)
    {
        pick(span.mergedFromBeat, span.mergedFromNote);
        if (!span.destNextBar && span.destNoteIndex >= 0)
            if (const StdBeat* destination = findStdBeat(bar, span.voice, span.destStart))
                pick(static_cast<std::size_t>(destination - bar.beats.data()), static_cast<std::size_t>(span.destNoteIndex));
    }
    return any ? best : 0.0;
}

int restDotPosition(const StdBar& bar, const StdBeat& beat) noexcept
{
    const int base = restBaseline(bar, beat);
    return beat.restKind == 0 ? base - 1 : base + 1;
}

} // namespace stdimpl

namespace
{

using namespace stdimpl;

int restKindOf(const Beat& beat, const Rational& barDuration) noexcept
{
    if (beat.duration >= barDuration)
        return 0; // a rest that fills the bar is a whole rest whatever the time signature
    // (the thresholds 1, 1/2, 1/4 ... are made once: a Rational division normalizes with a gcd)
    static const std::array<Rational, smufl::kRestKindCount> kThresholds = []
    {
        std::array<Rational, smufl::kRestKindCount> t{};
        for (int kind = 0; kind < smufl::kRestKindCount; ++kind)
            t[static_cast<std::size_t>(kind)] = Rational(1, std::int64_t{1} << kind);
        return t;
    }();
    for (int kind = 0; kind < smufl::kRestKindCount; ++kind)
        if (beat.noteValue >= kThresholds[static_cast<std::size_t>(kind)])
            return kind;
    return smufl::kRestKindCount - 1;
}

double headWidthOf(NoteheadKind kind, NoteheadStyle style) noexcept
{
    return static_cast<double>(noteheadMetrics(kind, style).box.width()) * kSp;
}

/** Index of an onset start in the sorted list of starts, or npos. */
std::size_t findOnset(std::span<const Rational> starts, const Rational& start) noexcept
{
    const auto it = std::lower_bound(starts.begin(), starts.end(), start, [](const Rational& a, const Rational& b) { return a < b; });
    if (it == starts.end() || !(*it == start))
        return static_cast<std::size_t>(-1);
    return static_cast<std::size_t>(it - starts.begin());
}

/**
 * Phase 4d-3: a legato slide whose destination (in the same bar) starts a plain hammer-on / pull-off of the same voice shares one
 * arc with it (see StdSpan::mergedHead). Each hammer-on / pull-off joins at most one slide.
 */
void mergeLegatoArcs(StdBar& bar)
{
    struct Key
    {
        std::size_t beat;
        std::size_t note;
        std::size_t span;
        bool operator<(const Key& o) const noexcept
        {
            if (beat != o.beat)
                return beat < o.beat;
            if (note != o.note)
                return note < o.note;
            return span < o.span;
        }
    };
    std::vector<Key> tails;
    bool anyHead = false;
    for (std::size_t i = 0; i < bar.spans.size(); ++i)
    {
        const StdSpan& span = bar.spans[i];
        if (span.kind == StdSpanKind::HammerPull && !span.stackedLabel)
            tails.push_back({span.beat, span.note, i});
        anyHead = anyHead || (span.kind == StdSpanKind::LegatoSlide && !span.destNextBar && span.destNoteIndex >= 0);
    }
    if (!anyHead || tails.empty())
        return;
    std::sort(tails.begin(), tails.end());
    for (StdSpan& head : bar.spans)
    {
        if (head.kind != StdSpanKind::LegatoSlide || head.destNextBar || head.destNoteIndex < 0)
            continue;
        const StdBeat* destBeat = findStdBeat(bar, head.voice, head.destStart);
        if (destBeat == nullptr)
            continue;
        const Key wanted{static_cast<std::size_t>(destBeat - bar.beats.data()), static_cast<std::size_t>(head.destNoteIndex), 0};
        const auto it = std::lower_bound(tails.begin(), tails.end(), wanted);
        if (it == tails.end() || it->beat != wanted.beat || it->note != wanted.note)
            continue;
        StdSpan& tail = bar.spans[it->span];
        if (tail.mergedTail)
            continue;
        head.mergedHead = true;
        tail.mergedTail = true;
        tail.mergedFromBeat = head.beat;
        tail.mergedFromNote = head.note;
    }
}

/** The destination note of a tie, hammer-on or slide: the note of the same string (else the same pitch) in the beat. */
int destinationNote(const Note& origin, const Beat& destination, bool mustBeTieDestination, bool byArticulation) noexcept
{
    if (byArticulation)
    {
        // A drum note continues into the same articulation (two drums can sound the same MIDI note).
        for (std::size_t i = 0; i < destination.notes.size(); ++i)
        {
            const Note& n = destination.notes[i];
            if (n.articulation == origin.articulation && (!mustBeTieDestination || isTieDestination(n.tie)))
                return static_cast<int>(i);
        }
        return -1;
    }
    if (origin.string >= 1)
    {
        const StringIndex index(destination);
        const int note = index.noteOnString(origin.string);
        if (note < 0)
            return -1;
        if (mustBeTieDestination && !isTieDestination(destination.notes[static_cast<std::size_t>(note)].tie))
            return -1;
        return note;
    }
    for (std::size_t i = 0; i < destination.notes.size(); ++i)
    {
        const Note& n = destination.notes[i];
        if (n.midiPitch == origin.midiPitch && (!mustBeTieDestination || isTieDestination(n.tie)))
            return static_cast<int>(i);
    }
    return -1;
}

} // namespace

StdBar measureStdBar(const StdMeasureInput& in)
{
    StdBar out;
    const Track& track = *in.track;
    const MasterBar& master = *in.master;
    const KeySignature key = writtenKey(master.keySig, track);
    std::optional<StaffBarPrevious> previous;
    if (in.previousMaster != nullptr)
        previous = StaffBarPrevious{writtenKey(in.previousMaster->keySig, track),
                                    in.previousBar != nullptr ? in.previousBar->clef : Clef::G2};

    // ---- The beats that are kept (limits) ----
    // A bar within the limits is analysed as it is; only a bar that needs cutting (too many beats or notes, a beat that cannot
    // be placed) is copied, so that the analysis never sees more than the limits allow.
    Bar capped; // (empty until a bar needs cutting: it is also the bar of a score that has no content here)
    const Bar* used = &capped;
    bool identity = false;
    std::vector<std::vector<std::size_t>> sourceIndex; // copy only: [voice][kept beat] = index of the beat in the model voice
    if (in.bar != nullptr)
    {
        const double barWhole = in.barDuration.toDouble();
        const auto scan = [&](bool build)
        {
            std::size_t beatCount = 0;
            std::size_t noteCount = 0;
            bool clean = true;
            for (std::size_t v = 0; v < in.bar->voices.size(); ++v)
            {
                const auto& beats = in.bar->voices[v].beats;
                for (std::size_t b = 0; b < beats.size(); ++b)
                {
                    const Beat& beat = beats[b];
                    if (beat.start.isNegative() || beat.start.toDouble() >= barWhole ||
                        findOnset(in.onsetStarts, beat.start) == static_cast<std::size_t>(-1))
                    {
                        clean = false; // outside the bar, or its onset was cut off / a grace note without a beat to belong to
                        continue;
                    }
                    if (beatCount >= in.beatBudget)
                    {
                        out.truncated = true;
                        return false;
                    }
                    const std::size_t room = in.noteBudget > noteCount ? in.noteBudget - noteCount : 0;
                    const std::size_t keep = std::min(beat.notes.size(), room);
                    if (keep < beat.notes.size())
                    {
                        out.truncated = true;
                        clean = false;
                    }
                    if (keep == 0 && !beat.notes.empty())
                        continue; // all its notes were cut: it would be drawn as a rest
                    noteCount += keep;
                    ++beatCount;
                    if (build)
                    {
                        Beat copy = beat;
                        copy.notes.resize(keep);
                        capped.voices[v].beats.push_back(std::move(copy));
                        sourceIndex[v].push_back(b);
                    }
                }
            }
            return clean;
        };
        if (scan(false))
        {
            used = in.bar;
            identity = true;
        }
        else
        {
            capped.clef = in.bar->clef;
            capped.voices.resize(in.bar->voices.size());
            sourceIndex.resize(in.bar->voices.size());
            scan(true);
            used = &capped;
        }
    }

    // The techniques of Phase 4d-3 (curves, diamonds) may add notes, but never beyond the limit of the notes of a bar.
    StaffBarOptions staffOptions;
    staffOptions.techniques = true;
    {
        std::size_t noteCount = 0;
        for (const Voice& voice : used->voices)
            for (const Beat& beat : voice.beats)
                noteCount += beat.notes.size();
        staffOptions.extraNoteBudget = noteCount < in.noteBudget ? in.noteBudget - noteCount : 0;
        staffOptions.curveBudget = in.curveBudget;
    }
    staffOptions.octaveLines = in.octaveLines;
    const StaffBar analysis = in.percussion ? analyzePercussionBar(track, *used)
                                            : analyzeStaffBar(track, *used, key, previous, staffOptions);
    out.percussion = in.percussion;
    out.clef = analysis.clef;
    out.keyCount = analysis.keyAccidentalCount;
    out.multiVoice = analysis.multiVoice;
    out.previousClef = analysis.previousClef;
    out.previousKeyCount = analysis.previousKeyAccidentalCount;
    out.clefChanged = analysis.clefChanged();
    out.keyChanged = analysis.keyChanged();
    out.clefChangeWidth = out.clefChanged ? stdClefChangeWidth(out.clef) : 0.0;
    out.keyChangeWidth = out.keyChanged ? stdKeyChangeWidth(out.previousKeyCount, out.keyCount) : 0.0;

    // ---- The beats ----
    struct Source
    {
        const Beat* beat = nullptr;
        std::size_t voice = 0;
        std::size_t modelIndex = 0; // index in the model voice
    };
    std::vector<Source> source;
    std::vector<StdCurve> rawCurves; // (the geometry is set when the heads are placed)
    std::vector<std::vector<std::size_t>> voiceMembers(used->voices.size()); // non-grace beats of each voice
    for (std::size_t v = 0; v < used->voices.size(); ++v)
    {
        for (std::size_t b = 0; b < used->voices[v].beats.size(); ++b)
        {
            const Beat& beat = used->voices[v].beats[b];
            const StaffBeat& sb = analysis.voices[v][b];
            StdBeat sbeat;
            sbeat.onset = findOnset(in.onsetStarts, beat.start);
            sbeat.voice = static_cast<int>(v);
            sbeat.start = beat.start;
            sbeat.grace = beat.grace;
            sbeat.rest = beat.notes.empty();
            sbeat.deadSlap = sbeat.rest && beat.effects.deadSlapped && beat.grace == GraceType::None;
            sbeat.head = noteheadKindOf(beat.noteValue);
            sbeat.dots = std::clamp(beat.dots, 0, kMaxStdDots);
            sbeat.stem = sb.stem;
            if (sbeat.rest)
            {
                sbeat.restKind = restKindOf(beat, in.barDuration);
                // Only a rest that fills the bar is a whole-bar rest (centred, without dots, whatever its written value).
                sbeat.wholeBarRest = beat.duration >= in.barDuration && beat.grace == GraceType::None;
                if (sbeat.wholeBarRest)
                    sbeat.dots = 0;
            }
            else
            {
                sbeat.hasStem = stemKindOf(beat.noteValue) != StemKind::None;
                sbeat.level = sbeat.hasStem ? beamLevelOf(beat.noteValue) : 0;
                // (Guitar Pro 8 draws a flam of a drum kit with one flag, whether the grace note is a 16th or a 32nd.)
                if (in.percussion && beat.grace != GraceType::None)
                    sbeat.level = std::min(sbeat.level, 1);
                sbeat.lowest = sb.lowestPosition;
                sbeat.highest = sb.highestPosition;
                sbeat.ledger = sb.ledger;
                sbeat.notes.reserve(beat.notes.size());
                for (std::size_t i = 0; i < beat.notes.size(); ++i)
                {
                    const Note& note = beat.notes[i];
                    StdNote n;
                    n.pitch = sb.notes[i].pitch;
                    n.position = sb.notes[i].position;
                    n.string = note.string;
                    n.fret = note.fret;
                    n.accidental = sb.notes[i].accidental;
                    n.side = sb.notes[i].side;
                    n.style = in.percussion ? NoteheadStyle::Normal : noteheadStyleOf(note.effects);
                    if (in.percussion)
                    {
                        n.drumHead = percussionNotehead(track, note, sbeat.head);
                        n.articulation = note.articulation;
                    }
                    n.tieDestination = isTieDestination(note.tie);
                    n.ghost = note.effects.ghost;
                    if (in.percussion)
                    {
                        // A mute (technique symbol "parenthesis"): the head is drawn in parentheses, as a ghost note is.
                        const DrumArticulation* art = percussionArticulation(track, note);
                        if (art != nullptr && art->technique == DrumTechniqueSymbol::Parenthesis)
                            n.ghost = true;
                    }
                    n.noteIndex = static_cast<std::uint16_t>(i);
                    // The short lines before and after the head: a slide that starts or ends at no other note.
                    if ((note.effects.slides & SlideFlag::kInFromBelow) != 0)
                        n.slideIn = 1;
                    else if ((note.effects.slides & SlideFlag::kInFromAbove) != 0)
                        n.slideIn = -1;
                    if ((note.effects.slides & SlideFlag::kOutUp) != 0)
                        n.slideOut = 1;
                    else if ((note.effects.slides & SlideFlag::kOutDown) != 0)
                        n.slideOut = -1;
                    sbeat.notes.push_back(n);

                    if (note.effects.staccato)
                        sbeat.articulations |= StdArtic::kStaccato;
                    if (note.effects.tenuto)
                        sbeat.articulations |= StdArtic::kTenuto;
                    if (note.effects.accent)
                        sbeat.articulations |= StdArtic::kAccent;
                    if (note.effects.heavyAccent)
                        sbeat.articulations |= StdArtic::kHeavyAccent;
                    if (n.ghost)
                    {
                        sbeat.ghostLow = sbeat.ghost ? std::min(sbeat.ghostLow, n.position) : n.position;
                        sbeat.ghostHigh = sbeat.ghost ? std::max(sbeat.ghostHigh, n.position) : n.position;
                        sbeat.ghost = true;
                    }
                }
                // The diamonds of the harmonics (notes of the chord that the model does not have) follow the notes of the model.
                for (std::size_t k = 0; k < sb.extra.size(); ++k)
                {
                    StdNote d;
                    d.pitch = sb.extra[k].pitch;
                    d.position = sb.extra[k].position;
                    d.accidental = sb.extra[k].accidental;
                    d.side = sb.extra[k].side;
                    d.style = NoteheadStyle::Diamond;
                    d.extra = true;
                    d.noteIndex = static_cast<std::uint16_t>(sb.extraSource[k]);
                    // The diamond of a ghost note is part of it: the parentheses of the chord enclose it too.
                    d.ghost = sb.extraSource[k] < beat.notes.size() && beat.notes[sb.extraSource[k]].effects.ghost;
                    if (d.ghost)
                    {
                        sbeat.ghostLow = sbeat.ghost ? std::min(sbeat.ghostLow, d.position) : d.position;
                        sbeat.ghostHigh = sbeat.ghost ? std::max(sbeat.ghostHigh, d.position) : d.position;
                        sbeat.ghost = true;
                    }
                    sbeat.notes.push_back(d);
                }
                for (const StaffNoteCurve& c : sb.curves)
                {
                    StdCurve curve;
                    curve.beat = out.beats.size();
                    curve.note = c.note;
                    curve.hasPre = c.hasPre;
                    if (c.hasPre)
                    {
                        curve.prePosition = c.pre.position;
                        curve.preAccidental = c.pre.accidental;
                    }
                    for (const StaffCurveNode& node : c.nodes)
                        curve.nodes.push_back({node.position, node.accidental, node.head});
                    rawCurves.push_back(std::move(curve));
                }
                if (beat.grace == GraceType::None)
                {
                    sbeat.tremolo = std::clamp(beat.effects.tremoloSlashes, 0, 3);
                    sbeat.arpeggio = beat.effects.arpeggio;
                    sbeat.brush = in.brushOnStaff ? beat.effects.brush : StrokeDirection::None;
                }
                else
                    sbeat.articulations = 0; // (grace notes carry no marks)
            }
            if (beat.grace == GraceType::None)
                voiceMembers[v].push_back(out.beats.size());
            source.push_back({&beat, v, identity ? b : sourceIndex[v][b]});
            out.beats.push_back(std::move(sbeat));
        }
    }

    // ---- Beams and tuplets of every voice ----
    for (std::size_t v = 0; v < voiceMembers.size(); ++v)
    {
        const auto& members = voiceMembers[v];
        if (members.empty())
            continue;
        std::vector<BeamBeat> beamBeats;
        std::vector<TupletBeat> tupletBeats;
        beamBeats.reserve(members.size());
        tupletBeats.reserve(members.size());
        for (const std::size_t m : members)
        {
            const Beat& mb = *source[m].beat;
            const StdBeat& sb = out.beats[m];
            beamBeats.push_back({sb.start, !sb.rest && stemKindOf(mb.noteValue) == StemKind::Full && sb.level >= 1});
            tupletBeats.push_back({mb.noteValue, mb.duration, mb.tupletNumerator, mb.tupletDenominator});
        }
        const auto tuplets = groupTuplets(tupletBeats);
        // A tuplet is never cut by a segment of the beam grid: all its beats count as starting where the first one does.
        for (const TupletGroup& group : tuplets)
            for (std::size_t k = group.first + 1; k < group.first + group.count; ++k)
                beamBeats[k].start = beamBeats[group.first].start;
        const BeamBoundaries boundaries = BeamBoundaries::forMasterBar(master);
        std::vector<BeamGroup> beams;
        if (in.percussion)
        {
            // A drum staff beams across the rests of a group (as Guitar Pro 8 does): the rests are left out of the run, so that
            // a rest between two notes of one segment no longer cuts the beam. Only the notes are members of the group; the range
            // of the group (first .. count) still covers the rests between them, which is what a tuplet compares with.
            std::vector<BeamBeat> kept;
            std::vector<std::size_t> keptIndex;
            for (std::size_t k = 0; k < members.size(); ++k)
                if (!out.beats[members[k]].rest)
                {
                    kept.push_back(beamBeats[k]);
                    keptIndex.push_back(k);
                }
            for (const BeamGroup& group : groupBeams(kept, boundaries))
                beams.push_back({keptIndex[group.first], keptIndex[group.first + group.count - 1] - keptIndex[group.first] + 1});
        }
        else
            beams = groupBeams(beamBeats, boundaries);

        for (const BeamGroup& group : beams)
        {
            StdBeamGroup g;
            for (std::size_t k = group.first; k < group.first + group.count; ++k)
            {
                if (in.percussion && out.beats[members[k]].rest)
                    continue; // (a rest under the beam of a drum staff is not a member of it)
                g.members.push_back(members[k]);
                g.levels = std::max(g.levels, out.beats[members[k]].level);
                out.beats[members[k]].beamed = true;
                out.beats[members[k]].beamGroup = static_cast<int>(out.beams.size());
            }
            out.beams.push_back(std::move(g));
        }
        for (const TupletGroup& group : tuplets)
        {
            StdTuplet t;
            for (std::size_t k = group.first; k < group.first + group.count; ++k)
                t.members.push_back(members[k]);
            t.numerator = group.numerator;
            t.coveredByBeam = tupletCoveredByBeam(group, beams);
            out.tuplets.push_back(std::move(t));
        }
    }

    // ---- Stem direction of the beamed groups, then the sides of the noteheads ----
    std::vector<int> positions;
    for (StdBeamGroup& group : out.beams)
    {
        positions.clear();
        for (const std::size_t m : group.members)
            for (const StdNote& n : out.beats[m].notes)
                positions.push_back(n.position);
        group.dir = out.multiVoice ? out.beats[group.members.front()].stem : stemDirectionFor(positions);
        for (const std::size_t m : group.members)
            out.beats[m].stem = group.dir;
    }
    for (StdBeat& beat : out.beats)
    {
        if (beat.notes.empty())
            continue;
        positions.clear();
        for (const StdNote& n : beat.notes)
            positions.push_back(n.position);
        const StemDirection direction = beat.grace != GraceType::None ? StemDirection::Up : beat.stem;
        const auto sides = noteheadSides(positions, direction);
        for (std::size_t i = 0; i < beat.notes.size(); ++i)
            beat.notes[i].side = sides[i];
    }

    // ---- Beats of an onset (not grace notes) ----
    const std::size_t onsetCount = in.onsetStarts.size();
    // (grouped by a counting sort: one array each, not a vector per onset)
    struct OnsetGroups
    {
        std::vector<std::size_t> items;
        std::vector<std::size_t> start; // start[o] .. start[o + 1] in items
        std::span<const std::size_t> operator[](std::size_t o) const noexcept
        {
            return {items.data() + start[o], start[o + 1] - start[o]};
        }
        std::size_t size() const noexcept
        {
            return start.empty() ? 0 : start.size() - 1;
        }
    };
    const auto groupByOnset = [&](bool graces)
    {
        OnsetGroups g;
        g.start.assign(onsetCount + 1, 0);
        for (const StdBeat& beat : out.beats)
            if (beat.onset < onsetCount && (beat.grace != GraceType::None) == graces)
                ++g.start[beat.onset + 1];
        for (std::size_t o = 0; o < onsetCount; ++o)
            g.start[o + 1] += g.start[o];
        g.items.resize(g.start[onsetCount]);
        std::vector<std::size_t> next(g.start.begin(), g.start.end() - 1);
        for (std::size_t i = 0; i < out.beats.size(); ++i)
            if (out.beats[i].onset < onsetCount && (out.beats[i].grace != GraceType::None) == graces)
                g.items[next[out.beats[i].onset]++] = i;
        return g;
    };
    const OnsetGroups atOnset = groupByOnset(false);
    const OnsetGroups gracesAt = groupByOnset(true);

    // ---- Voices that meet at an onset: shared noteheads and displaced chords ----
    if (out.multiVoice)
    {
        std::vector<int> upper;
        std::vector<int> lower;
        for (std::size_t o = 0; o < atOnset.size(); ++o)
        {
            const auto list = atOnset[o];
            for (const std::size_t a : list)
            {
                if (out.beats[a].rest || out.beats[a].stem != StemDirection::Up)
                    continue;
                for (const std::size_t b : list)
                {
                    if (out.beats[b].rest || out.beats[b].stem != StemDirection::Down || out.beats[a].voice == out.beats[b].voice)
                        continue;
                    upper.clear();
                    lower.clear();
                    for (const StdNote& n : out.beats[a].notes)
                        upper.push_back(n.position);
                    for (const StdNote& n : out.beats[b].notes)
                        if (!n.shared)
                            lower.push_back(n.position);
                    const VoiceOverlap overlap = voiceOverlap(upper, out.beats[a].head, lower, out.beats[b].head);
                    if (overlap == VoiceOverlap::OffsetLowerVoice)
                        out.beats[b].dx = kRefHead;
                    else if (overlap == VoiceOverlap::SharedNotehead)
                    {
                        // One head is shared only by the same pitch (a C# and a C natural are different notes) and the same
                        // kind of head (a dead note and a normal one are not); otherwise the lower voice is moved aside.
                        const int unison = *std::min_element(upper.begin(), upper.end());
                        const StdNote* top = nullptr;
                        for (const StdNote& n : out.beats[a].notes)
                            if (n.position == unison && top == nullptr)
                                top = &n;
                        bool same = top != nullptr;
                        for (const StdNote& n : out.beats[b].notes)
                            if (n.position == unison && (top == nullptr || !(n.pitch == top->pitch) || n.style != top->style ||
                                                         n.drumHead != top->drumHead || n.articulation != top->articulation))
                                same = false;
                        if (same)
                        {
                            for (StdNote& n : out.beats[b].notes)
                                if (n.position == unison)
                                    n.shared = true;
                        }
                        else
                            out.beats[b].dx = kRefHead;
                    }
                }
            }
        }
    }

    // ---- Where the noteheads of a beat are (relative to its onset) ----
    std::vector<double> leftMost(out.beats.size(), 0.0);
    std::vector<double> rightMost(out.beats.size(), 0.0);
    for (std::size_t i = 0; i < out.beats.size(); ++i)
    {
        StdBeat& beat = out.beats[i];
        if (beat.rest || beat.notes.empty())
            continue;
        const bool grace = beat.grace != GraceType::None;
        const double scale = grace ? kGraceScale : 1.0;
        const bool up = grace || beat.stem == StemDirection::Up;

        std::size_t base = 0;
        for (std::size_t k = 1; k < beat.notes.size(); ++k)
            if (up ? beat.notes[k].position < beat.notes[base].position : beat.notes[k].position > beat.notes[base].position)
                base = k;
        const smufl::NoteheadMetrics& bm = noteheadMetricsOf(beat.head, beat.notes[base]);
        const double wBase = static_cast<double>(bm.box.width()) * kSp * scale;
        const double thick = kStemThick * scale;
        const double upAnchor = bm.stemUpX > 0.0f ? static_cast<double>(bm.stemUpX) * kSp * scale : wBase;
        const double stemRel = up ? (-wBase * 0.5 + upAnchor - thick * 0.5)
                                  : (-wBase * 0.5 + static_cast<double>(bm.stemDownX) * kSp * scale + thick * 0.5);
        // Grace notes are placed in a column of their own: x = 0 is the left edge of their normal heads.
        const double origin = grace ? wBase * 0.5 : 0.0;
        beat.stemX = origin + stemRel + beat.dx;

        double left = 1.0e9;
        double right = -1.0e9;
        for (StdNote& n : beat.notes)
        {
            n.headWidth = static_cast<double>(noteheadMetricsOf(beat.head, n).box.width()) * kSp * scale;
            if (n.side == NoteheadSide::Normal)
                n.headLeft = origin - n.headWidth * 0.5 + beat.dx;
            else if (up)
                n.headLeft = beat.stemX - thick * 0.5;
            else
                n.headLeft = beat.stemX + thick * 0.5 - n.headWidth;
            left = std::min(left, n.headLeft);
            right = std::max(right, n.headLeft + n.headWidth);
        }
        leftMost[i] = left;
        rightMost[i] = right;
    }

    // ---- Stem ends ----
    for (StdBeat& beat : out.beats)
    {
        if (!beat.hasStem)
            continue;
        const double extra = kExtraFlagSteps * static_cast<double>(std::max(0, beat.level - 2));
        if (beat.grace != GraceType::None)
            beat.stemEnd = static_cast<double>(beat.highest) + 5.0 + extra; // 2.5 staff spaces: grace notes have short stems
        else if (beat.stem == StemDirection::Up)
            beat.stemEnd = standardStemEndPosition(beat.lowest, beat.highest, StemDirection::Up) + extra;
        else
            beat.stemEnd = standardStemEndPosition(beat.lowest, beat.highest, StemDirection::Down) - extra;
    }
    {
        std::vector<double> t;
        std::vector<int> lows;
        std::vector<int> highs;
        for (const StdBeamGroup& group : out.beams)
        {
            t.clear();
            lows.clear();
            highs.clear();
            for (const std::size_t m : group.members)
            {
                const StdBeat& beat = out.beats[m];
                t.push_back(beat.onset < in.onsetPpq.size() ? in.onsetPpq[beat.onset] : 0.0);
                lows.push_back(beat.lowest);
                highs.push_back(beat.highest);
            }
            const auto ends = beamStemEnds(group.dir, group.levels, t, lows, highs, out.percussion);
            for (std::size_t k = 0; k < group.members.size(); ++k)
                out.beats[group.members[k]].stemEnd = ends[k];
        }
    }

    // ---- Accidentals of an onset: one set of columns for all voices ----
    std::vector<AccidentalItem> items;
    std::vector<std::pair<std::size_t, std::size_t>> itemOwner; // (beat, note)
    for (std::size_t o = 0; o < onsetCount; ++o)
    {
        items.clear();
        itemOwner.clear();
        double ref = 0.0;
        bool any = false;
        for (const std::size_t i : atOnset[o])
        {
            if (out.beats[i].rest)
                continue;
            for (std::size_t k = 0; k < out.beats[i].notes.size(); ++k)
            {
                const StdNote& n = out.beats[i].notes[k];
                if (n.shared)
                    continue;
                // The ledger lines of the chord reach 0.4 staff spaces beyond its heads: the signs keep clear of them.
                const double reach = n.headLeft - ((out.beats[i].ledger.above > 0 || out.beats[i].ledger.below > 0)
                                                       ? static_cast<double>(smufl::kLegerLineExtension) * kSp
                                                       : 0.0) -
                                     (out.beats[i].ghost ? kGhostReach : 0.0); // (the parenthesis is between the head and the sign)
                ref = any ? std::min(ref, reach) : reach;
                any = true;
                if (n.accidental != AccidentalKind::None)
                {
                    items.push_back({n.position, n.accidental});
                    itemOwner.emplace_back(i, k);
                }
            }
        }
        if (items.empty())
            continue;
        const auto placed = placeAccidentals(items);
        for (std::size_t k = 0; k < items.size(); ++k)
        {
            StdNote& n = out.beats[itemOwner[k].first].notes[itemOwner[k].second];
            const auto& box = smufl::kAccidentalBoxes[static_cast<std::size_t>(accidentalGlyphIndex(n.accidental))];
            n.accX = ref - (static_cast<double>(placed[k].rightEdgeOffset) + static_cast<double>(box.neX)) * kSp;
        }
    }

    // ---- The left edge of the notes of every onset (all voices, all columns of accidentals) ----
    std::vector<double> noteLeft(onsetCount, 0.0);
    for (std::size_t o = 0; o < onsetCount; ++o)
    {
        bool any = false;
        double edge = 0.0;
        for (const std::size_t i : atOnset[o])
        {
            const StdBeat& beat = out.beats[i];
            if (beat.rest)
                continue;
            for (const StdNote& n : beat.notes)
            {
                if (n.shared)
                    continue;
                double e = n.headLeft - (beat.ghost ? kGhostReach : 0.0);
                if (n.accidental != AccidentalKind::None)
                    e = std::min(e, n.accX); // (placed left of the parenthesis already)
                edge = any ? std::min(edge, e) : e;
                any = true;
            }
        }
        noteLeft[o] = any ? edge : 0.0;
    }

    // ---- Pitch curves (Phase 4d-3): the side of the line, the head in parentheses before the main head, the room after it ----
    {
        const double w = curveHeadWidth();
        const double scale = kCurveHeadScale;
        for (StdCurve& c : rawCurves)
        {
            const StdBeat& beat = out.beats[c.beat];
            const StdNote& main = beat.notes[c.note];
            c.above = beat.stem == StemDirection::Down;
            if (c.hasPre)
            {
                const double ref = std::min(main.headLeft, noteLeft[beat.onset]); // (clear of every note of the onset)
                const double bulge = (kPreParenBulgeSp + 0.5 * kPreParenThickSp) * kSp;
                c.preParenRight = ref - kPreGapSp * kSp - bulge;
                const double headRight = c.preParenRight - kPreParenGapSp * kSp;
                c.preHeadLeft = headRight - w;
                double edge = c.preHeadLeft;
                if (c.preAccidental != AccidentalKind::None)
                {
                    const auto& box = smufl::kAccidentalBoxes[static_cast<std::size_t>(accidentalGlyphIndex(c.preAccidental))];
                    c.preAccX = c.preHeadLeft - (static_cast<double>(kAccidentalNoteGap) + static_cast<double>(box.neX)) * kSp * scale;
                    edge = std::min(edge, c.preAccX + static_cast<double>(box.swX) * kSp * scale);
                }
                c.preParenLeft = edge - kPreParenGapSp * kSp;
                c.preInkLeft = c.preParenLeft - bulge;
            }
            std::size_t heads = 0;
            for (const StdCurveNode& node : c.nodes)
                heads += node.head ? 1 : 0;
            // The small heads start right of the rightmost head of the chord (a displaced one) and of its dots.
            double base = main.headLeft + main.headWidth;
            for (const StdNote& n : beat.notes)
                if (!n.shared)
                    base = std::max(base, n.headLeft + n.headWidth);
            if (beat.ghost)
                base += kGhostReach;
            if (beat.dots > 0)
                base += dotsWidthOf(beat.dots);
            c.rightBase = base;
            c.rightInk = heads > 0 ? curveHeadMinCentre(base, heads - 1) + 0.5 * w +
                                         static_cast<double>(smufl::kLegerLineExtension) * kSp * scale
                                   : 0.0;
            // The primitives: heads, accidentals, ledger lines, the parentheses and the lines between the heads.
            const auto headCost = [](int position, AccidentalKind accidental)
            {
                const LedgerLines ledger = ledgerLinesFor(position);
                return std::size_t{1} + (accidental != AccidentalKind::None ? 1 : 0) + static_cast<std::size_t>(ledger.above + ledger.below);
            };
            std::size_t cost = c.hasPre ? headCost(c.prePosition, c.preAccidental) + 2 : 0;
            for (const StdCurveNode& node : c.nodes)
                cost += node.head ? headCost(node.position, node.accidental) : 0;
            cost += c.nodes.size() + (c.hasPre ? 1 : 0); // one line per segment
            c.primitives = cost;
        }
        out.curves = std::move(rawCurves);
    }

    // ---- Grace notes: columns of their own ----
    out.onsets.assign(onsetCount, StdOnsetExtent{});
    for (std::size_t o = 0; o < onsetCount; ++o)
    {
        double total = 0.0;
        for (const std::size_t i : gracesAt[o])
        {
            StdBeat& beat = out.beats[i];
            if (beat.rest)
                continue;
            items.clear();
            for (const StdNote& n : beat.notes)
                if (n.accidental != AccidentalKind::None)
                    items.push_back({n.position, n.accidental});
            const auto placed = placeAccidentals(items);
            double accWidth = 0.0;
            std::size_t next = 0;
            for (StdNote& n : beat.notes)
            {
                if (n.accidental == AccidentalKind::None)
                    continue;
                const auto& box = smufl::kAccidentalBoxes[static_cast<std::size_t>(accidentalGlyphIndex(n.accidental))];
                const double extent = (static_cast<double>(placed[next].rightEdgeOffset) + static_cast<double>(box.neX)) * kSp * kGraceScale;
                n.accX = -extent;
                accWidth = std::max(accWidth, extent);
                ++next;
            }
            double headsRight = 0.0;
            for (const StdNote& n : beat.notes)
                headsRight = std::max(headsRight, n.headLeft + n.headWidth);
            double flagRight = 0.0;
            if (beat.hasStem)
            {
                flagRight = beat.stemX + kStemThick * kGraceScale * 0.5;
                if (beat.level >= 1)
                    flagRight += static_cast<double>(smufl::kFlagUpBoxes[flagIndex(beat.level)].neX) * kSp * kGraceScale;
            }
            beat.graceAccWidth = accWidth;
            beat.graceColumnWidth = accWidth + std::max(headsRight, flagRight) + kGraceColumnPad;
            total += beat.graceColumnWidth;
        }
        out.onsets[o].graceWidth = total > 0.0 ? total + kGraceGap : 0.0;
    }

    // ---- Horizontal extents of the onsets ----
    const double ledgerExtension = static_cast<double>(smufl::kLegerLineExtension) * kSp;
    for (std::size_t o = 0; o < onsetCount; ++o)
    {
        double left = 0.0;
        double right = 0.0;
        for (const std::size_t i : atOnset[o])
        {
            const StdBeat& beat = out.beats[i];
            if (beat.rest)
            {
                if (beat.deadSlap)
                {
                    left = std::max(left, kDeadSlapHalfWidth);
                    right = std::max(right, kDeadSlapHalfWidth);
                    continue;
                }
                if (restHidden(out, beat))
                    continue;
                const auto& box = smufl::kRestBoxes[static_cast<std::size_t>(beat.restKind)];
                const double half = 0.5 * static_cast<double>(box.width()) * kSp;
                left = std::max(left, half);
                double r = half;
                if (beat.dots > 0)
                    r = half + (kDotGapSp + kDotStepSp * static_cast<double>(beat.dots - 1) + static_cast<double>(smufl::kAugmentationDotBox.advance)) * kSp;
                right = std::max(right, r);
                continue;
            }
            double l = -leftMost[i];
            double r = rightMost[i];
            if (beat.ledger.above > 0 || beat.ledger.below > 0)
            {
                l += ledgerExtension;
                r += ledgerExtension;
            }
            if (beat.dots > 0)
                r = std::max(r, rightMost[i] + (kDotGapSp + kDotStepSp * static_cast<double>(beat.dots - 1) +
                                                static_cast<double>(smufl::kAugmentationDotBox.advance)) * kSp);
            if (beat.hasStem && beat.level >= 1 && !beat.beamed)
            {
                const auto& flags = beat.stem == StemDirection::Up ? smufl::kFlagUpBoxes : smufl::kFlagBoxes;
                r = std::max(r, beat.stemX + kStemThick * 0.5 + static_cast<double>(flags[flagIndex(beat.level)].neX) * kSp);
            }
            if (beat.ghost)
            {
                l += kGhostReach;
                r += kGhostReach;
            }
            for (const StdNote& n : beat.notes) // (the signs were placed left of the parenthesis already: see `reach`)
                if (n.accidental != AccidentalKind::None && !n.shared)
                    l = std::max(l, -n.accX);
            // Slides before and after the heads, and the small heads of the pitch curves.
            for (const StdNote& n : beat.notes)
            {
                if (n.extra || n.shared)
                    continue;
                if (n.slideIn != 0)
                    l = std::max(l, -std::min(n.headLeft, noteLeft[o]) + (kSlideGapInSp + kSlideWidthSp) * kSp);
                if (n.slideOut != 0)
                    r = std::max(r, n.headLeft + n.headWidth + dotsWidthOf(beat.dots) + (kSlideGapOutSp + kSlideWidthSp) * kSp);
            }
            for (const StdCurve& c : out.curves)
            {
                if (c.beat != i)
                    continue;
                if (c.hasPre)
                    l = std::max(l, -c.preInkLeft);
                r = std::max(r, c.rightInk);
            }
            if (beat.brush != StrokeDirection::None || beat.arpeggio != StrokeDirection::None)
            {
                // The arrow of a brush stroke or an arpeggio is left of everything else of the chord.
                out.beats[i].strokeX = -(l + kStrokeGap + 0.5 * kStrokeWidth);
                l += kStrokeGap + kStrokeWidth;
            }
            left = std::max(left, l);
            right = std::max(right, r);
        }
        out.onsets[o].leftInk = left;
        out.onsets[o].rightInk = right;
        out.onsets[o].noteLeft = noteLeft[o];
    }

    // ---- Ties, slurs and slides ----
    std::size_t decorations = in.decorationsSoFar;
    for (std::size_t i = 0; i < out.beats.size(); ++i)
    {
        StdBeat& beat = out.beats[i];
        if (beat.grace != GraceType::None || beat.rest)
            continue;
        const Source& src = source[i];
        const auto& voiceBeats = in.bar->voices[src.voice].beats;
        bool looked = false;
        NextBeat dest;
        for (std::size_t k = 0; k < std::min(beat.notes.size(), src.beat->notes.size()); ++k) // (not the diamonds of harmonics)
        {
            const Note& note = src.beat->notes[k];
            const bool legato = note.effects.hammerOnOrigin;
            const SlideKind slideKind = slideKindOf(note.effects.slides);
            const bool tieOrigin = isTieOrigin(note.tie);
            if (!legato && slideKind == SlideKind::None && !tieOrigin)
                continue;
            if (!looked)
            {
                looked = true;
                std::span<const Beat> nextBeats;
                const bool hasNext = in.nextBar != nullptr && src.voice < in.nextBar->voices.size();
                if (hasNext)
                    nextBeats = in.nextBar->voices[src.voice].beats;
                dest = findNextBeat(voiceBeats, src.modelIndex, nextBeats, hasNext);
            }
            if (!dest.found())
                break;
            StdSpan span;
            span.beat = i;
            span.note = k;
            span.destNextBar = dest.inNextBar;
            span.destStart = dest.beat->start;
            span.voice = static_cast<int>(src.voice);
            span.originFret = note.fret;

            const auto collect = [&](StdSpanKind kind, int destNote)
            {
                const int destFret = destNote >= 0 ? dest.beat->notes[static_cast<std::size_t>(destNote)].fret : note.fret;
                const std::size_t cost = stdSpanCost(kind, kind == StdSpanKind::HammerPull && kStdSlurLetters && destFret != note.fret);
                if (decorations + cost > in.decorationBudget)
                {
                    out.decorationsDropped = true;
                    return false;
                }
                decorations += cost;
                out.spanDecorations += cost;
                StdSpan s = span;
                s.kind = kind;
                s.destNoteIndex = destNote;
                s.destFret = destFret;
                out.spans.push_back(s);
                return true;
            };
            bool hammered = false;
            bool hammerLetter = false;
            if (legato)
            {
                const int destNote = destinationNote(note, *dest.beat, false, in.percussion);
                if (destNote >= 0)
                {
                    hammered = collect(StdSpanKind::HammerPull, destNote);
                    hammerLetter = kStdSlurLetters && dest.beat->notes[static_cast<std::size_t>(destNote)].fret != note.fret;
                }
            }
            if (slideKind != SlideKind::None)
            {
                const int destNote = destinationNote(note, *dest.beat, false, in.percussion);
                if (destNote >= 0)
                {
                    // As in the tab: a legato slide next to a hammer-on is drawn as a shift slide.
                    if (slideKind == SlideKind::Legato && !legato)
                        collect(StdSpanKind::LegatoSlide, destNote);
                    else
                    {
                        // On the note of a hammer-on / pull-off the "sl." stands over its arc, above its letter.
                        span.slideOnArc = hammered;
                        if (collect(StdSpanKind::Slide, destNote) && hammered)
                            out.spans[out.spans.size() - 2].stackedLabel = hammerLetter; // (the hammer-on was pushed just before)
                        span.slideOnArc = false;
                    }
                }
            }
            if (tieOrigin && !legato && slideKind != SlideKind::Legato)
            {
                const int destNote = destinationNote(note, *dest.beat, true, in.percussion);
                if (destNote >= 0)
                    collect(StdSpanKind::Tie, destNote);
            }
        }
    }

    mergeLegatoArcs(out);

    // Which side of the noteheads the arcs go: ties of a chord split (the upper half up, the lower half down, the middle
    // of an odd number against the stem), a single tie or slur goes against the stem; in a multi-voice bar by voice.
    {
        std::vector<std::size_t> ties;
        for (std::size_t s = 0; s < out.spans.size(); ++s)
        {
            StdSpan& span = out.spans[s];
            const StdBeat& beat = out.beats[span.beat];
            const bool against = beat.stem == StemDirection::Up; // an up stem: the arc is below
            span.down = out.multiVoice ? beat.stem == StemDirection::Down : against;
            if (span.kind == StdSpanKind::Tie && !out.multiVoice)
                ties.push_back(s);
        }
        std::sort(ties.begin(), ties.end(),
                  [&](std::size_t a, std::size_t b)
                  {
                      const StdSpan& x = out.spans[a];
                      const StdSpan& y = out.spans[b];
                      if (x.beat != y.beat)
                          return x.beat < y.beat;
                      const int px = out.beats[x.beat].notes[x.note].position;
                      const int py = out.beats[y.beat].notes[y.note].position;
                      if (px != py)
                          return px > py; // from the top
                      return a < b;
                  });
        for (std::size_t begin = 0; begin < ties.size();)
        {
            std::size_t end = begin + 1;
            while (end < ties.size() && out.spans[ties[end]].beat == out.spans[ties[begin]].beat)
                ++end;
            const std::size_t n = end - begin;
            if (n > 1)
            {
                for (std::size_t k = 0; k < n; ++k)
                {
                    StdSpan& s = out.spans[ties[begin + k]];
                    const bool middleOfOdd = n % 2 == 1 && k == n / 2;
                    if (!middleOfOdd)
                        s.down = k >= (n + 1) / 2;
                    const double middle = 0.5 * static_cast<double>(n - 1);
                    s.tieRank = std::abs(static_cast<double>(k) - middle) / middle;
                }
            }
            begin = end;
        }
    }

    placeDrumTechniques(out, track);

    // ---- How far the ink reaches above and below the staff (staff spaces above the bottom line) ----
    double top = 4.0;
    double bottom = 0.0;
    const auto touch = [&](double ySp)
    {
        top = std::max(top, ySp);
        bottom = std::min(bottom, ySp);
    };
    std::vector<double> ends(out.beats.size(), 0.0);
    for (std::size_t i = 0; i < out.beats.size(); ++i)
        ends[i] = out.beats[i].stemEnd;
    for (std::size_t i = 0; i < out.beats.size(); ++i)
    {
        const StdBeat& beat = out.beats[i];
        const double scale = beat.grace != GraceType::None ? kGraceScale : 1.0;
        if (beat.rest)
        {
            if (restHidden(out, beat))
                continue;
            const int base = restBaseline(out, beat);
            const auto& box = smufl::kRestBoxes[static_cast<std::size_t>(beat.restKind)];
            touch(spOf(base) + static_cast<double>(box.neY));
            touch(spOf(base) + static_cast<double>(box.swY));
            continue;
        }
        for (const StdNote& n : beat.notes)
        {
            const double y = spOf(n.position);
            touch(y + 0.5 * scale);
            touch(y - 0.5 * scale);
            if (n.accidental != AccidentalKind::None)
            {
                const auto& box = smufl::kAccidentalBoxes[static_cast<std::size_t>(accidentalGlyphIndex(n.accidental))];
                touch(y + static_cast<double>(box.neY) * scale);
                touch(y + static_cast<double>(box.swY) * scale);
            }
        }
        if (beat.hasStem)
            touch(spOf(beat.stemEnd));
        ArticSymbol symbols[4];
        const std::size_t symbolCount = articulationSymbols(beat, symbols, out.percussion);
        for (std::size_t k = 0; k < symbolCount; ++k)
        {
            touch(symbols[k].top);
            touch(symbols[k].bottom);
        }
        for (std::size_t k = 0; k < beat.techCount; ++k)
        {
            touch(beat.techMarks[k].top);
            touch(beat.techMarks[k].bottom);
        }
        if (beat.ghost)
        {
            touch(spOf(beat.ghostHigh) + 0.5 + kGhostPadSp);
            touch(spOf(beat.ghostLow) - 0.5 - kGhostPadSp);
        }
        if (beat.brush != StrokeDirection::None || beat.arpeggio != StrokeDirection::None)
        {
            double yTop = 0.0;
            double yBottom = 0.0;
            strokeSpan(beat, yTop, yBottom);
            touch(yTop);
            touch(yBottom);
        }
    }
    // The pitch curves: how far the small heads, their accidentals and the peaks of the lines reach (staff spaces above the
    // bottom line). The ledger lines of a head are between it and the staff.
    const auto curveExtent = [&](const StdCurve& c, double& curveTop, double& curveBottom)
    {
        const double scale = kCurveHeadScale;
        double lowest = spOf(out.beats[c.beat].notes[c.note].position);
        double highest = lowest;
        curveTop = lowest;
        curveBottom = lowest;
        const auto head = [&](int position, AccidentalKind accidental)
        {
            const double y = spOf(position);
            curveTop = std::max(curveTop, y + 0.5 * scale);
            curveBottom = std::min(curveBottom, y - 0.5 * scale);
            if (accidental != AccidentalKind::None)
            {
                const auto& box = smufl::kAccidentalBoxes[static_cast<std::size_t>(accidentalGlyphIndex(accidental))];
                curveTop = std::max(curveTop, y + static_cast<double>(box.neY) * scale);
                curveBottom = std::min(curveBottom, y + static_cast<double>(box.swY) * scale);
            }
        };
        if (c.hasPre)
        {
            head(c.prePosition, c.preAccidental);
            lowest = std::min(lowest, spOf(c.prePosition));
            highest = std::max(highest, spOf(c.prePosition));
        }
        for (const StdCurveNode& node : c.nodes)
        {
            lowest = std::min(lowest, spOf(node.position));
            highest = std::max(highest, spOf(node.position));
            if (node.head)
                head(node.position, node.accidental);
        }
        // The peaks are at most kCurveTowardSp beyond the heads on the side of the line.
        if (c.above)
            curveTop = std::max(curveTop, highest + kCurveTowardSp);
        else
            curveBottom = std::min(curveBottom, lowest - kCurveTowardSp);
    };
    for (const StdCurve& c : out.curves)
    {
        double curveTop = 0.0;
        double curveBottom = 0.0;
        curveExtent(c, curveTop, curveBottom);
        touch(curveTop);
        touch(curveBottom);
    }
    // A clef change and a key change before the bar (the signs of the key reach up to a space above the staff).
    if (out.clefChanged)
    {
        const int line = out.clef == Clef::F4 ? 6 : (out.clef == Clef::C3 ? 4 : (out.clef == Clef::C4 ? 6 : 2));
        const smufl::GlyphBox& box = out.clef == Clef::F4 ? smufl::kFClefBox
                                     : (out.clef == Clef::G2 ? smufl::kGClefBox : smufl::kCClefBox);
        touch(spOf(line) + static_cast<double>(box.neY) * 0.8);
        touch(spOf(line) + static_cast<double>(box.swY) * 0.8);
    }
    if (out.keyChanged)
    {
        std::vector<KeyAccidental> signs = keyCancellationNaturals(out.previousKeyCount, out.keyCount, out.clef);
        const auto added = keySignatureAccidentals(out.keyCount, out.clef);
        signs.insert(signs.end(), added.begin(), added.end());
        for (const KeyAccidental& a : signs)
        {
            const auto& box = smufl::kAccidentalBoxes[static_cast<std::size_t>(accidentalGlyphIndex(a.kind))];
            touch(spOf(a.position) + static_cast<double>(box.neY));
            touch(spOf(a.position) + static_cast<double>(box.swY));
        }
    }
    // The ink above the top line at each onset (for the number of the bar).
    {
        const auto raise = [&](std::size_t onset, double ySp)
        {
            if (onset < out.onsets.size() && ySp > 4.0)
                out.onsets[onset].topInk = std::max(out.onsets[onset].topInk, (ySp - 4.0) * kSp);
        };
        for (const StdBeat& beat : out.beats)
        {
            if (beat.rest)
            {
                if (restHidden(out, beat))
                    continue;
                const auto& box = smufl::kRestBoxes[static_cast<std::size_t>(beat.restKind)];
                raise(beat.onset, spOf(restBaseline(out, beat)) + static_cast<double>(box.neY));
                continue;
            }
            for (const StdNote& n : beat.notes)
            {
                raise(beat.onset, spOf(n.position) + 0.5);
                if (n.accidental != AccidentalKind::None)
                    raise(beat.onset, spOf(n.position) +
                                          static_cast<double>(smufl::kAccidentalBoxes[static_cast<std::size_t>(accidentalGlyphIndex(n.accidental))].neY));
            }
            if (beat.hasStem)
                raise(beat.onset, spOf(beat.stemEnd));
            ArticSymbol symbols[4];
            const std::size_t symbolCount = articulationSymbols(beat, symbols, out.percussion);
            for (std::size_t k = 0; k < symbolCount; ++k)
                raise(beat.onset, symbols[k].top);
            for (std::size_t k = 0; k < beat.techCount; ++k)
                raise(beat.onset, beat.techMarks[k].top);
            if (beat.ghost)
                raise(beat.onset, spOf(beat.ghostHigh) + 0.5 + kGhostPadSp);
            if (beat.brush != StrokeDirection::None || beat.arpeggio != StrokeDirection::None)
            {
                double yTop = 0.0;
                double yBottom = 0.0;
                strokeSpan(beat, yTop, yBottom);
                raise(beat.onset, yTop);
            }
        }
        for (const StdCurve& c : out.curves)
        {
            double curveTop = 0.0;
            double curveBottom = 0.0;
            curveExtent(c, curveTop, curveBottom);
            raise(out.beats[c.beat].onset, curveTop);
        }
        for (const StdSpan& span : out.spans)
        {
            const double y = spanArcHeadSp(out, span, !span.down);
            if (span.kind == StdSpanKind::Slide || (span.kind == StdSpanKind::LegatoSlide && span.down))
                raise(out.beats[span.beat].onset, y + 0.5 + kLabelRoomSp);
            else if (!span.down)
                raise(out.beats[span.beat].onset, y + 0.5 + 0.9 + (span.stackedLabel ? kLabelStepSp : 0.0));
        }
    }
    for (const StdSpan& span : out.spans)
    {
        const double y = spanArcHeadSp(out, span, !span.down);
        // (a hammer-on / pull-off whose letter has the "sl." of a slide above it, or that shares its arc with a legato slide: one
        // more label, or the label of the slide at the same height)
        const double room = kArcRoomSp +
                            ((span.kind == StdSpanKind::HammerPull && kStdSlurLetters) || span.kind == StdSpanKind::LegatoSlide ? kLabelRoomSp : 0.0) +
                            (span.stackedLabel ? kLabelStepSp : 0.0);
        if (span.kind == StdSpanKind::Slide)
        {
            // The label "sl." over the line (the end may be higher than the start: some slack).
            touch(y + 0.5 + kLabelRoomSp + 1.0);
            continue;
        }
        if (span.down)
        {
            touch(y - 0.5 - room);
            if (span.kind == StdSpanKind::LegatoSlide)
                touch(y + 0.5 + kLabelRoomSp + 1.0); // its label "sl." is above the heads
        }
        else
            touch(y + 0.5 + room);
    }
    for (const StdTuplet& tuplet : out.tuplets)
    {
        const StemDirection side = tupletSide(out, tuplet);
        const double extreme = spOf(tupletExtreme(out, tuplet, side, ends));
        touch(side == StemDirection::Up ? extreme + kTupletRoomSp : extreme - kTupletRoomSp);
    }
    out.inkAbove = top > 4.0 + 1.0e-9 ? (top - 4.0 + kMarginSp) * kSp : 0.0;
    out.inkBelow = bottom < -1.0e-9 ? (-bottom + kMarginSp) * kSp : 0.0;
    if (!out.percussion) // (the percussion clef stays inside the staff)
    {
        // The clef at the start of a system reaches below the staff.
        const smufl::GlyphBox& box = out.clef == Clef::F4 ? smufl::kFClefBox
                                     : (out.clef == Clef::G2 ? smufl::kGClefBox : smufl::kCClefBox);
        const int line = out.clef == Clef::F4 ? 6 : (out.clef == Clef::C3 ? 4 : (out.clef == Clef::C4 ? 6 : 2));
        out.inkBelow = std::max(out.inkBelow, std::max(0.0, -(spOf(line) + static_cast<double>(box.swY))) * kSp);
    }

    // ---- Upper bound of the primitives (see kMaxStdBarPrimitives) ----
    std::size_t estimate = 0;
    for (const StdBeat& beat : out.beats)
    {
        if (beat.rest)
        {
            estimate += 1 + static_cast<std::size_t>(beat.dots);
            continue;
        }
        estimate += static_cast<std::size_t>(beat.ledger.above + beat.ledger.below);
        estimate += beat.hasStem ? 1 : 0;
        estimate += (beat.hasStem && beat.level >= 1 && !beat.beamed) ? 1 : 0;
        estimate += beat.grace != GraceType::None ? 1 : 0;
        estimate += beat.notes.size() * (2 + static_cast<std::size_t>(beat.dots));
        ArticSymbol symbols[4];
        estimate += articulationSymbols(beat, symbols, out.percussion);
        estimate += beat.techCount;
        GhostRun runs[kMaxGhostRuns];
        estimate += 2 * ghostRuns(beat, runs);
        estimate += beat.hasStem ? static_cast<std::size_t>(beat.tremolo) : 0;
        estimate += (beat.brush != StrokeDirection::None || beat.arpeggio != StrokeDirection::None) ? 2 : 0;
    }
    for (const StdBeamGroup& group : out.beams)
        estimate += static_cast<std::size_t>(group.levels) * group.members.size();
    estimate += 6 * out.tuplets.size();
    for (const StdBeat& beat : out.beats)
        for (const StdNote& n : beat.notes)
            estimate += (n.slideIn != 0 ? 1 : 0) + (n.slideOut != 0 ? 1 : 0);
    for (const StdCurve& c : out.curves)
        estimate += c.primitives;
    out.primitiveEstimate = estimate; // never above kMaxStdBarNotationPrimitives: the beats and notes are capped
    return out;
}

double stdBarNumberPad(const StdBar& bar, std::span<const double> onsetX, double x, double width, double rise, double gap)
{
    double pad = 0.0;
    for (std::size_t o = 0; o < bar.onsets.size() && o < onsetX.size(); ++o)
    {
        const StdOnsetExtent& e = bar.onsets[o];
        if (e.topInk <= rise) // the ink stays below the digits
            continue;
        const double left = onsetX[o] - e.leftInk - e.graceWidth;
        const double right = onsetX[o] + e.rightInk;
        if (right > x && left < x + width)
            pad = std::max(pad, x + width + gap - left);
    }
    return pad;
}

void stdAddIncomingInk(StdBar& current, const StdBar& previous)
{
    using namespace stdimpl;
    for (const StdSpan& span : previous.spans)
    {
        if (!span.destNextBar || span.destNoteIndex < 0)
            continue;
        const StdBeat* beat = findStdBeat(current, span.voice, span.destStart);
        if (beat == nullptr || static_cast<std::size_t>(span.destNoteIndex) >= beat->notes.size() || span.kind == StdSpanKind::Slide)
            continue;
        const double y = spOf(beat->notes[static_cast<std::size_t>(span.destNoteIndex)].position);
        const double room = 0.5 + kArcRoomSp;
        if (span.down)
            current.inkBelow = std::max(current.inkBelow, std::max(0.0, -(y - room) + kMarginSp) * kSp);
        else
            current.inkAbove = std::max(current.inkAbove, std::max(0.0, (y + room) - 4.0 + kMarginSp) * kSp);
    }
}

} // namespace tss::core
