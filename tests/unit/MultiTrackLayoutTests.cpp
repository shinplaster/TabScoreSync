// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// Phase 6b: several tracks in one layout (stacked tracks that share the columns of the bars).
// band.gp: 0 guitar (6 strings), 1 bass (4 strings), 2 drum kit (a percussion staff), 3 piano (a grand staff).

#include "TestSupport.h"

#include "core/CancellationToken.h"
#include "core/layout/BarHitTest.h"
#include "core/layout/CursorMapping.h"
#include "core/layout/EditorSize.h"
#include "core/layout/FontMetrics.h"
#include "core/layout/LayoutDump.h"
#include "core/layout/LayoutEngine.h"
#include "core/layout/TrackBudget.h"
#include "core/layout/SmuflMetrics.h"
#include "core/layout/StaffSlots.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <set>
#include <string>
#include <variant>
#include <vector>

using namespace tss::test;
using Catch::Approx;

namespace
{

const FontMetrics kMetrics = FontMetrics::nominal();
constexpr double kUnit = 11.0;

LayoutSettings settingsFor(std::initializer_list<TrackView> views, LayoutMode mode = LayoutMode::Page, double width = 900.0)
{
    LayoutSettings settings;
    settings.mode = mode;
    settings.availableWidth = width;
    for (const TrackView& view : views)
        settings.tracks.push(view);
    return settings;
}

LayoutSettings singleSettings(int track, NotationMode notation, LayoutMode mode = LayoutMode::Page, double width = 900.0)
{
    LayoutSettings settings;
    settings.trackIndex = track;
    settings.notation = notation;
    settings.mode = mode;
    settings.availableWidth = width;
    return settings;
}

LayoutResult mustLayout(const ScoreModel& score, const LayoutSettings& settings)
{
    auto layout = layoutScore(score, settings, kMetrics);
    REQUIRE(layout.has_value());
    return std::move(*layout);
}

ScoreModel loadBand(const char* name = "band")
{
    auto loaded = loadFixture(name);
    REQUIRE(loaded.ok());
    return std::move(*loaded.score);
}

std::vector<const Text*> textsOf(const SystemLayout& system, TextRole role)
{
    std::vector<const Text*> out;
    for (const Primitive& primitive : system.primitives)
        if (const auto* text = std::get_if<Text>(&primitive))
            if (text->role == role)
                out.push_back(text);
    return out;
}

std::size_t countTexts(const LayoutResult& layout, TextRole role)
{
    std::size_t count = 0;
    for (const auto& system : layout.systems)
        count += textsOf(system, role).size();
    return count;
}

/** The lines of the staves (horizontal, inside a staff of the system): their smallest x1. */
float staffLeftOf(const SystemLayout& system)
{
    float left = 1.0e30f;
    for (const Primitive& primitive : system.primitives)
        if (const auto* line = std::get_if<Line>(&primitive))
            if (line->y1 == line->y2 && line->x1 < line->x2)
                for (const StaffExtent& staff : system.staves)
                    if (line->y1 >= staff.top - 0.01f && line->y1 <= staff.bottom + 0.01f)
                        left = std::min(left, line->x1);
    return left;
}

std::vector<int> beatsOffsets(const BarLayout& bar)
{
    std::vector<int> out;
    for (const BeatPosition& beat : bar.beats)
        out.push_back(static_cast<int>(std::lround(beat.offsetPpqInBar * 1000.0)));
    return out;
}

} // namespace

TEST_CASE("Several tracks: the status and what is dropped", "[multitrack]")
{
    const auto score = loadBand();
    // The drum kit is a percussion staff; a track without a staff is what cannot be drawn.
    CHECK(mustLayout(score, settingsFor({{2, NotationMode::Tab}})).status == LayoutStatus::Ok);
    ScoreModel noStaff = score;
    noStaff.tracks[2].staves.clear();
    CHECK(mustLayout(noStaff, settingsFor({{2, NotationMode::Tab}})).status == LayoutStatus::UnsupportedTrack);
    CHECK(mustLayout(noStaff, settingsFor({{2, NotationMode::Tab}, {2, NotationMode::Standard}})).status ==
          LayoutStatus::UnsupportedTrack);
    CHECK(mustLayout(score, settingsFor({{99, NotationMode::Tab}, {98, NotationMode::Tab}})).status == LayoutStatus::InvalidTrack);
    CHECK(mustLayout(noStaff, settingsFor({{2, NotationMode::Tab}, {99, NotationMode::Tab}})).status == LayoutStatus::InvalidTrack);

    // The track without a staff and the bad index are left out; the rest is drawn.
    const auto layout = mustLayout(noStaff, settingsFor({{0, NotationMode::Tab}, {2, NotationMode::Tab}, {99, NotationMode::Tab},
                                                           {3, NotationMode::Tab}}));
    REQUIRE(layout.ok());
    CHECK(layout.shownTracks == std::vector<int>{0, 3});
    CHECK(layout.trackIndex == 0);
    CHECK(layout.stringCount == 6);

    ScoreModel empty = score;
    empty.masterBars.clear();
    CHECK(mustLayout(empty, settingsFor({{0, NotationMode::Tab}, {1, NotationMode::Tab}})).status == LayoutStatus::EmptyScore);
}

