// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/diag/DiagLogFormat.h"
#include "core/layout/EditorSize.h"
#include "core/layout/LayoutResult.h"
#include "core/license/PracticeLock.h"
#include "core/score/LoadedScore.h"
#include "core/state/PluginState.h"
#include "core/sync/AudioTrackSettings.h"
#include "core/sync/AudioTrackStatus.h"
#include "core/sync/CursorEstimator.h"
#include "core/sync/BarRange.h"
#include "core/sync/HostSilenceHint.h"
#include "core/sync/PracticeSettings.h"
#include "core/sync/StandaloneLoop.h"
#include "core/sync/StandalonePosition.h"
#include "core/sync/StandaloneSettings.h"
#include "core/sync/SyncMapper.h"
#include "core/sync/SyncSettings.h"
#include "core/sync/TimeSigMismatch.h"
#include "core/sync/TransportState.h"
#include "core/timeline/TempoMap.h"
#include "ui/ControlPanel.h"
#include "ui/CountInOverlay.h"
#include "ui/AboutOverlay.h"
#include "ui/InfoPanel.h"
#include "ui/LayoutService.h"
#include "ui/LicensePanel.h"
#include "ui/PracticeLockedCard.h"
#include "ui/PracticePanel.h"
#include "plugin/LicenseService.h"
#include "ui/ScoreFonts.h"
#include "ui/ScoreRenderer.h"
#include "ui/ScoreView.h"
#include "ui/StatusBar.h"
#include "ui/TrialNotice.h"

