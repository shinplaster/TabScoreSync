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

#include "core/state/StandaloneDeviceSetup.h"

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
            getApplicationName(),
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
    }

    void shutdown() override
    {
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
};

} // namespace tss::plugin

START_JUCE_APPLICATION(tss::plugin::StandaloneApp)
