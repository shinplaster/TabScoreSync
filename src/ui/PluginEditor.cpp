// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "ui/PluginEditor.h"

#include "core/Version.h"
#include "core/layout/CursorMapping.h"
#include "core/layout/LayoutEngine.h"
#include "core/layout/NotationDefaults.h"
#include "core/layout/StaffSlots.h"
#include "core/layout/TrackSelection.h"
#include "core/layout/ViewZoom.h"
#include "core/license/TrialLimit.h"
#include "core/state/NotationOverrides.h"
#include "core/state/RestorePathPolicy.h"
#include "core/sync/OutputLatency.h"
#include "core/sync/CountInPlan.h"
#include "core/sync/RepeatRange.h"
#include "core/sync/SpeedTrainer.h"
#include "core/sync/StandaloneTransport.h"
#include "core/sync/SyncAnchor.h"
#include "core/sync/TimeSigMismatch.h"
#include "core/text/ExternalText.h"
#include "core/timeline/BarNavigation.h"
#include "core/timeline/BarSeek.h"
#include "plugin/PluginProcessor.h"
#include "ui/LicenseText.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace tss::ui
{

namespace
{

constexpr int kDefaultHeight = 640;
constexpr int kMaxWidth = 3840;
constexpr int kMaxHeight = 2160;

constexpr int kMargin = 12;
constexpr int kToolbarPadding = 8;
constexpr int kToolbarHeight = ControlPanel::kPreferredHeight + 2 * kToolbarPadding;
constexpr int kInfoPadding = 8;
// The diagnostics panel needs two columns of kMaxRows / 2 rows each and the strip of buttons (see InfoPanel), so that nothing
// (Host, Plugin) is clipped at the bottom.
constexpr int kInfoHeight = InfoPanel::kFullHeight + 2 * kInfoPadding;
constexpr int kFallbackScoreHeight = 160; // the score area's minimum while there is no layout to measure
// Longest track name (code points) in the track menu and on its button; the rest is cut with "...". Short, because
// a score can hold 256 tracks and every name in a script the embedded font lacks costs a system font lookup each time
// the menu opens.
constexpr int kMaxTrackNameCodePoints = 40;

// The smallest editor: both toolbar rows fit and, with the info panel open, a few systems stay
// visible.
constexpr int kMinWidth = juce::jmax(ControlPanel::kMinWidth, InfoPanel::kTwoColumnMinWidth) + 2 * kMargin;
// At least what the toolbar needs (the plugin row has grown with the "Embed score in project" toggle).
constexpr int kDefaultWidth = juce::jmax(900, kMinWidth);

/** Seconds on a monotonic clock, for the animation of the smooth scroll. */
double steadySeconds()
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

/** No processBlock call for this long: the host is not processing audio (same clock as the audio thread). */
constexpr double kStaleAfterSeconds = static_cast<double>(core::CursorEstimator::kStaleAfterNs) / 1.0e9;

/**
 * Standalone: positions this close below the trial limit count as at the limit (more than the 4 * kBoundaryEpsilonPpq
 * that applyTrialLimit steps back from it). The transport stops kTrialStopBackPpq before the limit, inside this range,
 * so that a stopped transport counts as at the limit and Play is refused there.
 */
constexpr double kTrialLimitEpsilonPpq = 1.0e-5;
constexpr double kTrialStopBackPpq = 6.0e-6;

/** How long a short notice stays in the status bar (a refused practice key, a file with audio after the trial). */
constexpr std::int64_t kFlashNoticeNs = 4'000'000'000;

/** The notice while the license records are being read (the limits hold meanwhile); cleared when they have been read. */
constexpr const char* kCheckingLicenseText = "Checking the license...";

/** The info rows with fast-changing PPQ values are refreshed at this interval while playing. */
constexpr std::int64_t kPositionTextIntervalNs = 100'000'000;

// Values beyond these are shown as "out of range" instead of being formatted (a hostile or broken
// host could report 1e300, which would produce a several hundred character string every frame).
constexpr double kMaxDisplayedPpq = 1.0e9;

std::int64_t steadyNowNs()
{
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

juce::String ellipsis()
{
    return juce::String::fromUTF8("\xe2\x80\xa6");
}

/** "5" for a whole bar number, "5.250" otherwise. */
juce::String formatBarNumber(double bars)
{
    const double rounded = std::round(bars);
    if (std::abs(bars - rounded) < 1.0e-6)
        return juce::String(static_cast<juce::int64>(rounded));
    return juce::String(bars, 3);
}

juce::String formatTimeSignature(int numerator, int denominator)
{
    return juce::String(numerator) + "/" + juce::String(denominator);
}

/** "123.456 PPQ", or "out of range" for non-finite and absurd values. */
juce::String formatPpq(double ppq)
{
    if (!std::isfinite(ppq) || std::abs(ppq) > kMaxDisplayedPpq)
        return "out of range";
    return juce::String(ppq, 3) + " PPQ";
}

/** "mm:ss.mmm" for a position in seconds; "out of range" for non-finite and absurd values. */
juce::String formatClock(double seconds)
{
    if (!std::isfinite(seconds) || seconds < 0.0 || seconds > 1.0e7)
        return "out of range";
    const auto totalMillis = static_cast<juce::int64>(std::llround(seconds * 1000.0));
    const auto minutes = totalMillis / 60000;
    const auto rest = totalMillis % 60000;
    return juce::String(minutes).paddedLeft('0', 2) + ":" + juce::String(rest / 1000).paddedLeft('0', 2) + "." +
           juce::String(rest % 1000).paddedLeft('0', 3);
}

/** "120.00 BPM", or "unavailable" when the host tempo is not a plausible value. */
juce::String formatTempo(double bpm)
{
    if (!std::isfinite(bpm) || bpm <= 0.0 || bpm > core::CursorEstimator::kMaxBpm)
        return "unavailable";
    return juce::String(bpm, 2) + " BPM";
}

} // namespace

class PluginEditor::InternalResize
{
public:
    InternalResize(PluginEditor& owner, bool trackForcedHeight)
        : editor(owner), track(trackForcedHeight), heightBefore(owner.getHeight())
    {
        ++editor.internalResizeDepth;
    }

    ~InternalResize()
    {
        --editor.internalResizeDepth;
        // A height that this operation changed was forced on the editor (by the minimum): remember it.
        if (track && editor.internalResizeDepth == 0 && editor.getHeight() != heightBefore)
            editor.rememberForcedHeight(editor.getHeight());
    }

private:
    PluginEditor& editor;
    const bool track;
    const int heightBefore;
};

PluginEditor::PluginEditor(plugin::PluginProcessor& owner)
    : AudioProcessorEditor(&owner)
    , processor(owner)
    , hostDescription(core::safeExternalText(plugin::PluginProcessor::getHostDescription()))
    , pluginDescription(juce::String(JucePlugin_Name) + " " + core::versionString() + " (" +
                        juce::AudioProcessor::getWrapperTypeDescription(owner.wrapperType) + ")")
    , isStandalone(owner.wrapperType == juce::AudioProcessor::wrapperType_Standalone)
    , lastBlockChangeNs(steadyNowNs())
    , silenceHint(lastBlockChangeNs)
    , renderer(fonts)
    , scoreView(renderer)
    , controlPanel(fonts, isStandalone)
    , statusBar(fonts)
    , infoPanel(fonts)
    , practicePanel(fonts)
    , trialNotice(fonts)
    , practiceLockedCard(fonts)
    , countInOverlay(fonts)
    , licensePanel(fonts)
    , aboutOverlay(fonts)
    , vblank(this, [this] { tick(); })
{
    // Never take keyboard focus: the host (DAW) must keep receiving its shortcuts, such as space to
    // play/stop. The only exception is the bar number field of the control panel.
    makeNonFocusable(*this);
    // Tooltips of the toolbar. A child of the editor (no window of its own), so it cannot take the
    // keyboard focus; it only ever draws.
    makeNonFocusable(tooltipWindow);
    if (isStandalone)
    {
        // The standalone app has no host shortcuts to protect: the editor itself takes the keyboard focus (Space plays
        // and pauses, Home returns to the start) and gets it back whenever a text field lets go of it.
        setWantsKeyboardFocus(true);
        keyboardFocusHome() = this;
    }

    addAndMakeVisible(scoreView);
    addAndMakeVisible(controlPanel);
    addAndMakeVisible(statusBar);
    addChildComponent(trialNotice);  // shown while the limited mode holds the cursor at the limit
    addChildComponent(licenseBadge); // shown during and after the trial (not when licensed)
    addChildComponent(infoPanel); // hidden until the Info button is pressed
    addChildComponent(practicePanel); // standalone: hidden until the Practice button or P
    addChildComponent(drawerShadow);  // over the practice panel and the Info drawer, under everything below
    addChildComponent(countInOverlay); // standalone: shown during a count-in
    addChildComponent(practiceLockedCard); // standalone after the trial: Practice or P shows it instead of the panel
    addChildComponent(aboutOverlay); // hidden until the About button is pressed; on top of everything
    addChildComponent(licensePanel); // hidden until opened from the badge, the notice or the Info panel

    // License: the badge, the notice over the score and the panel. The service evaluates on its own thread and tells
    // the editor when the state changed; until then the editor behaves as unlimited.
    makeNonFocusable(licenseBadge);
    licenseBadge.setTooltip("Trial and license");
    licenseBadge.onClick = [this] { openLicensePanel(); };
    trialNotice.onBuy = [this] { openPurchasePage(); };
    trialNotice.onEnterLicense = [this] { openLicensePanel(); };
    practiceLockedCard.onBuy = [this] { openPurchasePage(); };
    practiceLockedCard.onEnterLicense = [this] { openLicensePanel(); };
    practiceLockedCard.setToggleComponent(&controlPanel.getPracticeButton());
    infoPanel.onLicense = [this] { openLicensePanel(); };
    licensePanel.onBuy = [this] { openPurchasePage(); };
    licensePanel.onActivate = [this](const juce::String& input)
    {
        licenseMessage = {};
        licenseService->activate(input,
                                 [safe = juce::Component::SafePointer<PluginEditor>(this)](const auto& result)
                                 {
                                     if (safe == nullptr)
                                         return;
                                     safe->licenseMessage = licenseActionMessage(result, false);
                                     safe->licenseMessageTone = licenseActionTone(result);
                                     safe->refreshLicense();
                                 });
        refreshLicense();
    };
    licensePanel.onDeactivate = [this]
    {
        licenseMessage = {};
        licenseService->deactivate(
            [safe = juce::Component::SafePointer<PluginEditor>(this)](const auto& result)
            {
                if (safe == nullptr)
                    return;
                safe->licenseMessage = licenseActionMessage(result, true);
                safe->licenseMessageTone = licenseActionTone(result);
                safe->refreshLicense();
            });
        refreshLicense();
    };
    licenseService->addChangeListener(this);
    licenseService->start(); // the first editor of the process evaluates the records (not a mere scan of the plugin)

    buildLine = core::formatBuildLine(core::buildStamp());
    aboutOverlay.setProductInfo(core::versionString(), buildLine);
    infoPanel.onAbout = [this] { aboutOverlay.open(isStandalone); };
    infoPanel.onCopyDiagnostics = [this] { juce::SystemClipboard::copyTextToClipboard(diagnosticsText()); };

    scoreView.onLayoutWidthChanged = [this](int) { requestLayout(true); };
    scoreView.onAutoScrollSuspendedChanged = [this](bool suspended) { controlPanel.setBackToCursorVisible(suspended); };
    controlPanel.onBackToCursor = [this] { scoreView.resumeAutoScroll(); };
    controlPanel.onScrollModeChanged = [this](core::AutoScrollMode mode)
    {
        auto next = view;
        next.scrollMode = mode;
        changeView(next, false);
    };
    controlPanel.onLayoutModeChanged = [this](core::LayoutMode mode)
    {
        auto next = view;
        next.layoutMode = mode;
        changeView(next, false);
    };
    controlPanel.onPinHeaderChanged = [this](bool pinned)
    {
        auto next = view;
        next.pinHeader = pinned;
        changeView(next, false);
    };
    controlPanel.onDarkScoreToggled = [this](bool dark) { setDarkScore(dark); };
    controlPanel.onNotationChanged = [this](core::NotationMode mode) { chooseNotation(mode); };
    controlPanel.onTrackSelected = [this](int index) { chooseTrack(index); };
    controlPanel.onTrackToggled = [this](int index, bool on) { toggleTrack(index, on); };
    controlPanel.onTrackNotationChanged = [this](int index, core::NotationMode mode) { chooseNotationFor(index, mode); };
    controlPanel.onZoomSelected = [this](double zoom)
    {
        auto next = view;
        next.zoom = zoom;
        changeView(next, false);
    };
    scoreView.onZoomStepsRequested = [this](int steps) { stepZoom(steps); };
    controlPanel.onInfoToggled = [this](bool shown)
    {
        infoShown = shown;
        infoPanel.setVisible(shown);
        InternalResize internal(*this, true); // our own relayout and resize: not a size to save
        updateSizeLimits();
        resized();
    };
    controlPanel.setInfoShown(infoShown);

    controlPanel.onOpenRequested = [this] { chooseFile(); };
    controlPanel.onLoadFromNetwork = [this] { processor.loadPendingNetworkScore(); };
    controlPanel.onSaveVersion = [this] { processor.saveLoadedVersionInProject(); };
    controlPanel.onSetCurrentBarAsOne = [this] { setCurrentBarAsOne(); };
    controlPanel.onApplyBarNumber = [this](int barNumber) { applyDawBarNumber(barNumber); };
    controlPanel.onExpandRepeatsChanged = [this](bool enabled)
    {
        auto next = settings;
        next.expandRepeats = enabled;
        updateSettings(next);
    };
    scoreView.setBarClickEnabled(isStandalone);
    scoreView.onBarClicked = [this](int masterBarIndex) { seekToBar(masterBarIndex); };
    scoreView.setRangeEditing(isStandalone);
    scoreView.onBarsSelected = [this](int first, int last) { chooseBars(first, last, true); };
    scoreView.onBarShiftClicked = [this](int masterBarIndex)
    {
        if (practiceLocked())
        {
            showPracticeLockedNotice(core::license::PracticeFeature::BarRange);
            return;
        }
        // From the start of the range (or the cursor bar without one) to the bar that was clicked.
        std::optional<int> anchor;
        if (practice.repeatsBars())
            if (const auto range = currentBarRange())
                anchor = range->fromIndex;
        if (!anchor)
            anchor = cursorMasterBar();
        chooseBars(anchor.value_or(masterBarIndex), masterBarIndex, true);
    };
    scoreView.onRangeMarkersMoved = [this](int fromIndex, int toIndex) { chooseBars(fromIndex, toIndex, false); };
    controlPanel.onPracticeToggled = [this](bool shown) { setPracticePanelShown(shown, true); };
    practicePanel.onRepeatToggled = [this](bool enabled) { setRepeatEnabled(enabled); };
    practicePanel.onRangeModeChosen = [this](core::RepeatRangeMode mode)
    {
        if (mode == core::RepeatRangeMode::Bars && !practice.hasBars)
        {
            // No range yet: the bar of the cursor.
            if (const auto bar = cursorMasterBar())
                chooseBars(*bar, *bar, false);
            else
                refreshPracticeViews();
            return;
        }
        auto next = practice;
        next.rangeMode = mode;
        applyPractice(next);
    };
    practicePanel.onBarsTyped = [this](int fromBar, int toBar)
    {
        if (score == nullptr)
            return;
        if (const auto range = core::barRangeFromPrinted(score->model, fromBar, toBar))
            chooseBars(range->fromIndex, range->toIndex, false);
    };
    practicePanel.onCountInToggled = [this](bool enabled)
    {
        auto next = practice;
        next.countIn = enabled;
        applyPractice(next);
    };
    practicePanel.onCountInBarsChosen = [this](int bars)
    {
        auto next = practice;
        next.countInBars = bars;
        applyPractice(next);
    };
    practicePanel.onCountInEveryPassToggled = [this](bool enabled)
    {
        auto next = practice;
        next.countInEveryPass = enabled;
        applyPractice(next);
    };
    practicePanel.onTrainerToggled = [this](bool enabled)
    {
        auto next = practice;
        next.trainer = enabled;
        applyPractice(next);
    };
    practicePanel.onTrainerSettingsChanged = [this](int from, int to, int step, int every, bool stopAtEnd)
    {
        auto next = practice;
        next.trainerFrom = from;
        next.trainerTo = to;
        next.trainerStep = step;
        next.trainerEvery = every;
        next.trainerStopAtEnd = stopAtEnd;
        applyPractice(next);
    };
    practicePanel.onTrainerRestart = [this]
    {
        if (trainerShouldRun())
            startTrainer();
    };
    practicePanel.onSetStartAtCursor = [this] { setRangeEdgeAtCursor(true); };
    practicePanel.onSetEndAtCursor = [this] { setRangeEdgeAtCursor(false); };
    practicePanel.onAudioToggled = [this](bool enabled)
    {
        auto next = processor.getAudioTrackSettings();
        next.enabled = enabled;
        setAudioTrackSettingsFromPanel(next);
    };
    practicePanel.onAudioVolumeChanged = [this](double volume)
    {
        auto next = processor.getAudioTrackSettings();
        next.volume = volume;
        setAudioTrackSettingsFromPanel(next);
    };
    controlPanel.onStartRequested = [this] { returnToStart(); };
    controlPanel.onPlayPauseRequested = [this] { togglePlayPause(); };
    controlPanel.onRepeatToggled = [this](bool enabled) { setRepeatEnabled(enabled); };
    // The toolbar toggle and the check box of the panel switch the same setting.
    controlPanel.onCountInToggled = [this](bool enabled)
    {
        if (practiceLocked())
        {
            // The button is dimmed after the trial; should a click still arrive, the setting stays as it is.
            showPracticeLockedNotice(core::license::PracticeFeature::CountIn);
            refreshPracticeViews();
            return;
        }
        auto next = practice;
        next.countIn = enabled;
        applyPractice(next);
    };
    controlPanel.onTempoModeChanged = [this](core::TempoMode mode)
    {
        auto next = standaloneSettings;
        next.tempoMode = mode;
        applyStandaloneSettings(next, true);
    };
    controlPanel.onManualBpmApplied = [this](double bpm)
    {
        auto next = standaloneSettings;
        next.manualBpm = bpm;
        applyStandaloneSettings(next, true);
    };
    controlPanel.onRateApplied = [this](double rate)
    {
        auto next = standaloneSettings;
        next.rate = rate;
        applyStandaloneSettings(next, true);
    };
    controlPanel.onMetronomeChanged = [this](const core::MetronomeSettings& next)
    { processor.setMetronomeSettings(next); };
    controlPanel.onEmbedChanged = [this](bool enabled) { processor.setEmbedEnabled(enabled); };
    controlPanel.onDisplayOffsetChanged = [this](double milliseconds)
    {
        // Takes effect at once: tick() reads settings.displayOffsetMs for the next frame.
        auto next = settings;
        next.displayOffsetMs = milliseconds;
        updateSettings(next);
    };
    controlPanel.onFollowChanged = [this](bool enabled)
    {
        // Turning Follow off keeps displayPpq where it is; turning it on again makes the next frame
        // jump to the current position (FR-SYNC-8).
        auto next = settings;
        next.followEnabled = enabled;
        updateSettings(next);
    };

    processor.addChangeListener(this);
    layoutService.addChangeListener(this);
    refreshFromProcessor();
    if (isStandalone)
        processor.getStandaloneTransport().setRate(effectiveRate()); // the trainer's when a restored state started it

    // The saved size is read first, and nothing that resizes the editor in here is saved: setResizeLimits() ends with
    // setBoundsConstrained(getBounds()), which grows the 0 x 0 editor to the minimum and calls resized() at once (JUCE
    // AudioProcessorEditor::setResizeLimits), so a resized() that saved would overwrite the stored size before it is read.
    const auto saved = processor.getSavedEditorSize();
    {
        InternalResize internal(*this, false);
        setResizable(true, true);
        updateSizeLimits(); // before the size exists: only the limits
        setSize(saved.x > 0 ? juce::jlimit(kMinWidth, kMaxWidth, saved.x) : kDefaultWidth,
                saved.y > 0 ? juce::jlimit(appliedMinHeight, kMaxHeight, saved.y) : kDefaultHeight);
    }
    // A height that is not the saved one was forced by the minimum (or is the default): it is not saved by itself.
    // The processor remembers (not saved) the heights that were forced in earlier sessions; this one adds to them (it
    // does not replace them), so that a height forced earlier is still never saved if a host replays it now.
    forcedHeights = processor.getForcedEditorHeights();
    if (getHeight() != saved.y)
        rememberForcedHeight(getHeight()); // the minimum clamped it, or it is the default
    else
        processor.setForcedEditorHeights(forcedHeights);
    previousWidth = getWidth();

    refreshLicense();
    tick();
}

PluginEditor::~PluginEditor()
{
    if (keyboardFocusHome().getComponent() == this)
        keyboardFocusHome() = nullptr;
    licenseService->removeChangeListener(this);
    layoutService.removeChangeListener(this);
    processor.removeChangeListener(this);
}

void PluginEditor::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xff1e1e24));
}

