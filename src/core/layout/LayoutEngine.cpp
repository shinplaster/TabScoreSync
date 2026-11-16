// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/LayoutEngine.h"

#include "core/layout/SmuflMetrics.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <new>
#include <optional>
#include <string>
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
constexpr double kAboveStaff = 2.4; // room above the top tab line (bar numbers; tempo and sections later)
constexpr double kBelowStaff = 3.0; // room below the bottom tab line (rhythm stems later)
constexpr double kSystemGap = 1.5;
constexpr double kRectAbove = 1.8; // bar rect extent above the top line
constexpr double kRectBelow = 2.4; // bar rect extent below the bottom line

// ---- Text ----
constexpr double kFretFontSize = 1.25;
constexpr double kBarNumberFontSize = 0.95;
constexpr double kTuningFontSize = 1.0;
constexpr double kBoldWidthFactor = 1.12; // bold text is wider than the regular face that is measured
constexpr double kRepeatCountFontSize = 1.0;
constexpr double kKnockoutPadX = 0.18;
constexpr double kKnockoutPadY = 0.1;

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

// ---- Decorations ----
constexpr double kThin = smufl::kThinBarlineThickness;
constexpr double kThick = smufl::kThickBarlineThickness;
constexpr double kSeparation = smufl::kThinThickBarlineSeparation;
constexpr double kDotScale = 0.9;
constexpr double kDotWidth = smufl::kRepeatDotBox.advance * kDotScale;
constexpr double kDotGap = 0.3;
constexpr double kRepeatTrailPad = 0.25;
constexpr double kDoubleBarWidth = 0.6;
constexpr double kFinalBarPad = 0.3;
constexpr double kClefPad = 0.6;
constexpr double kNamesPad = 0.8;
constexpr double kTimeSigPad = 0.8;
constexpr double kTimeSigDigitHeight = 0.46; // of the staff height, per digit row

constexpr std::size_t kMaxBeatsPerBar = 16384;
constexpr std::size_t kBarPrimitiveOverhead = 40;   // bar number, time signature, decorations, ...
constexpr std::size_t kSystemPrimitiveOverhead = 48; // staff lines, start line, clef, tuning names
constexpr int kMaxTimeSigDisplay = 99;
constexpr double kMinSignatureStaff = 2.0; // a 1-string staff is 0 high: size the signature as if it were 2 u
constexpr int kMaxFretDisplay = 999;
constexpr int kPollInterval = 32;

/** log2 without libm: exact at powers of two, linear in between (monotonic and deterministic). */
double approxLog2(double x) noexcept
{
    int exponent = 0;
    const double mantissa = std::frexp(x, &exponent); // x = mantissa * 2^exponent, mantissa in [0.5, 1)
    return static_cast<double>(exponent - 1) + (mantissa * 2.0 - 1.0);
}

double clampd(double v, double lo, double hi) noexcept
{
    return v < lo ? lo : (v > hi ? hi : v);
}

struct NoteMark
{
    int string = 1; // 1 = top line
    int fret = 0;
};

struct Onset
{
    Rational start;
    double offsetPpq = 0.0;
    double width = kMinElementWidth; // widest element drawn at the onset (u)
    double minSpace = 0.0;           // distance to the next onset at the very least (u)
    double natSpace = 0.0;
    std::vector<NoteMark> notes; // sorted by string
    int restKind = -1;           // index into smufl::kRest*, -1 = no rest drawn
};

enum class RightStyle
{
    Normal,
    Double,
    RepeatEnd,
    Final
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
    double fixedWidth = 0.0; // everything that does not stretch
    double natFlex = 0.0;
    double minFlex = 0.0;
    /** Upper bound of the primitives the bar produces. */
    std::size_t primEstimate = 0;
};

struct Item
{
    const Beat* beat = nullptr;
    int voice = 0;
};

class Engine
{
public:
    Engine(const ScoreModel& scoreRef, const LayoutSettings& requested, const FontMetrics& metrics,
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
    }

    std::optional<LayoutResult> run();

private:
    bool cancelled() const noexcept
    {
        return isCancelled(cancel);
    }

