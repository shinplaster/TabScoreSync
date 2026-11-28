# SPDX-License-Identifier: AGPL-3.0-or-later
# Copyright (C) 2026 Shin-plaster

# TabScoreSyncAudio: decoding the audio embedded in a .gp file (embedded audio, PR 6) and time-stretching it
# (PR 7). Kept out of ScoreSyncCore, which
# may use juce_core and juce_cryptography only: decoding needs juce_audio_formats (WAV and MP3, both JUCE's own code).
# The playback on the audio thread and everything about time stays in the core (core::StandaloneAudioTrack,
# core::AudioSyncMap), where it is unit tested.
#
# Like the core, an INTERFACE library that carries sources. Consumers call tss_link_audio() after tss_link_core(); the
# JUCE modules it needs (juce_audio_formats, which brings juce_audio_basics) are linked by the consumer.

add_library(TabScoreSyncAudio INTERFACE)

target_sources(TabScoreSyncAudio INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/EmbeddedAudioDecoder.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/EmbeddedAudioDecoder.h
    ${CMAKE_CURRENT_SOURCE_DIR}/SignalsmithTimeStretcher.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/SignalsmithTimeStretcher.h
)

# Signalsmith Stretch and Linear (header-only, MIT; fetched by the top-level CMakeLists.txt). SYSTEM: their warnings are
# not ours. Only SignalsmithTimeStretcher.cpp includes them.
target_include_directories(TabScoreSyncAudio SYSTEM INTERFACE
    ${signalsmithstretch_SOURCE_DIR}/include
    ${signalsmithlinear_SOURCE_DIR}/include
)

function(tss_link_audio target)
    target_link_libraries(${target} PRIVATE TabScoreSyncAudio)
endfunction()
