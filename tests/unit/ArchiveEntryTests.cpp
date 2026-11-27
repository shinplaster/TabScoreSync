// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// GpArchiveReader::readEntry: extracting the embedded audio of a .gp archive (embedded audio PR 6).

#include "TestSupport.h"

#include "core/score/LoadedScore.h"

#include <catch2/catch_test_macros.hpp>

#include <string>

using namespace tss::test;

TEST_CASE("readEntry extracts an entry of an archive in memory", "[archive][audiotrack]")
{
    const std::string audio(100000, 'x');
    const auto zip = makeZip({{"Content/score.gpif", "<GPIF/>"}, {"Content/Assets/a.wav", audio}});
    const auto r = GpArchiveReader::readEntry(zip.getData(), zip.getSize(), "Content/Assets/a.wav", 1 << 20);
    REQUIRE(r.ok());
    REQUIRE(r.bytes != nullptr);
    CHECK(r.bytes->getSize() == audio.size());
    CHECK(std::string(static_cast<const char*>(r.bytes->getData()), r.bytes->getSize()) == audio);
}

TEST_CASE("readEntry reports what is wrong", "[archive][audiotrack][robustness]")
{
    const auto zip = makeZip({{"Content/score.gpif", "<GPIF/>"},
                              {"Content/Assets/a.wav", std::string(5000, 'y')},
                              {"Content/Assets/empty.wav", ""}});
    CHECK(GpArchiveReader::readEntry(zip.getData(), zip.getSize(), "Content/Assets/b.wav", 1 << 20).error ==
          LoadError::MissingScoreEntry);
    CHECK(GpArchiveReader::readEntry(zip.getData(), zip.getSize(), "", 1 << 20).error == LoadError::MissingScoreEntry);
    CHECK(GpArchiveReader::readEntry(zip.getData(), zip.getSize(), "Content/Assets/a.wav", 4999).error ==
          LoadError::TooLarge);
    CHECK(GpArchiveReader::readEntry(zip.getData(), zip.getSize(), "Content/Assets/a.wav", 0).error ==
          LoadError::TooLarge);
    CHECK(GpArchiveReader::readEntry(zip.getData(), zip.getSize(), "Content/Assets/empty.wav", 1 << 20).error ==
          LoadError::MalformedXml);
    const std::string notZip = "not a zip";
    CHECK(GpArchiveReader::readEntry(notZip.data(), notZip.size(), "Content/Assets/a.wav", 1 << 20).error ==
          LoadError::NotAZip);
    CHECK(GpArchiveReader::readEntry(nullptr, 0, "Content/Assets/a.wav", 1 << 20).error == LoadError::NotAZip);

    CancellationToken cancel;
    cancel.cancel();
    CHECK(GpArchiveReader::readEntry(zip.getData(), zip.getSize(), "Content/Assets/a.wav", 1 << 20, &cancel).error ==
          LoadError::Cancelled);

    CHECK(GpArchiveReader::readEntry(juce::File("does-not-exist.gp"), "Content/Assets/a.wav", 1 << 20).error ==
          LoadError::FileNotFound);
}

TEST_CASE("readEntry: the declared size is not trusted (a highly compressible entry over the limit)",
          "[archive][audiotrack][robustness]")
{
    // 8 MiB of zeros compress to a few kilobytes: the limit applies to what comes out.
    const auto zip = makeZip({{"Content/Assets/a.wav", std::string(8u << 20, '\0')}}, 9);
    CHECK(zip.getSize() < (1u << 20));
    CHECK(GpArchiveReader::readEntry(zip.getData(), zip.getSize(), "Content/Assets/a.wav", 1 << 20).error ==
          LoadError::TooLarge);
}

TEST_CASE("readEntry reads the audio of the fixtures from their files", "[archive][audiotrack][fixture]")
{
    for (const char* name : {"audio_wav_syncpoints", "audio_mp3_repeats", "audio_pickup"})
    {
        CAPTURE(name);
        auto loaded = buildLoadedScore(fixtureFile(name), loadFixture(name));
        REQUIRE(loaded != nullptr);
        const auto& entry = loaded->model.backingTrack->embeddedFilePath;
        const auto r = GpArchiveReader::readEntry(fixtureFile(name), entry, 320LL << 20);
        REQUIRE(r.ok());
        CHECK(r.bytes->getSize() > 10000);
    }
}