void PluginEditor::paintOverChildren(juce::Graphics& g)
{
    // (The shadow of the Info drawer is a child, drawerShadow: drawn here it would cover the About box.)
    if (!dragHighlight)
        return;

    g.setColour(juce::Colour(0x405fa8ff));
    g.fillRect(getLocalBounds());
    g.setColour(juce::Colour(0xff5fa8ff));
    g.drawRect(getLocalBounds(), 3);
    g.setColour(juce::Colours::white);
    g.setFont(juce::FontOptions(28.0f, juce::Font::bold));
    g.drawText("Drop a .gp file to open it", getLocalBounds(), juce::Justification::centred);
}

void PluginEditor::resized()
{
    // Standalone: maximising the window or restoring it changes the width a lot at once. Like the practice panel
    // (design 6.3, standalone polish 2.1) the page is laid out again at once (no debounce; the layouts of recent widths
    // are kept, see LayoutService), the old page stays until then, and the place on screen is kept.
    const bool maximised = isWindowMaximised();
    const bool maximiseToggled = maximised != windowMaximised;
    windowMaximised = maximised;
    std::optional<juce::ScopedValueSetter<bool>> immediateLayout;
    if (maximiseToggled)
    {
        scoreView.keepPlaceOnNextLayout(placeToKeepOnRelayout());
        immediateLayout.emplace(layoutImmediate, true);
    }

    auto area = getLocalBounds();
    controlPanel.setBounds(area.removeFromTop(kToolbarHeight).reduced(kMargin, kToolbarPadding));
    statusBar.setBounds(area.removeFromBottom(StatusBar::kHeight));

    if (infoShown)
    {
        // The score keeps at least one system; a small editor shows a clipped info panel instead. The Info drawer is
        // as wide as the window, also while the practice panel is open (owner's decision N1): the panel ends at its top.
        const int scoreMinimum = core::minimumScoreAreaHeight(sizeChrome(), systemHeight());
        const int height = juce::jlimit(0, kInfoHeight, area.getHeight() - scoreMinimum);
        infoPanel.setBounds(area.removeFromBottom(height).reduced(kMargin, kInfoPadding));
    }
    // The practice panel: a column of fixed width at the right (owner's decisions Q1, N2, N3); the score gets the rest.
    const bool practiceShown = practicePanelVisible();
    practicePanel.setVisible(practiceShown);
    if (practiceShown)
        practicePanel.setBounds(area.removeFromRight(juce::jmin(PracticePanel::kWidth, area.getWidth() / 2)));
    // The Info drawer lies over the practice panel (owner's decision N1): a soft shadow along its top edge there.
    const bool shadowShown = practiceShown && infoShown && infoPanel.isVisible();
    drawerShadow.setVisible(shadowShown);
    if (shadowShown)
    {
        const auto panel = practicePanel.getBounds();
        drawerShadow.setBounds(panel.withTop(panel.getBottom() - DrawerShadow::kHeight));
    }
    scoreView.setBounds(area);
    trialNotice.setBounds(area.withHeight(juce::jmin(TrialNotice::kHeight, area.getHeight())));
    countInOverlay.setBounds(area.withSizeKeepingCentre(juce::jmin(CountInOverlay::kWidth, area.getWidth()),
                                                        juce::jmin(CountInOverlay::kHeight, area.getHeight())));
    aboutOverlay.setBounds(getLocalBounds());
    licensePanel.setBounds(getLocalBounds());
    if (practiceLockedCard.isOpen())
        setPracticeLockedCardOpen(true); // stays below the Practice button (a resized or maximised window)
    layoutLicenseBadge();

    if (maximiseToggled)
        cancelKeepPlaceIfNoNewPage();

    // A resize from outside (the user, the host) is saved, but not the size of a maximised window, nor the step back
    // from it (the size from before, which the window returns to): the app keeps "maximised" apart, in its own
    // settings (StandaloneApp), and the next launch maximises a window of the saved size.
    if (internalResizeDepth == 0 && !maximised && !maximiseToggled)
        saveEditorSize();
    previousWidth = getWidth();
}

bool PluginEditor::isWindowMaximised() const
{
    if (!isStandalone)
        return false;
    if (const auto* window = findParentComponentOfClass<juce::ResizableWindow>())
        return window->isFullScreen();
    return false;
}

std::optional<int> PluginEditor::placeToKeepOnRelayout() const
{
    // The standalone app always follows its own playback (it has no Follow toggle): a suspended auto-scroll, after the
    // user scrolled away, is what keeps the bar at the top. The plugin keeps the cursor's bar while Follow is on.
    if (isStandalone)
        return !scoreView.isAutoScrollSuspended() ? cursorMasterBar() : std::nullopt;
    return settings.followEnabled ? cursorMasterBar() : std::nullopt;
}

void PluginEditor::cancelKeepPlaceIfNoNewPage()
{
    if (scoreView.getLayout() == nullptr ||
        (!layoutService.isBusy() && layoutService.getResult() == scoreView.getLayout()))
        scoreView.cancelKeepPlace();
}

void PluginEditor::rememberForcedHeight(int height)
{
    forcedHeights.add(height);
    processor.setForcedEditorHeights(forcedHeights);
}

void PluginEditor::saveEditorSize()
{
    // Rule A: the size that is saved must not depend on the score. The minimum height depends on the tallest system of
    // the loaded score (and on the info panel); a height that only follows it is never saved, so the size that was
    // restored or chosen stays. Otherwise a hostile project could tell from its own saved editor size whether a guessed
    // file loaded. The rules are in core::decideEditorSizeSave.
    // The height is saved only during a real drag (a mouse button is down: our corner resizer or the host's window frame).
    const bool userDragging = juce::ModifierKeys::getCurrentModifiersRealtime().isAnyMouseButtonDown();
    const auto saved = processor.getSavedEditorSize();
    const auto decision = core::decideEditorSizeSave(getWidth(), previousWidth, getHeight(), saved.y, forcedHeights,
                                                     appliedMinHeight, userDragging);
    forcedHeights = decision.forced;
    processor.setForcedEditorHeights(forcedHeights);
    // The width is written only when it changed, so that a resize from outside does not rewrite a stored width (which
    // may be out of range, or 0 = none) that came from the state.
    processor.setEditorSize(decision.saveWidth ? decision.width : saved.x, decision.height);
}

bool PluginEditor::keyStateChanged(bool)
{
    if (isStandalone && spaceHeld && !juce::KeyPress::isKeyCurrentlyDown(juce::KeyPress::spaceKey))
        spaceHeld = false;
    if (isStandalone && homeHeld && !juce::KeyPress::isKeyCurrentlyDown(juce::KeyPress::homeKey))
        homeHeld = false;
    if (isStandalone && endHeld && !juce::KeyPress::isKeyCurrentlyDown(juce::KeyPress::endKey))
        endHeld = false;
    return false;
}

void PluginEditor::focusLost(FocusChangeType)
{
    spaceHeld = false; // the release may go to another component
    homeHeld = false;
    endHeld = false;
}

void PluginEditor::mouseDown(const juce::MouseEvent&)
{
    // A click outside the bar number field ends editing, so the host gets its keys back.
    releaseKeyboardFocus();
}

bool PluginEditor::keyPressed(const juce::KeyPress& key)
{
    // Only the standalone app has the focus here; a plugin editor never does, so the host keeps every key.
    if (!isStandalone)
        return false;
    if (licensePanel.isOpen())
    {
        if (key == juce::KeyPress::escapeKey)
            licensePanel.close();
        return true; // nothing plays behind the license panel
    }
    // The card of the practice lock closes with Escape; every other key works as usual while it is open.
    if (practiceLockedCard.isOpen() && key == juce::KeyPress::escapeKey)
    {
        setPracticeLockedCardOpen(false);
        return true;
    }

    if (key == juce::KeyPress::spaceKey)
    {
        // Holding Space repeats the key press: toggle once per press (keyStateChanged sees the release).
        if (!spaceHeld)
        {
            spaceHeld = true;
            togglePlayPause();
        }
        return true;
    }
    if (key == juce::KeyPress::homeKey)
    {
        // Once per press: a second press goes on from the range start to the song start (see returnToStart).
        if (!homeHeld)
        {
            homeHeld = true;
            returnToStart();
        }
        return true;
    }
    const auto modifiers = key.getModifiers();
    // [ and ] by the character they type: they sit on other keys on other keyboard layouts, some behind AltGr (which
    // Windows reports as Ctrl + Alt). A shortcut with Ctrl alone is not ours.
    const bool shortcutModifier = (modifiers.isCtrlDown() || modifiers.isCommandDown()) && !modifiers.isAltDown();
    if ((key.getTextCharacter() == '[' || key.getTextCharacter() == ']') && !shortcutModifier)
    {
        if (practiceLocked())
            showPracticeLockedNotice(core::license::PracticeFeature::BarRange);
        else
            setRangeEdgeAtCursor(key.getTextCharacter() == '[');
        return true;
    }
    if (modifiers.isCommandDown() || modifiers.isCtrlDown() || modifiers.isAltDown())
        return false;

    // The keys of the score (standalone polish 2.7). A number field that is being typed in keeps them (it uses the
    // arrows, End and the page keys itself; a key it does not take must not move the score either).
    const int code = key.getKeyCode();
    const bool scoreKey = code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey ||
                          code == juce::KeyPress::upKey || code == juce::KeyPress::downKey ||
                          code == juce::KeyPress::pageUpKey || code == juce::KeyPress::pageDownKey ||
                          code == juce::KeyPress::endKey;
    if (scoreKey && textFieldHasFocus())
        return false;
    if (code == juce::KeyPress::endKey)
    {
        // Once per press, like Home: a second press goes on from the range end to the last bar.
        if (!endHeld)
        {
            endHeld = true;
            goToEnd();
        }
        return true;
    }
    // The arrows and the page keys repeat while held.
    if (code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey)
    {
        stepBar(code == juce::KeyPress::rightKey ? 1 : -1);
        return true;
    }
    if (code == juce::KeyPress::upKey || code == juce::KeyPress::downKey)
    {
        stepSection(code == juce::KeyPress::downKey ? 1 : -1);
        return true;
    }
    if (code == juce::KeyPress::pageUpKey || code == juce::KeyPress::pageDownKey)
    {
        scoreView.scrollByPage(code == juce::KeyPress::pageDownKey ? 1 : -1);
        return true;
    }
    if (code == 'C' || code == 'c')
    {
        toggleCountIn();
        return true;
    }
    if (code == 'T' || code == 't')
    {
        toggleTrainer();
        return true;
    }
    if (key.getKeyCode() == 'L' || key.getKeyCode() == 'l')
    {
        if (practiceLocked())
            showPracticeLockedNotice(core::license::PracticeFeature::Repeat);
        else
            setRepeatEnabled(!practice.repeat);
        return true;
    }
    if (key.getKeyCode() == 'P' || key.getKeyCode() == 'p')
    {
        if (practiceLocked())
            setPracticeLockedCardOpen(!practiceLockedCard.isOpen());
        else
            setPracticePanelShown(!practice.panelShown, true);
        return true;
    }
    if (key.getKeyCode() == 'D' || key.getKeyCode() == 'd')
    {
        setDarkScore(view.paper != core::PaperMode::Dark);
        return true;
    }
    return false;
}

// ------------------------------------------------------------------------------------------------
// Drag and drop
// ------------------------------------------------------------------------------------------------

bool PluginEditor::isInterestedInFileDrag(const juce::StringArray& files)
{
    // Not behind the About box or the license panel.
    return !aboutOverlay.isOpen() && !licensePanel.isOpen() && files.size() == 1 && files[0].endsWithIgnoreCase(".gp");
}

