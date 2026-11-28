# SPDX-License-Identifier: AGPL-3.0-or-later
# Copyright (C) 2026 Shin-plaster

include(Catch)

# The decoding of embedded audio (src/audio) and the audio device types of the standalone app. A separate binary from
# ScoreSyncTests on purpose: that one links nothing but juce_core, so that core code which uses another JUCE module fails
# to link there. This one links juce_audio_formats (WAV, MP3) and juce_audio_devices (with ASIO on Windows) like the
# standalone app.
add_executable(TabScoreSyncAudioTests
    AllocationCounter.cpp
    AllocationCounter.h
    AudioDecoderTests.cpp
    AudioDeviceTypeTests.cpp
    TimeStretchTests.cpp
    ${PROJECT_SOURCE_DIR}/tests/common/NoCrtDialogs.cpp
)

target_include_directories(TabScoreSyncAudioTests PRIVATE ${PROJECT_SOURCE_DIR}/tests ${PROJECT_SOURCE_DIR}/src)
target_compile_definitions(TabScoreSyncAudioTests PRIVATE
    TSS_FIXTURES_DIR="${PROJECT_SOURCE_DIR}/tests/fixtures"
    # The same codec switches as the plugin (src/plugin/CMakeLists.txt): WAV and MP3 only.
    JUCE_USE_FLAC=0
    JUCE_USE_OGGVORBIS=0
    JUCE_USE_OPUS=0
    JUCE_USE_WEBP=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_USE_WINDOWS_MEDIA_FORMAT=0
    JUCE_USE_CURL=0
    JUCE_WEB_BROWSER=0
)
# The same audio device types as the standalone app.
tss_enable_asio(TabScoreSyncAudioTests PRIVATE)

tss_link_core(TabScoreSyncAudioTests)
tss_link_audio(TabScoreSyncAudioTests)
target_link_libraries(TabScoreSyncAudioTests
    PRIVATE
        juce::juce_audio_formats
        juce::juce_audio_devices
        Catch2::Catch2WithMain
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
)

catch_discover_tests(TabScoreSyncAudioTests)