TEST_CASE("Several tracks: score order, the staves and the extents of the tracks", "[multitrack]")
{
    const auto score = loadBand();
    // (Asked in a different order: the layout has them in score order.)
    const auto layout = mustLayout(score, settingsFor({{3, NotationMode::Tab}, {1, NotationMode::Both}, {0, NotationMode::Tab}}));
    REQUIRE(layout.ok());
    CHECK(layout.shownTracks == std::vector<int>{0, 1, 3});
    CHECK(dumpLayout(layout).find(" tracks=0,1,3 staves=tab,standard,tab,standard,standard") != std::string::npos);

    const float gap = static_cast<float>(2.8 * kUnit) - 0.01f;
    for (const auto& system : layout.systems)
    {
        std::vector<int> order;
        for (const StaffExtent& staff : system.staves)
            order.push_back(staff.trackIndex);
        CHECK(order == std::vector<int>{0, 1, 1, 3, 3});
        CHECK(system.staffTop == system.staves.front().top);
        CHECK(system.staffBottom == system.staves.back().bottom);
        for (std::size_t i = 1; i < system.staves.size(); ++i)
        {
            CHECK(system.staves[i].top > system.staves[i - 1].bottom);
            if (system.staves[i].trackIndex != system.staves[i - 1].trackIndex)
                CHECK(system.staves[i].top - system.staves[i - 1].bottom >= gap); // kTrackStaffGap
        }
        REQUIRE(system.tracks.size() == 3);
        for (std::size_t t = 0; t < 3; ++t)
        {
            CHECK(system.tracks[t].trackIndex == layout.shownTracks[t]);
            CHECK(system.tracks[t].top < system.tracks[t].bottom);
            if (t > 0)
                CHECK(system.tracks[t].top > system.tracks[t - 1].bottom); // the blocks do not overlap
            // The staves of a track are inside its block.
            for (const StaffExtent& staff : system.staves)
                if (staff.trackIndex == system.tracks[t].trackIndex)
                {
                    CHECK(staff.top >= system.tracks[t].top);
                    CHECK(staff.bottom <= system.tracks[t].bottom + 0.01f);
                }
        }
        // The band of the system is from the top of the first block to the bottom of the last.
        CHECK(system.bounds.y == Approx(system.tracks.front().top).margin(0.01));
        CHECK(system.bounds.bottom() == Approx(system.tracks.back().bottom).margin(0.01));
    }
}

TEST_CASE("Several tracks: the names are written on every system, horizontally, left of the staves", "[multitrack]")
{
    const auto score = loadBand();
    const auto layout = mustLayout(score, settingsFor({{0, NotationMode::Tab}, {1, NotationMode::Tab}, {3, NotationMode::Tab}}));
    REQUIRE(layout.ok());
    REQUIRE(layout.systems.size() >= 2);
    const std::vector<std::string> expected{score.tracks[0].shortName, score.tracks[1].shortName, score.tracks[3].shortName};
    const float nameX = textsOf(layout.systems.front(), TextRole::TrackName).front()->x;
    for (const auto& system : layout.systems)
    {
        const auto names = textsOf(system, TextRole::TrackName);
        REQUIRE(names.size() == 3);
        const float left = staffLeftOf(system);
        for (std::size_t t = 0; t < 3; ++t)
        {
            CAPTURE(t);
            CHECK(names[t]->utf8 == expected[t]);
            CHECK(names[t]->align == TextAlign::Right);
            CHECK(names[t]->x < left);
            CHECK(names[t]->x == nameX); // one x for every track on every system (right-aligned at the edge of the column)
            // Centred on the staves of its track (the baseline is a little below the middle).
            float top = 1.0e30f;
            float bottom = -1.0e30f;
            for (const StaffExtent& staff : system.staves)
                if (staff.trackIndex == layout.shownTracks[t])
                {
                    top = std::min(top, staff.top);
                    bottom = std::max(bottom, staff.bottom);
                }
            CHECK(std::abs(names[t]->y - 0.5f * (top + bottom)) < 0.6f * names[t]->size);
        }
    }
    // One track: no name (the layout of one track is what it always was).
    const auto single = mustLayout(score, singleSettings(0, NotationMode::Tab));
    CHECK(countTexts(single, TextRole::TrackName) == 0);
}

