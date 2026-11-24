// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// The application class of the Standalone build.
//
// This file mirrors JUCE's StandaloneFilterApp (modules/juce_audio_plugin_client/
// juce_audio_plugin_client_Standalone.cpp, JUCE is used under the AGPLv3 here) so that the settings file (its name,
// location and the saved plugin state) and the behaviour of the window stay the same. The differences are:
//  - the saved audio device setup is cleaned of any audio input before it is used, the holder is told that there
//    are no input channels, and the device setup that the holder ends up with is checked once more. The standalone app
//    never opens an audio input: opening one makes macOS show the microphone permission dialog (see
//    makeDeviceSetupOutputOnly());
//  - the kiosk mode and the iOS / Android code paths are left out.
//
// When JUCE is upgraded, diff this file against StandaloneFilterApp in juce_audio_plugin_client_Standalone.cpp (and
// the StandalonePluginHolder in juce_StandaloneFilterWindow.h) and carry over what changed.
//
// JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1 (set for the Standalone target only, see src/plugin/CMakeLists.txt) stops
// JUCE from compiling its own StandaloneFilterApp and makes it declare juce_CreateApplication(), which is defined
// here by START_JUCE_APPLICATION. JUCE still emits main().

#if !JucePlugin_Build_Standalone
#error StandaloneApp.cpp belongs to the Standalone target only
#endif

// clang-format off
// The order of the JUCE includes matters (it is the order that JUCE uses in its own wrapper source).
#include <juce_core/system/juce_TargetPlatform.h>
#include <juce_audio_plugin_client/detail/juce_CheckSettingMacros.h>

#include <juce_audio_plugin_client/detail/juce_IncludeSystemHeaders.h>
#include <juce_audio_plugin_client/detail/juce_IncludeModuleHeaders.h>
#include <juce_audio_plugin_client/detail/juce_PluginUtilities.h>

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
// clang-format on

#include "core/Version.h"
#include "core/state/StandaloneDeviceSetup.h"
#include "core/sync/OutputLatency.h"
#include "plugin/OutputLatencySink.h"

#include <functional>
#include <memory>

namespace tss::plugin
{

namespace
{

/** The key under which StandalonePluginHolder keeps the audio device setup in the settings. */
constexpr const char* kAudioSetupKey = "audioSetup";

/** The number of audio channels the standalone app asks the device for: no input, a stereo output. */
constexpr short kStandaloneInputChannels = 0;
constexpr short kStandaloneOutputChannels = 2;

/**
 * Tells the processor how long the sound of a block takes to come out of the audio device, so that the editor can delay
 * the cursor by it (core::compensatedSeconds). Message thread only; the audio thread is never involved.
 *
 * The AudioDeviceManager of the holder is a ChangeBroadcaster that sends a message whenever the device setup changes
 * (another device, sample rate or buffer size, a restart after an error), so the latency is read again then.
 *
 * "Reset to default state" in the options menu (juce::StandaloneFilterWindow::resetToDefaultState) keeps the holder and
 * its device manager but deletes the processor and creates a new one (StandalonePluginHolder::deletePlugin() and
 * createPlugin(); checked in the JUCE sources of this build), and the new processor knows no latency. So a slow timer
 * pushes the latency again every tick (an atomic store, cheap), which also covers a new processor, and moves the
 * listener over if the holder that the app uses is ever another one.
 *
 * The latency is `getOutputLatencySeconds() = AudioIODevice::getOutputLatencyInSamples() / sample rate`. That figure
 * already includes the buffer of the device in all backends of the standalone app, so nothing is added (see
 * core::sanitizedOutputLatency).
 */
class OutputLatencyWatcher final : private juce::ChangeListener, private juce::Timer
{
public:
    explicit OutputLatencyWatcher(std::function<juce::StandalonePluginHolder*()> holderProvider)
        : currentHolder(std::move(holderProvider))
    {
        startTimer(kHolderCheckMs);
        follow(currentHolder());
    }

    ~OutputLatencyWatcher() override
    {
        stopTimer();
        follow(nullptr);
    }

private:
    static constexpr int kHolderCheckMs = 1000;

    void follow(juce::StandalonePluginHolder* holder)
    {
        if (watched != nullptr)
            watched->deviceManager.removeChangeListener(this);
        watched = holder;
        if (watched != nullptr)
            watched->deviceManager.addChangeListener(this);
        refresh();
    }

    void refresh()
    {
        double seconds = 0.0;
        if (watched != nullptr)
        {
            if (auto* device = watched->deviceManager.getCurrentAudioDevice())
            {
                const double rate = device->getCurrentSampleRate();
                if (rate > 0.0)
                    seconds = static_cast<double>(device->getOutputLatencyInSamples()) / rate;
            }
        }
        seconds = core::sanitizedOutputLatency(seconds);
        if (watched != nullptr)
            if (auto* processor = dynamic_cast<OutputLatencySink*>(watched->processor.get()))
                processor->setOutputLatencySeconds(seconds);
    }

    void changeListenerCallback(juce::ChangeBroadcaster*) override
    {
        refresh();
    }

    void timerCallback() override
    {
        if (auto* holder = currentHolder(); holder != watched)
            follow(holder); // follow() refreshes
        else
            refresh(); // also reaches a processor that was created after the last device change
    }

    std::function<juce::StandalonePluginHolder*()> currentHolder;
    juce::StandalonePluginHolder* watched = nullptr;
};

} // namespace

class StandaloneApp final : public juce::JUCEApplication
{
public:
    StandaloneApp()
    {
        juce::PropertiesFile::Options options;

        options.applicationName = juce::CharPointer_UTF8(JucePlugin_Name);
        options.filenameSuffix = ".settings";
        options.osxLibrarySubFolder = "Application Support";
#if JUCE_LINUX || JUCE_BSD
        options.folderName = "~/.config";
#else
        options.folderName = "";
#endif

        appProperties.setStorageParameters(options);
    }

