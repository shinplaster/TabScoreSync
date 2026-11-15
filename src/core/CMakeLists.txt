# SPDX-License-Identifier: AGPL-3.0-or-later
# Copyright (C) 2026 Shin-plaster

# ScoreSyncCore: platform-independent logic that depends ONLY on juce_core.
#
# This is deliberately an INTERFACE library. JUCE modules are INTERFACE libraries that add their
# sources to whichever target links them, so a STATIC ScoreSyncCore linking juce_core would compile
# juce_core once inside the static library and a second time inside every binary that also links
# other JUCE modules (the plugin). Making the core an INTERFACE library means each final binary
# (the plugin, the unit tests) compiles the core sources and juce_core exactly once.
#
# Consumers MUST link this target PRIVATE. Because it is an INTERFACE library that carries sources,
# linking it PUBLIC or INTERFACE would propagate those sources to every dependent of the consumer,
# and they would be compiled (and linked) more than once.
#
# The only JUCE module reachable from here is juce_core, so a consumer that links nothing but
# ScoreSyncCore (the test target) gets LINK errors if core code uses symbols from other JUCE
# modules. Including their headers is NOT caught by the build, because JUCE exposes a single
# modules/ include directory and header-only includes still compile. The include boundary is
# enforced by a CI check instead (see the "Check core include boundary" step in ci.yml).

# Generated header that carries the project version; only Version.cpp includes it, so a version
# bump recompiles a single translation unit.
set(tssGeneratedDir ${CMAKE_CURRENT_BINARY_DIR}/generated)
configure_file(BuildInfo.h.in ${tssGeneratedDir}/tss_core/BuildInfo.h @ONLY)

add_library(ScoreSyncCore INTERFACE)
add_library(tss::core ALIAS ScoreSyncCore)

target_sources(ScoreSyncCore INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/Version.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Version.h
    ${CMAKE_CURRENT_SOURCE_DIR}/gpif/GpArchiveReader.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/gpif/GpArchiveReader.h
    ${CMAKE_CURRENT_SOURCE_DIR}/gpif/GpifParser.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/gpif/GpifParser.h
    ${CMAKE_CURRENT_SOURCE_DIR}/gpif/LoadResult.h
    ${CMAKE_CURRENT_SOURCE_DIR}/gpif/ScoreLoader.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/gpif/ScoreLoader.h
    ${CMAKE_CURRENT_SOURCE_DIR}/gpif/ParseDiagnostics.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/gpif/ParseDiagnostics.h
    ${CMAKE_CURRENT_SOURCE_DIR}/gpif/Utf8Text.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/gpif/Utf8Text.h
    ${CMAKE_CURRENT_SOURCE_DIR}/gpif/XmlPrescan.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/gpif/XmlPrescan.h
    ${CMAKE_CURRENT_SOURCE_DIR}/model/Rational.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/model/Rational.h
    ${CMAKE_CURRENT_SOURCE_DIR}/model/ScoreModel.h
)

target_include_directories(ScoreSyncCore INTERFACE
    ${PROJECT_SOURCE_DIR}/src
    ${tssGeneratedDir}
)

# These definitions change how juce_core is compiled, so every binary must see the same values.
target_compile_definitions(ScoreSyncCore INTERFACE
    JUCE_USE_CURL=0
    JUCE_STRICT_REFCOUNTEDPOINTER=1
)

target_link_libraries(ScoreSyncCore INTERFACE juce::juce_core)