TEST_CASE("Several tracks: a name falls back to the full name, is sanitized and fitted", "[multitrack]")
{
    auto score = loadBand();
    score.tracks[0].shortName.clear();
    score.tracks[0].name = "Guitar";
    score.tracks[1].shortName = std::string(200, 'W') + "\x01";
    const auto layout = mustLayout(score, settingsFor({{0, NotationMode::Tab}, {1, NotationMode::Tab}}));
    REQUIRE(layout.ok());
    const auto names = textsOf(layout.systems.front(), TextRole::TrackName);
    REQUIRE(names.size() == 2);
    CHECK(names[0]->utf8 == "Guitar");
    // Without the control character, and fitted (with an ellipsis) to the width of the column (8 u).
    CHECK(names[1]->utf8.find('\x01') == std::string::npos);
    CHECK(names[1]->utf8.size() <= 24 * 3);
    CHECK(kMetrics.textAdvance(names[1]->utf8) * names[1]->size <= static_cast<float>(8.0 * kUnit) + 0.5f);
    CHECK(names[1]->utf8.size() < 200);
}

TEST_CASE("Several tracks: the staves start at the same x on every system", "[multitrack]")
{
    const auto score = loadBand();
    const auto layout = mustLayout(score, settingsFor({{0, NotationMode::Tab}, {1, NotationMode::Tab}, {3, NotationMode::Tab}}));
    REQUIRE(layout.systems.size() >= 3);
    const float later = staffLeftOf(layout.systems[1]);
    for (std::size_t s = 2; s < layout.systems.size(); ++s)
        CHECK(staffLeftOf(layout.systems[s]) == later);
    // The first system is indented by the tuning names (as with one track), not by the names of the tracks.
    CHECK(staffLeftOf(layout.systems[0]) > later);
    // The staves of all the tracks of a system start together.
    for (const auto& system : layout.systems)
    {
        std::set<float> starts;
        for (const Primitive& primitive : system.primitives)
            if (const auto* line = std::get_if<Line>(&primitive))
                if (line->y1 == line->y2 && line->x1 < line->x2)
                    for (const StaffExtent& staff : system.staves)
                        if (line->y1 >= staff.top - 0.01f && line->y1 <= staff.bottom + 0.01f)
                            starts.insert(line->x1);
        CHECK(starts.size() == 1);
    }
}

TEST_CASE("Several tracks: one line joins the staves, brackets and braces per track", "[multitrack]")
{
    const auto score = loadBand();
    const float thick = static_cast<float>(0.38 * kUnit);
    const auto joined = [&](const SystemLayout& system)
    {
        int count = 0;
        for (const Primitive& primitive : system.primitives)
            if (const auto* line = std::get_if<Line>(&primitive))
                if (line->x1 == line->x2 && std::abs(line->y1 - system.staffTop) < 0.01f &&
                    std::abs(line->y2 - system.staffBottom) < 0.01f)
                    ++count;
        return count;
    };
    const auto brackets = [&](const SystemLayout& system)
    {
        int count = 0;
        for (const Primitive& primitive : system.primitives)
            if (const auto* line = std::get_if<Line>(&primitive))
                if (line->x1 == line->x2 && std::abs(line->thickness - std::max(thick, 1.0f)) < 0.01f)
                    ++count;
        return count;
    };
    const auto paths = [&](const SystemLayout& system)
    {
        int count = 0;
        for (const Primitive& primitive : system.primitives)
            if (const auto* path = std::get_if<Path>(&primitive))
                if (path->fill)
                    ++count;
        return count;
    };

    // Guitar and bass as tab staves, the piano as a grand staff.
    const auto tabs = mustLayout(score, settingsFor({{0, NotationMode::Tab}, {1, NotationMode::Tab}}));
    for (const auto& system : tabs.systems)
    {
        CHECK(joined(system) == 1);
        CHECK(brackets(system) == 0); // single staves: no bracket
    }
    const auto withPiano = mustLayout(score, settingsFor({{0, NotationMode::Tab}, {1, NotationMode::Tab}, {3, NotationMode::Tab}}));
    REQUIRE(withPiano.systems.size() == tabs.systems.size());
    for (std::size_t s = 0; s < withPiano.systems.size(); ++s)
    {
        CHECK(joined(withPiano.systems[s]) == 1);
        CHECK(brackets(withPiano.systems[s]) == 0);
        CHECK(paths(withPiano.systems[s]) > paths(tabs.systems[s])); // the brace of the grand staff
    }
    // A bracket per track that has a five-line and a tab staff.
    const auto both = mustLayout(score, settingsFor({{0, NotationMode::Both}, {1, NotationMode::Both}, {3, NotationMode::Tab}}));
    for (const auto& system : both.systems)
    {
        CHECK(joined(system) == 1);
        CHECK(brackets(system) == 2);
    }
    // One track: no line of its own over the staves beyond what it always drew.
    const auto single = mustLayout(score, singleSettings(0, NotationMode::Both));
    CHECK(brackets(single.systems.front()) == 1);
}

