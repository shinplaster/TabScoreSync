// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// The pinned header of a row follows the scroll position: the clef, the key signature and the time signature of the bar right
// of it, at a width that does not change; and the line at the start of a Both system.

#include "TestSupport.h"

#include "core/layout/FontMetrics.h"
#include "core/layout/LayoutEngine.h"
#include "core/layout/PinnedHeader.h"
#include "core/layout/ScrollPolicy.h"
#include "core/layout/SmuflMetrics.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <variant>

using namespace tss::test;
using Catch::Approx;

namespace
{

const FontMetrics kMetrics = FontMetrics::nominal();

LayoutResult layoutFixture(const char* name, NotationMode mode, LayoutMode layoutMode, double width = 1000.0)
{
    auto loaded = loadFixture(name);
    REQUIRE(loaded.ok());
    LayoutSettings settings;
    settings.notation = mode;
    settings.mode = layoutMode;
    settings.availableWidth = width;
    auto result = layoutScore(*loaded.score, settings, kMetrics);
    REQUIRE(result.has_value());
    return std::move(*result);
}

std::vector<Glyph> glyphsOf(const SystemLayout& system)
{
    std::vector<Glyph> out;
    for (const auto& primitive : system.primitives)
        if (const auto* glyph = std::get_if<Glyph>(&primitive))
            out.push_back(*glyph);
    return out;
}

bool isTimeSigDigit(std::uint32_t codepoint)
{
    return codepoint >= smufl::kTimeSig0 && codepoint <= smufl::kTimeSig0 + 9;
}

/** The time signature of a strip as the digits of its two rows: top row first. */
std::vector<int> timeSigDigits(const SystemLayout& strip)
{
    std::vector<std::pair<float, int>> byRow; // (y, digit)
    for (const auto& glyph : glyphsOf(strip))
        if (isTimeSigDigit(glyph.codepoint))
            byRow.emplace_back(glyph.y, static_cast<int>(glyph.codepoint - smufl::kTimeSig0));
    std::stable_sort(byRow.begin(), byRow.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<int> digits;
    for (const auto& entry : byRow)
        digits.push_back(entry.second);
    return digits;
}

/** The accidentals of the key signature (the sharps and flats in the strip). */
std::size_t keyAccidentals(const SystemLayout& strip)
{
    std::size_t count = 0;
    for (const auto& glyph : glyphsOf(strip))
        if (glyph.codepoint == smufl::kAccidentalSharp || glyph.codepoint == smufl::kAccidentalFlat)
            ++count;
    return count;
}

const SystemLayout& stripOfBar(const LayoutResult& layout, int bar)
{
    const auto index = pinnedHeaderIndexForBar(layout, bar);
    REQUIRE(index.has_value());
    return layout.pinnedHeaders[*index];
}

} // namespace

TEST_CASE("Pinned header: a page has none, a row has strips of one width", "[pinned]")
{
    const auto page = layoutFixture("staff", NotationMode::Both, LayoutMode::Page);
    CHECK(page.pinnedHeaders.empty());
    CHECK(page.pinnedHeaderStarts.empty());
    CHECK(page.pinnedHeaderWidth == Approx(page.headerWidth));
    CHECK_FALSE(pinnedHeaderIndexAt(page, 100.0).has_value());

    for (const auto mode : {NotationMode::Tab, NotationMode::Standard, NotationMode::Both})
    {
        const auto row = layoutFixture("staff", mode, LayoutMode::Horizontal);
        INFO(static_cast<int>(mode));
        REQUIRE_FALSE(row.pinnedHeaders.empty());
        CHECK(row.pinnedHeaderWidth >= row.headerWidth);
        for (const auto& strip : row.pinnedHeaders)
        {
            CHECK(strip.bounds.x == 0.0f);
            CHECK(strip.bounds.w == Approx(row.pinnedHeaderWidth)); // the same for every strip: constant while scrolling
            CHECK(strip.bounds.y == Approx(row.systems[0].bounds.y));
            CHECK(strip.bounds.h == Approx(row.systems[0].bounds.h));
            CHECK(strip.primitives.size() <= strip.primitiveEstimate);
            for (const auto& glyph : glyphsOf(strip))
                if (isTimeSigDigit(glyph.codepoint))
                    CHECK(glyph.x < row.pinnedHeaderWidth); // the time signature is inside the strip
        }
        // The starts are sorted and the first one is the left end.
        REQUIRE_FALSE(row.pinnedHeaderStarts.empty());
        CHECK(row.pinnedHeaderStarts.front().x == 0.0f);
        CHECK(row.pinnedHeaderStarts.front().masterBarIndex == 0);
        for (std::size_t i = 1; i < row.pinnedHeaderStarts.size(); ++i)
        {
            CHECK(row.pinnedHeaderStarts[i].x > row.pinnedHeaderStarts[i - 1].x);
            CHECK(row.pinnedHeaderStarts[i].masterBarIndex > row.pinnedHeaderStarts[i - 1].masterBarIndex);
        }
    }
}

TEST_CASE("Pinned header: the key signature and the time signature of the bar that is shown", "[pinned]")
{
    const auto row = layoutFixture("staff", NotationMode::Both, LayoutMode::Horizontal);
    REQUIRE(row.pinnedHeaders.size() >= 4);

    // staff.gp: key 0 at bar 1, 2 sharps at bar 16, 5 flats at bar 21; 3/4 at bar 40 and 6/8 at bar 42 (0-based: minus 1).
    CHECK(keyAccidentals(stripOfBar(row, 0)) == 0);
    CHECK(keyAccidentals(stripOfBar(row, 15)) == 2);
    CHECK(keyAccidentals(stripOfBar(row, 20)) == 5);
    // The bar between two changes keeps the strip of the one before.
    CHECK(&stripOfBar(row, 16) != &stripOfBar(row, 15));
    CHECK(keyAccidentals(stripOfBar(row, 16)) == 2); // bar 17: two flats

    // The time signature is always there (not only where it changes).
    CHECK(timeSigDigits(stripOfBar(row, 0)) == std::vector<int>{4, 4});
    CHECK(timeSigDigits(stripOfBar(row, 5)) == std::vector<int>{4, 4});
    CHECK(timeSigDigits(stripOfBar(row, 39)) == std::vector<int>{3, 4});
    CHECK(timeSigDigits(stripOfBar(row, 40)) == std::vector<int>{3, 4}); // bar 41 still 3/4
    CHECK(timeSigDigits(stripOfBar(row, 41)) == std::vector<int>{6, 8});
    CHECK(timeSigDigits(stripOfBar(row, 43)) == std::vector<int>{4, 4});

    // Both: the time signature is on the five-line staff only.
    const auto& strip = stripOfBar(row, 41);
    REQUIRE(strip.staves.size() == 2);
    for (const auto& glyph : glyphsOf(strip))
        if (isTimeSigDigit(glyph.codepoint))
            CHECK(glyph.y < strip.staves[0].bottom + 1.0f);

    // Picking by x: the strip of the bar that contains the x (the bar right of the header).
    for (const auto& bar : row.systems[0].bars)
    {
        const auto at = pinnedHeaderIndexAt(row, bar.rect.x + bar.rect.w * 0.5);
        REQUIRE(at.has_value());
        CHECK(&row.pinnedHeaders[*at] == &stripOfBar(row, bar.masterBarIndex));
    }
    // Left of the first bar: the first strip.
    CHECK(pinnedHeaderIndexAt(row, -5.0) == pinnedHeaderIndexAt(row, 0.0));
}

TEST_CASE("Pinned header: Tab has the time signature on the tab staff, Standard on its staff", "[pinned]")
{
    const auto tab = layoutFixture("staff", NotationMode::Tab, LayoutMode::Horizontal);
    REQUIRE_FALSE(tab.pinnedHeaders.empty());
    CHECK(timeSigDigits(stripOfBar(tab, 41)) == std::vector<int>{6, 8});
    CHECK(timeSigDigits(stripOfBar(tab, 5)) == std::vector<int>{4, 4});
    // The tab strip has the tuning names (the tab does not change with the bars).
    std::size_t names = 0;
    for (const auto& primitive : stripOfBar(tab, 41).primitives)
        if (const auto* text = std::get_if<Text>(&primitive))
            names += text->role == TextRole::TuningName ? 1 : 0;
    CHECK(names == 6);

    const auto standard = layoutFixture("staff", NotationMode::Standard, LayoutMode::Horizontal);
    CHECK(keyAccidentals(stripOfBar(standard, 15)) == 2);
    CHECK(timeSigDigits(stripOfBar(standard, 39)) == std::vector<int>{3, 4});
}

TEST_CASE("Pinned header: the strip of the first bar is what the row starts with", "[pinned]")
{
    // The primitives of the strip that lie left of the first bar are those of the first segment (same lines, clef, names),
    // plus the time signature: nothing is missing and nothing moved.
    const auto row = layoutFixture("staff", NotationMode::Both, LayoutMode::Horizontal);
    const auto& strip = stripOfBar(row, 0);
    std::size_t clefsOfStrip = 0;
    std::size_t clefsOfRow = 0;
    for (const auto& glyph : glyphsOf(strip))
        clefsOfStrip += glyph.codepoint == smufl::kGClef || glyph.codepoint == smufl::kTab6StringClef ? 1 : 0;
    for (const auto& glyph : glyphsOf(row.systems[0]))
        clefsOfRow += (glyph.codepoint == smufl::kGClef || glyph.codepoint == smufl::kTab6StringClef) && glyph.x < row.headerWidth ? 1 : 0;
    CHECK(clefsOfStrip == clefsOfRow);
    CHECK(clefsOfStrip == 2);
}

TEST_CASE("Both: one line joins the left edges of the two staves", "[both][pinned]")
{
    for (const auto layoutMode : {LayoutMode::Page, LayoutMode::Horizontal})
    {
        const auto layout = layoutFixture("staff", NotationMode::Both, layoutMode, 700.0);
        for (const auto& system : layout.systems)
        {
            REQUIRE(system.staves.size() == 2);
            const float top = system.staves[0].top;
            const float bottom = system.staves[1].bottom;
            bool found = false;
            for (const auto& primitive : system.primitives)
                if (const auto* line = std::get_if<Line>(&primitive))
                    if (line->x1 == line->x2 && std::abs(std::min(line->y1, line->y2) - top) < 0.01f &&
                        std::abs(std::max(line->y1, line->y2) - bottom) < 0.01f)
                    {
                        found = true;
                        break;
                    }
            if (system.bounds.x == 0.0f)
                CHECK(found); // (a later segment of a row has no start)
        }
    }
    // The pinned header has it too.
    const auto row = layoutFixture("staff", NotationMode::Both, LayoutMode::Horizontal);
    for (const auto& strip : row.pinnedHeaders)
    {
        bool found = false;
        for (const auto& primitive : strip.primitives)
            if (const auto* line = std::get_if<Line>(&primitive))
                found = found || (line->x1 == line->x2 && std::abs(line->y1 - strip.staves[0].top) < 0.01f &&
                                  std::abs(line->y2 - strip.staves[1].bottom) < 0.01f);
        CHECK(found);
    }
}

TEST_CASE("Pinned header: the lookup at the edges, and a header index that is out of range", "[pinned]")
{
    const auto row = layoutFixture("staff", NotationMode::Both, LayoutMode::Horizontal);
    REQUIRE(row.pinnedHeaderStarts.size() >= 3);

    // Exactly at a start: that strip; a hair before: the strip before. (Bar 16 changes the key.)
    for (std::size_t i = 1; i < row.pinnedHeaderStarts.size(); ++i)
    {
        const auto& start = row.pinnedHeaderStarts[i];
        CHECK(pinnedHeaderIndexAt(row, start.x) == std::optional<std::size_t>(start.header));
        CHECK(pinnedHeaderIndexAt(row, static_cast<double>(start.x) - 0.01) ==
              std::optional<std::size_t>(row.pinnedHeaderStarts[i - 1].header));
        CHECK(pinnedHeaderIndexForBar(row, start.masterBarIndex) == std::optional<std::size_t>(start.header));
        CHECK(pinnedHeaderIndexForBar(row, start.masterBarIndex - 1) ==
              std::optional<std::size_t>(row.pinnedHeaderStarts[i - 1].header));
    }
    // Not finite: the first strip (NaN, -inf) or the last (+inf); never a crash.
    const std::optional<std::size_t> first(row.pinnedHeaderStarts.front().header);
    const std::optional<std::size_t> last(row.pinnedHeaderStarts.back().header);
    CHECK(pinnedHeaderIndexAt(row, std::nan("")) == first);
    CHECK(pinnedHeaderIndexAt(row, -std::numeric_limits<double>::infinity()) == first);
    CHECK(pinnedHeaderIndexAt(row, std::numeric_limits<double>::infinity()) == last);
    CHECK(pinnedHeaderIndexForView(row, std::nan("")) == first);
    CHECK(pinnedHeaderIndexForBar(row, -5) == first);
    CHECK(pinnedHeaderIndexForBar(row, 1000000) == last);

    // A start that names a strip that is not there: nothing, not a bad index.
    auto broken = row;
    for (auto& start : broken.pinnedHeaderStarts)
        start.header = 999;
    CHECK_FALSE(pinnedHeaderIndexAt(broken, 100.0).has_value());
    CHECK_FALSE(pinnedHeaderIndexForBar(broken, 3).has_value());
    broken.pinnedHeaderStarts.clear();
    CHECK_FALSE(pinnedHeaderIndexForView(broken, 100.0).has_value());
}

TEST_CASE("Pinned header: scrolled to a bar by the auto-scroll, the header shows that bar's signatures", "[pinned]")
{
    // The auto-scroll puts the left edge of a bar kRowScrollLeftPadding right of the right edge of the header (the scroll
    // position is rounded down: up to a pixel more). The strip is that of this bar, also where its key or time signature changes.
    for (const auto mode : {NotationMode::Tab, NotationMode::Standard, NotationMode::Both})
    {
        const auto row = layoutFixture("staff", mode, LayoutMode::Horizontal);
        INFO(static_cast<int>(mode));
        std::size_t bars = 0;
        for (const auto& system : row.systems)
            for (const auto& bar : system.bars)
            {
                ++bars;
                for (const double extra : {0.0, 0.4, 0.99})
                {
                const double headerRight = static_cast<double>(bar.rect.x) - kRowScrollLeftPadding - extra;
                const auto at = pinnedHeaderIndexForView(row, headerRight);
                const auto expected = pinnedHeaderIndexForBar(row, bar.masterBarIndex);
                REQUIRE(at.has_value());
                CHECK(at == expected);
                }
            }
        CHECK(bars == 44);
    }
    // And the signatures themselves: bar 16 (index 15) has two sharps, bar 40 (index 39) 3/4.
    const auto row = layoutFixture("staff", NotationMode::Both, LayoutMode::Horizontal);
    const BarLayout* bar16Ptr = nullptr;
    for (const auto& system : row.systems)
        for (const auto& bar : system.bars)
            if (bar.masterBarIndex == 15)
                bar16Ptr = &bar;
    REQUIRE(bar16Ptr != nullptr);
    const auto& bar16 = *bar16Ptr;
    const auto at16 = pinnedHeaderIndexForView(row, static_cast<double>(bar16.rect.x) - kRowScrollLeftPadding);
    REQUIRE(at16.has_value());
    CHECK(keyAccidentals(row.pinnedHeaders[*at16]) == 2);
}
