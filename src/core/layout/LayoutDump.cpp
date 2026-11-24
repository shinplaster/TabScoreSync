// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/LayoutDump.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <type_traits>

namespace tss::core
{

namespace
{

/** "%.2f" without a negative zero and independent of the locale of the C library user. */
std::string num(double value)
{
    if (!std::isfinite(value))
        return "nan";
    if (std::abs(value) < 0.005)
        value = 0.0;
    char buffer[48];
    std::snprintf(buffer, sizeof(buffer), "%.2f", value);
    return buffer;
}

const char* statusName(LayoutStatus status)
{
    switch (status)
    {
    case LayoutStatus::Ok:
        return "ok";
    case LayoutStatus::EmptyScore:
        return "empty-score";
    case LayoutStatus::InvalidTrack:
        return "invalid-track";
    case LayoutStatus::UnsupportedTrack:
        return "unsupported-track";
    }
    return "?";
}

const char* roleName(TextRole role)
{
    switch (role)
    {
    case TextRole::FretNumber:
        return "fret";
    case TextRole::BarNumber:
        return "barnum";
    case TextRole::TuningName:
        return "tuning";
    case TextRole::RepeatCount:
        return "repeat";
    case TextRole::GraceFret:
        return "grace";
    case TextRole::TechniqueLabel:
        return "label";
    case TextRole::FreeText:
        return "freetext";
    case TextRole::SectionLetter:
        return "sectionletter";
    case TextRole::SectionText:
        return "sectiontext";
    case TextRole::TempoValue:
        return "tempo";
    case TextRole::EndingLabel:
        return "ending";
    case TextRole::Capo:
        return "capo";
    case TextRole::TechniqueItalic:
        return "italic";
    case TextRole::TrackName:
        return "trackname";
    case TextRole::Direction:
        return "direction";
    case TextRole::TripletFeel:
        return "feel";
    }
    return "?";
}

const char* alignName(TextAlign align)
{
    switch (align)
    {
    case TextAlign::Left:
        return "left";
    case TextAlign::Centre:
        return "centre";
    case TextAlign::Right:
        return "right";
    }
    return "?";
}

std::string hex(std::uint32_t codepoint)
{
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "U+%04X", static_cast<unsigned>(codepoint));
    return buffer;
}

} // namespace

namespace
{
std::string staffKindName(StaffKind kind)
{
    switch (kind)
    {
        case StaffKind::Standard:
            return "standard";
        case StaffKind::Percussion:
            return "percussion";
        case StaffKind::Tab:
            break;
    }
    return "tab";
}
} // namespace

