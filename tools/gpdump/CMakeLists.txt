# SPDX-License-Identifier: AGPL-3.0-or-later
# Copyright (C) 2026 Shin-plaster

# gpdump: prints the ScoreModel of a .gp file as text. Console program, linked like the unit tests
# (ScoreSyncCore PRIVATE, see src/core/CMakeLists.txt).
add_executable(gpdump main.cpp)

target_link_libraries(gpdump
    PRIVATE
        ScoreSyncCore
        juce::juce_core
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
)

# Smoke test: every fixture must load and dump with exit code 0.
if(TSS_BUILD_TESTS)
    file(GLOB tssFixtureFiles CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/tests/fixtures/*.gp)
    foreach(tssFixture IN LISTS tssFixtureFiles)
        get_filename_component(tssFixtureName ${tssFixture} NAME_WE)
        add_test(NAME gpdump.${tssFixtureName} COMMAND gpdump ${tssFixture})
    endforeach()
endif()
