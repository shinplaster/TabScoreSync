// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/layout/EditorSize.h"
#include "core/layout/LayoutResult.h"
#include "core/score/LoadedScore.h"
#include "core/state/PluginState.h"
#include "core/sync/CursorEstimator.h"
#include "core/sync/SyncMapper.h"
#include "core/sync/SyncSettings.h"
#include "core/sync/TransportState.h"
#include "ui/ControlPanel.h"
#include "ui/InfoPanel.h"
#include "ui/LayoutService.h"
#include "ui/ScoreFonts.h"
#include "ui/ScoreRenderer.h"
#include "ui/ScoreView.h"
#include "ui/StatusBar.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>

namespace tss::plugin
{
class PluginProcessor;
}

namespace tss::ui
{

/**
 * Editor of TabScoreSync: the tab score with a cursor that follows the DAW transport, a compact
 * toolbar above it and a status bar below it. The diagnostics panel is hidden until the Info button
 * is pressed. Message thread only.
 *
 * It is driven by a VBlankAttachment owned by the editor, so nothing runs while the editor is
 * closed. Every frame it reads the transport snapshot, smooths it with CursorEstimator, maps it to a
 * bar and beat with SyncMapper and the bar to a place on the page with the layout; the components
 * are only touched when a value changed.
 *
 * The layout is computed on a background thread (LayoutService) whenever the score or the width of
 * the view changes.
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

    /** Shows `view` in the toolbar and the score view, and works out which track it names in the current score. */
    void applyViewToControls();
    /**
     * A change of the view by the user: shows it, stores it in the processor (which tells the host) and, when it
     * changes the page, asks for a new layout. `debounceLayout` collapses a burst of changes (the mouse wheel).
     */
    void changeView(const core::ViewState& next, bool debounceLayout);
    /** The entries of the track menu for the current score (empty without one). */
    std::vector<TrackChoice> buildTrackChoices() const;
    void chooseTrack(int index);
    void stepZoom(int steps);

    /** Re-reads settings, score and load status from the processor. */
    void refreshFromProcessor();
    /** Starts (or schedules) the layout of the current score for the current width. */
    void requestLayout(bool debounce);
    /** Takes over the result of the layout service. */
    void applyLayout();
    /** A warning about the page on screen (cut off by a size limit, layout failed), or empty. */
    juce::String layoutNotice() const;
    /** The message shown in the score area while there is nothing to draw. */
    void updatePlaceholder();
    /** One display frame. */
    void tick();

    /** The fixed parts of the editor's height, for the minimum size. */
    core::EditorChrome sizeChrome() const;
    /** Height of one system of the layout on screen, or empty. */
    std::optional<double> systemHeight() const;
    /**
     * Sets the resize limits from the toolbar, the status bar, one system of the current layout and (while
     * shown) the info panel, and grows the editor (and with it the host window) when it is below them.
     */
    void updateSizeLimits();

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
    core::ViewState view;
    int resolvedTrack = -1; // the track of `score` that `view` names (-1 without a score)
    std::vector<TrackChoice> trackChoices; // the track menu of `score`, made once when the score changes
    std::shared_ptr<const core::LoadedScore> score;
    // Title and file name of `score`, made safe to show once when the score changes (not every frame).
    juce::String scoreTitleText;
    juce::String scoreFileNameText;
    bool loading = false;
    juce::String loadError;       // the error text of the processor, made safe to show
    juce::String loadErrorSource; // ... and the text it was made from (to rebuild only when it changes)
    // Saved score path on a network location that has not been loaded (needs a click), and the text to show for it
    // (made safe and short once, when the path changes: the status bar uses it at every frame).
    juce::String pendingNetworkPath;
    juce::String pendingNetworkPathText;

    // The layout that is on screen (null while there is nothing to draw) and why.
    std::shared_ptr<const core::LayoutResult> layout;
    std::optional<core::LayoutStatus> layoutStatus;
    bool infoShown = false;
    int appliedMinHeight = 0;
    // Text of the "Host frame" row of the diagnostics panel (rebuilt at most every kPositionTextIntervalNs).
    juce::String hostFrameText;
    std::int64_t lastHostFrameTextNs = 0;

    // Transport follow state.
    core::CursorEstimator estimator;
    core::TransportState transport;
    bool haveTransport = false;
    bool wasPlaying = false;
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

    // Drawing. The renderer refers to the fonts, the view to the renderer: keep this order.
    ScoreFonts fonts;
    ScoreRenderer renderer;
    LayoutService layoutService;
    ScoreView scoreView;
    juce::TooltipWindow tooltipWindow{this, 700};
    ControlPanel controlPanel;
    StatusBar statusBar;
    InfoPanel infoPanel;

    // Last: it must be destroyed first so that no frame runs on half-destroyed members.
    juce::VBlankAttachment vblank;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginEditor)
};

} // namespace tss::ui
