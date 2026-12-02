# SPDX-License-Identifier: AGPL-3.0-or-later
# Copyright (C) 2026 Shin-plaster

include(Catch)

# Linking only ScoreSyncCore (which exposes juce_core and nothing else) means that core code using
# symbols from other JUCE modules fails to LINK here. It does not stop core from merely including
# other JUCE headers (JUCE exposes one modules/ include directory); that include boundary is
# enforced by a CI check. Core and juce_core are compiled once into this binary, which is why
# ScoreSyncCore must be linked PRIVATE (see src/core/CMakeLists.txt).
add_executable(ScoreSyncTests
    AccidentalTests.cpp
    AnacrusisTests.cpp
    ArchiveEntryTests.cpp
    AudioFixtureTests.cpp
    AudioSyncMapTests.cpp
    BandAllocationTests.cpp
    CircleGroupsTests.cpp
    BarHitTestTests.cpp
    BarSeekTests.cpp
    BarTableTests.cpp
    BarNavigationTests.cpp
    BothLayoutTests.cpp
    PinnedHeaderTests.cpp
    BeamGroupingTests.cpp
    CancellationTests.cpp
    ClickScheduleTests.cpp
    ChordLayoutTests.cpp
    CountInTests.cpp
    CursorEstimatorTests.cpp
    DiagLogFormatTests.cpp
    DiagLogPathsTests.cpp
    DiagLogWriterTests.cpp
    DisplayTextTests.cpp
    EditorSizeTests.cpp
    EmbedPolicyTests.cpp
    EmbedStateTests.cpp
    DrumLayoutTests.cpp
    DrumParseTests.cpp
    PercussionStaffTests.cpp
    EffectsLayoutTests.cpp
    StdTechniquesTests.cpp
    RunMarksTests.cpp
    SignpostLayoutTests.cpp
    SimileOttavaTests.cpp
    StdVoicesSpansTests.cpp
    EffectsParseTests.cpp
    ExternalTextTests.cpp
    FuzzRegressionTests.cpp
    # The code path of the fuzz targets (tests/fuzz); the regression test replays committed findings through it.
    ../fuzz/FuzzPipeline.cpp
    GpifAudioTrackTests.cpp
    GpifFixtureTests.cpp
    GpifRobustnessTests.cpp
    GpifSyntheticTests.cpp
    GpifVariantTests.cpp
    HorizontalLayoutTests.cpp
    KeySignatureTests.cpp
    LabelCharsetTests.cpp
    LayoutTests.cpp
    NotationParseTests.cpp
    NotationRenderTests.cpp
    NotationTextTests.cpp
    OutputLatencyTests.cpp
    PaintBudgetTests.cpp
    CreditsTests.cpp
    HostIdentityTests.cpp
    LoadedScoreTests.cpp
    PlaybackTimelineTests.cpp
    PluginStateTests.cpp
    PracticeRangeTests.cpp
    PortablePathTests.cpp
    ParseIntegerTests.cpp
    RationalTests.cpp
    RestoreDecisionTests.cpp
    RestorePathPolicyTests.cpp
    ScoreFileLoaderTests.cpp
    Sha256Tests.cpp
    RepeatExpanderTests.cpp
    SpeedTrainerTests.cpp
    StandaloneDeviceSetupTests.cpp
    StandaloneWindowStateTests.cpp
    RecentLayoutsTests.cpp
    StandaloneAudioTrackTests.cpp
    StandaloneMetronomeTests.cpp
    StandaloneRepeatTests.cpp
    StandalonePositionTests.cpp
    StandaloneSettingsTests.cpp
    StaffBarAnalysisTests.cpp
    StandardLayoutTests.cpp
    StaffPositionTests.cpp
    StandaloneTransportTests.cpp
    SyncAnchorTests.cpp
    StateHandoffTests.cpp
    SyncMapperTests.cpp
    TechniqueSpansTests.cpp
    TempoMapTests.cpp
    HostSilenceHintTests.cpp
    TimeSigMismatchTests.cpp
    PartConfigurationTests.cpp
    GrandStaffLayoutTests.cpp
    MultiTrackLayoutTests.cpp
    SharedColumnsTests.cpp
    StaffSlotsTests.cpp
    TrackEngineTests.cpp
    TrackSelectionTests.cpp
    TransportSnapshotTests.cpp
    TupletGroupingTests.cpp
    XmlPrescanTests.cpp
    VersionTests.cpp
    ViewZoomTests.cpp
    license/LicenseInputTests.cpp
    license/LicenseStatusTests.cpp
    license/LicenseStorageTests.cpp
    license/LicenseSyncTests.cpp
    license/LicenseTokenTests.cpp
    license/PracticeLockTests.cpp
    license/RefreshPolicyTests.cpp
    license/SessionPolicyTests.cpp
    license/TrialEvaluatorTests.cpp
    license/TrialLimitTests.cpp
    ${PROJECT_SOURCE_DIR}/tests/common/NoCrtDialogs.cpp
)

target_include_directories(ScoreSyncTests PRIVATE ${PROJECT_SOURCE_DIR}/tests)

target_compile_definitions(ScoreSyncTests PRIVATE
    TSS_FIXTURES_DIR="${PROJECT_SOURCE_DIR}/tests/fixtures"
    TSS_FONTS_DIR="${PROJECT_SOURCE_DIR}/resources/fonts"
    TSS_TEST_EXPECTED_VERSION="${PROJECT_VERSION}"
    TSS_NOTICES_FILE="${PROJECT_SOURCE_DIR}/packaging/THIRD_PARTY_NOTICES.txt"
    TSS_LICENSE_VECTORS_FILE="${PROJECT_SOURCE_DIR}/tests/unit/license/token-vectors.json"
)

tss_link_core(ScoreSyncTests)
# The platform side of the license (DPAPI, storage). The tests use a scratch folder and registry key only.
tss_link_license(ScoreSyncTests)
target_link_libraries(ScoreSyncTests
    PRIVATE
        juce::juce_core
        Catch2::Catch2WithMain
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
)

# Console binary: no window, no audio device, so it runs headless on CI.
catch_discover_tests(ScoreSyncTests)
