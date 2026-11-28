// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/state/StandaloneDeviceSetup.h"

#include <catch2/catch_test_macros.hpp>

#include <memory>

using namespace tss::core;

namespace
{

std::unique_ptr<juce::XmlElement> parse(const char* text)
{
    return juce::XmlDocument::parse(juce::String(text));
}

} // namespace

TEST_CASE("A setup with an input becomes output-only", "[standalone][devicesetup]")
{
    const auto xml =
        parse("<DEVICESETUP deviceType=\"Windows Audio\" audioOutputDeviceName=\"Speakers\" "
              "audioInputDeviceName=\"Microphone\" audioDeviceRate=\"48000.0\" audioDeviceBufferSize=\"480\" "
              "audioDeviceInChans=\"11\" audioDeviceOutChans=\"11\">"
              "<MIDIINPUT name=\"Keys\" identifier=\"id1\"/></DEVICESETUP>");
    REQUIRE(xml != nullptr);

    CHECK(makeDeviceSetupOutputOnly(*xml) == DeviceSetupCleanup::Cleaned);

    CHECK_FALSE(xml->hasAttribute("audioInputDeviceName"));
    CHECK_FALSE(xml->hasAttribute("audioDeviceInChans"));
    CHECK_FALSE(xml->hasAttribute("audioDeviceName"));
    // Everything else is kept.
    CHECK(xml->getStringAttribute("deviceType") == "Windows Audio");
    CHECK(xml->getStringAttribute("audioOutputDeviceName") == "Speakers");
    CHECK(xml->getStringAttribute("audioDeviceRate") == "48000.0");
    CHECK(xml->getIntAttribute("audioDeviceBufferSize") == 480);
    CHECK(xml->getStringAttribute("audioDeviceOutChans") == "11");
    const auto* midi = xml->getChildByName("MIDIINPUT");
    REQUIRE(midi != nullptr);
    CHECK(midi->getStringAttribute("name") == "Keys");
}

TEST_CASE("The legacy combined device name moves to the output name", "[standalone][devicesetup]")
{
    const auto xml = parse("<DEVICESETUP deviceType=\"CoreAudio\" audioDeviceName=\"MacBook Pro\"/>");
    REQUIRE(xml != nullptr);

    CHECK(makeDeviceSetupOutputOnly(*xml) == DeviceSetupCleanup::Cleaned);

    CHECK_FALSE(xml->hasAttribute("audioDeviceName"));
    CHECK(xml->getStringAttribute("audioOutputDeviceName") == "MacBook Pro");
    CHECK_FALSE(xml->hasAttribute("audioInputDeviceName"));
    CHECK(xml->getStringAttribute("deviceType") == "CoreAudio");
}

TEST_CASE("An existing output name wins over the legacy name", "[standalone][devicesetup]")
{
    const auto xml = parse("<DEVICESETUP audioDeviceName=\"Old\" audioOutputDeviceName=\"New\"/>");
    REQUIRE(xml != nullptr);

    CHECK(makeDeviceSetupOutputOnly(*xml) == DeviceSetupCleanup::Cleaned);

    CHECK_FALSE(xml->hasAttribute("audioDeviceName"));
    CHECK(xml->getStringAttribute("audioOutputDeviceName") == "New");
}

TEST_CASE("An empty output name is filled from the legacy name", "[standalone][devicesetup]")
{
    const auto xml = parse("<DEVICESETUP audioDeviceName=\"Old\" audioOutputDeviceName=\"\"/>");
    REQUIRE(xml != nullptr);

    CHECK(makeDeviceSetupOutputOnly(*xml) == DeviceSetupCleanup::Cleaned);

    CHECK(xml->getStringAttribute("audioOutputDeviceName") == "Old");
}

TEST_CASE("The same device as input and output keeps the output", "[standalone][devicesetup]")
{
    const auto xml =
        parse("<DEVICESETUP audioOutputDeviceName=\"USB Interface\" audioInputDeviceName=\"USB Interface\"/>");
    REQUIRE(xml != nullptr);

    CHECK(makeDeviceSetupOutputOnly(*xml) == DeviceSetupCleanup::Cleaned);

    CHECK(xml->getStringAttribute("audioOutputDeviceName") == "USB Interface");
    CHECK_FALSE(xml->hasAttribute("audioInputDeviceName"));
}

TEST_CASE("An ASIO setup keeps its driver, rate and buffer size", "[standalone][devicesetup]")
{
    // ASIO has one device for both directions: JUCE's audio settings write the driver as the input too. JUCE's ASIO
    // type opens the driver from the output name alone, so the input name can go like any other.
    const auto xml = parse("<DEVICESETUP deviceType=\"ASIO\" audioOutputDeviceName=\"Interface ASIO Driver\" "
                           "audioInputDeviceName=\"Interface ASIO Driver\" audioDeviceRate=\"96000.0\" "
                           "audioDeviceBufferSize=\"128\"/>");
    REQUIRE(xml != nullptr);

    CHECK(makeDeviceSetupOutputOnly(*xml) == DeviceSetupCleanup::Cleaned);

    CHECK(xml->getStringAttribute("deviceType") == "ASIO");
    CHECK(xml->getStringAttribute("audioOutputDeviceName") == "Interface ASIO Driver");
    CHECK_FALSE(xml->hasAttribute("audioInputDeviceName"));
    CHECK(xml->getStringAttribute("audioDeviceRate") == "96000.0");
    CHECK(xml->getIntAttribute("audioDeviceBufferSize") == 128);
}

