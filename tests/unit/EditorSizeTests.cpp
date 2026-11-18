// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/EditorSize.h"
#include "core/layout/LayoutResult.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <initializer_list>
#include <limits>

using namespace tss::core;

namespace
{

EditorChrome chromeForTests()
{
    EditorChrome chrome;
    chrome.toolbarHeight = 80;
    chrome.statusBarHeight = 28;
    chrome.infoHeight = 200;
    chrome.infoVisible = false;
    chrome.fallbackScoreHeight = 160;
    chrome.scoreMargin = 24;
    chrome.minScoreHeight = 96;
    chrome.maxScoreHeight = 640;
    return chrome;
}

} // namespace

TEST_CASE("EditorSize: the score area follows the height of one system", "[layout][editorsize]")
{
    const auto chrome = chromeForTests();

    // No layout: the fallback.
    CHECK(minimumScoreAreaHeight(chrome, std::nullopt) == 160);
    CHECK(minimumScoreAreaHeight(chrome, 0.0) == 160);
    CHECK(minimumScoreAreaHeight(chrome, -5.0) == 160);
    CHECK(minimumScoreAreaHeight(chrome, std::numeric_limits<double>::quiet_NaN()) == 160);
    CHECK(minimumScoreAreaHeight(chrome, std::numeric_limits<double>::infinity()) == 160);

    // One system plus the margin (rounded up).
    CHECK(minimumScoreAreaHeight(chrome, 114.4) == 139);
    CHECK(minimumScoreAreaHeight(chrome, 180.0) == 204);

    // Limits on both sides.
    CHECK(minimumScoreAreaHeight(chrome, 10.0) == 96);
    CHECK(minimumScoreAreaHeight(chrome, 5000.0) == 640);
}

TEST_CASE("EditorSize: the editor height adds the fixed parts", "[layout][editorsize]")
{
    auto chrome = chromeForTests();
    CHECK(minimumEditorHeight(chrome, std::nullopt) == 80 + 28 + 160);
    CHECK(minimumEditorHeight(chrome, 114.4) == 80 + 28 + 139);

    chrome.infoVisible = true;
    CHECK(minimumEditorHeight(chrome, std::nullopt) == 80 + 28 + 200 + 160);
    CHECK(minimumEditorHeight(chrome, 180.0) == 80 + 28 + 200 + 204);

    // Nonsense parts never make the result negative.
    EditorChrome odd;
    odd.toolbarHeight = -10;
    odd.statusBarHeight = -10;
    odd.fallbackScoreHeight = -10;
    CHECK(minimumEditorHeight(odd, std::nullopt) == 0);
}


TEST_CASE("EditorSize: the tallest system of a layout decides the minimum", "[layout][editorsize]")
{
    const auto chrome = chromeForTests();

    LayoutResult layout;
    CHECK(layout.tallestSystemHeight() == 0.0f);
    CHECK(minimumScoreAreaHeight(chrome, static_cast<double>(layout.tallestSystemHeight())) == 160); // no systems: fallback

    for (const float height : {100.0f, 180.0f, 90.0f})
    {
        SystemLayout system;
        system.bounds.h = height;
        layout.systems.push_back(system);
    }
    CHECK(layout.tallestSystemHeight() == 180.0f);
    CHECK(minimumScoreAreaHeight(chrome, static_cast<double>(layout.tallestSystemHeight())) == 204);

    // The cap stays: a very tall system does not ask for more than 640.
    layout.systems[1].bounds.h = 5000.0f;
    CHECK(minimumScoreAreaHeight(chrome, static_cast<double>(layout.tallestSystemHeight())) == 640);
}

TEST_CASE("ForcedHeights: a small set that drops the oldest", "[layout][editor]")
{
    ForcedHeights set;
    CHECK(set.size() == 0);
    CHECK_FALSE(set.contains(400));
    set.add(400);
    set.add(400); // no duplicates
    set.add(0);   // not a height
    set.add(-5);
    CHECK(set.size() == 1);
    CHECK(set.contains(400));

    for (int i = 1; i <= ForcedHeights::kCapacity; ++i)
        set.add(1000 + i);
    CHECK(set.size() == ForcedHeights::kCapacity);
    CHECK_FALSE(set.contains(400)); // the oldest was dropped
    CHECK(set.contains(1001));
    CHECK(set.contains(1000 + ForcedHeights::kCapacity));

    set.clear();
    CHECK(set.size() == 0);
    CHECK(set == ForcedHeights{});
}

