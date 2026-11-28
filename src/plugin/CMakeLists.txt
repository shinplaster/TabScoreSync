# SPDX-License-Identifier: AGPL-3.0-or-later
# Copyright (C) 2026 Shin-plaster

# Plugin formats to build. JUCE enables AU only when building on Apple platforms, so "AU" is ignored on
# Windows.
set(tssPluginFormats VST3 Standalone AU)

# Optional post-build copy of the VST3 bundle (for local DAW testing).
set(tssCopyArgs "")
if(TSS_VST3_COPY_DIR)
    list(APPEND tssCopyArgs COPY_PLUGIN_AFTER_BUILD TRUE VST3_COPY_DIR "${TSS_VST3_COPY_DIR}")
endif()

# App icon (sources and the size rules are in resources/icon/README.md). JUCE generates the platform icon
# file from ICON_BIG / ICON_SMALL during juce_add_plugin; it is replaced with our own below, so these two
# images only need to exist (and are a fallback for any other platform).
set(tssIconDir "${PROJECT_SOURCE_DIR}/resources/icon")
if(APPLE)
    set(tssIconBig "${tssIconDir}/macos/TabScoreSync.iconset/icon_512x512@2x.png")
    set(tssIconSmall "${tssIconDir}/macos/TabScoreSync.iconset/icon_32x32.png")
else()
    set(tssIconBig "${tssIconDir}/png/TabScoreSync-1024.png")
    set(tssIconSmall "${tssIconDir}/png/TabScoreSync-32.png")
endif()

# NOTE: PLUGIN_MANUFACTURER_CODE and PLUGIN_CODE identify the plugin to hosts and saved projects.
# They must never change after the first public release.
juce_add_plugin(TabScoreSync
    PRODUCT_NAME "TabScoreSync"
    COMPANY_NAME "Shin-plaster"
    BUNDLE_ID com.shinplaster.TabScoreSync
    DESCRIPTION "Guitar Pro score viewer that follows the DAW transport"
    PLUGIN_MANUFACTURER_CODE Shpl
    PLUGIN_CODE Tbss
    FORMATS ${tssPluginFormats}
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    VST3_CATEGORIES Fx Tools
    # AU: a plain audio effect (aufx), as the plugin passes audio through and has no MIDI. The type is set
    # explicitly because it is part of the AU identity (aufx Tbss Shpl) that saved projects refer to.
    AU_MAIN_TYPE kAudioUnitType_Effect
    AU_EXPORT_PREFIX TabScoreSyncAU
    # Least privilege for sandboxed hosts (GarageBand, Logic): declare "sandboxSafe" instead of the default
    # resourceUsage entries, which ask for network access and read-write access to all files. The plugin
    # uses neither (files come from the file chooser, drag and drop or the saved state).
    AU_SANDBOX_SAFE TRUE
    # The Standalone app never asks for an audio input (the processor has no input bus there and StandaloneApp.cpp
    # cleans the saved device setup). The usage description is a safety net all the same: JUCE's CoreAudio always
    # builds an aggregate device that contains the whole output device and never switches its input streams off, so
    # an output device that also has inputs (a USB interface, AirPods) can still make macOS check the microphone
    # permission. Without a description macOS would terminate the app instead of showing the dialog.
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "TabScoreSync does not record audio. macOS may ask because the selected audio device also has inputs."
    NEEDS_WEB_BROWSER FALSE
    NEEDS_CURL FALSE
    ICON_BIG "${tssIconBig}"
    ICON_SMALL "${tssIconSmall}"
    ${tssCopyArgs}
)

# Replace the icon file that JUCE generated. JUCE only scales the two images above (Windows: 16/32/48/256 px;
# macOS: 512/1024 px plus a 32 px PNG in the old "icp5" entry, which iconutil on macOS 26 decodes as noise).
# Ours has the drawings without the letters at the small sizes. The generated file is what the bundles and resource scripts refer to
# (Windows: the Standalone exe, the VST3 module and the VST3 bundle's Plugin.ico; macOS: Resources/AppIcon.icns
# of the app, the AU and the VST3), and JUCE regenerates it on every configure, so it is replaced on every
# configure too. Side effect: as the file is written twice per configure, a re-configure re-copies or recompiles
# the icon and relinks the targets.
get_target_property(tssGeneratedIcon TabScoreSync JUCE_ICON_FILE)
if(WIN32 OR APPLE)
    if(NOT tssGeneratedIcon)
        message(FATAL_ERROR "JUCE did not generate an icon file for TabScoreSync (JUCE_ICON_FILE is not set)")
    endif()
endif()
if(WIN32)
    # The committed multi-size .ico. configure_file() also re-runs the configure step when it changes.
    configure_file("${tssIconDir}/windows/TabScoreSync.ico" "${tssGeneratedIcon}" COPYONLY)