void PluginEditor::filesDropped(const juce::StringArray& files, int, int)
{
    dragHighlight = false;
    repaint();
    if (isInterestedInFileDrag(files))
        processor.openScore(juce::File(files[0]));
}

void PluginEditor::fileDragEnter(const juce::StringArray&, int, int)
{
    dragHighlight = true;
    repaint();
}

void PluginEditor::fileDragExit(const juce::StringArray&)
{
    dragHighlight = false;
    repaint();
}

// ------------------------------------------------------------------------------------------------
// Settings and processor state
// ------------------------------------------------------------------------------------------------

void PluginEditor::changeListenerCallback(juce::ChangeBroadcaster* source)
{
    if (source == &layoutService)
        applyLayout();
    else if (source == &licenseService.getObject())
        refreshLicense();
    else
        refreshFromProcessor();
}

void PluginEditor::refreshFromProcessor()
{
    const auto newSettings = processor.getSyncSettings();
    if (isStandalone && score != nullptr && newSettings.expandRepeats != settings.expandRepeats)
        rebaseStandalone([&] { settings = newSettings; }, true); // a restored state changed the playback order
    else
        settings = newSettings;
    // The score first: reading it adopts a newly loaded file in the processor, which drops the bar range of the practice
    // settings for another file (read below).
    const auto newScore = processor.getScore();
    if (isStandalone)
    {
        const auto newStandalone = processor.getStandaloneSettings();
        if (newStandalone != standaloneSettings)
            applyStandaloneSettings(newStandalone, false);
        if (processor.getAudioTrackSettings() != sentAudioSettings)
            publishAudio(false); // switched on or off, or a new volume: at once, also while playing
        controlPanel.setMetronomeSettings(processor.getMetronomeSettings());
        const auto newPractice = processor.getPracticeSettings();
        if (newPractice != practice)
        {
            // A restored state, or another file that dropped the bar range.
            if (newPractice.panelShown != practice.panelShown)
                setPracticePanelShown(newPractice.panelShown, false);
            if (newPractice.repeat != practice.repeat || newPractice.rangeMode != practice.rangeMode ||
                newPractice.hasBars != practice.hasBars || newPractice.fromBar != practice.fromBar ||
                newPractice.toBar != practice.toBar)
                passBaseWrapCount = transport.wrapCount;
            const bool trainerSettingsChanged =
                newPractice.trainerFrom != practice.trainerFrom || newPractice.trainerTo != practice.trainerTo ||
                newPractice.trainerStep != practice.trainerStep || newPractice.trainerEvery != practice.trainerEvery ||
                newPractice.trainerStopAtEnd != practice.trainerStopAtEnd;
            const bool wasRunning = trainerRunning;
            practice = newPractice;
            publishLoop(false);
            if (wasRunning && trainerRunning && trainerSettingsChanged)
                restartTrainerForNewSettings(); // a restored state with other trainer settings
        }
        refreshPracticeViews();
    }
    loading = processor.isLoadingScore();
    // The text may contain a file name from a saved state or from the score: make it safe to read.
    // Already made safe where they were built; again here (a path or a name inside them can be anything), with
    // room for the fixed words around a name and a path. The display strings are made ONCE, when the text from the
    // processor changes: this runs for every change message and the status bar asks for them at every frame.
    const auto errorText = processor.getLoadErrorText();
    if (errorText != loadErrorSource)
    {
        loadErrorSource = errorText;
        loadError = core::safeExternalText(errorText, 3 * core::kMaxExternalTextCodePoints);
    }
    const auto noticeText = processor.getNoticeText();
    if (noticeText != restoreNoticeSource)
    {
        restoreNoticeSource = noticeText;
        restoreNotice = core::safeExternalText(noticeText, 3 * core::kMaxExternalTextCodePoints);
    }
    const auto networkPath = processor.getPendingNetworkPath();
    if (networkPath != pendingNetworkPath)
    {
        pendingNetworkPath = networkPath;
        pendingNetworkPathText = core::safeExternalPath(networkPath);
    }
    controlPanel.setNetworkLoadVisible(pendingNetworkPath.isNotEmpty() && !loading);
    controlPanel.setSaveVersionVisible(!loading && processor.canSaveLoadedVersionInProject());

    controlPanel.setExpandRepeats(settings.expandRepeats);
    controlPanel.setFollow(settings.followEnabled);
    controlPanel.setDisplayOffset(settings.displayOffsetMs);
    controlPanel.setEmbedEnabled(processor.getEmbedEnabled());
    updateBarNumberField();

    // The view (track, zoom, scroll mode) belongs to the processor: take over a restored one. The page is laid
    // out again below (a different score) or here (the same score with another track or zoom).
    const auto newView = processor.getViewState();
    const bool viewChanged = newView != view;
    view = newView;

    if (newScore == score)
    {
        applyViewToControls();
        if (viewChanged)
            requestLayout(false);
    }
    else
    {
        // A different score: whatever is on screen belongs to the old one.
        score = newScore;
        standaloneLimitHit = false; // another score: another limit
        scoreTitleText.clear();
        scoreFileNameText.clear();
        if (score != nullptr)
        {
            // The same allowlist as the text inside the score: a title or a file name full of emoji or of rare
            // scripts would make every re-layout of the status bar look up fallback fonts character by character.
            scoreTitleText = core::safeExternalText(juce::String::fromUTF8(score->model.metadata.title.c_str()));
            // A score shown from the copy saved in the project has no path: show the file name of the saved path, if the
            // state gave one, else say where it comes from.
            scoreFileNameText =
                score->origin == core::ScoreOrigin::File ? core::safeExternalText(score->file.getFileName())
                : score->displayName.isNotEmpty()        ? core::safeExternalText(score->displayName)
                                                         : juce::String("(saved in project)");
        }
        trackChoices = buildTrackChoices();
        applyViewToControls();
        layout.reset();
        layoutStatus.reset();
        scoreView.setLayout(nullptr);
        requestLayout(false);

        // After the trial the audio of a file stays silent: said once, when the file opens.
        if (score != nullptr && practiceLockAnnounced() && hasEmbeddedAudio(*score))
            flashNotice(core::license::kAudioTrackLockedNotice);

        if (isStandalone)
        {
            // A new score (or none): stop and return to the start. The clicks and the repeat range of the new score
            // wait for that seek.
            passBaseWrapCount = transport.wrapCount;
            publishSchedule(true);
            if (trainerRunning)
                startTrainer(); // another file: the trainer starts again (design 3.4)
            seekToPpq(0.0, false);
            displayPpq = 0.0;
            haveDisplayPpq = true;
        }
    }
    updatePlaceholder();
}

void PluginEditor::applyViewToControls()
{
    controlPanel.setZoom(view.zoom);
    controlPanel.setScrollMode(view.scrollMode);
    controlPanel.setLayoutMode(view.layoutMode);
    controlPanel.setPinHeader(view.pinHeader);
    controlPanel.setDarkScore(view.paper == core::PaperMode::Dark);
    // The paper: new colours, no new layout. The canvas draws its cached systems again with them (it compares the
    // palette with the one they were drawn with).
    if (const auto palette = ScorePalette::forPaper(view.paper); palette != renderer.palette())
    {
        renderer.setPalette(palette);
        scoreView.repaint();
    }
    scoreView.setAutoScrollMode(view.scrollMode);
    scoreView.setHeaderPinned(view.pinHeader);
    resolvedTracks.clear();
    std::vector<TrackShowState> states(trackChoices.size());
    if (score != nullptr)
    {
        resolvedTracks = core::resolveShownTracks(score->model, view.shownTracks, view.trackIndex, view.trackName);
        for (const int index : resolvedTracks)
            if (index >= 0 && static_cast<std::size_t>(index) < states.size())
                states[static_cast<std::size_t>(index)].shown = true;
        for (std::size_t i = 0; i < states.size(); ++i)
            states[i].notation = core::effectiveNotation(score->model, view.notationOverrides, static_cast<int>(i));
    }
    controlPanel.setTracks(trackChoices, std::move(states), score != nullptr);
    if (score != nullptr)
    {
        // The toolbar toggles act on every shown track that can show tablature; they show "mixed" while those disagree.
        const auto notation = core::shownNotation(score->model, view.notationOverrides, resolvedTracks);
        controlPanel.setNotation(notation.mode, notation.available, notation.mixed);
    }
    else
    {
        controlPanel.setNotation(core::NotationMode::Tab, false);
    }
}

void PluginEditor::setDarkScore(bool dark)
{
    auto next = view;
    next.paper = dark ? core::PaperMode::Dark : core::PaperMode::Light;
    changeView(next, false); // saved with the view: per project in the plugin, in the settings file of the app
}

void PluginEditor::chooseNotation(core::NotationMode mode)
{
    if (score == nullptr)
        return;

    auto next = view;
    next.notationOverrides = core::withNotationForTracks(score->model, view.notationOverrides, resolvedTracks, mode);
    changeView(next, false);
}

void PluginEditor::chooseNotationFor(int index, core::NotationMode mode)
{
    if (score == nullptr || !core::canShowTabIndex(score->model, index))
        return;

    auto next = view;
    next.notationOverrides = core::withNotationOverride(
        score->model, view.notationOverrides, index, mode,
        core::defaultNotationFor(score->model.tracks[static_cast<std::size_t>(index)]));
    changeView(next, false);
}

std::vector<TrackChoice> PluginEditor::buildTrackChoices() const
{
    std::vector<TrackChoice> choices;
    if (score == nullptr)
        return choices;

    const auto& tracks = score->model.tracks;
    choices.reserve(tracks.size());
    for (std::size_t i = 0; i < tracks.size(); ++i)
    {
        // The name comes from the score file: the same allowlist as every other text from outside, and short.
        auto name = core::safeExternalText(juce::String::fromUTF8(tracks[i].name.c_str()), kMaxTrackNameCodePoints);
        if (name.trim().isEmpty())
            name = "(unnamed)";
        choices.push_back({juce::String(static_cast<int>(i) + 1) + ". " + name, core::isDrawableTrack(tracks[i]),
                           core::canShowTab(tracks[i])});
    }
    return choices;
}

void PluginEditor::changeView(const core::ViewState& requested, bool debounceLayout)
{
    const auto next = core::sanitizedView(requested);
    if (next == view)
        return;

    // The layout changes with the zoom, the track and the view mode (the pinned header only changes what is drawn on top).
    const bool pageChanges = next.zoom != view.zoom || next.trackIndex != view.trackIndex ||
                             next.trackName != view.trackName || next.shownTracks != view.shownTracks ||
                             next.layoutMode != view.layoutMode || next.notationOverrides != view.notationOverrides;
    view = next;
    applyViewToControls();
    processor.setViewState(view); // keeps it for the saved state and tells the host that the project changed
    if (pageChanges)
        requestLayout(debounceLayout);
}

void PluginEditor::chooseTrack(int index)
{
    if (score == nullptr || !core::isDrawableTrackIndex(score->model, index))
        return;

    // "Show only this track": one track, in the one-track form of the view.
    auto next = view;
    next.shownTracks.clear();
    next.trackIndex = index;
    next.trackName = core::trackNameForState(score->model, index);
    changeView(next, false);
}

void PluginEditor::toggleTrack(int index, bool on)
{
    if (score == nullptr)
        return;
    const auto shown = core::toggleShownTrack(score->model, resolvedTracks, index, on);
    if (shown == resolvedTracks)
        return;

    // The view keeps the shown tracks in the order of the score; with one track it is
    // the one-track form (see ViewState).
    auto next = view;
    next.shownTracks.clear();
    if (shown.size() >= 2)
        for (const int track : shown)
            next.shownTracks.push_back({track, core::trackNameForState(score->model, track)});
    next.trackIndex = shown.front();
    next.trackName = core::trackNameForState(score->model, shown.front());
    changeView(next, true); // ticks in a row lay the page out once at the end
}

void PluginEditor::stepZoom(int steps)
{
    double zoom = view.zoom;
    for (int i = 0; i < std::abs(steps); ++i)
        if (const auto stepped = core::steppedZoom(zoom, steps > 0 ? 1 : -1))
            zoom = *stepped;

    if (zoom == view.zoom)
        return;
    auto next = view;
    next.zoom = zoom;
    changeView(next, true); // a wheel sends a burst of steps: lay the page out once at the end
}

void PluginEditor::requestLayout(bool debounce)
{
    if (score == nullptr)
    {
        layoutService.clear();
        return;
    }

    const int width = scoreView.getLayoutWidth();
    if (width < 50)
        return; // the view has not been sized yet; its first resize asks again

    core::LayoutSettings layoutSettings;
    const auto shown = core::resolveShownTracks(score->model, view.shownTracks, view.trackIndex, view.trackName);
    layoutSettings.zoom = core::clampViewZoom(view.zoom);
    layoutSettings.availableWidth = static_cast<double>(width);
    layoutSettings.mode = view.layoutMode;
    if (shown.size() >= 2)
    {
        // Several tracks: the list, each in its effective notation (a track without tablature is Standard already, so
        // that equal choices are equal cache keys).
        layoutSettings.tracks = core::trackViewsFor(score->model, shown, view.notationOverrides);
    }
    else
    {
        // One track stays in the form that it always had (trackIndex and notation).
        layoutSettings.trackIndex = shown.front();
        layoutSettings.notation = core::effectiveNotation(score->model, view.notationOverrides, layoutSettings.trackIndex);
    }
    // A row does not depend on the width of the window: normalised, so that resizing it does not lay the row out again.
    layoutSettings = layoutSettings.normalized();

    // While a page is on screen a burst of resizes is collapsed into one layout; a first layout starts at once, and so
    // does the one for the practice panel (design 6.3).
    layoutService.request(score, layoutSettings, fonts.metrics(),
                          debounce && !layoutImmediate && layoutService.getResult() != nullptr);
}

core::EditorChrome PluginEditor::sizeChrome() const
{
    core::EditorChrome chrome;
    chrome.toolbarHeight = kToolbarHeight;
    chrome.statusBarHeight = StatusBar::kHeight;
    chrome.infoHeight = kInfoHeight;
    chrome.infoVisible = infoShown;
    chrome.fallbackScoreHeight = kFallbackScoreHeight;
    // A row is scrolled horizontally: its scroll bar takes room below it, and the row cannot be scrolled vertically.
    if (layout != nullptr && layout->mode == core::LayoutMode::Horizontal)
        chrome.scoreMargin += ScoreView::kScrollBarThickness;
    return chrome;
}

std::optional<double> PluginEditor::systemHeight() const
{
    if (layout != nullptr && !layout->systems.empty())
        // The height of the tallest system at 100%: a system is as high as the zoom makes it, so the window does not
        // have to grow when the user zooms in (it is only as high as one system at its natural size).
        return static_cast<double>(layout->tallestSystemHeight()) / std::max(layout->zoom, core::LayoutSettings::kMinZoom);
    return std::nullopt;
}

void PluginEditor::updateSizeLimits()
{
    // The height depends on the layout only through the height of the TALLEST system (systems that use
    // more rows above or below the staff are taller). A new width can regroup the bars and change it, but
    // the layout depends on the width only, never on the height: a change of the minimum height resizes
    // the editor at most once and asks for no new layout, so the layout and the size cannot chase each other.
    const int minimum = core::minimumEditorHeight(sizeChrome(), systemHeight());
    if (minimum == appliedMinHeight)
        return;
    appliedMinHeight = minimum;
    InternalResize internal(*this, true); // setResizeLimits and setSize resize the editor from inside
    setResizeLimits(kMinWidth, minimum, kMaxWidth, kMaxHeight);

    // The editor never stays below its minimum: a host window that follows the editor grows with it.
    if (getHeight() > 0 && getHeight() < minimum)
        setSize(getWidth(), minimum);
}

void PluginEditor::applyLayout()
{
    const auto result = layoutService.getResult();
    if (result != nullptr && layoutService.getScore() == score)
    {
        layoutStatus = result->status;
        layout = result->ok() ? result : nullptr;
    }
    else
    {
        layoutStatus.reset();
        layout.reset();
    }
    scoreView.setLayout(layout);
    // A keep-place request of the practice panel that no new page answered (the layout failed, or was the one shown).
    if (!layoutService.isBusy())
        scoreView.cancelKeepPlace();
    updatePlaceholder();
    updateSizeLimits();
}

