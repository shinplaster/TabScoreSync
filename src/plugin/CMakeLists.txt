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
    # The Standalone app opens the audio input; without this macOS terminates it on device access.
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "TabScoreSync needs access to your audio input so the standalone app can pass audio through."
    NEEDS_WEB_BROWSER FALSE
    NEEDS_CURL FALSE
    ${tssCopyArgs}
)

target_sources(TabScoreSync PRIVATE
    PluginProcessor.cpp
    PluginProcessor.h
    ScoreLoadService.cpp
    ScoreLoadService.h
    ${PROJECT_SOURCE_DIR}/src/ui/ControlPanel.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/ControlPanel.h
    ${PROJECT_SOURCE_DIR}/src/ui/DisplayModel.h
    ${PROJECT_SOURCE_DIR}/src/ui/InfoPanel.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/InfoPanel.h
    ${PROJECT_SOURCE_DIR}/src/ui/LayoutService.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/LayoutService.h
    ${PROJECT_SOURCE_DIR}/src/ui/PluginEditor.cpp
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
)

# Resolve "plugin/..." and "ui/..." includes from our own sources directly instead of relying on
# the INTERFACE include directory that ScoreSyncCore happens to export.
target_include_directories(TabScoreSync PRIVATE ${PROJECT_SOURCE_DIR}/src)

# The plugin never reads or writes audio files or WebP images, so the codecs (and the third-party code
# that JUCE bundles for them: FLAC, Ogg/Vorbis, Opus, libwebp) are not compiled in. This also keeps
# packaging/THIRD_PARTY_JUCE_LICENSES.txt short: update it if these switches change.
target_compile_definitions(TabScoreSync PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_USE_FLAC=0
    JUCE_USE_OGGVORBIS=0
    JUCE_USE_OPUS=0
    JUCE_USE_WEBP=0
    JUCE_USE_MP3AUDIOFORMAT=0
    JUCE_USE_WINDOWS_MEDIA_FORMAT=0
)

target_link_libraries(TabScoreSync
    PRIVATE
        ScoreSyncCore
        # The fonts are for the UI only; ScoreSyncCore must never link them.
        TabScoreSyncFonts
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)