elseif(APPLE)
    # Built from the committed iconset with iconutil (part of macOS), as Apple's tools write it.
    set(tssIconset "${tssIconDir}/macos/TabScoreSync.iconset")
    file(GLOB tssIconsetFiles CONFIGURE_DEPENDS "${tssIconset}/*.png")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${tssIconsetFiles})
    set(tssIcns "${CMAKE_CURRENT_BINARY_DIR}/TabScoreSync.icns")
    execute_process(COMMAND iconutil --convert icns --output "${tssIcns}" "${tssIconset}"
        RESULT_VARIABLE tssIconutilResult ERROR_VARIABLE tssIconutilError)
    if(NOT tssIconutilResult EQUAL 0)
        message(FATAL_ERROR "iconutil failed to build ${tssIcns}: ${tssIconutilError}")
    endif()
    configure_file("${tssIcns}" "${tssGeneratedIcon}" COPYONLY)
endif()

target_sources(TabScoreSync PRIVATE
    AudioTrackService.cpp
    AudioTrackService.h
    LicenseService.cpp
    LicenseService.h
    PluginProcessor.cpp
    PluginProcessor.h
    OutputLatencySink.h
    ScoreLoadService.cpp
    ScoreLoadService.h
    ${PROJECT_SOURCE_DIR}/src/ui/AboutOverlay.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/AboutOverlay.h
    ${PROJECT_SOURCE_DIR}/src/ui/ControlPanel.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/ControlPanel.h
    ${PROJECT_SOURCE_DIR}/src/ui/CountInOverlay.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/CountInOverlay.h
    ${PROJECT_SOURCE_DIR}/src/ui/DisplayModel.h
    ${PROJECT_SOURCE_DIR}/src/ui/InfoPanel.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/InfoPanel.h
    ${PROJECT_SOURCE_DIR}/src/ui/LayoutService.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/LayoutService.h
    ${PROJECT_SOURCE_DIR}/src/ui/LicensePanel.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/LicensePanel.h
    ${PROJECT_SOURCE_DIR}/src/ui/LicenseText.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/LicenseText.h
    ${PROJECT_SOURCE_DIR}/src/ui/PluginEditor.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/PracticeLockedCard.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/PracticeLockedCard.h
    ${PROJECT_SOURCE_DIR}/src/ui/PracticePanel.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/PracticePanel.h
    ${PROJECT_SOURCE_DIR}/src/ui/PluginEditor.h
    ${PROJECT_SOURCE_DIR}/src/ui/ScoreCanvas.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/ScoreCanvas.h
    ${PROJECT_SOURCE_DIR}/src/ui/ScoreFonts.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/ScoreFonts.h
    ${PROJECT_SOURCE_DIR}/src/ui/ScoreRenderer.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/ScoreRenderer.h
    ${PROJECT_SOURCE_DIR}/src/ui/ScoreView.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/ScoreView.h
    ${PROJECT_SOURCE_DIR}/src/ui/ScoreViewport.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/ScoreViewport.h
    ${PROJECT_SOURCE_DIR}/src/ui/StatusBar.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/StatusBar.h
    ${PROJECT_SOURCE_DIR}/src/ui/TrialNotice.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/TrialNotice.h
)

# The Standalone app: our own application class instead of JUCE's StandaloneFilterApp (it keeps an audio input
# from ever being opened). The define and the source belong to the Standalone target only; the wrapper source that
# JUCE compiles into it (juce_audio_plugin_client_Standalone.cpp) then declares juce_CreateApplication() and still
# defines main(). The VST3 and AU targets are not touched.
if(TARGET TabScoreSync_Standalone)
    target_compile_definitions(TabScoreSync_Standalone PRIVATE JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1)
    target_sources(TabScoreSync_Standalone PRIVATE StandaloneApp.cpp)
endif()

# Resolve "plugin/..." and "ui/..." includes from our own sources directly instead of relying on
# the INTERFACE include directory that ScoreSyncCore happens to export.
target_include_directories(TabScoreSync PRIVATE ${PROJECT_SOURCE_DIR}/src)

# The standalone app reads the audio embedded in a .gp file: WAV (always part of juce_audio_formats) and MP3
# (JUCE_USE_MP3AUDIOFORMAT, JUCE's own decoder). Both are JUCE's code, so they need no third-party notice. The plugin
# formats contain the same code but never call it. The other codecs (and the third-party code that JUCE bundles for
# them: FLAC, Ogg/Vorbis, Opus, libwebp) and WebP images are not compiled in. This also keeps
# packaging/THIRD_PARTY_JUCE_LICENSES.txt short: update it if these switches change.
target_compile_definitions(TabScoreSync PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_USE_FLAC=0
    JUCE_USE_OGGVORBIS=0
    JUCE_USE_OPUS=0
    JUCE_USE_WEBP=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_USE_WINDOWS_MEDIA_FORMAT=0
)

# ASIO audio devices for the Windows Standalone app (see tss_enable_asio in the top-level CMakeLists.txt; the SDK is used
# under its GPLv3 option, item 9 of packaging/THIRD_PARTY_NOTICES.txt). No effect on macOS.
tss_enable_asio(TabScoreSync PUBLIC)

tss_link_core(TabScoreSync)
tss_link_license(TabScoreSync)
tss_link_audio(TabScoreSync)
target_link_libraries(TabScoreSync
    PRIVATE
        # The fonts and images are for the UI only; ScoreSyncCore must never link them.
        TabScoreSyncFonts
        TabScoreSyncImages
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)
