// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/state/EmbedPolicy.h"

#include <catch2/catch_test_macros.hpp>

using namespace tss::core;

namespace
{
const juce::String kA(std::string(64, 'a'));
const juce::String kB(std::string(64, 'b'));
constexpr auto kUser = ScoreRequestKind::UserOpen;
constexpr auto kRestore = ScoreRequestKind::Restore;
constexpr auto kNetwork = ScoreRequestKind::NetworkConsent;
} // namespace

TEST_CASE("Embed policy: only a file the user opened is adopted by itself", "[state][embed][policy]")
{
    CHECK(shouldAdoptLoadedFile(kUser));
    CHECK_FALSE(shouldAdoptLoadedFile(kRestore));
    CHECK_FALSE(shouldAdoptLoadedFile(kNetwork)); // consent to load is not consent to embed
}

TEST_CASE("Embed policy: switching embedding on adopts a loaded file with bytes", "[state][embed][policy]")
{
    CHECK(shouldAdoptOnEmbedToggledOn(true, true));
    CHECK_FALSE(shouldAdoptOnEmbedToggledOn(true, false));  // over 64 MiB
    CHECK_FALSE(shouldAdoptOnEmbedToggledOn(false, true));  // the saved copy is shown
    CHECK_FALSE(shouldAdoptOnEmbedToggledOn(false, false));
}

TEST_CASE("Embed policy: when to offer Save this version in the project", "[state][embed][policy]")
{
    // User open: never offered (it is adopted).
    CHECK(decideSaveOffer(kUser, true, true, true, kA, juce::String()) == SaveOffer::None);
    CHECK(decideSaveOffer(kUser, true, true, true, kA, kB) == SaveOffer::None);

    // Restore: equal, different, missing copy.
    CHECK(decideSaveOffer(kRestore, true, true, true, kA, kA) == SaveOffer::None);
    CHECK(decideSaveOffer(kRestore, true, true, true, kA, kA.toUpperCase()) == SaveOffer::None);
    CHECK(decideSaveOffer(kRestore, true, true, true, kA, kB) == SaveOffer::FileChanged);
    CHECK(decideSaveOffer(kRestore, true, true, true, kA, juce::String()) == SaveOffer::NotSavedYet);

    // Network consent load behaves like a restore.
    CHECK(decideSaveOffer(kNetwork, true, true, true, kA, kA) == SaveOffer::None);
    CHECK(decideSaveOffer(kNetwork, true, true, true, kA, kB) == SaveOffer::FileChanged);
    CHECK(decideSaveOffer(kNetwork, true, true, true, kA, juce::String()) == SaveOffer::NotSavedYet);

    // Embedding off, a file over 64 MiB (no bytes), the saved copy shown, an unknown digest: nothing.
    CHECK(decideSaveOffer(kRestore, true, false, true, kA, kB) == SaveOffer::None);
    CHECK(decideSaveOffer(kRestore, true, true, false, juce::String(), juce::String()) == SaveOffer::None);
    CHECK(decideSaveOffer(kRestore, true, true, false, kA, kB) == SaveOffer::None);
    CHECK(decideSaveOffer(kRestore, false, true, true, kA, kB) == SaveOffer::None);
    CHECK(decideSaveOffer(kRestore, true, true, true, juce::String(), kB) == SaveOffer::None);
}
