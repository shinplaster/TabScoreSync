# SPDX-License-Identifier: AGPL-3.0-or-later
# Copyright (C) 2026 Shin-plaster

# scorerender: draws the tab page of a .gp file into a PNG with the plugin's renderer. Console
# program. It compiles the core and the renderer sources itself (ScoreSyncCore is an INTERFACE
# library and must be linked PRIVATE, see src/core/CMakeLists.txt).
add_executable(scorerender
    main.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/AboutOverlay.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/InfoPanel.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/ControlPanel.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/CountInOverlay.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/PracticePanel.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/ScoreCanvas.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/ScoreFonts.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/ScoreRenderer.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/StatusBar.cpp
)

target_include_directories(scorerender PRIVATE ${PROJECT_SOURCE_DIR}/src)

tss_link_core(scorerender)
target_link_libraries(scorerender
    PRIVATE
        TabScoreSyncFonts
        TabScoreSyncImages
        juce::juce_gui_basics
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
)
