// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/score/LoadedScore.h"
#include "core/sync/CursorEstimator.h"
#include "core/sync/SyncMapper.h"
#include "core/sync/SyncSettings.h"
#include "core/sync/TransportState.h"
#include "ui/ControlPanel.h"
#include "ui/InfoPanel.h"
#include "ui/PositionDisplay.h"

#include <cstdint>
#include <memory>
#include <optional>

#include <juce_audio_processors/juce_audio_processors.h>

namespace tss::plugin
{
class PluginProcessor;
}

namespace tss::ui
{

/**
 * Editor of TabScoreSync: shows where the DAW transport is in the score and lets the user open a
 * score and choose the sync anchor. Message thread only.
 *
 * It is driven by a VBlankAttachment owned by the editor, so nothing runs while the editor is
 * closed. Every frame it reads the transport snapshot, smooths it with CursorEstimator and maps it
 * to a bar and beat with SyncMapper; the components are only touched when a value changed.
 *
 * Keyboard focus: the editor and all components refuse it, except the bar number field while it is
 * being edited. A click anywhere else in the editor releases that focus, so the host keeps its
 * shortcuts (NFR-8).
 */
class PluginEditor final : public juce::AudioProcessorEditor,
                           public juce::FileDragAndDropTarget,
                           private juce::ChangeListener
{
public:
    explicit PluginEditor(plugin::PluginProcessor& owner);
    ~PluginEditor() override;

    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& event) override;

    // juce::FileDragAndDropTarget
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;
    void fileDragEnter(const juce::StringArray& files, int x, int y) override;
    void fileDragExit(const juce::StringArray& files) override;

private:
    void changeListenerCallback(juce::ChangeBroadcaster* source) override;

    /** Re-reads settings, score and load status from the processor. */
    void refreshFromProcessor();
    /** One display frame. */
    void tick();

    PositionModel buildPositionModel(const std::optional<core::ScorePosition>& position) const;
    InfoModel buildInfoModel(const std::optional<core::ScorePosition>& position, std::int64_t nowNs);

    void chooseFile();
    void setCurrentBarAsOne();
    void applyDawBarNumber(int barNumber);
    void setAnchor(double anchorDawPpq);
    void updateSettings(const core::SyncSettings& next);
    void updateBarNumberField();
    /** Time signature used to convert between DAW bars and PPQ: the DAW's, else the score's. */
    void timeSignatureForBars(int& numerator, int& denominator) const;

    plugin::PluginProcessor& processor;

    juce::String hostDescription;
    juce::String pluginDescription;
    const bool isStandalone;

    // Message-thread copies of what the processor owns.
    core::SyncSettings settings;
    std::shared_ptr<const core::LoadedScore> score;
    bool loading = false;
    juce::String loadError;
    // Saved score path on a network location that has not been loaded (needs a click).
    juce::String pendingNetworkPath;

    // Transport follow state.
    core::CursorEstimator estimator;
    core::TransportState transport;
    bool haveTransport = false;
    std::int64_t lastBlockChangeNs = 0;
    double staleSeconds = 0.0;
    double liveDawPpq = 0.0; // smoothed position of the host transport
    bool haveLivePpq = false;
    double displayPpq = 0.0; // position the readout shows; frozen while Follow is off
    bool haveDisplayPpq = false;

    // Throttled text of the fast-changing info rows (see buildInfoModel).
    juce::String dawPositionText;
    juce::String scorePositionText;
    std::int64_t lastPositionTextNs = 0;

    std::unique_ptr<juce::FileChooser> fileChooser;
    bool fileChooserOpen = false;
    bool dragHighlight = false;

    PositionDisplay positionDisplay;
    ControlPanel controlPanel;
    InfoPanel infoPanel;

    // Last: it must be destroyed first so that no frame runs on half-destroyed members.
    juce::VBlankAttachment vblank;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginEditor)
};

} // namespace tss::ui