TEST_CASE("Several tracks: the bar numbers, the tempo, the repeat counts and the endings are the top track's", "[multitrack][repeats]")
{
    const auto score = loadBand("band_repeats");
    const auto multi = mustLayout(score, settingsFor({{0, NotationMode::Tab}, {1, NotationMode::Tab}, {3, NotationMode::Tab}}));
    const auto top = mustLayout(score, singleSettings(0, NotationMode::Tab));
    REQUIRE(multi.ok());
    CHECK(countTexts(top, TextRole::BarNumber) > 0);
    for (const TextRole role : {TextRole::BarNumber, TextRole::TempoValue, TextRole::RepeatCount, TextRole::EndingLabel,
                                TextRole::SectionLetter, TextRole::SectionText})
    {
        CAPTURE(static_cast<int>(role));
        CHECK(countTexts(multi, role) == countTexts(top, role));
    }
    CHECK(countTexts(multi, TextRole::RepeatCount) > 0);
    CHECK(countTexts(multi, TextRole::EndingLabel) > 0);
    CHECK(countTexts(multi, TextRole::TempoValue) > 0);
    // They are above the first track.
    for (const auto& system : multi.systems)
    {
        const float firstTrackTop = system.staves.front().top;
        for (const TextRole role : {TextRole::BarNumber, TextRole::TempoValue, TextRole::RepeatCount, TextRole::EndingLabel})
            for (const Text* text : textsOf(system, role))
                CHECK(text->y <= firstTrackTop);
    }
    // The repeat signs are on every track: the dots are drawn on each staff, as when the tracks are alone.
    const auto dotsIn = [](const LayoutResult& layout)
    {
        std::size_t dots = 0;
        for (const auto& system : layout.systems)
            for (const Primitive& primitive : system.primitives)
                if (const auto* glyph = std::get_if<Glyph>(&primitive))
                    if (glyph->codepoint == smufl::kRepeatDot)
                        ++dots;
        return dots;
    };
    std::size_t alone = 0;
    for (const auto& pick : {std::pair{0, NotationMode::Tab}, std::pair{1, NotationMode::Tab}, std::pair{3, NotationMode::Tab}})
        alone += dotsIn(mustLayout(score, singleSettings(pick.first, pick.second)));
    CHECK(alone > 0);
    CHECK(dotsIn(multi) == alone);
}

TEST_CASE("Several tracks: the beats are the union of the columns of the tracks and every note stands on one", "[multitrack]")
{
    const auto score = loadBand();
    const auto multi = mustLayout(score, settingsFor({{0, NotationMode::Tab}, {1, NotationMode::Tab}, {3, NotationMode::Tab}}));
    REQUIRE(multi.ok());
    const auto a = mustLayout(score, singleSettings(0, NotationMode::Tab));
    const auto b = mustLayout(score, singleSettings(1, NotationMode::Tab));
    const auto c = mustLayout(score, singleSettings(3, NotationMode::Tab));

    const auto barOf = [](const LayoutResult& layout, int masterBar) -> const BarLayout&
    {
        const BarLayout* found = nullptr;
        for (const auto& system : layout.systems)
            for (const auto& bar : system.bars)
                if (bar.masterBarIndex == masterBar)
                    found = &bar;
        REQUIRE(found != nullptr);
        return *found;
    };
    for (int bar = 0; bar < 10; ++bar)
    {
        CAPTURE(bar);
        std::set<int> expected;
        for (const auto* layout : {&a, &b, &c})
            for (const int offset : beatsOffsets(barOf(*layout, bar)))
                expected.insert(offset);
        const auto got = beatsOffsets(barOf(multi, bar));
        CHECK(std::vector<int>(expected.begin(), expected.end()) == got);
        const BarLayout& shared = barOf(multi, bar);
        for (std::size_t i = 1; i < shared.beats.size(); ++i)
            CHECK(shared.beats[i].x > shared.beats[i - 1].x);
        CHECK(shared.beats.front().x > shared.rect.x);
        CHECK(shared.endX > shared.beats.back().x);
    }

    // Every fret number is centred on a beat of its bar.
    for (const auto& system : multi.systems)
    {
        std::vector<float> xs;
        for (const BarLayout& bar : system.bars)
            for (const BeatPosition& beat : bar.beats)
                xs.push_back(beat.x);
        for (const Text* text : textsOf(system, TextRole::FretNumber))
        {
            const bool onBeat = std::any_of(xs.begin(), xs.end(), [&](float x) { return std::abs(x - text->x) < 0.05f; });
            CHECK(onBeat);
        }
    }
}

TEST_CASE("Several tracks: a bar is as wide as the widest it is in any track, and a row is at least as long as each track alone", "[multitrack][row]")
{
    const auto score = loadBand();
    const auto multi = mustLayout(score, settingsFor({{0, NotationMode::Tab}, {1, NotationMode::Both}, {3, NotationMode::Tab}},
                                                       LayoutMode::Horizontal));
    REQUIRE(multi.ok());
    for (const auto& pick : {std::pair{0, NotationMode::Tab}, std::pair{1, NotationMode::Both}, std::pair{3, NotationMode::Tab}})
    {
        const auto alone = mustLayout(score, singleSettings(pick.first, pick.second, LayoutMode::Horizontal));
        CAPTURE(pick.first);
        CHECK(multi.totalWidth >= alone.totalWidth - 0.01);
        CHECK(multi.pinnedHeaderWidth >= alone.pinnedHeaderWidth - 0.01f);
    }

    // On a page every bar has one width in the system, from the one bar of the layout.
    const auto page = mustLayout(score, settingsFor({{0, NotationMode::Tab}, {1, NotationMode::Tab}}));
    for (const auto& system : page.systems)
    {
        float width = 0.0f;
        for (const auto& bar : system.bars)
            width += bar.rect.w;
        CHECK(system.bars.front().rect.x + width == Approx(system.bars.back().endX).margin(0.05));
    }
}

