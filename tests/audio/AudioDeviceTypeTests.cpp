// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// The audio device types that the Standalone app offers in its audio settings. This binary compiles juce_audio_devices
// with the same switches as the app (tss_enable_asio in the top-level CMakeLists.txt): ASIO on Windows, not elsewhere.
// No device is opened: the types are created without scanning, and the ASIO scan only reads the list of installed
// drivers from the registry (none on a CI machine is fine).

#include <catch2/catch_test_macros.hpp>

#include <juce_audio_devices/juce_audio_devices.h>

#include <memory>

namespace
{

/** The device types of an AudioDeviceManager, in the order of its audio settings. Needs a message manager (the
 *  Windows types watch for device changes with a hidden window and a timer). */
struct DeviceTypes
{
    DeviceTypes()
    {
        juce::MessageManager::getInstance();
        manager = std::make_unique<juce::AudioDeviceManager>();
        manager->createAudioDeviceTypes(types);
    }

    ~DeviceTypes()
    {
        types.clear();
        manager = nullptr;
        juce::DeletedAtShutdown::deleteAll();
        juce::MessageManager::deleteInstance();
    }

    juce::StringArray names() const
    {
        juce::StringArray result;
        for (const auto* type : types)
            result.add(type->getTypeName());
        return result;
    }

    juce::AudioIODeviceType* find(const juce::String& name) const
    {
        for (auto* type : types)
            if (type->getTypeName() == name)
                return type;
        return nullptr;
    }

    std::unique_ptr<juce::AudioDeviceManager> manager;
    juce::OwnedArray<juce::AudioIODeviceType> types;
};

} // namespace

#if JUCE_WINDOWS
TEST_CASE("the Windows audio settings offer ASIO next to Windows Audio and DirectSound", "[audio][devices]")
{
    DeviceTypes devices;
    const auto names = devices.names();
    INFO(names.joinIntoString(", "));
    CHECK(names.contains("Windows Audio"));
    CHECK(names.contains("DirectSound"));
    CHECK(names.contains("ASIO"));

    auto* asio = devices.find("ASIO");
    REQUIRE(asio != nullptr);
    // One device for input and output: the settings show a single "Device" menu for it.
    CHECK_FALSE(asio->hasSeparateInputsAndOutputs());
    // The scan reads the installed drivers from the registry and opens none of them.
    asio->scanForDevices();
    const auto drivers = asio->getDeviceNames(false);
    INFO("ASIO drivers: " << drivers.joinIntoString(", "));
    CHECK(drivers == asio->getDeviceNames(true));
}
#else
TEST_CASE("the audio settings offer no ASIO outside Windows", "[audio][devices]")
{
    DeviceTypes devices;
    const auto names = devices.names();
    INFO(names.joinIntoString(", "));
    CHECK_FALSE(names.contains("ASIO"));
#if JUCE_MAC
    CHECK(names.contains("CoreAudio"));
#endif
}
#endif
