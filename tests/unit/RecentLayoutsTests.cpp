// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/RecentLayouts.h"

#include <catch2/catch_test_macros.hpp>

#include <memory>

using namespace tss::core;

namespace
{

LayoutSettings settingsForWidth(double width)
{
    LayoutSettings settings;
    settings.availableWidth = width;
    return settings;
}

std::shared_ptr<const LayoutResult> makeLayout()
{
    return std::make_shared<const LayoutResult>();
}

} // namespace

TEST_CASE("A kept layout is found by its settings and taken out", "[layout][recent]")
{
    RecentLayouts recent;
    const auto narrow = makeLayout();
    recent.remember(narrow, settingsForWidth(824.0));

    CHECK(recent.take(settingsForWidth(1124.0)) == nullptr);
    CHECK(recent.take(settingsForWidth(824.0)) == narrow);
    CHECK(recent.size() == 0);
    CHECK(recent.take(settingsForWidth(824.0)) == nullptr);
}

TEST_CASE("Three layouts are kept besides the current one: panel and maximised", "[layout][recent]")
{
    // The four pages: panel closed / open, window normal / maximised. One is current, the other three are kept.
    RecentLayouts recent;
    const auto normalClosed = makeLayout();
    const auto normalOpen = makeLayout();
    const auto maximisedClosed = makeLayout();
    recent.remember(normalClosed, settingsForWidth(1124.0));
    recent.remember(normalOpen, settingsForWidth(824.0));
    recent.remember(maximisedClosed, settingsForWidth(1896.0));
    CHECK(recent.size() == RecentLayouts::kCapacity);

    CHECK(recent.take(settingsForWidth(1124.0)) == normalClosed);
    CHECK(recent.take(settingsForWidth(824.0)) == normalOpen);
    CHECK(recent.take(settingsForWidth(1896.0)) == maximisedClosed);
}

TEST_CASE("The oldest layout is dropped when a fourth one is kept", "[layout][recent]")
{
    RecentLayouts recent;
    const auto oldest = makeLayout();
    recent.remember(oldest, settingsForWidth(1000.0));
    recent.remember(makeLayout(), settingsForWidth(1100.0));
    recent.remember(makeLayout(), settingsForWidth(1200.0));
    recent.remember(makeLayout(), settingsForWidth(1300.0));

    CHECK(recent.size() == RecentLayouts::kCapacity);
    CHECK(recent.take(settingsForWidth(1000.0)) == nullptr);
    CHECK(recent.take(settingsForWidth(1100.0)) != nullptr);
}

TEST_CASE("Keeping a layout again for the same settings replaces the old one and makes it the most recent",
          "[layout][recent]")
{
    RecentLayouts recent;
    const auto first = makeLayout();
    const auto second = makeLayout();
    recent.remember(first, settingsForWidth(1000.0));
    recent.remember(makeLayout(), settingsForWidth(1100.0));
    recent.remember(makeLayout(), settingsForWidth(1200.0));
    recent.remember(second, settingsForWidth(1000.0)); // the same settings: no second entry, and now the newest

    CHECK(recent.size() == 3);
    recent.remember(makeLayout(), settingsForWidth(1300.0)); // drops 1100, the oldest now
    CHECK(recent.take(settingsForWidth(1100.0)) == nullptr);
    CHECK(recent.take(settingsForWidth(1000.0)) == second);
}

TEST_CASE("A null layout is not kept and clear() drops everything", "[layout][recent]")
{
    RecentLayouts recent;
    recent.remember(nullptr, settingsForWidth(1000.0));
    CHECK(recent.size() == 0);

    recent.remember(makeLayout(), settingsForWidth(1000.0));
    recent.remember(makeLayout(), settingsForWidth(1100.0));
    recent.clear();
    CHECK(recent.size() == 0);
    CHECK(recent.take(settingsForWidth(1000.0)) == nullptr);
}