    float px(double staffUnits) const noexcept
    {
        return static_cast<float>(staffUnits * unit);
    }

    bool measureBar(std::size_t barIndex, BarMeasure& out);
    void finishMeasure(BarMeasure& bar);
    bool emitSystem(LayoutResult& result, std::size_t first, std::size_t count, bool isFirst, bool isLast,
                    double yTop, double startX, double rightEdge);

    // Text and glyph helpers (staff units in, primitives out).
    void addText(SystemLayout& sys, std::string text, double x, double y, double size, TextRole role,
                 TextAlign align) const;
    double fretWidth(int fret) const;

    const ScoreModel& score;
    FontMetrics fm;
    const CancellationToken* cancel;
    LayoutSettings settings;
    double unit = 11.0;

    const Track* track = nullptr;
    int strings = 0;
    double staffHeight = 0.0; // (strings - 1)
    std::vector<BarMeasure> bars;
    std::vector<Item> itemBuffer;
    double namesWidth = 0.0;
    std::vector<std::string> tuningNames;
    // Clef.
    const smufl::GlyphBox* clefBox = nullptr;
    std::uint32_t clefCodepoint = 0;
    double clefScale = 0.0; // staff spaces of the glyph, in u
    double clefRegion = 0.0;
    std::size_t primitiveCount = 0;
    bool onsetsTruncated = false;
};

