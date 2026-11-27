# SPDX-License-Identifier: AGPL-3.0-or-later
# Copyright (C) 2026 Shin-plaster

# libFuzzer targets (TSS_BUILD_FUZZERS=ON only; the top-level CMakeLists.txt adds this folder just then).
#
# INSTRUMENTATION. ScoreSyncCore is an INTERFACE library: the core sources and the juce_core sources it needs are compiled
# INTO each executable that links it. So the flags on the executable are what instruments them, and one set of flags covers
# the harness, the core and juce_core:
#   compile: /fsanitize=address /fsanitize=fuzzer   (AddressSanitizer plus the libFuzzer coverage counters, trace-cmp)
#   link:    /fsanitize=fuzzer                      (links clang_rt.fuzzer, which provides main(), and the ASan runtime)
# The MSVC runtime stays static (/MT, see the top-level CMakeLists.txt): MSVC's ASan supports that since VS 17.7.
# Check that the instrumentation reaches the core: libFuzzer prints "cov:" and "ft:" that grow while the run goes on.

if(NOT CMAKE_BUILD_TYPE)
    message(WARNING "TSS_BUILD_FUZZERS: set CMAKE_BUILD_TYPE (the windows-fuzz preset uses RelWithDebInfo)")
endif()

set(tssFuzzTargets fuzz_gp_archive fuzz_gpif_xml fuzz_plugin_state)

foreach(target IN LISTS tssFuzzTargets)
    add_executable(${target} ${target}.cpp FuzzPipeline.cpp FuzzPipeline.h)
    target_include_directories(${target} PRIVATE ${PROJECT_SOURCE_DIR}/tests)
    target_compile_options(${target} PRIVATE /fsanitize=address /fsanitize=fuzzer)
    # ASan cannot work with incremental linking; the debug info is wanted for the stack traces of a finding.
    target_link_options(${target} PRIVATE /fsanitize=fuzzer /INCREMENTAL:NO /DEBUG)
    tss_link_core(${target})
    target_link_libraries(${target} PRIVATE juce::juce_core)
    set_target_properties(${target} PROPERTIES FOLDER fuzz)
endforeach()

# The embedded audio decoder (src/audio): JUCE's WAV and MP3 decoders, with the codec switches of the plugin. The JUCE
# audio modules are compiled into this executable only, with the same instrumentation.
add_executable(fuzz_audio_decode fuzz_audio_decode.cpp)
target_include_directories(fuzz_audio_decode PRIVATE ${PROJECT_SOURCE_DIR}/tests ${PROJECT_SOURCE_DIR}/src)
target_compile_options(fuzz_audio_decode PRIVATE /fsanitize=address /fsanitize=fuzzer)
target_link_options(fuzz_audio_decode PRIVATE /fsanitize=fuzzer /INCREMENTAL:NO /DEBUG)
target_compile_definitions(fuzz_audio_decode PRIVATE
    JUCE_USE_FLAC=0 JUCE_USE_OGGVORBIS=0 JUCE_USE_OPUS=0 JUCE_USE_WEBP=0 JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_USE_WINDOWS_MEDIA_FORMAT=0 JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
tss_link_core(fuzz_audio_decode)
tss_link_audio(fuzz_audio_decode)
target_link_libraries(fuzz_audio_decode PRIVATE juce::juce_core juce::juce_audio_formats)
set_target_properties(fuzz_audio_decode PROPERTIES FOLDER fuzz)

# The seed generator is an ordinary console program (AddressSanitizer only, no fuzzer main).
add_executable(fuzz_seedgen fuzz_seedgen.cpp)
target_compile_options(fuzz_seedgen PRIVATE /fsanitize=address)
target_link_options(fuzz_seedgen PRIVATE /INCREMENTAL:NO /DEBUG)
tss_link_core(fuzz_seedgen)
target_link_libraries(fuzz_seedgen PRIVATE juce::juce_core)
set_target_properties(fuzz_seedgen PROPERTIES FOLDER fuzz)
