// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/NotationText.h"

#include "core/text/DisplayText.h"

#include <algorithm>
#include <cmath>

namespace tss::core
{

namespace
{

constexpr int kMaxFretText = 999;
constexpr int kMaxCombiningMarks = 2;
constexpr std::uint32_t kMaxEndingsListed = 8;

constexpr const char* kQuarter = "\xC2\xBC";      // U+00BC
constexpr const char* kHalf = "\xC2\xBD";         // U+00BD
constexpr const char* kThreeQuarters = "\xC2\xBE"; // U+00BE

/** Length in bytes of the UTF-8 sequence at `i` and its code point (an invalid byte counts as one). */
std::size_t decodeStep(std::string_view s, std::size_t i, char32_t& codePoint) noexcept
{
    const auto b0 = static_cast<unsigned char>(s[i]);
    std::size_t extra = 0;
    char32_t cp = b0;
    if (b0 < 0x80)
    {
        codePoint = b0;
        return 1;
    }
    if ((b0 & 0xE0) == 0xC0)
    {
        extra = 1;
        cp = b0 & 0x1Fu;
    }
    else if ((b0 & 0xF0) == 0xE0)
    {
        extra = 2;
        cp = b0 & 0x0Fu;
    }
    else if ((b0 & 0xF8) == 0xF0)
    {
        extra = 3;
        cp = b0 & 0x07u;
    }
    else
    {
        codePoint = 0xFFFD;
        return 1;
    }
    if (extra >= s.size() - i)
    {
        codePoint = 0xFFFD;
        return 1;
    }
    for (std::size_t k = 1; k <= extra; ++k)
    {
        const auto b = static_cast<unsigned char>(s[i + k]);
        if ((b & 0xC0) != 0x80)
        {
            codePoint = 0xFFFD;
            return 1;
        }
        cp = (cp << 6) | (b & 0x3Fu);
    }
    codePoint = cp;
    return extra + 1;
}

} // namespace

std::string fretText(int fret, std::uint8_t style)
{
    std::string text = (style & FretStyle::kDead) != 0 ? std::string("x") : std::to_string(std::clamp(fret, 0, kMaxFretText));
    if ((style & FretStyle::kNaturalHarmonic) != 0 && (style & FretStyle::kDead) == 0)
        text = "<" + text + ">";
    if ((style & (FretStyle::kTieDestination | FretStyle::kGhost)) != 0)
        text = "(" + text + ")";
    return text;
}

bool isFretCircled(const Rational& noteValue) noexcept
{
    return !noteValue.isNegative() && noteValue >= Rational(1, 2);
}

std::string bendLabel(double quarterTones)
{
    if (!std::isfinite(quarterTones))
        return {};
    const double rounded = std::round(std::min(quarterTones, 1000.0));
    if (rounded < 1.0)
        return {};
    const auto total = static_cast<int>(rounded);
    const int whole = total / 4;
    const int fraction = total % 4;

    if (fraction == 0)
        return whole == 1 ? std::string("full") : std::to_string(whole);

    const char* mark = fraction == 1 ? kQuarter : (fraction == 2 ? kHalf : kThreeQuarters);
    if (whole == 0)
        return mark;
    return std::to_string(whole) + mark;
}

int bendQuarterTonesOf(const NoteEffects& effects) noexcept
{
    if (effects.bendKind == BendKind::None)
        return 0;
    double best = 0.0;
    for (const BendPoint& point : effects.bendPoints)
        if (std::isfinite(point.quarterTones))
            best = std::max(best, point.quarterTones);
    if (best < 0.5)
        return 0;
    return static_cast<int>(std::min(255.0, std::round(best)));
}

const char* jumpLabel(DirectionJump jump) noexcept
{
    switch (jump)
    {
    case DirectionJump::DaCapo:
        return "Da Capo";
    case DirectionJump::DaCapoAlCoda:
        return "D.C. al Coda";
    case DirectionJump::DaCapoAlDoubleCoda:
        return "D.C. al Double Coda";
    case DirectionJump::DaCapoAlFine:
        return "D.C. al Fine";
    case DirectionJump::DaSegno:
        return "Dal Segno";
    case DirectionJump::DaSegnoAlCoda:
        return "D.S. al Coda";
    case DirectionJump::DaSegnoAlDoubleCoda:
        return "D.S. al Double Coda";
    case DirectionJump::DaSegnoAlFine:
        return "D.S. al Fine";
    case DirectionJump::DaSegnoSegno:
        return "Dal Segno Segno";
    case DirectionJump::DaSegnoSegnoAlCoda:
        return "D.S.S. al Coda";
    case DirectionJump::DaSegnoSegnoAlDoubleCoda:
        return "D.S.S. al Double Coda";
    case DirectionJump::DaSegnoSegnoAlFine:
        return "D.S.S. al Fine";
    case DirectionJump::DaCoda:
        return "Da Coda";
    case DirectionJump::DaDoubleCoda:
        return "Da Double Coda";
    }
    return "";
}

std::string endingLabel(std::uint32_t passMask)
{
    // Runs of consecutive passes are written as a range ("1-2"); the runs are joined with ", ".
    std::string label;
    std::uint32_t listed = 0;
    std::uint32_t numbers = 0;
    std::uint32_t bit = 0;
    while (bit < 32)
    {
        if ((passMask & (1u << bit)) == 0)
        {
            ++bit;
            continue;
        }
        std::uint32_t last = bit;
        while (last + 1 < 32 && (passMask & (1u << (last + 1))) != 0)
            ++last;
        if (listed == kMaxEndingsListed)
        {
            label += ", ...";
            return label;
        }
        if (listed > 0)
            label += ", ";
        label += std::to_string(bit + 1);
        if (last > bit)
            label += "-" + std::to_string(last + 1);
        numbers += last - bit + 1;
        ++listed;
        bit = last + 1;
    }
    if (numbers == 1)
        label += "."; // a single pass keeps its dot: "3."
    return label;
}

TextRole techniqueRoleFor(std::string_view label) noexcept
{
    return label == "sl." || label == "let ring" ? TextRole::TechniqueItalic : TextRole::TechniqueLabel;
}

const char* harmonicLabel(HarmonicType type) noexcept
{
    switch (type)
    {
    case HarmonicType::Artificial:
        return "A.H.";
    case HarmonicType::Pinch:
        return "P.H.";
    case HarmonicType::Tap:
        return "T.H.";
    case HarmonicType::Semi:
        return "S.H.";
    case HarmonicType::Feedback:
        return "Fb.";
    case HarmonicType::None:
    case HarmonicType::Natural:
        break;
    }
    return "";
}

std::string sanitizeLabel(std::string_view utf8)
{
    // Replace each run of code points that no embedded font has (emoji, symbols, private use, joiners and
    // variation selectors) by a single "?" and every control character by a blank, before anything else:
    // such a character would otherwise need a system fallback font for every one of them.
    std::string flat;
    flat.reserve(utf8.size());
    bool inBlockedRun = false;
    int marks = 0; // combining marks in a row
    for (std::size_t i = 0; i < utf8.size();)
    {
        char32_t cp = 0;
        const std::size_t length = decodeStep(utf8, i, cp);
        if (cp < 0x20 || (cp >= 0x7F && cp <= 0x9F))
        {
            inBlockedRun = false;
            marks = 0;
            flat += ' '; // a control character (tab, line feed, ...) is a blank
        }
        else if (isBlockedLabelCodePoint(cp))
        {
            marks = 0;
            if (!inBlockedRun)
                flat += '?';
            inBlockedRun = true;
        }
        else
        {
            inBlockedRun = false;
            // A stack of combining marks grows into the rows above and below the text: keep two per base.
            if (isCombiningMarkCodePoint(cp))
            {
                if (++marks <= kMaxCombiningMarks)
                    flat.append(utf8.substr(i, length));
            }
            else
            {
                marks = 0;
                flat.append(utf8.substr(i, length));
            }
        }
        i += length;
    }

    // Invisible formatting characters that remain are shown as visible escapes.
    const juce::String safe = makeDisplaySafe(juce::String::fromUTF8(flat.c_str(), static_cast<int>(flat.size())));
    return safe.trim().toStdString();
}

std::string fitText(std::string_view utf8, double maxWidth, double size, const FontMetrics& metrics)
{
    if (!(size > 0.0) || !std::isfinite(maxWidth))
        return {};
    const double fullWidth = static_cast<double>(metrics.textAdvance(utf8)) * size;
    if (fullWidth <= maxWidth)
        return std::string(utf8);

    const double ellipsis = static_cast<double>(metrics.textAdvance("...")) * size;
    const double budget = maxWidth - ellipsis;
    if (budget < 0.0)
        return {};

    double used = 0.0;
    std::size_t end = 0;
    while (end < utf8.size())
    {
        char32_t cp = 0;
        const std::size_t length = decodeStep(utf8, end, cp);
        const double next = used + static_cast<double>(metrics.advanceOf(cp)) * size;
        if (next > budget)
            break;
        used = next;
        end += length;
    }
    return std::string(utf8.substr(0, end)) + "...";
}

} // namespace tss::core