TEST_CASE("Several tracks: the cursor and the hit test cover all the tracks", "[multitrack][cursor]")
{
    const auto score = loadBand();
    const auto layout = mustLayout(score, settingsFor({{0, NotationMode::Tab}, {1, NotationMode::Both}, {3, NotationMode::Tab}}));
    REQUIRE(layout.ok());
    for (int bar : {0, 3, 9})
    {
        CAPTURE(bar);
        const auto place = locateCursor(layout, bar, 0.0);
        REQUIRE(place.has_value());
        const SystemLayout& system = layout.systems[place->systemIndex];
        CHECK(place->lineTop <= system.staffTop);
        CHECK(place->lineBottom >= system.staffBottom);
        CHECK(place->barRect.y <= system.staffTop);
        CHECK(place->barRect.bottom() >= system.staffBottom);
        // A click in the gap between two tracks is on the bar.
        for (std::size_t t = 1; t < system.tracks.size(); ++t)
        {
            float lastBottom = -1.0f;
            float nextTop = 1.0e30f;
            for (const StaffExtent& staff : system.staves)
            {
                if (staff.trackIndex == system.tracks[t - 1].trackIndex)
                    lastBottom = std::max(lastBottom, staff.bottom);
                if (staff.trackIndex == system.tracks[t].trackIndex)
                    nextTop = std::min(nextTop, staff.top);
            }
            const float y = 0.5f * (lastBottom + nextTop);
            CHECK(hitTestBar(layout, place->barRect.x + 0.5f * place->barRect.w, y) == bar);
        }
    }
}

TEST_CASE("Several tracks in a row: the pinned header has the names, every clef and the line", "[multitrack][row]")
{
    const auto score = loadBand();
    const auto layout = mustLayout(score, settingsFor({{0, NotationMode::Tab}, {1, NotationMode::Both}, {3, NotationMode::Tab}},
                                                        LayoutMode::Horizontal));
    REQUIRE(layout.ok());
    REQUIRE(layout.pinnedHeader.has_value());
    const SystemLayout& header = *layout.pinnedHeader;
    CHECK(layout.pinnedHeaderWidth > 0.0f);
    CHECK(header.bounds.w == layout.pinnedHeaderWidth);
    CHECK(header.staves == layout.systems.front().staves);
    CHECK(textsOf(header, TextRole::TrackName).size() == 3);
    CHECK(textsOf(header, TextRole::TuningName).size() == 6 + 4);
    int clefs = 0;
    int lines = 0;
    for (const Primitive& primitive : header.primitives)
    {
        if (std::holds_alternative<Glyph>(primitive))
            ++clefs;
        if (const auto* line = std::get_if<Line>(&primitive))
            if (line->x1 == line->x2 && std::abs(line->y1 - header.staffTop) < 0.01f &&
                std::abs(line->y2 - header.staffBottom) < 0.01f)
                ++lines;
    }
    CHECK(clefs >= 5); // a clef on each of the five staves of the three tracks
    CHECK(lines == 1);
    // Every staff line of the strip reaches the same right end.
    std::set<float> rights;
    for (const Primitive& primitive : header.primitives)
        if (const auto* line = std::get_if<Line>(&primitive))
            if (line->y1 == line->y2 && line->x1 < line->x2)
                rights.insert(line->x2);
    CHECK(rights.size() == 1);
    CHECK(*rights.begin() == Approx(layout.pinnedHeaderWidth).margin(0.01));
    // And the row has the names too.
    std::size_t names = 0;
    for (const auto& segment : layout.systems)
        names += textsOf(segment, TextRole::TrackName).size();
    CHECK(names >= 3);
}

namespace
{

/** `strings[t]` strings for track t, 4 bars of `onsets` onsets with a chord on every string at each. */
ScoreModel denseScore(const std::vector<int>& strings, int onsets)
{
    ScoreModel score;
    for (int b = 0; b < 4; ++b)
        score.masterBars.emplace_back();
    for (std::size_t t = 0; t < strings.size(); ++t)
    {
        Track track;
        track.name = "T" + std::to_string(t);
        track.shortName = track.name;
        track.instrument = InstrumentKind::Guitar;
        for (int s = 0; s < strings[t]; ++s)
            track.tuningMidi.push_back(70 - 4 * s);
        track.staves.resize(1);
        for (int b = 0; b < 4; ++b)
        {
            Bar bar;
            Voice voice;
            for (int i = 0; i < onsets; ++i)
            {
                Beat beat;
                beat.start = Rational(i, onsets);
                beat.duration = Rational(1, onsets);
                beat.noteValue = Rational(1, onsets);
                for (int s = 1; s <= strings[t]; ++s)
                {
                    Note note;
                    note.string = s;
                    note.fret = (i + s + static_cast<int>(t)) % 20;
                    note.midiPitch = track.tuningMidi[static_cast<std::size_t>(s - 1)] + note.fret;
                    beat.notes.push_back(note);
                }
                voice.beats.push_back(std::move(beat));
            }
            bar.voices.push_back(std::move(voice));
            track.staves[0].bars.push_back(std::move(bar));
        }
        score.tracks.push_back(std::move(track));
    }
    return score;
}

} // namespace

