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

project(TabScoreSync VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

option(TSS_BUILD_TESTS "Build the unit tests (fetches Catch2)" ON)
option(TSS_BUILD_TOOLS "Build developer tools such as gpdump" ON)
set(TSS_VST3_COPY_DIR "" CACHE STRING
    "If non-empty, copy the built VST3 bundle into this directory after every build")

# Treat all sources as UTF-8 regardless of the system code page (avoids C4819 noise from JUCE on
# East Asian Windows locales).
if(MSVC)
    add_compile_options(/utf-8)
endif()

include(FetchContent)
set(FETCHCONTENT_QUIET OFF)

# JUCE: only the library targets are needed (no Projucer, no examples).
set(JUCE_BUILD_EXTRAS OFF CACHE BOOL "" FORCE)
set(JUCE_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 9.0.5
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(JUCE)

add_subdirectory(src/core)
add_subdirectory(resources)
add_subdirectory(src/plugin)

if(TSS_BUILD_TESTS)
    FetchContent_Declare(
        Catch2
        GIT_REPOSITORY https://github.com/catchorg/Catch2.git
        GIT_TAG v3.16.1
        GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(Catch2)
    list(APPEND CMAKE_MODULE_PATH ${catch2_SOURCE_DIR}/extras)

    enable_testing()
    add_subdirectory(tests/unit)
endif()

# Developer tools. Added after the tests block so that their smoke tests can be registered with
# CTest (enable_testing() has to be in effect first).
if(TSS_BUILD_TOOLS)
    add_subdirectory(tools)
endif()