TEST_CASE("decideEditorSizeSave: a height that the score forced is never saved", "[layout][editor]")
{
    constexpr int kMin = 400;
    constexpr int kInfo = 120;
    constexpr bool kDrag = true;
    constexpr bool kNoDrag = false;
    const ForcedHeights none;
    const auto decide = [](int w, int prevW, int h, int savedH, const ForcedHeights& forced, int minimum, bool drag)
    { return decideEditorSizeSave(w, prevW, h, savedH, forced, minimum, drag); };
    const auto with = [](std::initializer_list<int> heights)
    {
        ForcedHeights set;
        for (const int h : heights)
            set.add(h);
        return set;
    };

    // A drag to a height that is neither forced nor the minimum is saved (larger or smaller) and empties the forced set.
    auto r = decide(900, 900, 700, 640, with({kMin + 150}), kMin, kDrag);
    CHECK(r.height == 700);
    CHECK(r.forced.size() == 0);
    CHECK(decide(900, 900, 450, 640, none, kMin, kDrag).height == 450);

    // A drag that ends exactly at the minimum is not saved: the saved height stays and the minimum becomes forced.
    r = decide(900, 900, kMin, 640, none, kMin, kDrag);
    CHECK(r.height == 640);
    CHECK(r.forced.contains(kMin));

    // A host replaying the previous size when the editor reopens, no mouse button: the height is not saved.
    r = decide(900, 900, 700, 1, none, kMin, kNoDrag);
    CHECK(r.height == 1);
    CHECK(r.forced.contains(700));
    CHECK(decide(900, 900, 300, 640, none, kMin, kNoDrag).height == 640); // a stale or late size

    // Info on then off, with a hostile stored height of 1: M, then M + info (our own resizes add them to the set; the
    // host echoes them), then the minimum falls but the window stays.
    constexpr int kSaved = 1;
    ForcedHeights forced = with({kMin, kMin + kInfo});
    r = decide(900, 900, kMin + kInfo, kSaved, forced, kMin, kNoDrag);
    CHECK(r.height == kSaved);
    r = decide(900, 900, kMin + kInfo, kSaved, r.forced, kMin, kDrag); // even with a button down
    CHECK(r.height == kSaved);
    // A width-only drag keeps the saved height (the height is forced) and writes the width.
    r = decide(1100, 900, kMin + kInfo, kSaved, r.forced, kMin, kDrag);
    CHECK(r.height == kSaved);
    CHECK(r.saveWidth);
    CHECK(r.width == 1100);
    // The user drags to another height: saved, the set starts empty.
    r = decide(1100, 1100, kMin + 37, kSaved, r.forced, kMin, kDrag);
    CHECK(r.height == kMin + 37);
    CHECK(r.forced.size() == 0);
    // A host echo of that size afterwards keeps it.
    r = decide(1100, 1100, kMin + 37, r.height, r.forced, kMin, kNoDrag);
    CHECK(r.height == kMin + 37);

    // Scenario (a): reopen. The score forced Ms in an earlier session (remembered by the processor); the editor reopens at
    // another height; the host replays onSize(Ms) while the mouse button is still down from the double-click that opened
    // the window. Ms is in the remembered set, so it is not saved.
    constexpr int kMs = 560;
    const ForcedHeights remembered = with({kMs});
    r = decide(900, 900, kMs, 300, remembered, kMin, kDrag);
    CHECK(r.height == 300);
    CHECK(r.forced.contains(kMs));

    // Scenario (b): a drag of the frame's side edge. The height stays H0, which was forced. While dragging, the minimum
    // goes up (forcing M1) and down again: H0 must never be saved.
    constexpr int kH0 = 500;
    constexpr int kM1 = 620;
    ForcedHeights edge = with({kH0});
    r = decide(950, 900, kH0, 300, edge, kMin, kDrag); // the drag starts: a width change at H0
    CHECK(r.height == 300);
    CHECK(r.saveWidth);
    r = decide(960, 950, kM1, 300, r.forced.contains(kM1) ? r.forced : with({kH0, kM1}), kM1, kDrag); // minimum up
    CHECK(r.height == 300);
    r = decide(970, 960, kH0, 300, r.forced, kMin, kDrag); // minimum down again: the height is H0 again
    CHECK(r.height == 300);
    CHECK(r.forced.contains(kH0));

    // The width is written only when it changed: a resize from outside at the same width leaves a stored width alone.
    CHECK_FALSE(decide(900, 900, 700, 640, none, kMin, kDrag).saveWidth);
    CHECK_FALSE(decide(900, 900, 700, 640, none, kMin, kNoDrag).saveWidth);
    CHECK(decide(901, 900, 700, 640, none, kMin, kNoDrag).saveWidth);
}
