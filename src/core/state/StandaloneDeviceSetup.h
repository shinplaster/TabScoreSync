// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <juce_core/juce_core.h>

namespace tss::core
{

/** What makeDeviceSetupOutputOnly() did to a saved audio device setup, and what the caller must do with it. */
enum class DeviceSetupCleanup
{
    /** Nothing had to change; the setup can be used as it is. */
    Unchanged,
    /** The element was changed and still names an output device: write it back. */
    Cleaned,
    /** The element names no output device: delete the saved setup. */
    Discard
};

/**
 * Makes a saved audio device setup output-only. The element is the DEVICESETUP XML that the JUCE standalone wrapper
 * keeps in its settings file under "audioSetup" (AudioDeviceManager::createStateXml).
 *
 * The standalone app never opens an audio input (the plugin has no input bus there), but JUCE reopens whatever input
 * the saved setup names, and opening it makes macOS ask for the microphone. A setup saved by an older version, which
 * had an input, must therefore be cleaned before it is used:
 *  - "audioDeviceName" (the legacy name that sets both devices) is moved to "audioOutputDeviceName" when that is
 *    missing or empty, and removed when it is not empty. When both are present, audioOutputDeviceName wins (JUCE
 *    itself prefers the legacy name, but it never writes both, so the case only arises in a hand-made file);
 *  - a non-empty "audioInputDeviceName" is removed (an empty one is what JUCE itself writes and is kept). For ASIO
 *    (Windows), which has one device for both directions, JUCE writes the driver as the input too; its ASIO type opens
 *    the driver from the output name alone;
 *  - "audioDeviceInChans" is removed.
 * Every other attribute and all children (the output device, rate, buffer size, output channels, MIDI entries) are
 * kept. The tag name is not checked: only the attributes matter.
 *
 * A setup that is left without an output device name (it named an input only, or nothing) must not be used at all:
 * JUCE inserts default devices only when asked for channels, and with both names empty it closes the device without an
 * error, so the app would get no audio callbacks. The caller then deletes the saved setup so that JUCE picks the
 * default devices (the result is Discard; the element is still cleaned as far as possible).
 *
 * Never throws.
 */
DeviceSetupCleanup makeDeviceSetupOutputOnly(juce::XmlElement& deviceSetup) noexcept;

} // namespace tss::core