TEST_CASE("Several tracks: eight dense tracks stay within the limits of a system", "[multitrack][budget]")
{
    // Four bars of far more onsets than a track of eight gets (113), a chord on every string; counted on the primitives that are
    // really there, not on the estimate. The arrangements that take the most per bar are the five-line staff with the tab staff
    // (Both) and the tab staff with many strings.
    const std::vector<std::vector<int>> arrangements{{6, 6, 6, 6, 6, 6, 6, 6},
                                                     {12, 12, 12, 12, 12, 12, 12, 12},
                                                     {12, 12, 12, 12, 12, 12, 12, 7},
                                                     {7, 7, 7, 7, 7, 7, 7, 7}};
    for (const auto& strings : arrangements)
    {
        const auto score = denseScore(strings, 300);
        for (const NotationMode mode : {NotationMode::Tab, NotationMode::Standard, NotationMode::Both})
            for (const LayoutMode layoutMode : {LayoutMode::Page, LayoutMode::Horizontal})
            {
                CAPTURE(strings.front(), strings.back(), static_cast<int>(mode), static_cast<int>(layoutMode));
                LayoutSettings settings;
                settings.mode = layoutMode;
                for (int t = 0; t < 8; ++t)
                    settings.tracks.push({t, mode});
                const auto layout = mustLayout(score, settings);
                REQUIRE(layout.ok());
                CHECK(layout.shownTracks.size() == 8);
                CHECK(layout.truncated); // 300 onsets are more than the 113 that a track of eight gets
                REQUIRE_FALSE(layout.systems.empty());
                for (const auto& system : layout.systems)
                {
                    CHECK(system.primitives.size() <= kMaxLayoutSystemPrimitives);
                    CHECK(system.primitives.size() <= system.primitiveEstimate);
                    CHECK_FALSE(system.bars.empty());
                    if (mode == NotationMode::Both)
                    {
                        // The fret numbers of the tab staves are limited by the share of a track, not by the limit of a single track.
                        CHECK(textsOf(system, TextRole::FretNumber).size() <=
                              system.bars.size() * 8 * budgetFor(8).stdNotes);
                    }
                }
            }
    }
    // Two and three tracks have a bigger share each and are within the limit too.
    const auto score = denseScore({12, 12, 12}, 400);
    for (const std::size_t count : {2u, 3u})
        for (const NotationMode mode : {NotationMode::Tab, NotationMode::Both})
        {
            LayoutSettings settings;
            for (std::size_t t = 0; t < count; ++t)
                settings.tracks.push({static_cast<int>(t), mode});
            const auto layout = mustLayout(score, settings);
            REQUIRE(layout.ok());
            for (const auto& system : layout.systems)
                CHECK(system.primitives.size() <= kMaxLayoutSystemPrimitives);
        }
}

TEST_CASE("Several tracks: the bars of all the tracks together stay within the bar limit", "[multitrack][budget][robustness]")
{
    static_assert(maxLayoutBarsFor(8) == kMaxLayoutBars / 8);
    static_assert(maxLayoutBarsFor(2) == kMaxLayoutBars / 2);
    static_assert(maxLayoutBarsFor(1) == kMaxLayoutBars);
    for (std::size_t n = 1; n <= kMaxShownTracks; ++n)
        CHECK(maxLayoutBarsFor(n) * n <= kMaxLayoutBars);

    // Eight tracks of a few more bars than a track of eight may have: the rest is cut off and flagged.
    const std::size_t bars = maxLayoutBarsFor(8) + 5;
    ScoreModel score;
    score.masterBars.resize(bars);
    for (int t = 0; t < 8; ++t)
    {
        Track track;
        track.name = "T";
        track.shortName = "T";
        track.instrument = InstrumentKind::Guitar;
        track.tuningMidi = {64, 59, 55, 50, 45, 40};
        track.staves.resize(1);
        track.staves[0].bars.resize(bars);
        score.tracks.push_back(std::move(track));
    }
    LayoutSettings settings;
    settings.availableWidth = 2000.0;
    for (int t = 0; t < 8; ++t)
        settings.tracks.push({t, NotationMode::Tab});
    const auto layout = mustLayout(score, settings);
    REQUIRE(layout.ok());
    CHECK(layout.truncated);
    std::size_t drawn = 0;
    for (const auto& system : layout.systems)
        drawn += system.bars.size();
    CHECK(drawn > 0);
    CHECK(drawn <= maxLayoutBarsFor(8));
    CHECK_FALSE(locateCursor(layout, static_cast<int>(bars) - 1, 0.0).has_value());
}