TEST_CASE("A setup that is output-only already is left unchanged", "[standalone][devicesetup]")
{
    // This is what JUCE writes when no input is open: the input name is there but empty.
    const auto xml =
        parse("<DEVICESETUP deviceType=\"Windows Audio\" audioOutputDeviceName=\"Speakers\" audioInputDeviceName=\"\" "
              "audioDeviceRate=\"44100.0\" audioDeviceBufferSize=\"512\"/>");
    REQUIRE(xml != nullptr);
    const auto before = xml->toString();

    CHECK(makeDeviceSetupOutputOnly(*xml) == DeviceSetupCleanup::Unchanged);
    CHECK(xml->toString() == before);
}

TEST_CASE("Cleaning is idempotent", "[standalone][devicesetup]")
{
    const auto xml = parse("<DEVICESETUP audioOutputDeviceName=\"Out\" audioInputDeviceName=\"Mic\" "
                           "audioDeviceInChans=\"1\"/>");
    REQUIRE(xml != nullptr);

    CHECK(makeDeviceSetupOutputOnly(*xml) == DeviceSetupCleanup::Cleaned);
    CHECK(makeDeviceSetupOutputOnly(*xml) == DeviceSetupCleanup::Unchanged);
}

TEST_CASE("Input channels alone are removed", "[standalone][devicesetup]")
{
    const auto xml = parse("<DEVICESETUP audioOutputDeviceName=\"Speakers\" audioDeviceInChans=\"\"/>");
    REQUIRE(xml != nullptr);

    CHECK(makeDeviceSetupOutputOnly(*xml) == DeviceSetupCleanup::Cleaned);
    CHECK_FALSE(xml->hasAttribute("audioDeviceInChans"));
}

TEST_CASE("A setup that names an input only is discarded", "[standalone][devicesetup]")
{
    const auto xml = parse("<DEVICESETUP deviceType=\"Windows Audio\" audioInputDeviceName=\"Microphone\" "
                           "audioDeviceInChans=\"11\"/>");
    REQUIRE(xml != nullptr);

    CHECK(makeDeviceSetupOutputOnly(*xml) == DeviceSetupCleanup::Discard);
    // The input is gone from the element whatever the caller does with it.
    CHECK_FALSE(xml->hasAttribute("audioInputDeviceName"));
    CHECK_FALSE(xml->hasAttribute("audioDeviceInChans"));
}

TEST_CASE("A setup with empty names is discarded", "[standalone][devicesetup]")
{
    const auto emptyNames = parse("<DEVICESETUP audioOutputDeviceName=\"\" audioInputDeviceName=\"\" "
                                  "audioDeviceName=\"\"/>");
    REQUIRE(emptyNames != nullptr);
    CHECK(makeDeviceSetupOutputOnly(*emptyNames) == DeviceSetupCleanup::Discard);

    const auto emptyOutputWithInput = parse("<DEVICESETUP audioOutputDeviceName=\"\" audioInputDeviceName=\"Mic\"/>");
    REQUIRE(emptyOutputWithInput != nullptr);
    CHECK(makeDeviceSetupOutputOnly(*emptyOutputWithInput) == DeviceSetupCleanup::Discard);
    CHECK_FALSE(emptyOutputWithInput->hasAttribute("audioInputDeviceName"));

    const auto onlyRate = parse("<DEVICESETUP audioDeviceRate=\"48000.0\"/>");
    REQUIRE(onlyRate != nullptr);
    CHECK(makeDeviceSetupOutputOnly(*onlyRate) == DeviceSetupCleanup::Discard);
}

TEST_CASE("Other tag names are cleaned by their attributes and nothing else changes", "[standalone][devicesetup]")
{
    const auto odd =
        parse("<SOMETHING audioOutputDeviceName=\"Out\" audioInputDeviceName=\"Mic\" other=\"x\"><child/></SOMETHING>");
    REQUIRE(odd != nullptr);

    CHECK(makeDeviceSetupOutputOnly(*odd) == DeviceSetupCleanup::Cleaned);
    CHECK_FALSE(odd->hasAttribute("audioInputDeviceName"));
    CHECK(odd->getStringAttribute("other") == "x");
    CHECK(odd->getChildByName("child") != nullptr);

    const auto unrelated = parse("<SOMETHING audioOutputDeviceName=\"Out\" other=\"x\"/>");
    REQUIRE(unrelated != nullptr);
    CHECK(makeDeviceSetupOutputOnly(*unrelated) == DeviceSetupCleanup::Unchanged);
}

TEST_CASE("An element without attributes is discarded and not changed", "[standalone][devicesetup]")
{
    juce::XmlElement empty("DEVICESETUP");
    CHECK(makeDeviceSetupOutputOnly(empty) == DeviceSetupCleanup::Discard);
    CHECK(empty.getNumAttributes() == 0);
}
