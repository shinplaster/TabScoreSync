// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/state/StandaloneDeviceSetup.h"

namespace tss::core
{

namespace
{

constexpr const char* kLegacyDeviceName = "audioDeviceName";
constexpr const char* kInputDeviceName = "audioInputDeviceName";
constexpr const char* kOutputDeviceName = "audioOutputDeviceName";
constexpr const char* kInputChannels = "audioDeviceInChans";

} // namespace

DeviceSetupCleanup makeDeviceSetupOutputOnly(juce::XmlElement& deviceSetup) noexcept
{
    try
    {
        bool changed = false;

        const auto legacyName = deviceSetup.getStringAttribute(kLegacyDeviceName);
        if (legacyName.isNotEmpty())
        {
            if (deviceSetup.getStringAttribute(kOutputDeviceName).isEmpty())
                deviceSetup.setAttribute(kOutputDeviceName, legacyName);
            deviceSetup.removeAttribute(kLegacyDeviceName);
            changed = true;
        }

        if (deviceSetup.getStringAttribute(kInputDeviceName).isNotEmpty())
        {
            deviceSetup.removeAttribute(kInputDeviceName);
            changed = true;
        }

        if (deviceSetup.hasAttribute(kInputChannels))
        {
            deviceSetup.removeAttribute(kInputChannels);
            changed = true;
        }

        if (deviceSetup.getStringAttribute(kOutputDeviceName).isEmpty())
            return DeviceSetupCleanup::Discard;

        return changed ? DeviceSetupCleanup::Cleaned : DeviceSetupCleanup::Unchanged;
    }
    catch (...)
    {
        // Something is wrong with the element (out of memory): do not use it.
        return DeviceSetupCleanup::Discard;
    }
}

} // namespace tss::core