TEST_CASE("Several tracks: the bar lines of the tracks are at the same x", "[multitrack]")
{
    const auto score = loadBand();
    for (const NotationMode mode : {NotationMode::Tab, NotationMode::Both})
        for (const LayoutMode layoutMode : {LayoutMode::Page, LayoutMode::Horizontal})
        {
            CAPTURE(static_cast<int>(mode), static_cast<int>(layoutMode));
            const auto layout = mustLayout(score, settingsFor({{0, mode}, {1, mode}, {3, mode}}, layoutMode));
            REQUIRE(layout.ok());
            for (const auto& system : layout.systems)
            {
                // The vertical lines of each track: from the top of one of its staves to the bottom of one of its staves.
                std::vector<std::vector<float>> xs(3);
                for (const Primitive& primitive : system.primitives)
                    if (const auto* line = std::get_if<Line>(&primitive))
                        if (line->x1 == line->x2)
                            for (std::size_t t = 0; t < 3; ++t)
                            {
                                float top = 1.0e30f;
                                float bottom = -1.0e30f;
                                for (const StaffExtent& staff : system.staves)
                                    if (staff.trackIndex == layout.shownTracks[t])
                                    {
                                        top = std::min(top, staff.top);
                                        bottom = std::max(bottom, staff.bottom);
                                    }
                                const float low = std::min(line->y1, line->y2);
                                const float high = std::max(line->y1, line->y2);
                                const bool onStaves = low >= top - 0.01f && high <= bottom + 0.01f;
                                bool oneStaff = false;
                                for (const StaffExtent& staff : system.staves)
                                    oneStaff = oneStaff || (staff.trackIndex == layout.shownTracks[t] &&
                                                            std::abs(low - staff.top) < 0.01f && std::abs(high - staff.bottom) < 0.01f);
                                const bool wholeTrack = std::abs(low - top) < 0.01f && std::abs(high - bottom) < 0.01f;
                                if (onStaves && (oneStaff || wholeTrack))
                                    xs[t].push_back(line->x1);
                            }
                for (auto& list : xs)
                    std::sort(list.begin(), list.end());
                REQUIRE_FALSE(xs[0].empty());
                // (A track draws its bar lines once for each staff, or once through all of its staves: compare the distinct x.)
                for (auto& list : xs)
                    list.erase(std::unique(list.begin(), list.end(), [](float a, float b) { return std::abs(a - b) < 0.01f; }), list.end());
                for (std::size_t t = 1; t < 3; ++t)
                {
                    REQUIRE(xs[t].size() == xs[0].size());
                    for (std::size_t i = 0; i < xs[0].size(); ++i)
                        CHECK(xs[t][i] == Approx(xs[0][i]).margin(0.01));
                }
                // And the bars of the layout end at them (the right bar line is drawn inside the bar, at most a unit from its end).
                for (const BarLayout& bar : system.bars)
                {
                    const bool atALine = std::any_of(xs[0].begin(), xs[0].end(),
                                                     [&](float x) { return x <= bar.endX + 0.01f && x >= bar.endX - static_cast<float>(kUnit); });
                    CHECK(atALine);
                }
            }
        }
}

TEST_CASE("A track alone has no system line, the tracks together have one", "[multitrack]")
{
    const auto score = loadBand();
    // The vertical lines at the left end of the staves.
    const auto startLines = [](const SystemLayout& system)
    {
        int count = 0;
        const float left = staffLeftOf(system);
        for (const Primitive& primitive : system.primitives)
            if (const auto* line = std::get_if<Line>(&primitive))
                if (line->x1 == line->x2 && line->x1 >= left && line->x1 <= left + 2.0f)
                    ++count;
        return count;
    };
    // Tab staves alone: the one start line of the staff. Together: one for each and the line that joins them.
    const auto a = mustLayout(score, singleSettings(0, NotationMode::Tab));
    const auto b = mustLayout(score, singleSettings(1, NotationMode::Tab));
    const auto both = mustLayout(score, settingsFor({{0, NotationMode::Tab}, {1, NotationMode::Tab}}));
    CHECK(startLines(a.systems[1]) == 1);
    CHECK(startLines(b.systems[1]) == 1);
    CHECK(startLines(both.systems[1]) == 3);
    // A list of one is the track alone.
    CHECK(startLines(mustLayout(score, settingsFor({{0, NotationMode::Tab}})).systems[1]) == 1);
}

TEST_CASE("Several tracks: the layout is deterministic and stops when cancelled", "[multitrack]")
{
    const auto score = loadBand();
    const auto settings = settingsFor({{0, NotationMode::Both}, {1, NotationMode::Tab}, {3, NotationMode::Tab}});
    CHECK(dumpLayout(mustLayout(score, settings)) == dumpLayout(mustLayout(score, settings)));
    auto horizontal = settings;
    horizontal.mode = LayoutMode::Horizontal;
    CHECK(dumpLayout(mustLayout(score, horizontal)) == dumpLayout(mustLayout(score, horizontal)));

    for (const std::uint64_t polls : {1, 2, 5, 20})
    {
        CancellationToken token;
        token.cancelAfterPolls(polls);
        CAPTURE(polls);
        const auto layout = layoutScore(score, settings, kMetrics, &token);
        CHECK_FALSE(layout.has_value());
    }
}