juce::String PluginEditor::layoutNotice() const
{
    if (layoutService.hasFailed() && layout != nullptr)
        return "Layout failed (out of memory); showing the previous page";
    if (layout != nullptr && !layout->truncated && layout->decorationsDropped)
        return "Some marks of very dense bars were left out (size limit)"; // every bar and note is there
    if (layout == nullptr || !layout->truncated || layout->systems.empty() || layout->systems.back().bars.empty())
        return {};

    const auto shown = layout->systems.back().bars.back().masterBarIndex + 1;
    const auto total = score != nullptr ? static_cast<int>(score->model.masterBars.size()) : shown;
    if (shown >= total)
        return "Dense bars were cut short (size limit)"; // every bar is there, but some lost onsets
    return "Only bars 1-" + juce::String(shown) + " of " + juce::String(total) + " are shown (size limit)";
}

void PluginEditor::updatePlaceholder()
{
    if (layout != nullptr)
        return; // the page is shown instead

    if (score == nullptr)
    {
        if (loading)
            scoreView.setPlaceholder("Loading" + ellipsis(), {}, Tone::Neutral);
        else if (loadError.isNotEmpty())
            scoreView.setPlaceholder("The score could not be opened", loadError, Tone::Error);
        else if (pendingNetworkPath.isNotEmpty())
            scoreView.setPlaceholder("The saved score is on a network location",
                                     pendingNetworkPathText +
                                         (isStandalone
                                              ? juce::String("\n\nPress Open (the folder button) to open it. It is never "
                                                             "opened automatically.")
                                              : juce::String("\n\nPress \"Load from network\" to open it. It is never opened "
                                                             "automatically.")),
                                     Tone::Warning);
        else
            scoreView.setPlaceholder("No score", "Press Open (the folder button) or drop a .gp file here.",
                                     Tone::Neutral);
        return;
    }

    if (!layoutStatus)
    {
        if (layoutService.hasFailed())
            scoreView.setPlaceholder("The score could not be laid out",
                                     "The computer ran out of memory. Open the score again or enlarge the window.",
                                     Tone::Error);
        else
            scoreView.setPlaceholder("Laying out" + ellipsis(), {}, Tone::Neutral);
        return;
    }
    switch (*layoutStatus)
    {
    case core::LayoutStatus::UnsupportedTrack:
        scoreView.setPlaceholder("No notation to show",
                                 "No track in this score has a staff to show (tracks without a staff are not supported).",
                                 Tone::Warning);
        break;
    case core::LayoutStatus::InvalidTrack:
    case core::LayoutStatus::EmptyScore:
        scoreView.setPlaceholder("Nothing to show", "The score has no bars or no track.", Tone::Warning);
        break;
    case core::LayoutStatus::Ok:
        break;
    }
}

void PluginEditor::updateSettings(const core::SyncSettings& next)
{
    // Show the change at once; the processor echoes it back asynchronously. In the standalone app a new playback
    // order keeps the position (the start of the current bar's first pass in the new order).
    if (isStandalone && score != nullptr && next.expandRepeats != settings.expandRepeats)
        rebaseStandalone([&] { settings = next; }, true);
    else
        settings = next;
    processor.setSyncSettings(next);
    updateBarNumberField();
}

void PluginEditor::timeSignatureForBars(int& numerator, int& denominator) const
{
    numerator = 4;
    denominator = 4;
    if (haveTransport && core::barLengthPpq(transport.timeSigNum, transport.timeSigDen))
    {
        numerator = transport.timeSigNum;
        denominator = transport.timeSigDen;
    }
    else if (score != nullptr && !score->model.masterBars.empty())
    {
        // No usable DAW time signature: fall back to the first bar of the score.
        const auto& timeSig = score->model.masterBars.front().timeSig;
        if (core::barLengthPpq(timeSig.numerator, timeSig.denominator))
        {
            numerator = timeSig.numerator;
            denominator = timeSig.denominator;
        }
    }
}

void PluginEditor::updateBarNumberField()
{
    int numerator = 4;
    int denominator = 4;
    timeSignatureForBars(numerator, denominator);
    if (const auto length = core::barLengthPpq(numerator, denominator))
        controlPanel.setBarNumberText(formatBarNumber(settings.anchorDawPpq / *length + 1.0));
}

void PluginEditor::setAnchor(double anchorDawPpq)
{
    auto next = settings;
    next.anchorDawPpq = anchorDawPpq;
    updateSettings(next);
}

void PluginEditor::setCurrentBarAsOne()
{
    releaseKeyboardFocus();

    core::TransportState latest;
    if (!processor.getTransportSnapshot().tryRead(latest))
    {
        if (!haveTransport)
        {
            controlPanel.setFeedback("No DAW transport data yet.", true);
            return;
        }
        latest = transport;
    }

    const auto anchor = core::anchorFromCurrentBar(latest);
    if (!anchor)
    {
        controlPanel.setFeedback("The host gives no usable position.", true);
        return;
    }

    setAnchor(*anchor);
    const auto length = core::barLengthPpq(latest.timeSigNum, latest.timeSigDen).value_or(4.0);
    controlPanel.setFeedback("Score bar 1 = DAW bar " + formatBarNumber(*anchor / length + 1.0) + " (" +
                                 juce::String(*anchor, 3) + " PPQ)",
                             false);
}

void PluginEditor::applyDawBarNumber(int barNumber)
{
    int numerator = 4;
    int denominator = 4;
    timeSignatureForBars(numerator, denominator);

    const auto anchor = core::anchorFromDawBarNumber(barNumber, numerator, denominator);
    if (!anchor)
    {
        controlPanel.setFeedback("That bar number is out of range.", true);
        return;
    }

    setAnchor(*anchor);
    controlPanel.setFeedback("Score bar 1 = DAW bar " + juce::String(barNumber) + " (" + juce::String(*anchor, 3) +
                                 " PPQ, assuming " + formatTimeSignature(numerator, denominator) + ")",
                             false);
}

// ------------------------------------------------------------------------------------------------
// Standalone transport
// ------------------------------------------------------------------------------------------------

const core::TempoMap& PluginEditor::activeTempoMap() const
{
    if (standaloneSettings.tempoMode == core::TempoMode::Manual)
        return manualTempoMap;
    if (score != nullptr)
        return score->tempoMap(settings.expandRepeats);
    return fallbackTempoMap;
}

double PluginEditor::currentScorePpq() const
{
    const auto& map = activeTempoMap();
    if (pendingSeek)
        return map.secondsToPpq(pendingSeek->seconds);
    if (haveLiveSeconds)
        return map.secondsToPpq(liveSeconds);
    return 0.0;
}

std::optional<core::ScorePosition> PluginEditor::mapStandalonePpq(double scorePpq) const
{
    if (score == nullptr)
        return std::nullopt;
    // The DAW anchor means nothing here: the score starts at the start of the internal transport (the transport position is a
    // timeline position, so the anchor is where the timeline puts bar 1).
    const auto& timeline = score->timeline(settings.expandRepeats);
    auto standaloneSync = settings;
    standaloneSync.anchorDawPpq = timeline.barOnePpq();
    const core::SyncMapper mapper(timeline, score->model, standaloneSync);
    const auto mapped = mapper.map(scorePpq);
    if (mapped.status == core::SyncStatus::NoScore)
        return std::nullopt;
    return mapped;
}

void PluginEditor::seekToPpq(double scorePpq, std::optional<bool> play)
{
    const double seconds = std::clamp(activeTempoMap().ppqToSeconds(scorePpq), 0.0, core::kMaxStandaloneSeconds);
    auto& transportControl = processor.getStandaloneTransport();
    const bool playing = play.value_or(transportControl.command().playing);
    const auto generation = transportControl.seekAndSetPlaying(seconds, playing);

    // Show the target until the audio thread reports that it has applied the seek (see tickStandalone).
    pendingSeek = core::PendingSeek{generation, seconds};
    liveSeconds = seconds;
    haveLiveSeconds = true;
    estimator.reset();
}

void PluginEditor::rebaseStandalone(const std::function<void()>& change, bool timelineChanges)
{
    std::optional<core::RebaseOrigin> origin;
    if (haveLiveSeconds || pendingSeek)
    {
        const double oldPpq = currentScorePpq();
        origin = core::rebaseOrigin(oldPpq, mapStandalonePpq(oldPpq));
    }

    change();

    std::optional<double> target;
    if (origin)
    {
        static const core::PlaybackTimeline kNoTimeline;
        const auto& newTimeline = score != nullptr ? score->timeline(settings.expandRepeats) : kNoTimeline;
        target = core::rebaseTargetPpq(*origin, timelineChanges, newTimeline);
    }

    // The metronome gets the clicks of the new playback order or tempo base first (the transport its repeat range),
    // and waits for the seek below.
    publishSchedule(target.has_value());
    if (target)
    {
        // A seek ends a count-in; one that was running when the time base changed starts again at the new place.
        const bool countingIn =
            haveTransport && transport.countingIn && processor.getStandaloneTransport().command().playing;
        if (!(countingIn && activePractice().countIn && startWithCountIn(*target)))
            seekToPpq(*target);
    }
}

void PluginEditor::publishMetronome(bool seekFollows)
{
    if (!isStandalone)
        return;
    auto& transportControl = processor.getStandaloneTransport();
    const auto validFrom = core::scheduleValidFromGeneration(seekFollows, transportControl.command().seekGeneration);

    core::ClickSource source;
    if (score != nullptr)
    {
        const auto& schedule = score->clickSchedule(settings.expandRepeats);
        source.owner = score; // keeps the array alive; the metronome retires it safely when it is replaced
        source.data = schedule.clicks.data();
        source.size = schedule.clicks.size();
        // The limited mode: no clicks from the end of the free bars on.
        if (const auto limit = trialLimitPpqNow())
        {
            const auto end = std::lower_bound(schedule.clicks.begin(), schedule.clicks.end(),
                                              *limit - kTrialLimitEpsilonPpq,
                                              [](const core::ClickPoint& click, double ppq) { return click.ppq < ppq; });
            source.size = static_cast<std::size_t>(end - schedule.clicks.begin());
        }
    }
    processor.getStandaloneMetronome().setSchedule(std::move(source),
                                                   standaloneSettings.tempoMode == core::TempoMode::Manual,
                                                   standaloneSettings.manualBpm, validFrom);
}

void PluginEditor::publishLoop(bool seekFollows)
{
    if (!isStandalone)
        return;
    auto& transportControl = processor.getStandaloneTransport();
    const auto validFrom = core::scheduleValidFromGeneration(seekFollows, transportControl.command().seekGeneration);

    // The settings that take effect: after the trial no repeat, no bar range and no count-in (the saved ones stay).
    const auto active = activePractice();
    // The bar range in the current playback order (it follows Expand repeats: the same bar numbers, placed again).
    rangePlacement.reset();
    if (score != nullptr && active.repeatsBars())
        if (const auto bars = currentBarRange())
            rangePlacement = core::placeBarRange(score->timeline(settings.expandRepeats), *bars);

    std::optional<core::RepeatRangePpq> range;
    if (active.repeat && score != nullptr)
    {
        std::optional<core::RepeatRangePpq> wanted;
        if (active.repeatsBars())
        {
            if (rangePlacement)
                wanted = rangePlacement->ppq;
        }
        else
        {
            wanted = core::wholeSongRepeatRange(score->timeline(settings.expandRepeats));
        }
        // The limited mode decides by position: a range past the free bars does not repeat (the transport stops at the
        // limit with the notice, as without repeat). A chosen bar range is kept within them (chooseBars).
        if (wanted)
            range = core::repeatRangeWithinLimit(*wanted, trialLimitPpqNow());
    }
    sentLoop = core::loopForRange(range, activeTempoMap(), validFrom);
    // "Before every pass": the count-in of the bar the range starts in, without the missing beats of a pickup (the play
    // head waits at the start of the range, which holds them).
    if (sentLoop.enabled && range && active.countIn && active.countInEveryPass)
        if (const auto plan = core::planCountIn(score->timeline(settings.expandRepeats), score->model, activeTempoMap(),
                                                range->startPpq, active.countInBars, false))
            sentLoop.passCountIn = plan->countIn;
    transportControl.setLoop(sentLoop);
    refreshPracticeViews();
    reconcileTrainer();
}

core::AudioConditions PluginEditor::audioConditions() const
{
    core::AudioConditions conditions;
    // After the trial the audio track does not play (it is not even decoded: see PluginProcessor::refreshAudioTrack).
    conditions.enabled = sentAudioSettings.enabled && !practiceLocked();
    conditions.tempoFromScore = standaloneSettings.tempoMode == core::TempoMode::Score;
    conditions.expandRepeats = settings.expandRepeats;
    conditions.aligned = score != nullptr && score->audioSyncMap(true).audioAligned();
    return conditions;
}

double PluginEditor::audioRateShown() const
{
    return processor.getAudioTrack().buffer().stretch != nullptr ? effectiveRate() : 1.0;
}

void PluginEditor::publishAudio(bool seekFollows)
{
    if (!isStandalone)
        return;
    auto& transportControl = processor.getStandaloneTransport();
    sentAudioSettings = processor.getAudioTrackSettings();

    core::AudioTrackMapping mapping;
    mapping.validFromSeekGeneration =
        core::scheduleValidFromGeneration(seekFollows, transportControl.command().seekGeneration);
    mapping.gain = core::audioTrackGain(sentAudioSettings.volume);
    if (score != nullptr)
    {
        mapping.scoreToken = score->loadId;
        mapping.offsetSeconds = score->audioSyncMap(true).audioOffsetSeconds();
        // Any speed plays (time-stretched); the audio thread follows the rate of the transport, so a change of the rate
        // needs no new mapping.
        mapping.playable = core::audioBlocker(audioConditions()) == core::AudioBlocker::None;
        // The limited mode: no audio from the end of the free bars on (the transport stops there, a tick late).
        if (const auto limit = trialLimitPpqNow())
            mapping.endSeconds = score->tempoMap(true).ppqToSeconds(*limit);
    }
    processor.getAudioTrack().setMapping(mapping);
}

void PluginEditor::publishSchedule(bool seekFollows)
{
    publishMetronome(seekFollows);
    publishLoop(seekFollows);
    publishAudio(seekFollows);
}

void PluginEditor::setRepeatEnabled(bool enabled)
{
    if (practiceLocked())
    {
        // The toolbar button is dimmed after the trial; until the records are read it only looks usable. Either way
        // the saved setting stays as it is.
        showPracticeLockedNotice(core::license::PracticeFeature::Repeat);
        refreshPracticeViews();
        return;
    }
    auto next = practice;
    next.repeat = enabled;
    applyPractice(next);
}

void PluginEditor::applyPractice(const core::PracticeSettings& requested)
{
    if (!isStandalone)
        return;
    auto next = core::sanitizedPractice(requested);
    // The trainer runs on top of repeat: switching it on switches repeat on, switching repeat off stops it.
    if (next.trainer && !practice.trainer)
        next.repeat = true;
    if (!next.repeat)
        next.trainer = false;
    if (next == practice)
    {
        refreshPracticeViews(); // a control may show something else (a radio button that was clicked)
        return;
    }
    const bool rangeChanged = next.repeat != practice.repeat || next.rangeMode != practice.rangeMode ||
                              next.hasBars != practice.hasBars || next.fromBar != practice.fromBar ||
                              next.toBar != practice.toBar;
    const bool trainerSettingsChanged = next.trainerFrom != practice.trainerFrom || next.trainerTo != practice.trainerTo ||
                                        next.trainerStep != practice.trainerStep ||
                                        next.trainerEvery != practice.trainerEvery ||
                                        next.trainerStopAtEnd != practice.trainerStopAtEnd;
    const bool trainerToggled = next.trainer != practice.trainer;
    if (rangeChanged)
        passBaseWrapCount = transport.wrapCount;
    practice = next;
    publishLoop(false); // takes effect at once, also while playing; starts or stops the trainer as needed
    // A new range, or new settings, start the trainer's passes again (design 3.4). Switching it on starts it in
    // reconcileTrainer() (from publishLoop).
    if (trainerRunning && !trainerToggled && (trainerSettingsChanged || rangeChanged))
        restartTrainerForNewSettings();
    refreshTrainerViews();
    processor.setPracticeSettings(practice);
}

