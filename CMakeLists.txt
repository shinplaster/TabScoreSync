# SPDX-License-Identifier: AGPL-3.0-or-later
# Copyright (C) 2026 Shin-plaster

cmake_minimum_required(VERSION 3.25)

# NOTE: Before project() the toolchain-dependent platform variables MSVC and APPLE are still empty,
# so they must not guard the settings below (the guard would silently never fire). WIN32 and
# CMAKE_HOST_APPLE / CMAKE_HOST_WIN32 are already set from the host system. The MSVC runtime
# variable below needs no platform guard: non-MSVC toolchains ignore it.

# macOS deployment target must be chosen before project(). JUCE 9 requires macOS 12 or later.
# Only the host is known at this point, which is sufficient because we do not cross-compile for
# Apple platforms from other hosts.
if(CMAKE_HOST_APPLE AND NOT DEFINED CMAKE_OSX_DEPLOYMENT_TARGET)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS deployment target")
endif()

# Default to linking the MSVC runtime statically so the plugin does not depend on the VC++
# redistributable. The default is applied only if CMAKE_MSVC_RUNTIME_LIBRARY is not already defined,
# so a -D option or a preset cache variable takes precedence. CMake only honours the variable under
# policy CMP0091 (NEW), which cmake_minimum_required(3.25) enables. It is a normal variable set
# before any target is created, so it initialises MSVC_RUNTIME_LIBRARY of every target in this
# tree: JUCE, Catch2 and our code all agree. Ignored by non-MSVC toolchains.
if(NOT DEFINED CMAKE_MSVC_RUNTIME_LIBRARY)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