    const juce::String getApplicationName() override
    {
        return juce::CharPointer_UTF8(JucePlugin_Name);
    }

    const juce::String getApplicationVersion() override
    {
        return JucePlugin_VersionString;
    }

    bool moreThanOneInstanceAllowed() override
    {
        return true;
    }

    void anotherInstanceStarted(const juce::String&) override
    {
    }

    std::unique_ptr<juce::StandaloneFilterWindow> createWindow()
    {
        if (juce::Desktop::getInstance().getDisplays().displays.isEmpty())
        {
            // No displays are available, so no window will be created!
            jassertfalse;
            return nullptr;
        }

        return std::make_unique<juce::StandaloneFilterWindow>(
            getApplicationName() + " " + core::versionString(), // the title shows the version
            juce::LookAndFeel::getDefaultLookAndFeel().findColour(juce::ResizableWindow::backgroundColourId),
            createPluginHolder());
    }

    std::unique_ptr<juce::StandalonePluginHolder> createPluginHolder()
    {
        removeAudioInputFromSavedSetup();

        // The processor has no input bus in the standalone build, so the holder would ask for no input anyway; the
        // explicit configuration keeps it that way whatever the settings say.
        const juce::StandalonePluginHolder::PluginInOuts channels[]{
            {kStandaloneInputChannels, kStandaloneOutputChannels}};
        const juce::Array<juce::StandalonePluginHolder::PluginInOuts> channelConfig(channels,
                                                                                    juce::numElementsInArray(channels));

        auto holder = std::make_unique<juce::StandalonePluginHolder>(appProperties.getUserSettings(), false,
                                                                     juce::String{}, nullptr, channelConfig, false);
        closeAudioInputIfOpen(holder->deviceManager);
        return holder;
    }

    //==============================================================================
    void initialise(const juce::String&) override
    {
        mainWindow = createWindow();

        if (mainWindow != nullptr)
            mainWindow->setVisible(true);
        else
            pluginHolder = createPluginHolder();

        latencyWatcher = std::make_unique<OutputLatencyWatcher>(
            [this]() -> juce::StandalonePluginHolder*
            {
                if (mainWindow != nullptr)
                    return mainWindow->pluginHolder.get();
                return pluginHolder.get();
            });
    }

    void shutdown() override
    {
        latencyWatcher = nullptr; // before the holder (and the device manager that it listens to) goes
        pluginHolder = nullptr;
        mainWindow = nullptr;
        appProperties.saveIfNeeded();
    }

    //==============================================================================
    void systemRequestedQuit() override
    {
        if (pluginHolder != nullptr)
            pluginHolder->savePluginState();

        if (mainWindow != nullptr)
            mainWindow->pluginHolder->savePluginState();

        if (juce::ModalComponentManager::getInstance()->cancelAllModalComponents())
        {
            juce::Timer::callAfterDelay(100,
                                        []()
                                        {
                                            if (auto* app = juce::JUCEApplicationBase::getInstance())
                                                app->systemRequestedQuit();
                                        });
        }
        else
        {
            quit();
        }
    }

private:
    /**
     * Removes the audio input from a device setup that an older version has saved (and writes it back at once). A
     * setup that names no output device is deleted, so that JUCE picks the default devices: with no names at all it
     * would close the device without an error and the app would get no audio callbacks.
     */
    void removeAudioInputFromSavedSetup()
    {
        auto* settings = appProperties.getUserSettings();
        if (settings == nullptr)
            return;

        auto setup = settings->getXmlValue(kAudioSetupKey);
        if (setup == nullptr)
            return;

        switch (core::makeDeviceSetupOutputOnly(*setup))
        {
        case core::DeviceSetupCleanup::Unchanged:
            break;
        case core::DeviceSetupCleanup::Cleaned:
            settings->setValue(kAudioSetupKey, setup.get());
            settings->saveIfNeeded();
            break;
        case core::DeviceSetupCleanup::Discard:
            settings->removeValue(kAudioSetupKey);
            settings->saveIfNeeded();
            break;
        }
    }

    /**
     * A last guard, once, right after the holder has opened the devices (message thread): if the device manager has an
     * input device or input channels in spite of everything above, close the input. The cleaned settings and the
     * missing input bus should make this impossible, so debug builds assert.
     */
    static void closeAudioInputIfOpen(juce::AudioDeviceManager& deviceManager)
    {
        auto setup = deviceManager.getAudioDeviceSetup();
        if (setup.inputDeviceName.isEmpty() && setup.inputChannels.isZero())
            return;

        jassertfalse;
        setup.inputDeviceName = juce::String();
        setup.inputChannels.clear();
        setup.useDefaultInputChannels = true; // no input channels are needed (the processor has no input bus)
        // Reopens the output without an input. A failure leaves the app silent; the status bar then reports that the
        // audio device is not running.
        [[maybe_unused]] const auto error = deviceManager.setAudioDeviceSetup(setup, true);
        jassert(error.isEmpty());
    }

    juce::ApplicationProperties appProperties;
    std::unique_ptr<juce::StandaloneFilterWindow> mainWindow;
    std::unique_ptr<juce::StandalonePluginHolder> pluginHolder;
    std::unique_ptr<OutputLatencyWatcher> latencyWatcher;
};

} // namespace tss::plugin

START_JUCE_APPLICATION(tss::plugin::StandaloneApp)