#include <cstdint>
#include <functional>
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
 * The soft shadow along the top edge of the Info drawer where it lies under the practice panel (owner's decision N1).
 * A child of its own, above the panels and below the overlays (the count-in, the practice card, About, the license
 * panel), so that those cover it; drawn in the editor's paintOverChildren it was drawn over the About box. It only
 * draws: no mouse clicks, no keyboard focus.
 */
class DrawerShadow final : public juce::Component
{
public:
    static constexpr int kHeight = 8;

    DrawerShadow()
    {
        setInterceptsMouseClicks(false, false);
        makeNonFocusable(*this);
    }

    void paint(juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat();
        g.setGradientFill(juce::ColourGradient(juce::Colour(0x00000000), 0.0f, area.getY(), juce::Colour(0x66000000),
                                               0.0f, area.getBottom(), false));
        g.fillRect(area);
    }
};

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
 *
 * Standalone app (Phase 3d). There is no host: the processor moves an internal transport along score seconds
 * (core::StandaloneTransport) and the editor drives it (play/pause, seek, rate) and shows it. Every frame the
 * seconds of the snapshot are smoothed with CursorEstimator (see core::secondsEstimatorInput) and turned into
 * PPQ with the TempoMap of the score (tempo mode Score) or a constant one (Manual); the position in the score is
 * that PPQ with anchor 0 (the DAW anchor does not apply). Changing the tempo mode, the manual tempo or
 * "Expand repeats" re-bases the position: it is kept (for "Expand repeats": the start of the current master
 * bar's first pass in the new order) by computing its seconds in the new time base and seeking there. A seek
 * stays "pending" (the position shown is the target) until the audio thread reports that it applied it, so a
 * click on a bar answers at once even while the audio device is not running. The editor takes the keyboard
 * focus in this mode only (Space plays and pauses, Home returns to the start, L switches repeat, P shows the practice
 * panel, [ and ] put the cursor bar at the start or the end of the repeat range); a plugin editor never does.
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
    /** Standalone app only: Space, Home, L, P, [ and ] (see the class comment). */
    bool keyPressed(const juce::KeyPress& key) override;
    bool keyStateChanged(bool isKeyDown) override;
    void focusLost(FocusChangeType cause) override;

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
    /** The user clicked the name of a track: show that track only (a view of one track). */
    void chooseTrack(int index);
    /**
     * The user ticked or unticked a track: the shown tracks (in the order of the score, at least
     * one, at most core::kMaxShownTracks).
     */
    void toggleTrack(int index, bool on);
    /** Draws the score on dark (true) or light paper, through the view (both builds; the key D in the app). */
    void setDarkScore(bool dark);
    /**
     * The user turned the notation toggles of the toolbar: stores the choice for every
     * shown track that can show tablature.
     */
    void chooseNotation(core::NotationMode mode);
    /** The user chose a notation for one track in the track list. */
    void chooseNotationFor(int index, core::NotationMode mode);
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
    /**
     * Marks a resize that the editor does itself (setSize, setResizeLimits, a direct resized() call). While one is in
     * progress resized() does not save the size. With `trackForcedHeight` (every use but the constructor's) a height that
     * the outermost one changed is added to the forced heights (see core::decideEditorSizeSave); the constructor works
     * out its forced height itself. Only resizes from outside the editor (the user, the host) are ever saved.
     */
    class InternalResize;
    /** Saves the size after a resize from outside, by core::decideEditorSizeSave (rule A). */
    void saveEditorSize();
    void rememberForcedHeight(int height); // adds it to the forced heights, here and in the processor
    int internalResizeDepth = 0;
    core::ForcedHeights forcedHeights; // every height given to the editor other than by the user since it last saved one
    int previousWidth = 0;              // the width at the end of the last resized(), to write the width only when it changes
    /**
     * Standalone: true while the window that holds the editor is maximised (juce::ResizableWindow::isFullScreen()).
     * Always false in a plugin: its window belongs to the host.
     */
    bool isWindowMaximised() const;
    bool windowMaximised = false; // what isWindowMaximised() said at the last resized()

    /**
     * Feeds the time signature mismatch detector (FR-SYNC-7) with what this frame shows: only while a score is
     * followed from a live, fresh host transport with a valid time signature, and the position is inside the score.
     */
    void updateTimeSigMismatch(bool hasHostPosition, const std::optional<core::ScorePosition>& position,
                               std::int64_t nowNs);

    PositionModel buildPositionModel(const std::optional<core::ScorePosition>& position) const;
    /**
     * Diagnostic log (plugin build; does nothing when the log is off): posts a D row when what the editor shows changed or
     * 100 ms have passed since the last one. `model` is what the status bar gets this frame. Message thread; the editor
     * is the only caller, so nothing is posted while it is closed.
     */
    void logDisplay(const PositionModel& model, const std::optional<core::ScorePosition>& position, std::int64_t nowNs);
    /** Diagnostic log: posts an E license row when the license mode (or the days of a trial left) changed. */
    void logLicense(const core::license::LicenseStatus& status);
    InfoModel buildInfoModel(const std::optional<core::ScorePosition>& position, std::int64_t nowNs);
    /** The plain-text block that "Copy diagnostics" puts on the clipboard (English, no file paths). */
    juce::String diagnosticsText() const;

    // ---- Standalone transport (see the class comment) ----

    /** The tempo map that converts between seconds and PPQ now: Manual, or the score's for the current order. */
    const core::TempoMap& activeTempoMap() const;
    /** Position in the score (timeline PPQ) now: the target of a pending seek, else the smoothed live position. */
    double currentScorePpq() const;
    /** The position at `scorePpq` in the current timeline (anchor 0), or empty without a score. */
    std::optional<core::ScorePosition> mapStandalonePpq(double scorePpq) const;
    /** Moves the transport to a position in the current timeline; `play` empty keeps the play state. */
    void seekToPpq(double scorePpq, std::optional<bool> play = std::nullopt);
    /**
     * Runs `change` (which changes the tempo map or the playback order) and keeps the position: the same PPQ for
     * a new tempo (the seconds are computed again), or, with `timelineChanges`, the end of the new order when the
     * position was at the end, else the start of the first pass of the master bar that was current (the rule is
     * core::rebaseTargetPpq). Without a position yet it only runs `change`.
     */
    void rebaseStandalone(const std::function<void()>& change, bool timelineChanges);
    /** Takes over new standalone settings (from the user or a restored state); `store` also saves them. */
    void applyStandaloneSettings(const core::StandaloneSettings& next, bool store);
    /**
     * Standalone: sends the click schedule of the current score, playback order and tempo base to the metronome.
     * `seekFollows`: the caller issues a seek right after this call (the schedule then waits for that seek, see
     * core::StandaloneMetronome); false: no seek follows, the schedule is valid as soon as the seeks issued so far
     * have been applied. Call it AFTER the new state is in place and BEFORE the seek.
     */
    void publishMetronome(bool seekFollows);
    /**
     * Standalone: sends the repeat range of the current score, playback order, tempo base and license mode to the
     * transport (or switches it off). `seekFollows` as for publishMetronome, and the same place to call it from.
     */
    void publishLoop(bool seekFollows);
    /**
     * Standalone: sends how the current score maps to its audio track (the offset of the sync points, whether it may
     * play, the volume) to the audio track. `seekFollows` as for publishMetronome.
     */
    void publishAudio(bool seekFollows);
    /** What decides whether the audio track may play, from the current settings. */
    core::AudioConditions audioConditions() const;
    /** The speed to show as "time-stretched": the playback rate when the audio track's buffer has its stretchers, 1
        otherwise (out of memory leaves it at 100 % only). */
    double audioRateShown() const;
    /** publishMetronome, publishLoop and publishAudio together: everything the audio thread needs after a change of the
        time base. */
    void publishSchedule(bool seekFollows);
    // ---- Practice (standalone app; design docs/design/standalone-practice.md, sections 3.1, 3.2 and 6) ----
    /** Switches repeat playback (the toolbar toggle, the panel, the L key) and saves it. */
    void setRepeatEnabled(bool enabled);
    /**
     * Takes over practice settings changed by the user: sanitizes them, sends the repeat range, updates the toolbar, the
     * panel and the band on the score, and saves them. A new range or repeat switch starts the pass count again.
     */
    void applyPractice(const core::PracticeSettings& next);
    /**
     * Shows or hides the practice panel (the Practice toggle, P); `store` saves it (false: a restored state). While the
     * practice lock holds the panel stays hidden: a request from the user (`store`) opens or closes the card instead.
     */
    void setPracticePanelShown(bool shown, bool store);
    /**
     * Standalone after the trial (core::license::practiceLocked): repeat, bar ranges, the count-in, the speed trainer,
     * the audio track and the practice panel do not work (standalone polish 2.8). The saved `practice` and audio
     * settings are kept as they are.
     */
    bool practiceLocked() const noexcept
    {
        return core::license::practiceLocked(isStandalone, limitsApply());
    }
    /**
     * The limits (the free bars, the practice lock) apply: in the limited mode, and until the license records have been
     * read (core::license::limitsApply). This decides only what is allowed; what is announced (the badge, the
     * notices, "needs a license") waits for `licenseLimited`, so a licensed user sees nothing while the records load.
     */
    bool limitsApply() const noexcept
    {
        return core::license::limitsApply(licenseEvaluated, licenseLimited);
    }
    /** The practice lock is shown to the user (dimmed buttons, the card): it holds and the records have been read. */
    bool practiceLockAnnounced() const noexcept
    {
        return practiceLocked() && licenseEvaluated;
    }
    /** The practice settings that take effect now: `practice`, or with the lock its features off. */
    core::PracticeSettings activePractice() const noexcept
    {
        return core::license::effectivePractice(practice, practiceLocked());
    }
    /**
     * True when the practice panel is on screen: standalone, saved as shown, and not locked. It waits for the license
     * records (read in the background at the start), so that a panel saved as open never shows after the trial.
     */
    bool practicePanelVisible() const noexcept
    {
        return isStandalone && licenseEvaluated && activePractice().panelShown;
    }
    /** Lays the editor out again after the practice panel appeared or went (design 6.3: at once, keeping the place). */
    void relayoutForPracticePanel();
    /** Says in the status bar that the lock refuses `feature` (the key or the mouse did nothing). */
    void showPracticeLockedNotice(core::license::PracticeFeature feature);
    /** The practice lock began or ended (a license was removed, entered, or the trial ran out while open). */
    void practiceLockChanged();
    /** Opens or closes the card of the practice lock below the Practice button. */
    void setPracticeLockedCardOpen(bool open);
    /** A short notice in the status bar, in the notice colour, for a few seconds (kFlashNoticeNs). */
    void flashNotice(const juce::String& text);
    /** True when `loadedScore` has an embedded audio track (one that the trial's end keeps silent). */
    static bool hasEmbeddedAudio(const core::LoadedScore& loadedScore);
    /**
     * Makes the bars `first`..`last` (master bar indices, any order) the repeat range: the limited mode keeps it within
     * the free bars (with a message when it was cut), the range mode becomes Bars, and `turnRepeatOn` switches repeat on
     * (a drag on the score, Shift + click, [ and ]: owner's decision Q9).
     */
    void chooseBars(int first, int last, bool turnRepeatOn);
    /** [ or ]: the bar of the cursor becomes the start (or the end) of the range. */
    void setRangeEdgeAtCursor(bool start);
    /** The bar range of the settings on the current score (master bar indices), or empty. */
    std::optional<core::BarRange> currentBarRange() const;
    /** The master bar that the cursor is on, or empty without a score. */
    std::optional<int> cursorMasterBar() const;
    /**
     * The bar to keep in place when the width changes at once (the practice panel, the window maximised or restored;
     * design of the practice panel 6.3): the cursor's bar while auto-scroll follows it (standalone) or Follow is on
     * (plugin), else empty (the bar at the top).
     */
    std::optional<int> placeToKeepOnRelayout() const;
    /**
     * After a relayout that asked to keep the place: no new page is coming (a row does not depend on the width, the
     * page of this width is the one shown, or there is none yet), so the request must not apply to a later, unrelated
     * layout.
     */
    void cancelKeepPlaceIfNoNewPage();
    /** Updates the toolbar toggles, the panel and the band on the score from `practice` and `rangePlacement`. */
    void refreshPracticeViews();
    /** Updates the Audio track section of the practice panel (cheap when nothing changed: it runs at the frame rate
        while the panel is shown, to follow the loading). */
    void refreshAudioPanel();
    /** The switch or the volume of the Audio track section: stores it and sends it to the audio thread at once. */
    void setAudioTrackSettingsFromPanel(const core::AudioTrackSettings& next);
    /** The repeat part of the status bar ("Repeat bars 5-10 · Pass 3"), empty while repeat is off. */
    juce::String repeatStatusText() const;
    /** The pass of the repeat range that is playing (1 + the wraps since the pass count started). */
    int currentPass() const;
    /** Starts playing with a count-in planned for `fromPpq` (design 3.3); false when none can be planned. */
    bool startWithCountIn(double fromPpq);
    /** Standalone, every frame: the countdown over the score and the status text while a count-in runs. */
    void updateCountIn(std::int64_t nowNs);

    // ---- Speed trainer (design 3.4) ----
    /** The trainer is on, repeat is on and the transport repeats a range: the trainer drives the speed. */
    bool trainerShouldRun() const;
    /** Starts the trainer, or stops it, when trainerShouldRun() changed (no reset while it keeps running). */
    void reconcileTrainer();
    /** Starts (or restarts) the trainer at pass 1: the speed of From now, the next change armed for the next wrap. */
    void startTrainer();
    /**
     * The settings changed while the trainer runs: while playing, the current pass goes on and pass 1 starts at the
     * next wrap (design 3.4); while stopped, at once.
     */
    void restartTrainerForNewSettings();
    /** Stops the trainer: the user's speed again, nothing armed. */
    void stopTrainer();
    /** Arms the change at the end of the pass that is playing (the next speed, or the stop of "Stop"). */
    void armTrainer();
    /** Every frame: follows the wraps of the transport (next pass, next speed) and the stop of "Stop". */
    void tickTrainer();
    /** The speed that plays now: the trainer's while it runs, else the user's. */
    double effectiveRate() const;
    /** Shows the trainer's state in the panel and the toolbar. */
    void refreshTrainerViews();
    void togglePlayPause();
    void returnToStart();
    /** A click on a bar of the score: the transport goes to the start of the bar's first pass. */
    void seekToBar(int masterBarIndex);
    /** Stops at the end of the score (called when playback runs past the last bar). */
    void stopAtEnd();

    // ---- Keys of the score (standalone polish 2.7; the targets are worked out in core/timeline/BarNavigation) ----
    /** Left / Right: one bar in printed order (`direction` -1 or +1). */
    void stepBar(int direction);
    /** Up / Down: one section mark in printed order; a score without sections says so. */
    void stepSection(int direction);
    /** End: the last bar of the range, then the last bar (the trial: within the free bars). */
    void goToEnd();
    /**
     * Moves the play head to `target` like a click on a bar (the play state stays, the cursor goes there and the page
     * follows it if it is off screen). In the limited mode a target past the free bars is refused with the notice.
     */
    void navigateTo(std::optional<double> target);
    /** The position that the keys of the score start from (see navigationPpq() in the .cpp). */
    double navigationPpq() const;
    /** C and T: the count-in and the speed trainer on or off (after the trial: the notice only). */
    void toggleCountIn();
    void toggleTrainer();
    /** True while a text field (a number field of the toolbar or the panel) has the keyboard focus. */
    static bool textFieldHasFocus();

    // ---- License (the limited mode after the trial) ----
    /** Takes over the state of the license service: badge, panel, About line, metronome range. */
    void refreshLicense();
    void openLicensePanel();
    /** Places the license badge over the right end of the status bar (only the badge: no resize of the editor). */
    void layoutLicenseBadge();
    /** Opens the purchase page in the browser. */
    void openPurchasePage();
    /** Where the limited mode stops following (timeline PPQ), or empty when it does not apply now. */
    std::optional<double> trialLimitPpqNow() const;
    /** Holds a position at the end of the free bars (32 played bars) in the limited mode. */
    void applyTrialLimitTo(std::optional<core::ScorePosition>& position) const;
    /** One frame of the standalone transport: reads the snapshot, smooths it, stops at the end. */
    void tickStandalone(std::int64_t nowNs);
    /**
     * Standalone, every frame: while the app window has the focus and no dialog or menu is up, the keyboard focus
     * belongs to the editor or something inside it (a number field being typed in). Brings it back when it is
     * nowhere (the window first shows) or on a part of the window outside the editor: the Options button of the JUCE
     * wrapper takes it when clicked and gets it back when the Audio/MIDI Settings dialog closes, and Space then
     * never reaches the editor.
     */
    void keepKeyboardFocusInWindow();
    /** Text of the tempo in the status bar: "90.0 BPM (x0.75)". */
    juce::String standaloneTempoText() const;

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
    juce::String buildLine; // core::formatBuildLine of this build, made once
    const bool isStandalone;

    // Message-thread copies of what the processor owns.
    core::SyncSettings settings;
    core::ViewState view;
    std::vector<int> resolvedTracks; // the tracks of `score` that `view` shows, in score order (empty without a score)
    std::vector<TrackChoice> trackChoices; // the track menu of `score`, made once when the score changes
    std::shared_ptr<const core::LoadedScore> score;
    // Title and file name of `score`, made safe to show once when the score changes (not every frame).
    juce::String scoreTitleText;
    juce::String scoreFileNameText;
    bool loading = false;
    juce::String loadError;       // the error text of the processor, made safe to show
    juce::String loadErrorSource; // ... and the text it was made from (to rebuild only when it changes)
    juce::String restoreNotice;   // the informational text of the processor (a restore note), made safe to show
    juce::String restoreNoticeSource; // ... and the text it was made from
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
    // The time signature warning of the status bar, after its debounce (empty: nothing to warn about).
    core::TimeSigMismatchDetector timeSigDetector;
    std::optional<core::TimeSigObservation> timeSigMismatch;
    // "The host does not process this track" hint (plugin build only): see core::HostSilenceHint.
    core::HostSilenceHint silenceHint; // starts at the opening time (initialised from lastBlockChangeNs)
    bool showSilenceHint = false;

    // Standalone transport state (message thread).
    core::StandaloneSettings standaloneSettings;
    core::TempoMap manualTempoMap = core::TempoMap::constant(core::kDefaultManualBpm);
    core::TempoMap fallbackTempoMap; // constant 120 BPM, used while there is no score
    std::optional<core::PendingSeek> pendingSeek;
    // Standalone: where the playing started from (the last seek target, or the paused position); the output latency
    // compensation never draws the cursor before it.
    double playStartSeconds = 0.0;
    // Standalone repeat: the settings, the loop last sent to the transport, the wrap count of the transport when the
    // playing started and when it was last seen, and the loop in force at the last wrap (for the latency compensation).
    core::PracticeSettings practice;
    core::StandaloneLoop sentLoop;
    // The audio track settings the last publishAudio() used (standalone; a change from the processor republishes).
    core::AudioTrackSettings sentAudioSettings;
    std::uint64_t playStartWrapCount = 0;
    bool playingBefore = false; // playingNow of the previous frame (tickStandalone)
    std::uint64_t seenWrapCount = 0;
    core::StandaloneLoop wrapLoop;
    // Where the bar range of `practice` lies in the playback order (empty: whole song, or not placeable).
    std::optional<core::BarRangePlacement> rangePlacement;
    // The wrap count of the transport when the pass count started (the status bar's "Pass n").
    std::uint64_t passBaseWrapCount = 0;
    // A relayout requested while this is set starts at once (the practice panel, or the window maximised or restored,
    // changes the width: design 6.3).
    bool layoutImmediate = false;
    // The status text of a count-in that runs ("Count-in 3 of 4 · Bar 5"), empty otherwise.
    juce::String countInStatusText;
    // The speed trainer: running, the wrap count when its pass 1 starts, the pass and speed that play now, the wrap
    // count last seen, whether "Stop" is armed for the end of this pass, and whether it stopped there (finished).
    bool trainerRunning = false;
    std::uint64_t trainerBaseWrap = 0;
    int trainerPass = 1;
    double trainerRate = 1.0;
    std::uint64_t trainerSeenWrap = 0;
    bool trainerStopArmed = false;
    bool trainerFinished = false;
    bool spaceHeld = false; // Space is down: its auto-repeat must not toggle again
    bool homeHeld = false;  // Home is down: its auto-repeat must not alternate between the range start and the song start
    // End is down: likewise for the range end and the last bar.
    bool endHeld = false;
    double liveSeconds = 0.0; // smoothed position of the internal transport, in score seconds
    bool haveLiveSeconds = false;
    double liveScorePpq = 0.0; // the same in quarter notes (after the tempo map)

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
    PracticePanel practicePanel; // standalone only: the column at the right of the score
    DrawerShadow drawerShadow;   // at the bottom of the practice panel while the Info drawer is open below it
    TrialNotice trialNotice;   // over the top of the score while the cursor is held at the limit
    PracticeLockedCard practiceLockedCard; // standalone after the trial: below the Practice button instead of the panel
    CountInOverlay countInOverlay; // standalone: the countdown over the score during a count-in
    juce::TextButton licenseBadge; // right end of the status bar: "Trial: 12 days left", "Trial ended"
    LicensePanel licensePanel; // covers the editor while open
    AboutOverlay aboutOverlay; // covers the editor while the About box is open (only the license panel is above it)
    // The license state of this process (shared by every editor and the processor, see LicenseService).
    juce::SharedResourcePointer<plugin::LicenseService> licenseService;
    bool licenseLimited = false;     // the records were read and the limited mode applies (cached from licenseService)
    bool licenseEvaluated = false;   // the license records have been read (cached likewise); see limitsApply()
    bool standaloneLimitHit = false; // standalone: play stopped or refused at the limit (shows the notice)
    // A short notice in the status bar (a refused practice key, a file with audio after the trial) until this time.
    juce::String flashText;
    std::int64_t flashUntilNs = 0;
    juce::String licenseMessage;      // the result of the last activation or deactivation
    Tone licenseMessageTone = Tone::Neutral;
    InfoModel lastInfoModel;   // what the info panel shows now (for "Copy diagnostics")

    // Diagnostic log: the values that make a D row necessary (the others, such as the beat fraction, change every frame),
    // when the last D row was posted, and the license state of the last E row (mode, days left; -1 without days).
    struct DiagDisplayKey
    {
        core::DiagDisplayStatus status = core::DiagDisplayStatus::NoScore;
        std::optional<int> syncStatus;
        std::optional<std::int64_t> entry;
        std::int64_t entries = 0;
        std::optional<int> bar;
        std::optional<int> pass;
        std::optional<int> beat;
        bool warnTimeSig = false;
        bool hintSilence = false;
        bool follow = true;

        bool operator==(const DiagDisplayKey& other) const = default;
    };
    std::optional<DiagDisplayKey> lastDiagKey;
    std::int64_t lastDiagRowNs = 0;
    std::optional<std::pair<int, int>> lastLoggedLicense;

    // Last: it must be destroyed first so that no frame runs on half-destroyed members.
    juce::VBlankAttachment vblank;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginEditor)
};

} // namespace tss::ui
