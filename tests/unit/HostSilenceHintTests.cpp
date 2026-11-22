// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/sync/HostSilenceHint.h"

#include <catch2/catch_test_macros.hpp>

using namespace tss::core;

namespace
{
constexpr std::int64_t kSec = 1'000'000'000;
}

TEST_CASE("HostSilenceHint: shown only after the editor has been open for 2 s without a block", "[sync][hint]")
{
    HostSilenceHint hint(10 * kSec);
    CHECK_FALSE(hint.update(false, 10 * kSec));
    CHECK_FALSE(hint.update(false, 11 * kSec));
    CHECK_FALSE(hint.update(false, 12 * kSec - 1));
    CHECK(hint.update(false, 12 * kSec));
    CHECK(hint.update(false, 60 * kSec));
}

TEST_CASE("HostSilenceHint: a block hides the hint for good", "[sync][hint]")
{
    HostSilenceHint hint(0);
    REQUIRE(hint.update(false, 5 * kSec));
    CHECK_FALSE(hint.update(true, 5 * kSec));
    // The host stops calling processBlock again (blockSeen is "ever", but even if the caller reports false).
    CHECK_FALSE(hint.update(false, 100 * kSec));
    CHECK_FALSE(hint.update(true, 101 * kSec));
}

TEST_CASE("HostSilenceHint: a block within the first 2 s means it is never shown", "[sync][hint]")
{
    HostSilenceHint hint(0);
    CHECK_FALSE(hint.update(true, kSec));
    CHECK_FALSE(hint.update(false, 10 * kSec));
}

TEST_CASE("HostSilenceHint: a clock that runs backwards keeps the hint hidden", "[sync][hint]")
{
    HostSilenceHint hint(100 * kSec);
    CHECK_FALSE(hint.update(false, 50 * kSec));
}