void PluginEditor::setPracticePanelShown(bool shown, bool store)
{
    if (!isStandalone)
        return;
    if (store && isStandalone && !licenseEvaluated)
    {
        // The first moment at the start, before the license records are read: the panel would not show yet, so the
        // press changes nothing (it must not save a state that nobody saw).
        refreshPracticeViews();
        return;
    }
    if (store && practiceLocked())
    {
        // The Practice button after the trial: the card instead of the panel, and nothing is saved (standalone polish
        // 2.8). The button toggles the card.
        setPracticeLockedCardOpen(!practiceLockedCard.isOpen());
        refreshPracticeViews();
        return;
    }
    if (practice.panelShown != shown)
    {
        const bool wasVisible = practicePanelVisible();
        practice.panelShown = shown;
        if (practicePanelVisible() != wasVisible)
            relayoutForPracticePanel();
        if (store)
            processor.setPracticeSettings(practice);
    }
    refreshPracticeViews();
}

void PluginEditor::relayoutForPracticePanel()
{
    // Design 6.3: the page is laid out again for the new width at once (no debounce; the layouts of recent widths are
    // kept, see LayoutService), the old page stays until then, and the place on screen is kept: the cursor's bar while
    // auto-scroll follows it, else the bar at the top (see placeToKeepOnRelayout).
    scoreView.keepPlaceOnNextLayout(placeToKeepOnRelayout());
    {
        const juce::ScopedValueSetter<bool> immediate(layoutImmediate, true);
        InternalResize internal(*this, true); // our own relayout: not a size to save
        resized();
    }
    cancelKeepPlaceIfNoNewPage();
}

void PluginEditor::setPracticeLockedCardOpen(bool open)
{
    if (!open || !practiceLockAnnounced())
    {
        practiceLockedCard.close();
        return;
    }
    // Below the Practice button, its right edge under the button's (mock-trial.png), within the editor.
    const auto button = getLocalArea(&controlPanel, controlPanel.getPracticeButton().getBounds());
    practiceLockedCard.open({button.getRight(), button.getBottom() + 4}, getLocalBounds().reduced(4));
}

void PluginEditor::showPracticeLockedNotice(core::license::PracticeFeature feature)
{
    // Until the records are read the lock only waits: say so instead of "the trial has ended".
    flashNotice(licenseEvaluated ? juce::String(core::license::lockedFeatureNotice(feature))
                                 : juce::String(kCheckingLicenseText));
}

void PluginEditor::flashNotice(const juce::String& text)
{
    flashText = text;
    flashUntilNs = steadyNowNs() + kFlashNoticeNs;
}

bool PluginEditor::hasEmbeddedAudio(const core::LoadedScore& loadedScore)
{
    // The same test as AudioTrackService::request() before it decodes (a local track whose audio is in the file).
    const auto& backing = loadedScore.model.backingTrack;
    return backing && backing->source == core::BackingTrackSource::Local && !backing->embeddedFilePath.empty() &&
           (loadedScore.fileBytes != nullptr || loadedScore.file != juce::File());
}

void PluginEditor::practiceLockChanged()
{
    if (!isStandalone)
        return;
    const bool locked = practiceLocked();
    if (locked)
    {
        // A count-in that runs ends at once: a seek to where playing goes on (a seek ends a count-in). Playing goes
        // on without repeat and stops at the end of the free bars, as without a license.
        const auto& command = processor.getStandaloneTransport().command();
        if (haveTransport && transport.countingIn && command.playing)
            seekToPpq(currentScorePpq(), true);
        // The lock began with a file open (the license records were read after it, or the license went): its audio
        // stays silent from now on.
        if (score != nullptr && hasEmbeddedAudio(*score))
            flashNotice(core::license::kAudioTrackLockedNotice);
    }
    else
    {
        setPracticeLockedCardOpen(false);
    }
    controlPanel.setPracticeLocked(practiceLockAnnounced());
    // The loop, the clicks and the audio follow the lock (publishSchedule in refreshLicense); the trainer follows the
    // loop. The panel's visibility is handled by the caller.
    reconcileTrainer();
    refreshPracticeViews();
}

void PluginEditor::chooseBars(int first, int last, bool turnRepeatOn)
{
    if (!isStandalone || score == nullptr || score->model.masterBars.empty())
        return;
    if (practiceLocked())
    {
        // After the trial a drag on the score only seeks (as a click), and the markers, [ ] and Shift + click do
        // nothing.
        showPracticeLockedNotice(core::license::PracticeFeature::BarRange);
        return;
    }
    const int count = static_cast<int>(score->model.masterBars.size());
    core::BarRange range{juce::jlimit(0, count - 1, std::min(first, last)), juce::jlimit(0, count - 1, std::max(first, last))};

    // The limited mode: the range ends within the free bars (design 5), with a word about it.
    if (limitsApply())
    {
        const auto& timeline = score->timeline(settings.expandRepeats);
        const auto limited = core::limitBarRange(timeline, range, core::license::trialLimitEntry(timeline, score->model));
        if (limited.clamped)
        {
            range = limited.range;
            controlPanel.setFeedback("The free bars end at bar " +
                                         juce::String(core::printedBarNumber(score->model, range.toIndex)) +
                                         ": the range stops there",
                                     false);
        }
    }

    auto next = practice;
    next.hasBars = true;
    next.fromBar = core::printedBarNumber(score->model, range.fromIndex);
    next.toBar = core::printedBarNumber(score->model, range.toIndex);
    next.rangeMode = core::RepeatRangeMode::Bars;
    if (turnRepeatOn)
        next.repeat = true;
    applyPractice(next);
}

void PluginEditor::setRangeEdgeAtCursor(bool start)
{
    const auto bar = cursorMasterBar();
    if (!bar)
        return;
    auto range = practice.hasBars ? currentBarRange() : std::nullopt;
    if (!range)
        range = core::BarRange{*bar, *bar};
    if (start)
        range = core::BarRange{*bar, std::max(*bar, range->toIndex)};
    else
        range = core::BarRange{std::min(*bar, range->fromIndex), *bar};
    chooseBars(range->fromIndex, range->toIndex, true);
}

std::optional<core::BarRange> PluginEditor::currentBarRange() const
{
    if (score == nullptr || !practice.hasBars)
        return std::nullopt;
    return core::barRangeFromPrinted(score->model, practice.fromBar, practice.toBar);
}

std::optional<int> PluginEditor::cursorMasterBar() const
{
    if (score == nullptr)
        return std::nullopt;
    if (const auto position = mapStandalonePpq(haveDisplayPpq ? displayPpq : currentScorePpq()))
        return position->masterBarIndex;
    return std::nullopt;
}

void PluginEditor::refreshPracticeViews()
{
    if (!isStandalone)
        return;
    const auto active = activePractice();
    controlPanel.setPracticeLocked(practiceLockAnnounced()); // dimmed only once the records are read (no flash)
    scoreView.setRangeLocked(practiceLocked());
    // Until the records are read the toggles show what is saved (the lock that waits for them takes effect silently, so
    // a licensed user sees no flicker); then they show what takes effect.
    const auto& shown = licenseEvaluated ? active : practice;
    controlPanel.setRepeat(shown.repeat);
    controlPanel.setCountIn(shown.countIn);
    controlPanel.setPracticeShown(practicePanelVisible());
    juce::String tooltip;
    if (rangePlacement)
        tooltip = "Entries " + juce::String(static_cast<juce::int64>(rangePlacement->startEntry) + 1) +
                  juce::String::fromUTF8("\xe2\x80\x93") +
                  juce::String(static_cast<juce::int64>(rangePlacement->endEntry) + 1) + " of the playback order";
    practicePanel.setPractice(practice, score != nullptr, tooltip);
    refreshAudioPanel();
    std::optional<RangeBand> band; // none after the trial: no bar range is used then
    if (shown.repeatsBars())
        if (const auto range = currentBarRange())
            band = RangeBand{range->fromIndex, range->toIndex, shown.repeat};
    scoreView.setRangeBand(band);
}

void PluginEditor::refreshAudioPanel()
{
    if (!isStandalone)
        return;
    AudioTrackView audioView;
    audioView.settings = processor.getAudioTrackSettings();
    if (score == nullptr)
        audioView.state = "No score";
    else if (auto* audioService = processor.getAudioTrackService())
    {
        const auto text = core::audioPanelText(audioService->status(), core::audioBlocker(audioConditions()),
                                               score->audioSyncMap(true).points().size(), audioRateShown());
        audioView.available = text.available;
        audioView.playable = text.playable;
        audioView.format = juce::String::fromUTF8(text.format.c_str());
        audioView.state = juce::String::fromUTF8(text.state.c_str());
        audioView.warning = text.warning;
    }
    practicePanel.setAudioTrack(audioView);
}

void PluginEditor::setAudioTrackSettingsFromPanel(const core::AudioTrackSettings& next)
{
    processor.setAudioTrackSettings(next);
    if (processor.getAudioTrackSettings() != sentAudioSettings)
        publishAudio(false); // at once, also while playing (the change message would do it a moment later)
    refreshAudioPanel();
}

int PluginEditor::currentPass() const
{
    const auto wraps = transport.wrapCount >= passBaseWrapCount ? transport.wrapCount - passBaseWrapCount : 0;
    return static_cast<int>(std::min<std::uint64_t>(wraps, 999999)) + 1;
}

juce::String PluginEditor::repeatStatusText() const
{
    if (!isStandalone || !activePractice().repeat || score == nullptr)
        return {};
    juce::String text = "Repeat whole song";
    if (practice.repeatsBars())
        if (const auto range = currentBarRange()) // the numbers as they lie on this score (rounded to its bars)
            text = "Repeat bars " + juce::String(core::printedBarNumber(score->model, range->fromIndex)) +
                   juce::String::fromUTF8("\xe2\x80\x93") +
                   juce::String(core::printedBarNumber(score->model, range->toIndex));
    if (sentLoop.enabled && trainerRunning && trainerPass >= 1)
        text << juce::String::fromUTF8(" \xc2\xb7 Pass ") << trainerPass << juce::String::fromUTF8(" \xc2\xb7 ")
             << juce::roundToInt(trainerRate * 100.0) << "%";
    else if (sentLoop.enabled)
        text << juce::String::fromUTF8(" \xc2\xb7 Pass ") << currentPass();
    else if (licenseLimited)
        text << ": stops at the end of the free bars";
    return text;
}

void PluginEditor::applyStandaloneSettings(const core::StandaloneSettings& requested, bool store)
{
    const auto next = core::sanitizedStandalone(requested);
    const auto previous = standaloneSettings;
    if (next == previous)
        return;

    // A new tempo mode, or a new manual tempo while it is in use, changes the seconds of every position.
    const bool timeBaseChanges = next.tempoMode != previous.tempoMode ||
                                 (next.tempoMode == core::TempoMode::Manual && next.manualBpm != previous.manualBpm);
    const auto apply = [&]
    {
        standaloneSettings = next;
        if (next.manualBpm != previous.manualBpm)
            manualTempoMap = core::TempoMap::constant(next.manualBpm);
    };
    if (timeBaseChanges)
        rebaseStandalone(apply, false);
    else
        apply();

    if (next.rate != previous.rate && !trainerRunning) // the trainer has the speed while it runs
        processor.getStandaloneTransport().setRate(next.rate);
    controlPanel.setStandaloneSettings(next);
    if (store)
        processor.setStandaloneSettings(next);
}

void PluginEditor::togglePlayPause()
{
    if (!isStandalone || score == nullptr || score->timeline(settings.expandRepeats).empty())
        return;

    auto& transportControl = processor.getStandaloneTransport();
    if (transportControl.command().playing)
    {
        transportControl.setPlaying(false);
        return;
    }

    // The trainer stopped at its end ("Stop"): playing again starts it again from its first speed.
    if (trainerFinished && trainerShouldRun())
        startTrainer();
    const double here = currentScorePpq();
    // Where playing starts when it is not here: in the repeat range of bars (from outside it, at its start: owner's
    // request of 2026-11-28; the range lies within the free bars), or at the start when the score has run out.
    std::optional<double> jump;
    const auto active = activePractice();
    if (active.repeat && active.repeatsBars() && rangePlacement && sentLoop.enabled)
    {
        const double start = core::repeatPlayStartPpq(rangePlacement->ppq, here, core::kBoundaryEpsilonPpq);
        if (start != here)
            jump = start;
    }
    else if (const auto position = mapStandalonePpq(here); position && position->status == core::SyncStatus::AfterEnd)
    {
        jump = 0.0;
    }
    // The limited mode plays the free bars only: from the limit on, the notice instead of playing. (A jump always goes
    // below the limit: the range repeats only when it ends within the free bars, and 0 is the start.)
    if (const auto limit = trialLimitPpqNow(); !jump && limit && here >= *limit - kTrialLimitEpsilonPpq)
    {
        standaloneLimitHit = true;
        return;
    }
    standaloneLimitHit = false;
    if (jump)
    {
        passBaseWrapCount = transport.wrapCount;
        scoreView.resumeAutoScroll(true); // the start of the range may be off screen
    }
    // The count-in starts at the head of the bar that playing starts in (owner's decision Q8): the start of the range
    // after a jump.
    if (active.countIn && startWithCountIn(jump.value_or(here)))
        return;
    if (jump)
    {
        seekToPpq(*jump, true);
        displayPpq = *jump;
        haveDisplayPpq = true;
        return;
    }
    transportControl.setPlaying(true);
}

bool PluginEditor::startWithCountIn(double fromPpq)
{
    if (score == nullptr)
        return false;
    const auto plan = core::planCountIn(score->timeline(settings.expandRepeats), score->model, activeTempoMap(), fromPpq,
                                        practice.countInBars, true);
    if (!plan || !core::isUsableCountIn(plan->countIn))
        return false;
    const double seconds = std::clamp(activeTempoMap().ppqToSeconds(plan->startPpq), 0.0, core::kMaxStandaloneSeconds);
    const auto generation = processor.getStandaloneTransport().startWithCountIn(seconds, plan->countIn);
    // Shown at the start of the bar until the audio thread reports the seek (see tickStandalone).
    pendingSeek = core::PendingSeek{generation, seconds};
    liveSeconds = seconds;
    haveLiveSeconds = true;
    estimator.reset();
    displayPpq = plan->startPpq;
    haveDisplayPpq = true;
    return true;
}

void PluginEditor::updateCountIn(std::int64_t nowNs)
{
    countInStatusText.clear();
    const bool running = haveTransport && transport.hasSeconds && transport.countingIn && !pendingSeek &&
                         staleSeconds <= kStaleAfterSeconds && processor.getStandaloneTransport().command().playing &&
                         score != nullptr && transport.countInBeats > 0;
    if (running)
    {
        // The beat that is being HEARD: from the start of the block on at the speed of the count-in, the output latency
        // later (the clicks come out of the speakers after it).
        const double secondsPerBeat = transport.countInSecondsPerBeat;
        double beat = transport.countInBeat;
        if (secondsPerBeat > 0.0 && std::isfinite(secondsPerBeat))
        {
            const double elapsed = std::clamp(static_cast<double>(nowNs - transport.wallTimeNs) * 1.0e-9, 0.0, 0.2);
            beat += (elapsed - processor.getOutputLatencySeconds()) / secondsPerBeat;
        }
        const int total = transport.countInBeats;
        const int index = juce::jlimit(0, total - 1, static_cast<int>(std::floor(beat)));
        const int perBar = juce::jmax(1, transport.countInBeatsPerBar);

        juce::String detail;
        int barNumber = 1;
        if (const auto where = mapStandalonePpq(liveScorePpq))
        {
            barNumber = where->barNumber;
            const double rate = effectiveRate();
            detail = "Bar " + juce::String(barNumber) + juce::String::fromUTF8(" \xc2\xb7 ") +
                     formatTimeSignature(where->timeSig.numerator, where->timeSig.denominator) +
                     juce::String::fromUTF8(" \xc2\xb7 ") +
                     juce::String(juce::roundToInt(activeTempoMap().bpmAt(liveScorePpq) * rate)) + " BPM";
            if (std::abs(rate - 1.0) > 1.0e-9)
                detail << " (" << juce::roundToInt(rate * 100.0) << "%)";
        }
        countInOverlay.setContent(index % perBar + 1, detail);
        countInStatusText = "Count-in " + juce::String(index + 1) + " of " + juce::String(total) +
                            juce::String::fromUTF8(" \xc2\xb7 Bar ") + juce::String(barNumber);
    }
    if (countInOverlay.isVisible() != running)
        countInOverlay.setVisible(running);
}

