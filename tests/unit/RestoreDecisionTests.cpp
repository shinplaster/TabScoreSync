// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/state/RestoreDecision.h"

#include <catch2/catch_test_macros.hpp>

using namespace tss::core;

namespace
{

constexpr auto kLocal = RestorePathClass::Local;
constexpr auto kNetwork = RestorePathClass::Network;
constexpr auto kRejected = RestorePathClass::Rejected;

} // namespace

TEST_CASE("planRestoreStart: every row of the table", "[state][restore]")
{
    // Local: with a copy the file is tried first and the copy is the fallback.
    CHECK(planRestoreStart(kLocal, false, false) == RestoreStart::LoadFile);
    CHECK(planRestoreStart(kLocal, false, true) == RestoreStart::LoadFileOrEmbedded);

    // Network: the path is never touched; the copy is shown at once, if there is one.
    CHECK(planRestoreStart(kNetwork, false, false) == RestoreStart::Clear);
    CHECK(planRestoreStart(kNetwork, false, true) == RestoreStart::ShowEmbedded);

    // Rejected or no path: the copy is shown, if there is one.
    CHECK(planRestoreStart(kRejected, false, false) == RestoreStart::Clear);
    CHECK(planRestoreStart(kRejected, false, true) == RestoreStart::ShowEmbedded);
    CHECK(planRestoreStart(kRejected, true, false) == RestoreStart::Clear);
    CHECK(planRestoreStart(kRejected, true, true) == RestoreStart::ShowEmbedded);

    // An empty path wins over whatever class the caller passes.
    CHECK(planRestoreStart(kLocal, true, true) == RestoreStart::ShowEmbedded);
    CHECK(planRestoreStart(kLocal, true, false) == RestoreStart::Clear);
}

TEST_CASE("decideAfterFileLoad: the file wins, the copy is the fallback", "[state][restore]")
{
    using E = LoadError;
    constexpr auto kUseFile = RestoreChoice::UseFile;
    constexpr auto kUseCopy = RestoreChoice::UseEmbedded;
    constexpr auto kReport = RestoreChoice::ReportFileError;

    // File exists and loads: the file wins (a differing copy is dealt with by decideSaveOffer, not here).
    CHECK(decideAfterFileLoad(E::None, true) == RestoreDecision{kUseFile, RestoreNotice::None});
    CHECK(decideAfterFileLoad(E::None, false) == RestoreDecision{kUseFile, RestoreNotice::None});

    // File missing -> the copy.
    CHECK(decideAfterFileLoad(E::FileNotFound, true) == RestoreDecision{kUseCopy, RestoreNotice::FileNotFound});
    // File fails to load for any other reason (but Cancelled) -> the copy.
    for (const auto error : {E::NotAZip, E::MissingScoreEntry, E::TooLarge, E::MalformedXml, E::NotGpif, E::TooComplex,
                             E::EmptyScore, E::OutOfMemory, E::InternalError})
        CHECK(decideAfterFileLoad(error, true) == RestoreDecision{kUseCopy, RestoreNotice::FileUnreadable});

    // No copy -> today's error.
    for (const auto error : {E::FileNotFound, E::NotAZip, E::MalformedXml, E::OutOfMemory})
        CHECK(decideAfterFileLoad(error, false) == RestoreDecision{kReport, RestoreNotice::None});

    // Cancelled is never a reason to show the copy.
    CHECK(decideAfterFileLoad(E::Cancelled, true) == RestoreDecision{kReport, RestoreNotice::None});
    CHECK(decideAfterFileLoad(E::Cancelled, false) == RestoreDecision{kReport, RestoreNotice::None});
}