const char* noteName(int midi) noexcept
{
    static constexpr const char* kNames[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    const int index = ((midi % 12) + 12) % 12;
    return kNames[index];
}

double Engine::fretWidth(int fret) const
{
    return fm.textAdvance(std::to_string(std::clamp(fret, 0, kMaxFretDisplay))) * kFretFontSize;
}

void Engine::addText(SystemLayout& sys, std::string text, double x, double y, double size, TextRole role,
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

bool Engine::measureBar(std::size_t barIndex, BarMeasure& out)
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

    // Collect the beats of all voices of the (first) staff.
    itemBuffer.clear();
    const Bar* bar = nullptr;
    if (!track->staves.empty() && barIndex < track->staves.front().bars.size())
        bar = &track->staves.front().bars[barIndex];
    if (bar != nullptr)
    {
        for (std::size_t v = 0; v < bar->voices.size(); ++v)
        {
            for (const Beat& beat : bar->voices[v].beats)
            {
                if (itemBuffer.size() >= kMaxBeatsPerBar)
                {
                    onsetsTruncated = true; // beats are dropped: the bar is not complete
                    break;
                }
                if (beat.grace != GraceType::None || beat.start.isNegative())
                    continue;
                if (beat.start.toDouble() >= barWhole)
                    continue;
                itemBuffer.push_back({&beat, static_cast<int>(v)});
            }
        }
        std::stable_sort(itemBuffer.begin(), itemBuffer.end(),
                         [](const Item& a, const Item& b) { return a.beat->start < b.beat->start; });
    }

    // Group them into onsets (equal start = one onset).
    auto& onsets = out.onsets;
    onsets.clear();
    for (const Item& item : itemBuffer)
    {
        if (onsets.empty() || !(onsets.back().start == item.beat->start))
        {
            if (onsets.size() >= kMaxLayoutOnsetsPerBar)
            {
                onsetsTruncated = true;
                break; // sorted by start: everything that follows is later in the bar
            }
            Onset onset;
            onset.start = item.beat->start;
            onset.offsetPpq = item.beat->start.toDouble() * 4.0;
            onsets.push_back(std::move(onset));
        }
        Onset& onset = onsets.back();
        for (const Note& note : item.beat->notes)
        {
            if (note.string < 1 || note.string > strings)
                continue;
            const auto pos = std::lower_bound(onset.notes.begin(), onset.notes.end(), note.string,
                                              [](const NoteMark& m, int s) { return m.string < s; });
            if (pos != onset.notes.end() && pos->string == note.string)
                continue; // the same string at the same onset from another voice: draw once
            onset.notes.insert(pos, NoteMark{note.string, std::clamp(note.fret, 0, kMaxFretDisplay)});
        }
        if (item.voice == 0 && item.beat->isRest && item.beat->notes.empty() && onset.restKind < 0)
            onset.restKind = restKindFor(*item.beat, barDuration);
    }

    // Every bar has an onset at 0 so that the cursor has a place to start from.
    if (onsets.empty() || !onsets.front().start.isZero())
    {
        Onset first;
        first.start = Rational(0, 1);
        first.offsetPpq = 0.0;
        onsets.insert(onsets.begin(), std::move(first));
        // The cap is exact: the inserted onset takes the place of the last one.
        if (onsets.size() > kMaxLayoutOnsetsPerBar)
        {
            onsets.pop_back();
            onsetsTruncated = true;
        }
    }

    // Width of what is drawn at each onset.
    for (Onset& onset : onsets)
    {
        double width = kMinElementWidth;
        for (const NoteMark& note : onset.notes)
            width = std::max(width, fretWidth(note.fret) + 2.0 * kKnockoutPadX);
        if (onset.notes.empty() && onset.restKind >= 0)
            width = std::max(width, static_cast<double>(smufl::kRestBoxes[static_cast<std::size_t>(onset.restKind)].width()));
        onset.width = width;
    }
    return true;
}

void Engine::finishMeasure(BarMeasure& bar)
{
    auto& onsets = bar.onsets;
    const std::size_t count = onsets.size();
    bar.natFlex = 0.0;
    bar.minFlex = 0.0;
    bar.primEstimate = 0;
    for (std::size_t i = 0; i < count; ++i)
    {
        Onset& onset = onsets[i];
        double minSpace = 0.0;
        double duration = 0.0; // in quarter notes
        if (i + 1 < count)
        {
            minSpace = 0.5 * (onset.width + onsets[i + 1].width) + kOnsetPad;
            duration = onsets[i + 1].offsetPpq - onset.offsetPpq;
        }
        else
        {
            minSpace = 0.5 * onset.width + kEndPad;
            duration = bar.lengthPpq - onset.offsetPpq;
        }
        duration = clampd(duration, 1.0 / 32.0, 16.0);
        const double relative = std::max(kMinRelativeSpace, 1.0 + kSpacePerOctave * approxLog2(duration));
        onset.minSpace = minSpace;
        onset.natSpace = std::max(minSpace, kQuarterSpace * relative);
        bar.natFlex += onset.natSpace;
        bar.minFlex += onset.minSpace;
        bar.primEstimate += 1 + 2 * onset.notes.size();
    }
    bar.primEstimate += kBarPrimitiveOverhead;
    if (bar.natFlex < kMinBarFlex && count > 0)
    {
        onsets.back().natSpace += kMinBarFlex - bar.natFlex;
        bar.natFlex = kMinBarFlex;
    }

    // Decorations that take room.
    bar.leftWidth = bar.repeatStart ? kThick + kSeparation + kThin + kDotGap + kDotWidth + kRepeatTrailPad : 0.0;
    switch (bar.right)
    {
    case RightStyle::Normal:
        bar.rightWidth = 0.0;
        break;
    case RightStyle::Double:
        bar.rightWidth = kDoubleBarWidth;
        break;
    case RightStyle::RepeatEnd:
        bar.rightWidth = kThick + kSeparation + kThin + kDotGap + kDotWidth + kRepeatTrailPad;
        break;
    case RightStyle::Final:
        bar.rightWidth = kThick + kSeparation + kThin + kFinalBarPad;
        break;
    }

    bar.timeSigWidth = 0.0;
    if (bar.showTimeSig)
    {
        const std::string numerator = std::to_string(bar.timeNum);
        const std::string denominator = std::to_string(bar.timeDen);
        const double rowHeight = kTimeSigDigitHeight * std::max(staffHeight, kMinSignatureStaff);
        const double scale = rowHeight / 2.0; // digits are 2 staff spaces high
        double numWidth = 0.0;
        double denWidth = 0.0;
        for (const char c : numerator)
            numWidth += smufl::kTimeSigBoxes[static_cast<std::size_t>(c - '0')].advance * scale;
        for (const char c : denominator)
            denWidth += smufl::kTimeSigBoxes[static_cast<std::size_t>(c - '0')].advance * scale;
        bar.timeSigWidth = std::max(numWidth, denWidth) + kTimeSigPad;
    }

    bar.fixedWidth = bar.leftWidth + bar.timeSigWidth + kLeadPad + 0.5 * onsets.front().width + bar.rightWidth;
}

std::optional<LayoutResult> Engine::run()
{
    LayoutResult result;
    result.trackIndex = settings.trackIndex;
    result.zoom = settings.zoom;
    result.pageWidth = settings.availableWidth;

    if (score.masterBars.empty() || score.tracks.empty())
    {
        result.status = LayoutStatus::EmptyScore;
        return result;
    }
    if (settings.trackIndex < 0 || static_cast<std::size_t>(settings.trackIndex) >= score.tracks.size())
    {
        result.status = LayoutStatus::InvalidTrack;
        return result;
    }

    track = &score.tracks[static_cast<std::size_t>(settings.trackIndex)];
    strings = std::min(track->stringCount(), kMaxLayoutStrings);
    if (track->instrument == InstrumentKind::Drums || strings < 1)
    {
        result.status = LayoutStatus::UnsupportedTrack;
        return result;
    }
    result.stringCount = strings;
    staffHeight = static_cast<double>(strings - 1);

    // Clef and tuning names (prefix of a system).
    clefBox = strings <= 4 ? &smufl::kTab4StringClefBox : &smufl::kTab6StringClefBox;
    clefCodepoint = strings <= 4 ? smufl::kTab4StringClef : smufl::kTab6StringClef;
    const double clefTarget = std::max(staffHeight, 2.0);
    clefScale = clefTarget / static_cast<double>(clefBox->height());
    clefRegion = kClefPad + static_cast<double>(clefBox->advance) * clefScale + kClefPad;

    tuningNames.clear();
    namesWidth = 0.0;
    for (int s = 0; s < strings; ++s)
    {
        tuningNames.emplace_back(noteName(track->tuningMidi[static_cast<std::size_t>(s)]));
        namesWidth = std::max(namesWidth, fm.textAdvance(tuningNames.back()) * kTuningFontSize * kBoldWidthFactor);
    }
    namesWidth += kNamesPad;

    // ---- Phase 1: measure every bar ----
    bool truncated = false;
    std::size_t barCount = score.masterBars.size();
    if (barCount > kMaxLayoutBars)
    {
        barCount = kMaxLayoutBars;
        truncated = true;
    }
    bars.clear();
    bars.resize(barCount);
    for (std::size_t b = 0; b < barCount; ++b)
    {
        if (b % kPollInterval == 0 && cancelled())
            return std::nullopt;

        BarMeasure& bar = bars[b];
        measureBar(b, bar);

        const MasterBar& master = score.masterBars[b];
        bar.showTimeSig = b == 0 || master.timeSig.numerator != score.masterBars[b - 1].timeSig.numerator ||
                          master.timeSig.denominator != score.masterBars[b - 1].timeSig.denominator;
        if (master.repeatEndCount > 0)
            bar.right = RightStyle::RepeatEnd;
        else if (b + 1 == score.masterBars.size())
            bar.right = RightStyle::Final;
        else if (b + 1 < score.masterBars.size() &&
                 (score.masterBars[b + 1].timeSig.numerator != master.timeSig.numerator ||
                  score.masterBars[b + 1].timeSig.denominator != master.timeSig.denominator ||
                  score.masterBars[b + 1].section.has_value()))
            bar.right = RightStyle::Double;
        else
            bar.right = RightStyle::Normal;
        finishMeasure(bar);
    }

    // ---- Phase 2: break into systems ----
    const double pageU = settings.availableWidth / unit;
    const double rightEdge = pageU - kPageMargin;
    const double firstStart = kPageMargin + namesWidth + clefRegion;
    const double laterStart = kPageMargin + clefRegion;

    struct Plan
    {
        std::size_t first = 0;
        std::size_t count = 0;
        std::size_t estimate = kSystemPrimitiveOverhead; // upper bound of the primitives
    };
    std::vector<Plan> plans;
    {
        std::size_t index = 0;
        while (index < barCount)
        {
            if (cancelled())
                return std::nullopt;
            const double avail = std::max(1.0, rightEdge - (plans.empty() ? firstStart : laterStart));
            Plan plan;
            plan.first = index;
            double used = 0.0;
            while (index < barCount)
            {
                const double width = bars[index].fixedWidth + bars[index].natFlex;
                if (plan.count > 0 && used + width > avail + 1.0e-6)
                    break;
                // A system never gets more than kMaxLayoutSystemPrimitives: the bar starts the next one.
                if (plan.count > 0 && plan.estimate + bars[index].primEstimate > kMaxLayoutSystemPrimitives)
                    break;
                used += width;
                plan.estimate += bars[index].primEstimate;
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

    // ---- Phase 3: place ----
    result.systems.reserve(plans.size());
    double y = kTopMargin;
    for (std::size_t s = 0; s < plans.size(); ++s)
    {
        if (cancelled())
            return std::nullopt;
        if (primitiveCount + plans[s].estimate > kMaxLayoutPrimitives)
        {
            truncated = true;
            break;
        }
        const bool isFirst = s == 0;
        const bool isLast = s + 1 == plans.size() && !truncated;
        if (!emitSystem(result, plans[s].first, plans[s].count, isFirst, isLast, y, isFirst ? firstStart : laterStart,
                        rightEdge))
            return std::nullopt;
        y += (kAboveStaff + staffHeight + kBelowStaff) + kSystemGap;
    }

    result.truncated = truncated || onsetsTruncated;
    result.totalHeight = px(y - kSystemGap + kBottomMargin);
    return result;
}

bool Engine::emitSystem(LayoutResult& result, std::size_t first, std::size_t count, bool isFirst, bool isLast,
                        double yTop, double startX, double rightEdge)
{
    SystemLayout sys;
    const double staffTop = yTop + kAboveStaff;
    const double staffBottom = staffTop + staffHeight;
    const double staffCentre = staffTop + staffHeight * 0.5;
    const double staffLeft = isFirst ? kPageMargin + namesWidth : kPageMargin;

    sys.bounds = {0.0f, px(yTop), static_cast<float>(settings.availableWidth), px(kAboveStaff + staffHeight + kBelowStaff)};
    sys.staffTop = px(staffTop);
    sys.staffBottom = px(staffBottom);

    // ---- Justification ----
    double sumFixed = 0.0;
    double sumNat = 0.0;
    double sumMin = 0.0;
    for (std::size_t i = first; i < first + count; ++i)
    {
        sumFixed += bars[i].fixedWidth;
        sumNat += bars[i].natFlex;
        sumMin += bars[i].minFlex;
    }
    const double avail = std::max(1.0, rightEdge - startX);
    const double natural = sumFixed + sumNat;
    bool shrink = false;
    double stretch = 1.0; // factor on the natural spaces
    double shrinkT = 1.0; // 0 = minimum spaces, 1 = natural spaces
    if (natural > avail)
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

    // Where the last bar ends: the staff stops there (a short last system is not stretched, and a
    // single bar that is wider than the page overflows it).
    double systemEnd = startX;
    for (std::size_t i = first; i < first + count; ++i)
    {
        systemEnd += bars[i].fixedWidth;
        for (const Onset& onset : bars[i].onsets)
            systemEnd += spaceOf(onset);
    }

    auto& prims = sys.primitives;
    prims.reserve(std::min<std::size_t>(count * 40 + 64, kMaxLayoutSystemPrimitives));

    // ---- Staff lines, start line, clef, names ----
    const double lineThickness = std::max(static_cast<double>(smufl::kStaffLineThickness), 1.0 / std::max(unit, 1.0));
    for (int k = 0; k < strings; ++k)
    {
        const float ly = px(staffTop + k);
        prims.emplace_back(Line{px(staffLeft), ly, px(systemEnd), ly, px(lineThickness)});
    }
    prims.emplace_back(Line{px(staffLeft + kThin * 0.5), px(staffTop), px(staffLeft + kThin * 0.5), px(staffBottom),
                            px(kThin)});

    {
        Glyph clef;
        clef.codepoint = clefCodepoint;
        clef.size = px(4.0 * clefScale);
        clef.x = px(staffLeft + kClefPad - static_cast<double>(clefBox->swX) * clefScale);
        clef.y = px(staffCentre + static_cast<double>(clefBox->centreY()) * clefScale);
        prims.emplace_back(clef);
    }

    if (isFirst)
    {
        const double fontSize = kTuningFontSize;
        const double halfDigit = fm.digitHeight * fontSize * 0.5;
        for (int k = 0; k < strings; ++k)
            addText(sys, tuningNames[static_cast<std::size_t>(k)], kPageMargin + namesWidth - 0.3, staffTop + k + halfDigit,
                    fontSize, TextRole::TuningName, TextAlign::Right);
    }

    // ---- Bars ----
    const double fretSize = kFretFontSize;
    const double halfDigit = fm.digitHeight * fretSize * 0.5;
    double x = startX;
    for (std::size_t i = first; i < first + count; ++i)
    {
        if (i % kPollInterval == 0 && cancelled())
            return false;

        const BarMeasure& bar = bars[i];
        const double x0 = x;

        double flex = 0.0;
        for (const Onset& onset : bar.onsets)
            flex += spaceOf(onset);
        const double x1 = x0 + bar.fixedWidth + flex;

        BarLayout layout;
        layout.masterBarIndex = bar.masterBarIndex;
        layout.lengthPpq = bar.lengthPpq;
        layout.rect = {px(x0), px(staffTop - kRectAbove), px(x1 - x0), px(kRectAbove + staffHeight + kRectBelow)};
        layout.endX = px(x1);

        // Bar number.
        addText(sys, std::to_string(bar.masterBarIndex + 1), x0 + 0.25, staffTop - 0.7, kBarNumberFontSize,
                TextRole::BarNumber, TextAlign::Left);

        // Left decoration: repeat start (thick, thin, dots).
        if (bar.repeatStart)
        {
            prims.emplace_back(Line{px(x0 + kThick * 0.5), px(staffTop), px(x0 + kThick * 0.5), px(staffBottom), px(kThick)});
            const double thinX = x0 + kThick + kSeparation + kThin * 0.5;
            prims.emplace_back(Line{px(thinX), px(staffTop), px(thinX), px(staffBottom), px(kThin)});
            for (const double offset : {-1.0, 1.0})
            {
                Glyph dot;
                dot.codepoint = smufl::kRepeatDot;
                dot.size = px(4.0 * kDotScale);
                dot.x = px(x0 + kThick + kSeparation + kThin + kDotGap);
                dot.y = px(staffCentre + offset);
                prims.emplace_back(dot);
            }
        }

        // Time signature.
        double cursorX = x0 + bar.leftWidth;
        if (bar.showTimeSig)
        {
            const double sigHeight = std::max(staffHeight, kMinSignatureStaff);
            const double rowHeight = kTimeSigDigitHeight * sigHeight;
            const double scale = rowHeight / 2.0;
            const double centreX = cursorX + (bar.timeSigWidth) * 0.5;
            const std::string rows[2] = {std::to_string(bar.timeNum), std::to_string(bar.timeDen)};
            const double centresY[2] = {staffCentre - sigHeight * 0.25, staffCentre + sigHeight * 0.25};
            for (int row = 0; row < 2; ++row)
            {
                double width = 0.0;
                for (const char c : rows[row])
                    width += smufl::kTimeSigBoxes[static_cast<std::size_t>(c - '0')].advance * scale;
                double gx = centreX - width * 0.5;
                for (const char c : rows[row])
                {
                    const int digit = c - '0';
                    Glyph glyph;
                    glyph.codepoint = smufl::kTimeSig0 + static_cast<std::uint32_t>(digit);
                    glyph.size = px(4.0 * scale);
                    glyph.x = px(gx);
                    glyph.y = px(centresY[row]);
                    prims.emplace_back(glyph);
                    gx += smufl::kTimeSigBoxes[static_cast<std::size_t>(digit)].advance * scale;
                }
            }
        }
        cursorX += bar.timeSigWidth;

        // Onsets: positions first, then the content.
        double ox = cursorX + kLeadPad + 0.5 * bar.onsets.front().width;
        layout.beats.reserve(bar.onsets.size());
        for (const Onset& onset : bar.onsets)
        {
            layout.beats.push_back({onset.offsetPpq, px(ox)});

            if (!onset.notes.empty())
            {
                for (const NoteMark& note : onset.notes)
                {
                    const double width = fretWidth(note.fret) + 2.0 * kKnockoutPadX;
                    const double height = fm.digitHeight * fretSize + 2.0 * kKnockoutPadY;
                    const double ly = staffTop + (note.string - 1);
                    prims.emplace_back(Rect{RectRole::Knockout,
                                            {px(ox - width * 0.5), px(ly - height * 0.5), px(width), px(height)}});
                }
                for (const NoteMark& note : onset.notes)
                    addText(sys, std::to_string(note.fret), ox, staffTop + (note.string - 1) + halfDigit, fretSize,
                            TextRole::FretNumber, TextAlign::Centre);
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
                prims.emplace_back(rest);
            }
            ox += spaceOf(onset);
        }

        // Right decoration.
        const double thinInside = x1 - kThin * 0.5;
        switch (bar.right)
        {
        case RightStyle::Normal:
            prims.emplace_back(Line{px(thinInside), px(staffTop), px(thinInside), px(staffBottom), px(kThin)});
            break;
        case RightStyle::Double:
            prims.emplace_back(Line{px(thinInside), px(staffTop), px(thinInside), px(staffBottom), px(kThin)});
            prims.emplace_back(Line{px(thinInside - kSeparation - kThin), px(staffTop), px(thinInside - kSeparation - kThin),
                                    px(staffBottom), px(kThin)});
            break;
        case RightStyle::Final:
            prims.emplace_back(Line{px(x1 - kThick * 0.5), px(staffTop), px(x1 - kThick * 0.5), px(staffBottom), px(kThick)});
            prims.emplace_back(Line{px(x1 - kThick - kSeparation - kThin * 0.5), px(staffTop),
                                    px(x1 - kThick - kSeparation - kThin * 0.5), px(staffBottom), px(kThin)});
            break;
        case RightStyle::RepeatEnd:
        {
            prims.emplace_back(Line{px(x1 - kThick * 0.5), px(staffTop), px(x1 - kThick * 0.5), px(staffBottom), px(kThick)});
            const double thinX = x1 - kThick - kSeparation - kThin * 0.5;
            prims.emplace_back(Line{px(thinX), px(staffTop), px(thinX), px(staffBottom), px(kThin)});
            for (const double offset : {-1.0, 1.0})
            {
                Glyph dot;
                dot.codepoint = smufl::kRepeatDot;
                dot.size = px(4.0 * kDotScale);
                dot.x = px(x1 - kThick - kSeparation - kThin - kDotGap - kDotWidth);
                dot.y = px(staffCentre + offset);
                prims.emplace_back(dot);
            }
            if (bar.repeatEndCount > 2)
                addText(sys, "x" + std::to_string(bar.repeatEndCount), x1 - 0.2, staffTop - 0.7, kRepeatCountFontSize,
                        TextRole::RepeatCount, TextAlign::Right);
            break;
        }
        }

        sys.bars.push_back(std::move(layout));
        x = x1;
    }

    primitiveCount += sys.primitives.size();
    result.systems.push_back(std::move(sys));
    return true;
}

} // namespace

int firstTabTrackIndex(const ScoreModel& score) noexcept
{
    for (std::size_t i = 0; i < score.tracks.size(); ++i)
    {
        const Track& track = score.tracks[i];
        if (track.instrument != InstrumentKind::Drums && !track.tuningMidi.empty())
            return static_cast<int>(i);
    }
    return 0;
}

std::optional<LayoutResult> layoutScore(const ScoreModel& score, const LayoutSettings& settings,
                                        const FontMetrics& fontMetrics, const CancellationToken* cancel)
{
    try
    {
        Engine engine(score, settings, fontMetrics, cancel);
        return engine.run();
    }
    catch (...) // std::bad_alloc and anything else: the public API does not throw
    {
        return std::nullopt;
    }
}

} // namespace tss::core