void PluginEditor::returnToStart()
{
    if (!isStandalone)
        return;
    // With a bar range: its start, and from there the start of the song (design 3.1 and 6.5; also while repeat is off,
    // the range is still there). Not into the limited part (a range kept from before the trial ended).
    std::optional<double> rangeStart;
    if (rangePlacement)
    {
        const auto limit = trialLimitPpqNow();
        if (!limit || rangePlacement->ppq.startPpq < *limit - kTrialLimitEpsilonPpq)
            rangeStart = rangePlacement->ppq.startPpq;
    }
    const double target = core::homeTargetPpq(rangeStart, currentScorePpq(), 1.0e-4);
    seekToPpq(target); // the play state stays
    standaloneLimitHit = false;
    passBaseWrapCount = transport.wrapCount;
    displayPpq = target;
    haveDisplayPpq = true;
    scoreView.resumeAutoScroll(true); // the start is usually off screen
}

void PluginEditor::seekToBar(int masterBarIndex)
{
    if (!isStandalone || score == nullptr)
        return;
    const auto start = core::firstOccurrenceStartPpq(score->timeline(settings.expandRepeats), masterBarIndex);
    if (!start)
        return;
    // The limited mode: a bar after the limit can be looked at (scrolled to) but the transport does not go there.
    if (const auto limit = trialLimitPpqNow(); limit && *start >= *limit - kTrialLimitEpsilonPpq)
    {
        standaloneLimitHit = true;
        return;
    }

    seekToPpq(*start); // the play state stays: playing goes on from there, paused stays paused
    standaloneLimitHit = false;
    passBaseWrapCount = transport.wrapCount;
    // The click is an explicit request to look there, so the cursor goes there even while Follow is off (it then
    // stays on that bar).
    displayPpq = *start;
    haveDisplayPpq = true;
    // The page does not move (the bar is on screen); it follows the cursor again from here on.
    scoreView.resumeAutoScroll(false);
}

void PluginEditor::navigateTo(std::optional<double> target)
{
    if (!isStandalone || score == nullptr || !target)
        return;
    // The limited mode: like a click on a bar after the limit, the transport does not go there (the notice says why).
    if (const auto limit = trialLimitPpqNow(); limit && *target >= *limit - kTrialLimitEpsilonPpq)
    {
        standaloneLimitHit = true;
        return;
    }
    seekToPpq(*target); // the play state stays, as for a click on a bar
    standaloneLimitHit = false;
    passBaseWrapCount = transport.wrapCount;
    displayPpq = *target;
    haveDisplayPpq = true;
    // The page follows the cursor again: it moves only when the cursor is off screen.
    scoreView.resumeAutoScroll(false);
}

double PluginEditor::navigationPpq() const
{
    // While playing, the position that is heard and shown (the transport runs the output latency ahead of it), so that
    // the keys act on the bar the cursor is on; a seek that has not been applied yet counts as done.
    if (!pendingSeek && haveLivePpq && processor.getStandaloneTransport().command().playing)
        return liveScorePpq;
    return currentScorePpq();
}

void PluginEditor::stepBar(int direction)
{
    if (!isStandalone || score == nullptr)
        return;
    const auto& timeline = score->timeline(settings.expandRepeats);
    const double here = navigationPpq();
    if (direction > 0)
    {
        navigateTo(core::nextBarTarget(timeline, here));
        return;
    }
    const bool playing = processor.getStandaloneTransport().command().playing;
    navigateTo(core::previousBarTarget(timeline, here, core::headTolerancePpq(score->model, timeline, here, playing)));
}

void PluginEditor::stepSection(int direction)
{
    if (!isStandalone || score == nullptr)
        return;
    const auto& timeline = score->timeline(settings.expandRepeats);
    const double here = navigationPpq();
    const bool playing = processor.getStandaloneTransport().command().playing;
    const auto target =
        direction > 0 ? core::nextSectionTarget(score->model, timeline, here)
                      : core::previousSectionTarget(score->model, timeline, here,
                                                    core::headTolerancePpq(score->model, timeline, here, playing));
    if (target.noSections)
    {
        flashNotice("This score has no sections");
        return;
    }
    navigateTo(target.ppq);
}

void PluginEditor::goToEnd()
{
    if (!isStandalone || score == nullptr)
        return;
    const auto& timeline = score->timeline(settings.expandRepeats);
    const auto rangeEnd = rangePlacement ? std::optional<std::size_t>(rangePlacement->endEntry) : std::nullopt;
    const double here = navigationPpq();
    const bool playing = processor.getStandaloneTransport().command().playing;
    auto target =
        core::endTarget(timeline, rangeEnd, here, core::headTolerancePpq(score->model, timeline, here, playing));
    if (!target)
        return;
    // The limited mode: as far as the last free bar, with the notice of the limit.
    bool clamped = false;
    if (limitsApply())
    {
        const double limited =
            core::endTargetWithinLimit(timeline, *target, core::license::trialLimitEntry(timeline, score->model));
        clamped = limited != *target;
        target = limited;
    }
    navigateTo(target);
    if (clamped)
        standaloneLimitHit = true;
}

void PluginEditor::toggleCountIn()
{
    if (!isStandalone)
        return;
    if (practiceLocked())
    {
        showPracticeLockedNotice(core::license::PracticeFeature::CountIn);
        return;
    }
    auto next = practice;
    next.countIn = !practice.countIn;
    applyPractice(next); // the same as the check box of the panel (a count-in that runs is left alone)
}

void PluginEditor::toggleTrainer()
{
    if (!isStandalone)
        return;
    if (practiceLocked())
    {
        showPracticeLockedNotice(core::license::PracticeFeature::SpeedTrainer);
        return;
    }
    auto next = practice;
    next.trainer = !practice.trainer;
    applyPractice(next); // switching it on switches repeat on (applyPractice), as the check box of the panel does
}

bool PluginEditor::textFieldHasFocus()
{
    return dynamic_cast<juce::TextEditor*>(juce::Component::getCurrentlyFocusedComponent()) != nullptr;
}

void PluginEditor::stopAtEnd()
{
    if (score == nullptr)
        return;
    seekToPpq(score->timeline(settings.expandRepeats).totalLengthPpq(), false);
}

// ------------------------------------------------------------------------------------------------
// License (the limited mode after the trial)
// ------------------------------------------------------------------------------------------------

void PluginEditor::refreshLicense()
{
    const auto snapshot = licenseService->snapshot();
    const bool hadLimits = limitsApply();
    const bool wasLocked = practiceLocked();
    const bool wasEvaluated = licenseEvaluated;
    const bool wasPanelVisible = practicePanelVisible();
    if (snapshot.evaluated)
        logLicense(snapshot.status); // diagnostic log: an E row when the mode changed (nothing when the log is off)
    licenseLimited = snapshot.evaluated && !snapshot.status.unlimited();
    licenseEvaluated = snapshot.evaluated;
    // The records were read: what was awaited is decided (the usual notices follow when they apply), so the waiting
    // notice does not stay up for the rest of its time.
    if (licenseEvaluated && flashText == kCheckingLicenseText)
        flashText.clear();

    const auto badge = snapshot.evaluated ? licenseBadgeText(snapshot.status) : juce::String();
    licenseBadge.setButtonText(badge);
    licenseBadge.setColour(juce::TextButton::textColourOffId, toneColour(licenseBadgeTone(snapshot.status)));
    licenseBadge.setVisible(badge.isNotEmpty());

    LicensePanelModel model;
    model.evaluated = snapshot.evaluated;
    model.recordsRead = snapshot.recordsRead;
    model.status = snapshot.status;
    model.busy = snapshot.busy;
    model.machineId = snapshot.machineId;
    model.message = licenseMessage;
    model.messageTone = licenseMessageTone;
    model.standalone = isStandalone;
    licensePanel.setModel(model);

    aboutOverlay.setStatusLine(snapshot.evaluated ? "License: " + licenseSummary(snapshot.status) : juce::String());

    if (hadLimits != limitsApply())
    {
        standaloneLimitHit = false;
        publishSchedule(false); // the click range, the repeat range and the audio of the standalone app follow the mode
    }
    // The lock began or ended; or the records were read and the lock that waited for them now stands (its notices and
    // dimmed buttons come only now).
    if (wasLocked != practiceLocked() || (!wasEvaluated && licenseEvaluated && practiceLocked()))
        practiceLockChanged();
    if (wasPanelVisible != practicePanelVisible())
        relayoutForPracticePanel(); // the panel waits for the license records, and goes with the lock (and comes back)
    layoutLicenseBadge();
}

void PluginEditor::layoutLicenseBadge()
{
    // The badge covers the right end of the status bar, which leaves that width free. Measured with the font that the
    // button draws with.
    int badgeWidth = 0;
    if (licenseBadge.isVisible())
    {
        const auto font = getLookAndFeel().getTextButtonFont(licenseBadge, StatusBar::kHeight - 8);
        badgeWidth = juce::jmin(statusBar.getWidth() / 3,
                                juce::GlyphArrangement::getStringWidthInt(font, licenseBadge.getButtonText()) + 24);
    }
    licenseBadge.setBounds(statusBar.getBounds().removeFromRight(badgeWidth).reduced(2, 4));
    statusBar.setRightInset(badgeWidth);
}

void PluginEditor::openLicensePanel()
{
    licenseMessage = {};
    refreshLicense();
    licensePanel.open(isStandalone);
}

void PluginEditor::openPurchasePage()
{
    juce::URL(kPurchaseUrl).launchInDefaultBrowser();
}

std::optional<double> PluginEditor::trialLimitPpqNow() const
{
    if (!limitsApply() || score == nullptr)
        return std::nullopt;
    const auto& timeline = score->timeline(settings.expandRepeats);
    const auto limit = core::license::trialLimitEntry(timeline, score->model);
    if (!limit)
        return std::nullopt;
    return core::license::trialLimitPpq(timeline, *limit);
}

void PluginEditor::applyTrialLimitTo(std::optional<core::ScorePosition>& position) const
{
    if (!limitsApply() || !position || score == nullptr)
        return;
    const auto& timeline = score->timeline(settings.expandRepeats);
    if (const auto limit = core::license::trialLimitEntry(timeline, score->model))
        position = core::license::applyTrialLimit(*position, timeline, score->model, *limit);
}

void PluginEditor::tickStandalone(std::int64_t nowNs)
{
    // The seek has taken effect once the audio thread reports its generation (or a later one).
    if (pendingSeek && haveTransport && transport.hasSeconds && core::isSeekApplied(*pendingSeek, transport.seekGeneration))
        pendingSeek.reset();

    // The repeat range that the audio thread applies now (it waits for the seek that a new range was tagged with).
    const bool haveSeconds = haveTransport && transport.hasSeconds;
    const auto activeLoop = haveSeconds && transport.seekGeneration >= sentLoop.validFromSeekGeneration
                                ? sentLoop
                                : core::StandaloneLoop{};
    // The transport reported a position inside the range: it wraps at the end of the range instead of running out.
    const bool loopHolds = core::isUsableLoop(activeLoop, core::kMaxStandaloneSeconds) &&
                           transport.seconds >= activeLoop.startSeconds && transport.seconds < activeLoop.endSeconds;
    if (haveSeconds && transport.wrapCount != seenWrapCount)
    {
        seenWrapCount = transport.wrapCount;
        wrapLoop = activeLoop;
    }

    bool folded = false;
    if (pendingSeek)
    {
        liveSeconds = pendingSeek->seconds;
        haveLiveSeconds = true;
    }
    else if (haveSeconds)
    {
        const double estimate = estimator.update(core::secondsEstimatorInput(transport), nowNs);
        // An estimate that ran past the end of the repeat range goes on at its start, where the audio thread wraps.
        liveSeconds = core::foldIntoLoop(estimate, transport.seconds, activeLoop);
        folded = liveSeconds != estimate;
        haveLiveSeconds = true;
    }

    // The sound of a block comes out of the speakers after the output latency of the audio device, and the click that
    // the user hears is the one to agree with: while playing, the cursor is drawn where the sound is, not where the
    // transport is. Not while stopped or while a seek is pending (the target is shown); never before the place that the
    // playing started from (see core::compensatedSeconds).
    // (A count-in is not playing: the play head waits at the start of the bar, and the cursor with it.)
    const bool playingNow =
        !pendingSeek && haveTransport && transport.hasSeconds && transport.isPlaying && !transport.countingIn;
    if (!playingNow)
        playStartSeconds = liveSeconds; // the last seek target, or where it is paused
    else if (!playingBefore)
        playStartWrapCount = transport.wrapCount; // taken when the playing starts: wraps before a seek do not count
    playingBefore = playingNow;
    // Once the range has wrapped, the floor at the start of the playing no longer applies, and the sound of the end of
    // the range that is still on its way is drawn there (core::compensatedLoopSeconds).
    const bool wrappedSinceStart = playingNow && (folded || transport.wrapCount != playStartWrapCount);
    const double shownSeconds =
        wrappedSinceStart
            ? core::compensatedLoopSeconds(liveSeconds, processor.getOutputLatencySeconds(), transport.rate,
                                           folded ? activeLoop : wrapLoop, core::kMaxStandaloneSeconds)
            : core::compensatedSeconds(liveSeconds, processor.getOutputLatencySeconds(),
                                       playingNow ? transport.rate : 1.0, playingNow, pendingSeek.has_value(),
                                       playStartSeconds);

    if (haveLiveSeconds)
    {
        liveScorePpq = activeTempoMap().secondsToPpq(shownSeconds);
        haveLivePpq = true;
        if (settings.followEnabled || !haveDisplayPpq)
        {
            displayPpq = liveScorePpq;
            haveDisplayPpq = true;
        }
    }

    // Stop at the end of the score. (Not while a seek is pending: the position is not the playing one then. Not while
    // the repeat range holds: the audio thread wraps at its end, which lies within the score and the free bars.)
    if (score != nullptr && haveLivePpq && !pendingSeek && !loopHolds &&
        processor.getStandaloneTransport().command().playing)
    {
        const auto live = mapStandalonePpq(liveScorePpq);
        if (live && live->status == core::SyncStatus::AfterEnd)
            stopAtEnd();
        // The limited mode stops at the end of the free bars (32 played bars), with the notice.
        else if (const auto limit = trialLimitPpqNow(); limit && liveScorePpq >= *limit - kTrialLimitEpsilonPpq)
        {
            standaloneLimitHit = true;
            seekToPpq(*limit - kTrialStopBackPpq, false);
        }
    }

    updateCountIn(nowNs);
    tickTrainer();
    controlPanel.setPlaying(processor.getStandaloneTransport().command().playing);
}

bool PluginEditor::trainerShouldRun() const
{
    const auto active = activePractice();
    return isStandalone && active.trainer && active.repeat && sentLoop.enabled && score != nullptr;
}

void PluginEditor::reconcileTrainer()
{
    if (!isStandalone)
        return;
    if (!activePractice().trainer)
        trainerFinished = false;
    if (trainerShouldRun() && !trainerRunning)
        startTrainer();
    else if (!trainerShouldRun() && trainerRunning)
        stopTrainer();
    refreshTrainerViews();
}

void PluginEditor::startTrainer()
{
    trainerRunning = true;
    trainerFinished = false;
    trainerBaseWrap = transport.wrapCount;
    trainerSeenWrap = transport.wrapCount;
    trainerPass = 1;
    trainerRate = core::trainerRateOfPass(practice, 1);
    processor.getStandaloneTransport().setRate(trainerRate);
    armTrainer();
    refreshTrainerViews();
}

void PluginEditor::restartTrainerForNewSettings()
{
    if (!processor.getStandaloneTransport().command().playing)
    {
        startTrainer();
        return;
    }
    // The pass that plays goes on at its speed; pass 1 of the new settings starts at the next wrap.
    trainerFinished = false;
    trainerBaseWrap = transport.wrapCount + 1;
    trainerPass = 0;
    trainerStopArmed = false;
    processor.getStandaloneTransport().setAtWrap(transport.wrapCount, core::trainerRateOfPass(practice, 1), false);
    refreshTrainerViews();
}

void PluginEditor::stopTrainer()
{
    trainerRunning = false;
    trainerStopArmed = false;
    auto& transportControl = processor.getStandaloneTransport();
    // (Disarming also lets go of a stop at a wrap that the audio thread may have made just now: playing goes on.)
    transportControl.clearAtWrap();
    transportControl.setRate(standaloneSettings.rate); // the speed from before the trainer
    refreshTrainerViews();
}