project(TabScoreSync VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

option(TSS_BUILD_TESTS "Build the unit tests (fetches Catch2)" ON)
option(TSS_BUILD_TOOLS "Build developer tools such as gpdump" ON)
option(TSS_BUILD_PLUGIN "Build the VST3 / Standalone plugin (needs the GUI JUCE modules)" ON)
option(TSS_BUILD_FUZZERS "Build the libFuzzer targets of tests/fuzz INSTEAD of the product (MSVC, AddressSanitizer; see tests/fuzz/README.md)" OFF)
set(TSS_LICENSE_SERVER "production" CACHE STRING
    "License server: production; dev (local wrangler dev) or staging (api-staging) for development builds only")
set_property(CACHE TSS_LICENSE_SERVER PROPERTY STRINGS production staging dev)
set(TSS_VST3_COPY_DIR "" CACHE STRING
    "If non-empty, copy the built VST3 bundle into this directory after every build")

# Treat all sources as UTF-8 regardless of the system code page (avoids C4819 noise from JUCE on
# East Asian Windows locales).
if(MSVC)
    add_compile_options(/utf-8)
    # Function-level linking and string pooling in optimised builds, so that the linker can drop unreferenced
    # functions and merge identical strings. CMake's default /O2 implies both, but juce_recommended_config_flags
    # adds /Ox, and the Visual Studio generator maps the last optimisation flag to a single vcxproj setting
    # (Optimization=Full), which loses them: the VS preset then produced a Release VST3 about 2.5 MB larger
    # than the Ninja build of the CI, which passes both flags to cl. Stating them keeps every generator alike.
    add_compile_options("$<$<CONFIG:Release,RelWithDebInfo,MinSizeRel>:/Gy>" "$<$<CONFIG:Release,RelWithDebInfo,MinSizeRel>:/GF>")
endif()

if(TSS_BUILD_FUZZERS)
    # A fuzz-only tree: no plugin, no unit tests, no tools. See tests/fuzz/CMakeLists.txt for the instrumentation.
    if(NOT MSVC)
        message(FATAL_ERROR "TSS_BUILD_FUZZERS needs MSVC (cl with /fsanitize=fuzzer); use the windows-fuzz preset")
    endif()
    set(TSS_BUILD_PLUGIN OFF)
    set(TSS_BUILD_TESTS OFF)
    set(TSS_BUILD_TOOLS OFF)
endif()

include(FetchContent)
set(FETCHCONTENT_QUIET OFF)

# JUCE: only the library targets are needed (no Projucer, no examples).
set(JUCE_BUILD_EXTRAS OFF CACHE BOOL "" FORCE)
set(JUCE_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)

# Dependencies are pinned to a commit and verified by the SHA-256 of its source archive, so that a moved tag or a
# tampered download cannot change what is built. To update one: change the commit (keep the tag in the comment),
# download the archive and put its SHA-256 here.
#
# TSS_JUCE_VERSION is the release that the commit is tagged with. The packaging scripts read it (the committed
# licence texts of the libraries bundled in JUCE must be for this version), and the check below makes sure that it
# matches the JUCE that was fetched.
set(TSS_JUCE_VERSION 9.0.5)
FetchContent_Declare(
    JUCE
    URL https://github.com/juce-framework/JUCE/archive/d60b7a78030661574a615b586d9325ba7a7fa7dd.tar.gz
    URL_HASH SHA256=8237b2976871982eb9107fd67b576d95bf02355d99540a0127c4e7c001ecd9f5
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(JUCE)

file(STRINGS "${juce_SOURCE_DIR}/CMakeLists.txt" tssJuceProjectLine REGEX "^project\\(JUCE VERSION ")
if(NOT tssJuceProjectLine MATCHES "^project\\(JUCE VERSION ${TSS_JUCE_VERSION}[ )]")
    message(FATAL_ERROR "The fetched JUCE is not version ${TSS_JUCE_VERSION} (found: '${tssJuceProjectLine}'). "
                        "Update TSS_JUCE_VERSION together with the pinned commit.")
endif()

# ASIO SDK (Steinberg; dual licence, used under its GPLv3 option): the Windows Standalone app offers ASIO audio devices.
# The SDK headers that JUCE needs come bundled in the JUCE archive above (modules/juce_audio_devices/native/asio), so
# they are pinned and hash-checked with it; nothing else is downloaded. The files below are byte for byte those of
# Steinberg's ASIO-SDK_2.3.4_2025-10-15.zip (https://www.steinberg.net/asiosdk). The check makes a JUCE update that
# changes them fail here, so that TSS_ASIO_SDK_VERSION, packaging/THIRD_PARTY_NOTICES.txt (item 9),
# packaging/THIRD_PARTY_JUCE_LICENSES.txt and src/core/Credits.cpp are updated with them.
set(TSS_ASIO_SDK_VERSION 2.3.4)
set(tssAsioSdkFiles
    "asio.h=93d2f80d49b4ac9c963514e7c1307ab5111d8104246192233745beb058534ea1"
    "asiosys.h=f44a1ed0fd7c056ff047aeebc4c05a8c185f0585a24d8debc55c70107777dbef"
    "iasiodrv.h=86ad4788452c74823653cf57d4bd557c48bb6542d7e6eb7fff80102c705a066d"
    "LICENSE.txt=61e56814f24b32216884b2db0b4dcc317111a5ab354d54d19dd9fc13d71b1c7a"
)
foreach(tssAsioEntry IN LISTS tssAsioSdkFiles)
    string(REPLACE "=" ";" tssAsioPair "${tssAsioEntry}")
    list(GET tssAsioPair 0 tssAsioName)
    list(GET tssAsioPair 1 tssAsioExpected)
    set(tssAsioPath "${juce_SOURCE_DIR}/modules/juce_audio_devices/native/asio/${tssAsioName}")
    if(NOT EXISTS "${tssAsioPath}")
        message(FATAL_ERROR "The ASIO SDK file ${tssAsioName} is missing from the fetched JUCE (${tssAsioPath}).")
    endif()
    file(SHA256 "${tssAsioPath}" tssAsioActual)
    if(NOT tssAsioActual STREQUAL tssAsioExpected)
        message(FATAL_ERROR "The ASIO SDK file ${tssAsioName} bundled in JUCE is not the one of ASIO SDK "
                            "${TSS_ASIO_SDK_VERSION} (SHA-256 ${tssAsioActual}). Check its licence and update "
                            "TSS_ASIO_SDK_VERSION, the hashes and the third-party notices together.")
    endif()
endforeach()

# Turns on JUCE's ASIO device type (Windows only; JUCE_ASIO is ignored elsewhere, but it is not even set there). It
# goes on the targets that compile juce_audio_devices for the Standalone app: the plug-in's shared code (src/plugin)
# and the test that checks the device type list (tests/audio). JUCE compiles its modules once into the shared code of
# all plug-in formats, so the VST3 module is built with the same setting; it never creates an AudioDeviceManager, and
# the linker drops the unreferenced ASIO code from it.
function(tss_enable_asio target scope)
    if(WIN32)
        target_compile_definitions(${target} ${scope} JUCE_ASIO=1)
    endif()
endfunction()

# Monocypher (dual-licensed CC0-1.0 / BSD-2-Clause; used under CC0): the Ed25519 signature checks of the license
# tokens. It is a plain C library without a CMake project; src/core/CMakeLists.txt builds the files that are needed.
FetchContent_Declare(
    Monocypher
    # Tag 4.0.3 (pinned like JUCE above).
    URL https://github.com/LoupVaillant/Monocypher/archive/ab2b16dd619ad5f6979a4fbe69cfa324a6fcc35f.tar.gz
    URL_HASH SHA256=60dda1114a817826a0c753275190968e1b4a2d9f7e31e3d6daa09272c4746f5f
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(Monocypher)

# Signalsmith Stretch (MIT) and the Signalsmith Linear library it uses for its FFT (MIT): the time-stretching of the
# Standalone app's audio track (embedded audio, PR 7). Both are header-only. Their own CMake files are not used (they
# would add /bigobj to every target of the directory and link Accelerate on Apple): SOURCE_SUBDIR points at a folder
# without a CMakeLists.txt, so FetchContent only downloads and unpacks them, and src/audio/CMakeLists.txt declares the
# include directories. Linear is the version that Stretch 1.4.0 itself asks for (0.6.4).
FetchContent_Declare(
    SignalsmithStretch
    # Tag 1.4.0 (pinned like JUCE above).
    URL https://github.com/Signalsmith-Audio/signalsmith-stretch/archive/a670068d9aeb64913331d5cc29337b19a457a7df.tar.gz
    URL_HASH SHA256=948b8382bb13f316d13536cdfe06111789a538e8fee7f7a531ee2aec94de1747
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR tss-no-cmake
)
FetchContent_Declare(
    SignalsmithLinear
    # Tag 0.6.4 (pinned like JUCE above).
    URL https://github.com/Signalsmith-Audio/linear/archive/de55e6a50ffcf6f8f43f649692d94691c7025151.tar.gz
    URL_HASH SHA256=cc39693d5c8bc96451b5503819bb82b2d88c1df450183c55595e5d9d4b517012
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR tss-no-cmake
)
FetchContent_MakeAvailable(SignalsmithStretch SignalsmithLinear)

add_subdirectory(src/core)
add_subdirectory(src/license)
add_subdirectory(src/audio)
if(TSS_BUILD_PLUGIN)
    add_subdirectory(resources)
    add_subdirectory(src/plugin)
endif()

if(TSS_BUILD_TESTS)
    FetchContent_Declare(
        Catch2
        # Tag v3.16.1 (pinned like JUCE above).
        URL https://github.com/catchorg/Catch2/archive/08092139210881f01a34e60c5f2fd6afa0ea4024.tar.gz
        URL_HASH SHA256=c66daf9f31712f673ebdffb074c90b5d7e61ea50adc6a1d2db95e798af027940
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(Catch2)
    list(APPEND CMAKE_MODULE_PATH ${catch2_SOURCE_DIR}/extras)

    enable_testing()
    add_subdirectory(tests/unit)
    add_subdirectory(tests/audio)
endif()

# Developer tools. Added after the tests block so that their smoke tests can be registered with
# CTest (enable_testing() has to be in effect first).
if(TSS_BUILD_TOOLS)
    add_subdirectory(tools)
endif()

if(TSS_BUILD_FUZZERS)
    add_subdirectory(tests/fuzz)
endif()