TEST_CASE("Several tracks: every fixture lays out in every notation without trouble", "[multitrack][fixture]")
{
    for (const std::string name : {"simple_44", "staff", "multitrack", "piano_grand", "band", "band_repeats", "notation", "techniques",
                                   "effects", "tempo", "repeats", "alternate_endings", "dc_al_fine", "ds_al_coda", "rhythm"})
    {
        const auto score = loadBand(name.c_str());
        for (const NotationMode mode : {NotationMode::Tab, NotationMode::Standard, NotationMode::Both})
            for (const LayoutMode layoutMode : {LayoutMode::Page, LayoutMode::Horizontal})
            {
                CAPTURE(name, static_cast<int>(mode), static_cast<int>(layoutMode));
                LayoutSettings settings;
                settings.mode = layoutMode;
                for (std::size_t t = 0; t < score.tracks.size(); ++t)
                    settings.tracks.push({static_cast<int>(t), mode});
                const auto layout = mustLayout(score, settings);
                if (!layout.ok())
                    continue;
                for (const auto& system : layout.systems)
                    CHECK(system.primitives.size() <= system.primitiveEstimate);
                if (layout.shownTracks.size() >= 2)
                    for (const auto& system : layout.systems)
                        CHECK(system.tracks.size() == layout.shownTracks.size());
            }
    }
}

TEST_CASE("Several tracks: the editor height stays capped however tall the stacked systems are", "[multitrack][editorsize]")
{
    const auto score = loadBand();
    LayoutSettings settings = settingsFor({{0, NotationMode::Both}, {1, NotationMode::Both}, {3, NotationMode::Standard}});
    settings.staffSpacing = LayoutSettings::kMaxStaffSpacing; // the tallest a system gets
    const auto layout = mustLayout(score, settings);
    const double tallest = static_cast<double>(layout.tallestSystemHeight()) / std::max(layout.zoom, LayoutSettings::kMinZoom);

    EditorChrome chrome;
    chrome.toolbarHeight = 80;
    chrome.statusBarHeight = 28;
    chrome.fallbackScoreHeight = 160;
    chrome.scoreMargin = 24;
    chrome.minScoreHeight = 96;
    chrome.maxScoreHeight = 640;
    REQUIRE(tallest > 640.0); // otherwise the test says nothing about the cap
    CHECK(minimumScoreAreaHeight(chrome, tallest) == 640);
    CHECK(minimumEditorHeight(chrome, tallest) == 80 + 28 + 640);
}

TEST_CASE("Several tracks: a padded bar of the top track keeps the first onset of every track in one column", "[multitrack]")
{
    const auto score = loadBand("band_repeats");
    const auto layout = mustLayout(score, settingsFor({{0, NotationMode::Standard}, {1, NotationMode::Standard}, {3, NotationMode::Standard}}));
    REQUIRE(layout.ok());
    for (const auto& system : layout.systems)
    {
        REQUIRE(system.staves.size() >= 3);
        // The number of every bar stands at the same height (the top staff's top line minus 0.7 u).
        for (const Text* number : textsOf(system, TextRole::BarNumber))
            CHECK(number->y == Approx(system.staves[0].top - 0.7 * kUnit));
        for (const auto& bar : system.bars)
        {
            // The leftmost notehead of every staff in the bar: one column (heads of a chord may be displaced by a head width).
            std::vector<float> firstHeads;
            for (const auto& staff : system.staves)
            {
                float first = 1.0e9f;
                for (const Primitive& primitive : system.primitives)
                    if (const auto* glyph = std::get_if<Glyph>(&primitive))
                        if ((glyph->codepoint == smufl::kNoteheadBlack || glyph->codepoint == smufl::kNoteheadHalf ||
                             glyph->codepoint == smufl::kNoteheadWhole) &&
                            glyph->x >= bar.rect.x && glyph->x < bar.endX && glyph->y >= staff.top - 30.0f && glyph->y <= staff.bottom + 30.0f)
                            first = std::min(first, glyph->x);
                if (first < 1.0e8f)
                    firstHeads.push_back(first);
            }
            if (firstHeads.size() > 1)
            {
                const auto [lo, hi] = std::minmax_element(firstHeads.begin(), firstHeads.end());
                CHECK(*hi - *lo < 0.9f * static_cast<float>(kUnit) * 1.4f); // within a head width (displaced chord heads)
            }
            // The bar lines are shared by all tracks: the bar ends where the next begins.
        }
        for (std::size_t i = 0; i + 1 < system.bars.size(); ++i)
            CHECK(system.bars[i].endX == Approx(system.bars[i + 1].rect.x).margin(0.6));
    }
}