void PluginEditor::armTrainer()
{
    // The pass that plays now has wrap count base + pass - 1; the change happens at its wrap.
    const auto atWrap = trainerBaseWrap + static_cast<std::uint64_t>(std::max(trainerPass, 1) - 1);
    const auto finalPass = core::trainerFinalPass(practice);
    trainerStopArmed = finalPass && trainerPass >= *finalPass;
    processor.getStandaloneTransport().setAtWrap(atWrap, trainerStopArmed ? 0.0 : core::trainerRateOfPass(practice, trainerPass + 1),
                                                 trainerStopArmed);
}

void PluginEditor::tickTrainer()
{
    if (!trainerRunning || !haveTransport || !transport.hasSeconds)
        return;
    auto& transportControl = processor.getStandaloneTransport();
    // "Stop": the wrap after the last pass stopped the play head at the start of the range.
    if (trainerStopArmed && transportControl.command().playing && !transport.isPlaying &&
        transport.wrapCount > trainerBaseWrap + static_cast<std::uint64_t>(trainerPass - 1))
    {
        transportControl.setPlaying(false);
        trainerFinished = true;
        stopTrainer();
        return;
    }
    if (transport.wrapCount == trainerSeenWrap)
        return;
    trainerSeenWrap = transport.wrapCount;
    if (transport.wrapCount < trainerBaseWrap)
        return; // still the pass before the trainer's pass 1 (new settings while playing)
    const int pass = static_cast<int>(std::min<std::uint64_t>(transport.wrapCount - trainerBaseWrap, 1000000)) + 1;
    if (pass == trainerPass)
        return;
    trainerPass = pass;
    trainerRate = core::trainerRateOfPass(practice, pass);
    transportControl.setRate(trainerRate); // the speed that the wrap switched to (it holds until this)
    armTrainer();
    refreshTrainerViews();
}

double PluginEditor::effectiveRate() const
{
    return trainerRunning ? trainerRate : standaloneSettings.rate;
}

void PluginEditor::refreshTrainerViews()
{
    if (!isStandalone)
        return;
    controlPanel.setTrainerRate(trainerRunning ? std::optional<double>(trainerRate) : std::nullopt);
    juce::String text = "Off";
    if (practiceLockAnnounced())
        text = core::license::lockedFeatureNotice(core::license::PracticeFeature::SpeedTrainer);
    else if (practice.trainer && !practice.repeat)
        text = "Needs repeat";
    else if (practice.trainer && !sentLoop.enabled)
        text = licenseLimited ? "Not past the free bars" : "Needs a range to repeat";
    else if (trainerFinished)
        text = "Done: press Play to start again";
    else if (trainerRunning && trainerPass < 1)
        text = "Starts again at the next pass";
    else if (practice.trainer)
        text = "Ready";
    practicePanel.setTrainerProgress(trainerRunning && trainerPass >= 1, trainerPass, trainerRate,
                                     core::trainerStepOfPass(practice, std::max(trainerPass, 1)),
                                     core::trainerStepCount(practice), text);
}

juce::String PluginEditor::standaloneTempoText() const
{
    const double rate = effectiveRate();
    const double bpm = activeTempoMap().bpmAt(currentScorePpq()) * rate;
    juce::String text = "Tempo " + juce::String(bpm, 1) + " BPM";
    if (std::abs(rate - 1.0) > 1.0e-9)
        text << " (x" << juce::String(rate, 2) << ")";
    return text;
}

void PluginEditor::chooseFile()
{
    if (fileChooserOpen)
        return;

    // Start in the folder of the current score, but only when its saved path looks local: probing a
    // network or otherwise unusual path (isDirectory) can block this thread for many seconds and
    // talk to a server the user never chose. Everything else starts in the documents folder.
    juce::File startDirectory = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
    const auto statePath = processor.getStatePath();
    if (statePath.isNotEmpty())
    {
        // The double check (raw text and juce::File's normalisation) must pass before any stat.
        const auto checked = core::checkRestorePath(statePath);
        if (checked.pathClass == core::RestorePathClass::Local)
        {
            auto folder = juce::File(checked.path).getParentDirectory();
            // The parent of "C:\x.gp" comes back as the bare drive "C:", which Windows reads as
            // "the current directory of drive C" (possibly a network path). Use the drive root.
            const auto folderPath = folder.getFullPathName();
            if (folderPath.length() == 2 && folderPath[1] == ':')
                folder = juce::File(folderPath + juce::File::getSeparatorString());
            if (folder.isDirectory())
                startDirectory = folder;
        }
    }

    fileChooser = std::make_unique<juce::FileChooser>("Open score", startDirectory, "*.gp");
    fileChooserOpen = true;

    const auto chooserFlags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles;
    fileChooser->launchAsync(
        chooserFlags,
        [safeThis = juce::Component::SafePointer<PluginEditor>(this)](const juce::FileChooser& chooser)
        {
            if (safeThis == nullptr)
                return;
            safeThis->fileChooserOpen = false;

            const auto result = chooser.getResult();
            if (result != juce::File())
                safeThis->processor.openScore(result);
        });
}

// ------------------------------------------------------------------------------------------------
// Frame update
// ------------------------------------------------------------------------------------------------

void PluginEditor::keepKeyboardFocusInWindow()
{
    if (!isShowing() || !juce::Process::isForegroundProcess())
        return;
    // A modal component (the Options menu, the Audio/MIDI Settings dialog, an alert) has the keys; leave them alone.
    if (juce::ModalComponentManager::getInstance()->getNumModalComponents() > 0)
        return;
    auto* window = getTopLevelComponent();
    auto* peer = window != nullptr ? window->getPeer() : nullptr;
    if (peer == nullptr || !peer->isFocused())
        return; // another window of the app (or a native file chooser) is in front

    auto* focused = juce::Component::getCurrentlyFocusedComponent();
    if (focused == this || isParentOf(focused))
        return; // the editor or one of its fields has it already
    if (focused == nullptr || focused == window || window->isParentOf(focused))
        grabKeyboardFocus();
}

void PluginEditor::tick()
{
    const auto nowNs = steadyNowNs();

    core::TransportState fresh;
    if (processor.getTransportSnapshot().tryRead(fresh))
    {
        if (!haveTransport || fresh.blockCounter != transport.blockCounter)
            lastBlockChangeNs = nowNs;
        transport = fresh;
        haveTransport = true;
    }
    staleSeconds = static_cast<double>(nowNs - lastBlockChangeNs) / 1.0e9;

    if (isStandalone)
        keepKeyboardFocusInWindow();

    // The Standalone wrapper of JUCE reports a position that runs on with its audio clock although nothing
    // plays. It is not a transport, so the standalone app ignores it and runs its own (StandaloneTransport:
    // see tickStandalone); following the JUCE one moved the cursor and repainted the status bar and the page
    // about 30 times a second for as long as the window was open.
    bool hasHostPosition = false;
    if (isStandalone)
    {
        tickStandalone(nowNs);
    }
    else
    {
        hasHostPosition = haveTransport && transport.hasPosition;
        if (hasHostPosition)
        {
            liveDawPpq = estimator.update(transport, nowNs, settings.displayOffsetMs);
            haveLivePpq = true;
            if (settings.followEnabled)
            {
                displayPpq = liveDawPpq;
                haveDisplayPpq = true;
            }
        }
    }

    std::optional<core::ScorePosition> position;
    if (score != nullptr && haveDisplayPpq)
    {
        if (isStandalone)
        {
            position = mapStandalonePpq(displayPpq);
        }
        else
        {
            const core::SyncMapper mapper(score->timeline(settings.expandRepeats), score->model, settings);
            const auto mapped = mapper.map(displayPpq);
            if (mapped.status != core::SyncStatus::NoScore)
                position = mapped;
        }
    }

    applyTrialLimitTo(position);
    {
        // Standalone: the notice stays after a refused play until the position is back inside the free bars.
        const auto limit = trialLimitPpqNow();
        // The notice of a refused play or bar click stays until the user moves the transport (returnToStart, a bar
        // inside the free bars) or the limit goes away; it is a latch, not a function of the position.
        if (standaloneLimitHit && !limit)
            standaloneLimitHit = false;
        const bool showNotice = licenseLimited && ((position && position->trialLimited) || standaloneLimitHit);
        if (trialNotice.isVisible() != showNotice)
            trialNotice.setVisible(showNotice);
        // Until the license records are read the limit holds but is not announced (licenseLimited is false): say what
        // is awaited, so that a click past the limit does not seem to do nothing.
        if (!licenseEvaluated && ((position && position->trialLimited) || standaloneLimitHit))
            flashNotice(kCheckingLicenseText);
    }

    updateTimeSigMismatch(hasHostPosition, position, nowNs);
    // Plugin build only: the standalone app has its own transport and no host to wait for.
    showSilenceHint = !isStandalone && silenceHint.update(haveTransport && transport.blockCounter != 0, nowNs);
    if (flashText.isNotEmpty() && nowNs >= flashUntilNs)
        flashText.clear();
    const auto positionModel = buildPositionModel(position);
    statusBar.setModel(positionModel);
    if (infoShown)
    {
        lastInfoModel = buildInfoModel(position, nowNs);
        infoPanel.setModel(lastInfoModel);
    }
    // The audio track's loading and its blockers change without a change message of the processor.
    if (isStandalone && practicePanel.isVisible())
        refreshAudioPanel();

    // Where the cursor goes on the page, and the scrolling that follows it. Auto-scroll that the user
    // suspended by scrolling resumes when the transport starts playing.
    const bool playing = isStandalone ? (haveLiveSeconds && processor.getStandaloneTransport().command().playing)
                                      : (hasHostPosition && transport.isPlaying);
    if (playing && !wasPlaying && scoreView.isAutoScrollSuspended())
        scoreView.resumeAutoScroll();
    wasPlaying = playing;

    std::optional<core::CursorPlacement> placement;
    if (layout != nullptr && position)
        placement = core::locateCursor(*layout, *position);
    scoreView.update(placement, steadySeconds());
    logDisplay(positionModel, position, nowNs);
}

void PluginEditor::updateTimeSigMismatch(bool hasHostPosition, const std::optional<core::ScorePosition>& position,
                                         std::int64_t nowNs)
{
    std::optional<core::TimeSigObservation> observed;
    // The standalone app has no host (hasHostPosition is false there). With Follow off the position is frozen
    // while the host's time signature is not, so they say nothing about each other.
    if (score != nullptr && hasHostPosition && settings.followEnabled && staleSeconds <= kStaleAfterSeconds &&
        core::barLengthPpq(transport.timeSigNum, transport.timeSigDen) && position &&
        position->status == core::SyncStatus::Inside)
        observed = core::TimeSigObservation{transport.timeSigNum, transport.timeSigDen, position->timeSig.numerator,
                                            position->timeSig.denominator};
    timeSigMismatch = timeSigDetector.update(observed, nowNs);
}

void PluginEditor::logDisplay(const PositionModel& model, const std::optional<core::ScorePosition>& position,
                              std::int64_t nowNs)
{
    auto* log = processor.getDiagnosticLog(); // null when the log is off (and always in the standalone app)
    if (log == nullptr)
        return;

    // Posting rows is the message thread's side of the log; a row that cannot be made (out of memory) is lost.
    try
    {
        core::DiagDisplay row;
        row.status = core::diagDisplayStatusFromJuceText(model.status);
        row.follow = settings.followEnabled;

        // "No score" and "Loading" say nothing else: the status alone.
        if (row.status != core::DiagDisplayStatus::NoScore && row.status != core::DiagDisplayStatus::Loading)
        {
            if (score != nullptr)
                row.entries = static_cast<std::int64_t>(score->timeline(settings.expandRepeats).entries().size());
            if (position)
            {
                row.syncStatus = static_cast<int>(position->status);
                row.entry = static_cast<std::int64_t>(position->entryIndex) + 1;
                row.bar = position->barNumber;
                row.pass = position->pass;
                if (position->status != core::SyncStatus::BeforeStart) // the status bar shows "Beat -" before the start
                {
                    row.beat = position->beatIndex + 1;
                    row.beatFraction = position->beatFraction;
                }
            }
            if (haveDisplayPpq)
                row.displayPpq = displayPpq;
            if (haveTransport)
                row.staleSeconds = staleSeconds;

            // The two hints share the status bar's detail line with the load error and the flash notice, which win over
            // them (see buildPositionModel): "shown" means what the user can read.
            const bool detailFree = loadError.isEmpty() && flashText.isEmpty();
            row.hintSilence = detailFree && showSilenceHint;
            row.warnTimeSig = detailFree && !showSilenceHint && timeSigMismatch.has_value();
        }

        DiagDisplayKey key;
        key.status = row.status;
        key.syncStatus = row.syncStatus;
        key.entry = row.entry;
        key.entries = row.entries;
        key.bar = row.bar;
        key.pass = row.pass;
        key.beat = row.beat;
        key.warnTimeSig = row.warnTimeSig;
        key.hintSilence = row.hintSilence;
        key.follow = row.follow;

        constexpr std::int64_t kDiagRowIntervalNs = 100'000'000; // 100 ms
        if (lastDiagKey && *lastDiagKey == key && nowNs - lastDiagRowNs < kDiagRowIntervalNs)
            return;
        lastDiagKey = key;
        lastDiagRowNs = nowNs;
        log->postTimedLine([&row](std::int64_t ns) { return core::formatDisplayRow(ns, row); });
    }
    catch (...)
    {
    }
}

void PluginEditor::logLicense(const core::license::LicenseStatus& status)
{
    auto* log = processor.getDiagnosticLog();
    if (log == nullptr)
        return;

    try
    {
        const bool trial = status.mode == core::license::LicenseMode::Trial;
        const std::pair<int, int> key{static_cast<int>(status.mode), trial ? static_cast<int>(status.trial.daysLeft) : -1};
        if (lastLoggedLicense == key)
            return;
        lastLoggedLicense = key;

        const char* name = status.mode == core::license::LicenseMode::Licensed ? "Licensed"
                           : trial                                              ? "Trial"
                                                                                : "Limited";
        const std::optional<int> daysLeft = trial ? std::optional<int>(key.second) : std::nullopt;
        log->postTimedLine([name, daysLeft](std::int64_t ns) { return core::formatLicenseEvent(ns, name, daysLeft); });
    }
    catch (...)
    {
    }
}

