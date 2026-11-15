// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/EditorSize.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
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