std::string dumpLayout(const LayoutResult& layout)
{
    std::string out;
    out += "layout status=" + std::string(statusName(layout.status)) + " track=" + std::to_string(layout.trackIndex) +
           " strings=" + std::to_string(layout.stringCount) + " zoom=" + num(layout.zoom) +
           " width=" + num(layout.pageWidth) + " height=" + num(layout.totalHeight) +
           " truncated=" + (layout.truncated ? "1" : "0") + " systems=" + std::to_string(layout.systems.size());
    // Only the other arrangements say so: the dump of a tab layout stays what it was. Both has the five-line staff on top of
    // the tab staff; any other arrangement lists its staves.
    // Several tracks: the tracks, and every staff of the first system in order.
    if (layout.shownTracks.size() >= 2)
    {
        out += " tracks=";
        for (std::size_t i = 0; i < layout.shownTracks.size(); ++i)
            out += (i > 0 ? "," : "") + std::to_string(layout.shownTracks[i]);
        if (!layout.systems.empty())
        {
            out += " staves=";
            const auto& staves = layout.systems.front().staves;
            for (std::size_t i = 0; i < staves.size(); ++i)
                out += (i > 0 ? "," : "") + staffKindName(staves[i].kind);
        }
    }
    else if (!layout.systems.empty() && !layout.systems.front().staves.empty())
    {
        const auto& staves = layout.systems.front().staves;
        const bool firstIsStandard = staves.front().kind == StaffKind::Standard;
        if (staves.size() == 1 && staves.front().kind == StaffKind::Percussion)
            out += " notation=percussion";
        else if (staves.size() == 1 && firstIsStandard)
            out += " notation=standard";
        else if (staves.size() == 2 && firstIsStandard && staves[1].kind == StaffKind::Tab)
            out += " notation=both";
        else if (!(staves.size() == 1 && staves.front().kind == StaffKind::Tab))
        {
            out += " staves=";
            for (std::size_t i = 0; i < staves.size(); ++i)
                out += (i > 0 ? "," : "") + staffKindName(staves[i].kind);
        }
    }
    out += "\n";

    for (std::size_t s = 0; s < layout.systems.size(); ++s)
    {
        const SystemLayout& system = layout.systems[s];
        out += "system " + std::to_string(s) + " bounds=" + num(system.bounds.x) + "," + num(system.bounds.y) + "," +
               num(system.bounds.w) + "," + num(system.bounds.h) + " staff=" + num(system.staffTop) + ".." +
               num(system.staffBottom) + "\n";

        for (const BarLayout& bar : system.bars)
        {
            out += "  bar " + std::to_string(bar.masterBarIndex) + " rect=" + num(bar.rect.x) + "," + num(bar.rect.y) +
                   "," + num(bar.rect.w) + "," + num(bar.rect.h) + " len=" + num(bar.lengthPpq) +
                   " end=" + num(bar.endX) + " beats=";
            for (std::size_t i = 0; i < bar.beats.size(); ++i)
            {
                if (i > 0)
                    out += ' ';
                out += num(bar.beats[i].offsetPpqInBar) + "@" + num(bar.beats[i].x);
            }
            out += "\n";
        }

        for (const Primitive& primitive : system.primitives)
        {
            std::visit(
                [&out](const auto& p)
                {
                    using T = std::decay_t<decltype(p)>;
                    if constexpr (std::is_same_v<T, Line>)
                    {
                        out += "  L " + num(p.x1) + " " + num(p.y1) + " " + num(p.x2) + " " + num(p.y2) + " t" +
                               num(p.thickness) + "\n";
                    }
                    else if constexpr (std::is_same_v<T, Rect>)
                    {
                        out += std::string("  R ") + (p.role == RectRole::Knockout ? "knockout " : "fill ") +
                               num(p.rect.x) + " " + num(p.rect.y) + " " + num(p.rect.w) + " " + num(p.rect.h) + "\n";
                    }
                    else if constexpr (std::is_same_v<T, Ellipse>)
                    {
                        out += "  E " + num(p.rect.x) + " " + num(p.rect.y) + " " + num(p.rect.w) + " " + num(p.rect.h) +
                               " t" + num(p.thickness) + "\n";
                    }
                    else if constexpr (std::is_same_v<T, Glyph>)
                    {
                        out += "  G " + hex(p.codepoint) + " " + num(p.x) + " " + num(p.y) + " size" + num(p.size);
                        if (p.repeat > 1)
                            out += " x" + std::to_string(p.repeat) + " step" + num(p.step);
                        out += "\n";
                    }
                    else if constexpr (std::is_same_v<T, Path>)
                    {
                        out += std::string("  P ") + (p.fill ? std::string("fill") : "stroke t" + num(p.thickness));
                        if (!p.fill && p.dashOn > 0.0f)
                            out += " dash" + num(p.dashOn) + "/" + num(p.dashOff);
                        for (const PathSegment& s : p.segments)
                        {
                            switch (s.kind)
                            {
                            case PathSegmentKind::MoveTo:
                                out += " M" + num(s.x1) + "," + num(s.y1);
                                break;
                            case PathSegmentKind::LineTo:
                                out += " L" + num(s.x1) + "," + num(s.y1);
                                break;
                            case PathSegmentKind::QuadTo:
                                out += " Q" + num(s.x1) + "," + num(s.y1) + "," + num(s.x2) + "," + num(s.y2);
                                break;
                            case PathSegmentKind::CubicTo:
                                out += " C" + num(s.x1) + "," + num(s.y1) + "," + num(s.x2) + "," + num(s.y2) + "," +
                                       num(s.x3) + "," + num(s.y3);
                                break;
                            case PathSegmentKind::Close:
                                out += " Z";
                                break;
                            }
                        }
                        out += "\n";
                    }
                    else
                    {
                        out += std::string("  T ") + roleName(p.role) + " " + alignName(p.align) + " " + num(p.x) + " " +
                               num(p.y) + " size" + num(p.size) + " \"" + p.utf8 + "\"\n";
                    }
                },
                primitive);
        }
    }
    return out;
}

} // namespace tss::core