PositionModel PluginEditor::buildPositionModel(const std::optional<core::ScorePosition>& position) const
{
    PositionModel model;

    if (position)
    {
        const auto& timeline = score->timeline(settings.expandRepeats);
        model.bar = "Bar " + juce::String(position->barNumber);
        model.pass = "Pass " + juce::String(position->pass);
        model.entry = "Entry " + juce::String(static_cast<juce::int64>(position->entryIndex) + 1) + " / " +
                      juce::String(static_cast<juce::int64>(timeline.entries().size()));

        if (position->status == core::SyncStatus::BeforeStart)
        {
            model.beat = "Beat - / " + juce::String(position->timeSig.numerator);
            model.progressPermille = 0;
        }
        else
        {
            model.beat = "Beat " + juce::String(position->beatIndex + 1) + " / " +
                         juce::String(position->timeSig.numerator) + "   +" + juce::String(position->beatFraction, 2);

            const auto& entry = timeline.entries()[position->entryIndex];
            const double progress = entry.lengthPpq > 0.0 ? position->inBarPpq / entry.lengthPpq : 0.0;
            model.progressPermille = juce::jlimit(0, 1000, static_cast<int>(std::lround(progress * 1000.0)));
        }
    }
    else
    {
        model.bar = "Bar -";
        model.beat = "Beat -";
        model.pass = "Pass -";
        model.entry = "Entry -";
    }

    // Status, most fundamental problem first.
    if (loading)
    {
        model.status = "Loading" + ellipsis();
    }
    else if (score == nullptr)
    {
        model.status = "No score";
        model.statusTone = Tone::Warning;
    }
    else if (isStandalone)
    {
        // The internal transport: the audio callbacks are what moves it.
        if (!haveTransport && staleSeconds <= kStaleAfterSeconds)
        {
            model.status = "Starting audio" + ellipsis();
        }
        else if (!haveTransport || staleSeconds > kStaleAfterSeconds)
        {
            model.status = "Audio device is not running";
            model.statusTone = Tone::Warning;
        }
        else if (!settings.followEnabled)
        {
            model.status = "Follow paused";
            model.statusTone = Tone::Warning;
        }
        else if (position && position->status == core::SyncStatus::AfterEnd)
        {
            model.status = "End of score";
        }
        else if (countInStatusText.isNotEmpty())
        {
            model.status = countInStatusText; // "Count-in 3 of 4 · Bar 5"
            model.statusTone = Tone::Good;
        }
        else if (processor.getStandaloneTransport().command().playing)
        {
            model.status = "Playing";
            model.statusTone = Tone::Good;
        }
        else
        {
            model.status = "Paused";
        }
    }
    else if (!haveTransport || !transport.hasPosition)
    {
        model.status = "No host transport";
        model.statusTone = Tone::Warning;
    }
    else if (staleSeconds > kStaleAfterSeconds)
    {
        // The last snapshot is old: the host stopped calling processBlock (the estimator already treats
        // the transport as stopped, so the cursor does not run ahead).
        model.status = "Host is not processing audio";
        model.statusTone = Tone::Warning;
    }
    else if (!settings.followEnabled)
    {
        model.status = "Follow paused";
        model.statusTone = Tone::Warning;
    }
    else if (position && position->status == core::SyncStatus::BeforeStart)
    {
        model.status = "Waiting for bar 1 (before start)";
    }
    else if (position && position->status == core::SyncStatus::AfterEnd)
    {
        model.status = "End of score";
    }
    else
    {
        model.status = "Following";
        model.statusTone = Tone::Good;
    }

    if (isStandalone && score != nullptr && haveLivePpq)
        model.tempo = standaloneTempoText();

    if (loadError.isNotEmpty())
    {
        model.detail = loadError;
        model.detailTone = Tone::Error;
    }
    else if (flashText.isNotEmpty())
    {
        model.detail = flashText; // a refused practice key, a file with audio after the trial (for a few seconds)
        model.detailTone = Tone::Warning;
    }
    else if (showSilenceHint)
    {
        model.detail = kHostSilenceHintText;
        model.detailTooltip = kHostSilenceHintTooltip;
        model.detailTone = Tone::Warning;
    }
    else if (timeSigMismatch)
    {
        // The warning that matters while playing: the bars of the DAW and of the score have different lengths.
        model.detail = "Time signature: DAW " +
                       formatTimeSignature(timeSigMismatch->dawNumerator, timeSigMismatch->dawDenominator) +
                       ", score " +
                       formatTimeSignature(timeSigMismatch->scoreNumerator, timeSigMismatch->scoreDenominator);
        model.detailTone = Tone::Warning;
    }
    else if (restoreNotice.isNotEmpty())
    {
        // A score is shown; this says how it was restored (the file changed, or the saved copy is shown) or saved.
        model.detail = restoreNotice;
        model.detailTone = Tone::Warning;
    }
    else if (pendingNetworkPath.isNotEmpty() && !loading)
    {
        // The path is untrusted text: show it with invisible and bidi characters made visible.
        model.detail = "The saved score is on a network location: " + pendingNetworkPathText;
        model.detailTone = Tone::Warning;
    }
    else if (const auto cutOff = layoutNotice(); cutOff.isNotEmpty())
    {
        model.detail = cutOff;
        model.detailTone = Tone::Warning;
    }
    else if (const auto repeatText = repeatStatusText(); repeatText.isNotEmpty())
    {
        model.detail = repeatText; // in place of the title while repeat is on (design 6.4)
    }
    else if (score != nullptr)
    {
        // Title and file name come from the score and the user's files: show them with invisible and
        // bidirectional control characters made visible.
        model.detail = scoreTitleText.isNotEmpty() ? scoreTitleText + "  (" + scoreFileNameText + ")" : scoreFileNameText;
    }

    return model;
}

InfoModel PluginEditor::buildInfoModel(const std::optional<core::ScorePosition>& position, std::int64_t nowNs)
{
    InfoModel rows;
    auto add = [&rows](const char* label, const juce::String& value, Tone tone = Tone::Neutral)
    { rows.push_back({label, value, tone}); };
    auto addPersonal = [&rows](const char* label, const juce::String& value, Tone tone = Tone::Neutral)
    { rows.push_back({label, value, tone, true}); };

    // Score.
    if (score != nullptr)
    {
        addPersonal("Score", scoreTitleText.isNotEmpty() ? scoreTitleText : juce::String("(untitled)"));
        addPersonal("File", scoreFileNameText);

        const auto& timeline = score->timeline(settings.expandRepeats);
        add("Bars", juce::String(static_cast<juce::int64>(score->model.masterBars.size())) + " bars, " +
                        juce::String(static_cast<juce::int64>(timeline.entries().size())) +
                        (settings.expandRepeats ? " in play order" : " in score order"));

        const auto warnings = score->warningCount();
        const auto skipped = timeline.skippedBars();
        juce::String warningText(static_cast<juce::int64>(warnings));
        warningText << " (parser " << static_cast<juce::int64>(score->parserWarnings.size()) << ", repeats "
                    << static_cast<juce::int64>(score->expansionWarnings.size()) << ", skipped bars "
                    << static_cast<juce::int64>(skipped) << ")";
        if (score->expansionTruncated)
            warningText << ", expansion truncated";
        add("Warnings", warningText,
            (warnings > 0 || skipped > 0 || score->expansionTruncated) ? Tone::Warning : Tone::Neutral);
    }
    else
    {
        addPersonal("Score", "(none)");
        addPersonal("File", "-");
        add("Bars", "-");
        add("Warnings", "-");
    }

    // The frame the host gives the plug-in (the editor's parent: the VST3 wrapper) next to the editor's size
    // and its minimum. A host such as Sonar may show a smaller window than the minimum with its own
    // scroll bars; the frame then stays at the minimum and this row does not change (see design.md 7.5).
    if (nowNs - lastHostFrameTextNs >= kPositionTextIntervalNs)
    {
        lastHostFrameTextNs = nowNs;
        if (isStandalone)
            hostFrameText = "not applicable (Standalone)";
        else if (const auto* frame = getParentComponent())
            hostFrameText = juce::String(frame->getWidth()) + "x" + juce::String(frame->getHeight()) + " / editor " +
                            juce::String(getWidth()) + "x" + juce::String(getHeight()) + ", min " +
                            juce::String(kMinWidth) + "x" + juce::String(appliedMinHeight) + ", x" +
                            juce::String(juce::Component::getApproximateScaleFactorForComponent(this), 2);
        else
            hostFrameText = "no parent component";
    }
    add("Host frame", hostFrameText);

    // The page.
    {
        const auto notice = layoutNotice();
        if (layout != nullptr)
            add("Layout",
                notice.isNotEmpty() ? notice
                : layout->mode == core::LayoutMode::Horizontal
                    ? "row, " + juce::String(static_cast<juce::int64>(layout->systems.size())) + " segments"
                    : juce::String(static_cast<juce::int64>(layout->systems.size())) + " systems",
                notice.isNotEmpty() ? Tone::Warning : Tone::Neutral);
        else if (layoutService.hasFailed())
            add("Layout", "Failed (out of memory)", Tone::Error);
        else
            add("Layout", score != nullptr ? "Laying out" + ellipsis() : juce::String("-"));
    }

    if (loading)
        add("Load", "Loading" + ellipsis());
    else if (loadError.isNotEmpty())
        addPersonal("Load", loadError, Tone::Error); // may name a file
    else
        add("Load", score != nullptr ? "OK" : "-");

    if (isStandalone)
    {
        // The internal transport (same number of rows as the DAW ones below).
        if (haveLivePpq)
        {
            add("Position", formatPpq(liveScorePpq));
            add("Time", formatClock(liveSeconds));
        }
        else
        {
            add("Position", "-");
            add("Time", "-");
        }
        juce::String tempoSource = ", from the score";
        if (standaloneSettings.tempoMode == core::TempoMode::Manual)
            tempoSource = ", manual";
        else if (score != nullptr && score->tempoFromSyncPoints(settings.expandRepeats))
            tempoSource = ", from the score (sync points)";
        add("Tempo", standaloneTempoText().replace("Tempo ", "") + tempoSource);
        if (position)
            add("Score time sig", formatTimeSignature(position->timeSig.numerator, position->timeSig.denominator));
        else
            add("Score time sig", "-");

        if (!haveTransport)
            add("Transport", "-");
        else if (staleSeconds > kStaleAfterSeconds)
            add("Transport", "Unknown (no audio callbacks)", Tone::Warning);
        else
            add("Transport", juce::String(processor.getStandaloneTransport().command().playing ? "Playing" : "Paused") +
                                 ", internal");
        add("Rate", juce::String(effectiveRate() * 100.0, 1) + " %" + (trainerRunning ? " (trainer)" : ""));
        const juce::String lockedText = "Needs a license (the trial has ended)";
        if (practiceLockAnnounced())
            add("Count-in", practice.countIn ? lockedText : juce::String("Off"),
                practice.countIn ? Tone::Warning : Tone::Neutral);
        else if (practiceLocked() && practice.countIn) // the lock waits for the license records: count-in is not active yet
            add("Count-in", "Checking the license...");
        else
            add("Count-in", !practice.countIn
                                ? juce::String("Off")
                                : juce::String(practice.countInBars) + (practice.countInBars == 1 ? " bar" : " bars") +
                                      (practice.countInEveryPass ? ", before every pass" : ""));
        const juce::String rangeText = practice.repeatsBars()
                                           ? "Bars " + juce::String(practice.fromBar) + juce::String::fromUTF8("\xe2\x80\x93") +
                                                 juce::String(practice.toBar)
                                           : juce::String("Whole song");
        if (practiceLockAnnounced())
            add("Repeat", practice.repeat ? lockedText : juce::String("Off"),
                practice.repeat ? Tone::Warning : Tone::Neutral);
        else if (!practice.repeat)
            add("Repeat", "Off");
        else if (practiceLocked()) // the lock waits for the license records: repeat is not active yet
            add("Repeat", "Checking the license...");
        else if (sentLoop.enabled)
            add("Repeat", rangeText + ", pass " + juce::String(currentPass()));
        else if (score != nullptr && licenseLimited)
            add("Repeat", rangeText + ": stops at the end of the free bars", Tone::Warning);
        else
            add("Repeat", "On");
        if (auto* audioService = processor.getAudioTrackService())
        {
            const auto& loadStatus = audioService->status();
            const auto blocker = core::audioBlocker(audioConditions());
            const auto syncPoints = score != nullptr ? score->audioSyncMap(true).points().size() : 0;
            juce::String line = juce::String::fromUTF8(
                core::audioStatusLine(loadStatus, blocker, syncPoints, audioRateShown()).c_str());
            const bool problem = loadStatus.state == core::AudioLoadState::Failed ||
                                 loadStatus.state == core::AudioLoadState::NeedsLicense ||
                                 (loadStatus.state == core::AudioLoadState::Ready && blocker != core::AudioBlocker::None &&
                                  blocker != core::AudioBlocker::SwitchedOff);
            if (loadStatus.state == core::AudioLoadState::Ready && blocker == core::AudioBlocker::None &&
                processor.getAudioTrack().isSounding())
                line << ", playing";
            add("Audio", line, problem ? Tone::Warning : Tone::Neutral);
        }
        add("Output latency",
            juce::String(processor.getOutputLatencySeconds() * 1000.0, 1) + " ms (cursor delayed by it)");
    }
    else
    {
    // DAW transport.
    if (haveTransport && transport.hasPosition)
    {
        // These two values change every frame while playing. Refresh their text only every
        // kPositionTextIntervalNs then (and at once when stopped, where they hardly ever change), so
        // that the panel repaints these rows at about 10 Hz instead of at the frame rate.
        if (!transport.isPlaying || nowNs - lastPositionTextNs >= kPositionTextIntervalNs)
        {
            dawPositionText = formatPpq(liveDawPpq);
            const double barOne = score != nullptr ? score->timeline(settings.expandRepeats).barOnePpq() : 0.0;
            scorePositionText = formatPpq(liveDawPpq - settings.anchorDawPpq + barOne);
            lastPositionTextNs = nowNs;
        }
        add("DAW position", dawPositionText);
        add("Score position", scorePositionText);
    }
    else
    {
        add("DAW position", haveTransport ? "not provided by the host" : "no data", Tone::Warning);
        add("Score position", "-");
    }

    if (haveTransport)
    {
        add("DAW tempo", formatTempo(transport.bpm));

        juce::String timeSigText = formatTimeSignature(transport.timeSigNum, transport.timeSigDen);
        Tone timeSigTone = Tone::Neutral;
        if (position)
        {
            const auto& scoreSig = position->timeSig;
            if (core::barLengthsDiffer(scoreSig.numerator, scoreSig.denominator, transport.timeSigNum,
                                       transport.timeSigDen))
            {
                timeSigText << "  (score bar is " << formatTimeSignature(scoreSig.numerator, scoreSig.denominator)
                            << ": mismatch)";
                timeSigTone = Tone::Warning;
            }
            else if (core::barLengthPpq(transport.timeSigNum, transport.timeSigDen) &&
                     (scoreSig.numerator != transport.timeSigNum || scoreSig.denominator != transport.timeSigDen))
            {
                // Written differently, but the bars are equally long: nothing to warn about.
                timeSigText << "  (score bar is " << formatTimeSignature(scoreSig.numerator, scoreSig.denominator)
                            << ", same bar length)";
            }
        }
        add("DAW time sig", timeSigText, timeSigTone);

        if (staleSeconds > kStaleAfterSeconds)
            add("Transport", "Unknown (no audio callbacks)", Tone::Warning);
        else
            add("Transport", juce::String(transport.isPlaying ? "Playing" : "Stopped") +
                                 (transport.isLooping ? ", looping" : ", not looping"));
    }
    else
    {
        add("DAW tempo", "-");
        add("DAW time sig", "-");
        add("Transport", "-");
    }

    // Anchor.
    juce::String anchorText = formatPpq(settings.anchorDawPpq);
    {
        int numerator = 4;
        int denominator = 4;
        timeSignatureForBars(numerator, denominator);
        if (const auto length = core::barLengthPpq(numerator, denominator))
            anchorText << " (DAW bar " << formatBarNumber(settings.anchorDawPpq / *length + 1.0) << ")";
    }
    add("Anchor", anchorText);
    {
        const auto offsetMs = static_cast<int>(std::lround(settings.displayOffsetMs));
        add("Display offset", (offsetMs > 0 ? "+" : "") + juce::String(offsetMs) + " ms");
    }
    }

    // Diagnostics.
    if (!haveTransport)
        add("Audio callbacks", staleSeconds > kStaleAfterSeconds ? "No processBlock yet" : "waiting",
            staleSeconds > kStaleAfterSeconds ? Tone::Error : Tone::Neutral);
    else if (staleSeconds > kStaleAfterSeconds)
        add("Audio callbacks", "STALE: no processBlock for " + juce::String(static_cast<int>(staleSeconds)) + " s",
            Tone::Error);
    else
        add("Audio callbacks", "OK");

    add("Host", hostDescription);
    add("Plugin", pluginDescription);
    add("Build", buildLine);
    // Only when the log is on (never in the standalone app): the row count of the plugin build stays at most 20.
    if (const auto* diagLog = processor.getDiagnosticLog())
        add("Diagnostic log", juce::String(core::describeDiagLogStatus(diagLog->status())));

    const auto dropped = processor.getDroppedStateCount();
    if (dropped > 0)
        add("State drops", juce::String(static_cast<juce::int64>(dropped)) + " saved state(s) could not be restored",
            Tone::Warning);

    jassert(rows.size() <= static_cast<std::size_t>(InfoPanel::kMaxRows)); // the panel has room for this many rows
    return rows;
}


juce::String PluginEditor::diagnosticsText() const
{
    juce::StringArray lines;
    lines.add("OS: " + juce::SystemStats::getOperatingSystemName() +
              (juce::SystemStats::isOperatingSystem64Bit() ? " (64-bit)" : " (32-bit)"));

    // The Info rows (they carry the plugin, build and host lines), without the personal ones (a title, a file name).
    for (const auto& row : lastInfoModel)
        if (!row.personal)
            lines.add(row.label + ": " + row.value);
    // The mode only: no key, order number or computer ID.
    const auto license = licenseService->snapshot();
    lines.add("License: " + (license.evaluated ? licenseMode(license.status) : juce::String("not checked yet")));
    return lines.joinIntoString("\n") + "\n";
}

} // namespace tss::ui
