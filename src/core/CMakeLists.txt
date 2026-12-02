# SPDX-License-Identifier: AGPL-3.0-or-later
# Copyright (C) 2026 Shin-plaster

# ScoreSyncCore: platform-independent logic that depends ONLY on juce_core and juce_cryptography (SHA-256, Phase 3e).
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
# The only JUCE modules reachable from here are juce_core and juce_cryptography (no GUI, audio or event modules),
# so a consumer that links nothing but ScoreSyncCore (the test target) gets LINK errors if core code uses symbols
# from other JUCE modules. Including their headers is NOT caught by the build, because JUCE exposes a single
# modules/ include directory and header-only includes still compile. The include boundary is
# enforced by a CI check instead (see the "Check core include boundary" step in ci.yml).

# Generated header that carries the project version; only Version.cpp includes it, so a version
# bump recompiles a single translation unit.
set(tssGeneratedDir ${CMAKE_CURRENT_BINARY_DIR}/generated)
configure_file(BuildInfo.h.in ${tssGeneratedDir}/tss_core/BuildInfo.h @ONLY)

add_library(ScoreSyncCore INTERFACE)
add_library(tss::core ALIAS ScoreSyncCore)

target_sources(ScoreSyncCore INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/CancellationToken.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Credits.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Credits.h
    ${CMAKE_CURRENT_SOURCE_DIR}/HostIdentity.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/HostIdentity.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Version.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Version.h
    ${CMAKE_CURRENT_SOURCE_DIR}/diag/DiagBlockRecord.h
    ${CMAKE_CURRENT_SOURCE_DIR}/diag/DiagLogFormat.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/diag/DiagLogFormat.h
    ${CMAKE_CURRENT_SOURCE_DIR}/diag/DiagLogPaths.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/diag/DiagLogPaths.h
    ${CMAKE_CURRENT_SOURCE_DIR}/diag/DiagLogWriter.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/diag/DiagLogWriter.h
    ${CMAKE_CURRENT_SOURCE_DIR}/gpif/GpArchiveReader.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/gpif/GpArchiveReader.h
    ${CMAKE_CURRENT_SOURCE_DIR}/gpif/GpifParser.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/gpif/GpifParser.h
    ${CMAKE_CURRENT_SOURCE_DIR}/gpif/LoadResult.h
    ${CMAKE_CURRENT_SOURCE_DIR}/gpif/PartConfiguration.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/gpif/PartConfiguration.h
    ${CMAKE_CURRENT_SOURCE_DIR}/gpif/ScoreFileLoader.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/gpif/ScoreFileLoader.h
    ${CMAKE_CURRENT_SOURCE_DIR}/gpif/ScoreLoader.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/gpif/ScoreLoader.h
    ${CMAKE_CURRENT_SOURCE_DIR}/gpif/ParseDiagnostics.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/gpif/ParseDiagnostics.h
    ${CMAKE_CURRENT_SOURCE_DIR}/gpif/Utf8Text.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/gpif/Utf8Text.h
    ${CMAKE_CURRENT_SOURCE_DIR}/gpif/XmlPrescan.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/gpif/XmlPrescan.h
    ${CMAKE_CURRENT_SOURCE_DIR}/hash/Sha256.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/hash/Sha256.h
    ${CMAKE_CURRENT_SOURCE_DIR}/license/ByteCodec.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/license/ByteCodec.h
    ${CMAKE_CURRENT_SOURCE_DIR}/license/Ed25519.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/license/Ed25519.h
    ${CMAKE_CURRENT_SOURCE_DIR}/license/LicenseInput.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/license/LicenseInput.h
    ${CMAKE_CURRENT_SOURCE_DIR}/license/LicenseStatus.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/license/LicenseStatus.h
    ${CMAKE_CURRENT_SOURCE_DIR}/license/LicenseToken.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/license/LicenseToken.h
    ${CMAKE_CURRENT_SOURCE_DIR}/license/MachineHash.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/license/MachineHash.h
    ${CMAKE_CURRENT_SOURCE_DIR}/license/PracticeLock.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/license/PracticeLock.h
    ${CMAKE_CURRENT_SOURCE_DIR}/license/RefreshPolicy.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/license/RefreshPolicy.h
    ${CMAKE_CURRENT_SOURCE_DIR}/license/SessionPolicy.h
    ${CMAKE_CURRENT_SOURCE_DIR}/license/StoredRecords.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/license/StoredRecords.h
    ${CMAKE_CURRENT_SOURCE_DIR}/license/TrialEvaluator.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/license/TrialEvaluator.h
    ${CMAKE_CURRENT_SOURCE_DIR}/license/TrialLimit.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/license/TrialLimit.h
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/BarHitTest.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/BarHitTest.h
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/BandAllocation.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/BandAllocation.h
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/CircleGroups.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/CircleGroups.h
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/BeamGrouping.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/BeamGrouping.h
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/CursorMapping.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/CursorMapping.h
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/DynamicMarks.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/DynamicMarks.h
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/EffectMarks.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/EffectMarks.h
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/EditorSize.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/EditorSize.h
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/FontMetrics.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/FontMetrics.h
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/LayoutDump.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/LayoutDump.h
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/LayoutEngine.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/LayoutEngine.h
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/LayoutResult.h
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/LabelAdvanceTable.inc
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/LabelCharset.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/LabelCharset.h
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/LabelCharsetTable.inc
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/LabelCombiningTable.inc
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/LayoutSettings.h
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/MarkShapes.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/MarkShapes.h
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/NotationDefaults.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/NotationDefaults.h
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/NotationText.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/NotationText.h
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/PaintBudget.h
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/PrimitiveBounds.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/PrimitiveBounds.h
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/RecentLayouts.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/RecentLayouts.h
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/RowScrollAnchor.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/RowScrollAnchor.h
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/ScrollPolicy.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/ScrollPolicy.h
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/SmuflMetrics.h
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/SharedColumns.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/SharedColumns.h
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/StaffSlots.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/StaffSlots.h
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/StandardEmit.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/StandardMeasure.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/StandardStaff.h
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/StandardStaffInternal.h
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/TechniqueSpans.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/TechniqueSpans.h
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/TrackBudget.h
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/TrackSelection.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/TrackSelection.h
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/TripletFeelMark.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/TripletFeelMark.h
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/TupletGrouping.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/TupletGrouping.h
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/ViewZoom.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/layout/ViewZoom.h
    ${CMAKE_CURRENT_SOURCE_DIR}/model/Rational.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/model/Rational.h
    ${CMAKE_CURRENT_SOURCE_DIR}/model/ScoreModel.h
    ${CMAKE_CURRENT_SOURCE_DIR}/notation/Accidentals.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/notation/Accidentals.h
    ${CMAKE_CURRENT_SOURCE_DIR}/notation/ChordLayout.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/notation/ChordLayout.h
    ${CMAKE_CURRENT_SOURCE_DIR}/notation/KeySignatures.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/notation/KeySignatures.h
    ${CMAKE_CURRENT_SOURCE_DIR}/notation/PercussionStaff.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/notation/PercussionStaff.h
    ${CMAKE_CURRENT_SOURCE_DIR}/notation/PitchCurves.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/notation/PitchCurves.h
    ${CMAKE_CURRENT_SOURCE_DIR}/notation/StaffBarAnalysis.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/notation/StaffBarAnalysis.h
    ${CMAKE_CURRENT_SOURCE_DIR}/notation/StaffPosition.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/notation/StaffPosition.h
    ${CMAKE_CURRENT_SOURCE_DIR}/score/LoadedScore.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/score/LoadedScore.h
    ${CMAKE_CURRENT_SOURCE_DIR}/state/EmbedPolicy.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/state/EmbedPolicy.h
    ${CMAKE_CURRENT_SOURCE_DIR}/state/EmbedLimits.h
    ${CMAKE_CURRENT_SOURCE_DIR}/state/StateLimits.h
    ${CMAKE_CURRENT_SOURCE_DIR}/state/NotationOverrides.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/state/NotationOverrides.h
    ${CMAKE_CURRENT_SOURCE_DIR}/state/PluginState.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/state/PluginState.h
    ${CMAKE_CURRENT_SOURCE_DIR}/state/PluginStateBytes.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/state/PluginStateBytes.h
    ${CMAKE_CURRENT_SOURCE_DIR}/state/PortablePath.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/state/PortablePath.h
    ${CMAKE_CURRENT_SOURCE_DIR}/state/RestoreDecision.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/state/RestoreDecision.h
    ${CMAKE_CURRENT_SOURCE_DIR}/state/RestorePathPolicy.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/state/RestorePathPolicy.h
    ${CMAKE_CURRENT_SOURCE_DIR}/state/StandaloneDeviceSetup.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/state/StandaloneDeviceSetup.h
    ${CMAKE_CURRENT_SOURCE_DIR}/state/StandaloneWindowState.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/state/StandaloneWindowState.h
    ${CMAKE_CURRENT_SOURCE_DIR}/state/StateHandoff.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/state/StateHandoff.h
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/AudioTrackSettings.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/AudioTrackSettings.h
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/AudioTrackStatus.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/AudioTrackStatus.h
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/ClickSchedule.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/ClickSchedule.h
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/CursorEstimator.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/CursorEstimator.h
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/SyncAnchor.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/SyncAnchor.h
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/SyncMapper.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/SyncMapper.h
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/HostSilenceHint.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/HostSilenceHint.h
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/MetronomeSettings.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/MetronomeSettings.h
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/OutputLatency.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/OutputLatency.h
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/BarRange.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/BarRange.h
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/CountInPlan.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/CountInPlan.h
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/PracticeSettings.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/PracticeSettings.h
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/RepeatRange.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/RepeatRange.h
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/StandaloneAudioTrack.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/StandaloneAudioTrack.h
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/SpeedTrainer.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/SpeedTrainer.h
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/StandaloneMetronome.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/StandaloneLoop.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/StandaloneLoop.h
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/StandaloneMetronome.h
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/StandalonePosition.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/StandalonePosition.h
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/StandaloneSettings.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/StandaloneSettings.h
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/StandaloneTransport.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/StandaloneTransport.h
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/SyncSettings.h
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/TimeSigMismatch.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/TimeSigMismatch.h
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/TransportSnapshot.h
    ${CMAKE_CURRENT_SOURCE_DIR}/sync/TransportState.h
    ${CMAKE_CURRENT_SOURCE_DIR}/text/DisplayText.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/text/DisplayText.h
    ${CMAKE_CURRENT_SOURCE_DIR}/text/ExternalText.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/text/ExternalText.h
    ${CMAKE_CURRENT_SOURCE_DIR}/text/ParseInteger.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/text/ParseInteger.h
    ${CMAKE_CURRENT_SOURCE_DIR}/timeline/AudioSyncMap.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/timeline/AudioSyncMap.h
    ${CMAKE_CURRENT_SOURCE_DIR}/timeline/BarNavigation.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/timeline/BarNavigation.h
    ${CMAKE_CURRENT_SOURCE_DIR}/timeline/BarSeek.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/timeline/BarSeek.h
    ${CMAKE_CURRENT_SOURCE_DIR}/timeline/PlaybackTimeline.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/timeline/PlaybackTimeline.h
    ${CMAKE_CURRENT_SOURCE_DIR}/timeline/RepeatExpander.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/timeline/RepeatExpander.h
    ${CMAKE_CURRENT_SOURCE_DIR}/timeline/TempoMap.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/timeline/TempoMap.h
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

# The layout must give the same numbers on every platform (its snapshot test compares text). Clang and GCC
# may fuse a multiplication and an addition into one fused multiply-add on some CPUs (Apple Silicon), which
# rounds differently; MSVC does not do it by default. Forbid it for everything that compiles the core.
target_compile_options(ScoreSyncCore INTERFACE
    $<$<COMPILE_LANG_AND_ID:CXX,Clang,AppleClang,GNU>:-ffp-contract=off>
)

# Monocypher (fetched in the top-level CMakeLists.txt): the core of the library and its optional Ed25519 (SHA-512)
# variant, as a small static library. It is plain C and depends on nothing.
add_library(tss_monocypher STATIC
    ${monocypher_SOURCE_DIR}/src/monocypher.c
    ${monocypher_SOURCE_DIR}/src/optional/monocypher-ed25519.c
)
target_include_directories(tss_monocypher SYSTEM PUBLIC
    ${monocypher_SOURCE_DIR}/src
    ${monocypher_SOURCE_DIR}/src/optional
)
set_target_properties(tss_monocypher PROPERTIES FOLDER "third_party" POSITION_INDEPENDENT_CODE ON)

target_link_libraries(ScoreSyncCore INTERFACE juce::juce_core juce::juce_cryptography tss_monocypher)

# Build stamp (commit, uncommitted changes, date, CI or local). A custom target runs BuildStamp.cmake on EVERY build;
# the script rewrites the generated source only when its content changes, so nothing recompiles otherwise. The
# generated file lives in the build directory. Consumers link the core through tss_link_core() below (the
# BYPRODUCTS tell Ninja which command produces the file).
set(tssBuildStampSource ${tssGeneratedDir}/tss_core/BuildStamp.cpp)
add_custom_target(tss_build_stamp
    COMMAND ${CMAKE_COMMAND}
        -DTSS_SOURCE_DIR=${PROJECT_SOURCE_DIR}
        -DTSS_OUT=${tssBuildStampSource}
        -P ${CMAKE_CURRENT_SOURCE_DIR}/BuildStamp.cmake
    BYPRODUCTS ${tssBuildStampSource}
    COMMENT "Generating the build stamp"
    VERBATIM)
set_source_files_properties(${tssBuildStampSource} PROPERTIES GENERATED TRUE)
target_sources(ScoreSyncCore INTERFACE ${tssBuildStampSource})

# Every target that uses the core calls this instead of linking ScoreSyncCore itself: a utility target cannot be
# linked, so the dependency on tss_build_stamp has to be added next to the (PRIVATE) link, and a target that forgot it
# would fail to link BuildStamp.cpp.
function(tss_link_core target)
    target_link_libraries(${target} PRIVATE ScoreSyncCore)
    add_dependencies(${target} tss_build_stamp)
endfunction()
