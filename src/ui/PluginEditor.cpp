// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "ui/PluginEditor.h"

#include "core/Version.h"
#include "core/layout/CursorMapping.h"
#include "core/layout/LayoutEngine.h"
#include "core/layout/TrackSelection.h"
#include "core/layout/ViewZoom.h"
#include "core/state/RestorePathPolicy.h"
#include "core/sync/SyncAnchor.h"
#include "core/text/ExternalText.h"
#include "plugin/PluginProcessor.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace tss::ui
{

namespace
{

constexpr int kDefaultWidth = 900;
constexpr int kDefaultHeight = 640;
constexpr int kMaxWidth = 3840;
constexpr int kMaxHeight = 2160;

constexpr int kMargin = 12;
constexpr int kToolbarPadding = 8;
constexpr int kToolbarHeight = ControlPanel::kPreferredHeight + 2 * kToolbarPadding;
constexpr int kInfoPadding = 8;
// The diagnostics panel needs two columns of kMaxRows / 2 rows each (see InfoPanel), so that nothing
// (Host, Plugin) is clipped at the bottom.
constexpr int kInfoHeight = (InfoPanel::kMaxRows / 2) * InfoPanel::kRowHeight + 2 * kInfoPadding;
constexpr int kFallbackScoreHeight = 160; // the score area's minimum while there is no layout to measure
// Longest track name (code points) in the track menu and on its button; the rest is cut with "...". Short, because
// a score can hold 256 tracks and every name in a script the embedded font lacks costs a system font lookup each time
// the menu opens.
constexpr int kMaxTrackNameCodePoints = 40;

// The smallest editor: both toolbar rows fit and, with the info panel open, a few systems stay
// visible.
constexpr int kMinWidth = juce::jmax(ControlPanel::kMinWidth, InfoPanel::kTwoColumnMinWidth) + 2 * kMargin;

/** Seconds on a monotonic clock, for the animation of the smooth scroll. */
double steadySeconds()
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

/** No processBlock call for this long: the host is not processing audio (same clock as the audio thread). */
constexpr double kStaleAfterSeconds = static_cast<double>(core::CursorEstimator::kStaleAfterNs) / 1.0e9;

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

/** "120.00 BPM", or "unavailable" when the host tempo is not a plausible value. */
juce::String formatTempo(double bpm)
{
    if (!std::isfinite(bpm) || bpm <= 0.0 || bpm > core::CursorEstimator::kMaxBpm)
        return "unavailable";
    return juce::String(bpm, 2) + " BPM";
}

} // namespace

PluginEditor::PluginEditor(plugin::PluginProcessor& owner)
    : AudioProcessorEditor(&owner)
    , processor(owner)
    , hostDescription(core::safeExternalText(plugin::PluginProcessor::getHostDescription()))
    , pluginDescription(juce::String(JucePlugin_Name) + " " + core::versionString() + " (" +
                        juce::AudioProcessor::getWrapperTypeDescription(owner.wrapperType) + ")")
    , isStandalone(owner.wrapperType == juce::AudioProcessor::wrapperType_Standalone)
    , lastBlockChangeNs(steadyNowNs())
    , renderer(fonts)
    , scoreView(renderer)
    , controlPanel(fonts)
    , statusBar(fonts)
    , infoPanel(fonts)
    , vblank(this, [this] { tick(); })
{
    // Never take keyboard focus: the host (DAW) must keep receiving its shortcuts, such as space to
    // play/stop. The only exception is the bar number field of the control panel.
    makeNonFocusable(*this);
    // Tooltips of the toolbar. A child of the editor (no window of its own), so it cannot take the
    // keyboard focus; it only ever draws.
    makeNonFocusable(tooltipWindow);

    addAndMakeVisible(scoreView);
    addAndMakeVisible(controlPanel);
    addAndMakeVisible(statusBar);
    addChildComponent(infoPanel); // hidden until the Info button is pressed

    scoreView.onLayoutWidthChanged = [this](int) { requestLayout(true); };
    scoreView.onAutoScrollSuspendedChanged = [this](bool suspended) { controlPanel.setBackToCursorVisible(suspended); };
    controlPanel.onBackToCursor = [this] { scoreView.resumeAutoScroll(); };
    controlPanel.onScrollModeChanged = [this](core::AutoScrollMode mode)
    {
        auto next = view;
        next.scrollMode = mode;
        changeView(next, false);
    };
    controlPanel.onTrackSelected = [this](int index) { chooseTrack(index); };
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
        updateSizeLimits();
        resized();
    };
    controlPanel.setInfoShown(infoShown);

    controlPanel.onOpenRequested = [this] { chooseFile(); };
    controlPanel.onLoadFromNetwork = [this] { processor.loadPendingNetworkScore(); };
    controlPanel.onSetCurrentBarAsOne = [this] { setCurrentBarAsOne(); };
    controlPanel.onApplyBarNumber = [this](int barNumber) { applyDawBarNumber(barNumber); };
    controlPanel.onExpandRepeatsChanged = [this](bool enabled)
    {
        auto next = settings;
        next.expandRepeats = enabled;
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

    setResizable(true, true);
    updateSizeLimits(); // before the size exists: only the limits
    const auto saved = processor.getSavedEditorSize();
    setSize(saved.x > 0 ? juce::jlimit(kMinWidth, kMaxWidth, saved.x) : kDefaultWidth,
            saved.y > 0 ? juce::jlimit(appliedMinHeight, kMaxHeight, saved.y) : kDefaultHeight);

    tick();
}

PluginEditor::~PluginEditor()
{
    layoutService.removeChangeListener(this);
    processor.removeChangeListener(this);
}

void PluginEditor::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xff1e1e24));
}

void PluginEditor::paintOverChildren(juce::Graphics& g)
{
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
    auto area = getLocalBounds();
    controlPanel.setBounds(area.removeFromTop(kToolbarHeight).reduced(kMargin, kToolbarPadding));
    statusBar.setBounds(area.removeFromBottom(StatusBar::kHeight));

    if (infoShown)
    {
        // The score keeps at least one system; a small editor shows a clipped info panel instead.
        const int scoreMinimum = core::minimumScoreAreaHeight(sizeChrome(), systemHeight());
        const int height = juce::jlimit(0, kInfoHeight, area.getHeight() - scoreMinimum);
        infoPanel.setBounds(area.removeFromBottom(height).reduced(kMargin, kInfoPadding));
    }
    scoreView.setBounds(area);

    processor.setEditorSize(getWidth(), getHeight());
}

void PluginEditor::mouseDown(const juce::MouseEvent&)
{
    // A click outside the bar number field ends editing, so the host gets its keys back.
    juce::Component::unfocusAllComponents();
}

// ------------------------------------------------------------------------------------------------
// Drag and drop
// ------------------------------------------------------------------------------------------------

bool PluginEditor::isInterestedInFileDrag(const juce::StringArray& files)
{
    return files.size() == 1 && files[0].endsWithIgnoreCase(".gp");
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
    else
        refreshFromProcessor();
}

void PluginEditor::refreshFromProcessor()
{
    settings = processor.getSyncSettings();
    const auto newScore = processor.getScore();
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
    const auto networkPath = processor.getPendingNetworkPath();
    if (networkPath != pendingNetworkPath)
    {
        pendingNetworkPath = networkPath;
        pendingNetworkPathText = core::safeExternalPath(networkPath);
    }
    controlPanel.setNetworkLoadVisible(pendingNetworkPath.isNotEmpty() && !loading);

    controlPanel.setExpandRepeats(settings.expandRepeats);
    controlPanel.setFollow(settings.followEnabled);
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
        scoreTitleText.clear();
        scoreFileNameText.clear();
        if (score != nullptr)
        {
            // The same allowlist as the text inside the score: a title or a file name full of emoji or of rare
            // scripts would make every re-layout of the status bar look up fallback fonts character by character.
            scoreTitleText = core::safeExternalText(juce::String::fromUTF8(score->model.metadata.title.c_str()));
            scoreFileNameText = core::safeExternalText(score->file.getFileName());
        }
        trackChoices = buildTrackChoices();
        applyViewToControls();
        layout.reset();
        layoutStatus.reset();
        scoreView.setLayout(nullptr);
        requestLayout(false);
    }
    updatePlaceholder();
}

void PluginEditor::applyViewToControls()
{
    controlPanel.setZoom(view.zoom);
    controlPanel.setScrollMode(view.scrollMode);
    scoreView.setAutoScrollMode(view.scrollMode);
    resolvedTrack = score != nullptr ? core::resolveTrackIndex(score->model, view.trackIndex, view.trackName) : -1;
    controlPanel.setTracks(trackChoices, resolvedTrack, score != nullptr);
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
        choices.push_back({juce::String(static_cast<int>(i) + 1) + ". " + name, core::isTabTrack(tracks[i])});
    }
    return choices;
}

void PluginEditor::changeView(const core::ViewState& requested, bool debounceLayout)
{
    const auto next = core::sanitizedView(requested);
    if (next == view)
        return;

    const bool pageChanges =
        next.zoom != view.zoom || next.trackIndex != view.trackIndex || next.trackName != view.trackName;
    view = next;
    applyViewToControls();
    processor.setViewState(view); // keeps it for the saved state and tells the host that the project changed
    if (pageChanges)
        requestLayout(debounceLayout);
}

void PluginEditor::chooseTrack(int index)
{
    if (score == nullptr || !core::isTabTrackIndex(score->model, index))
        return;

    auto next = view;
    next.trackIndex = index;
    next.trackName = core::trackNameForState(score->model, index);
    changeView(next, false);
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
    layoutSettings.trackIndex = core::resolveTrackIndex(score->model, view.trackIndex, view.trackName);
    layoutSettings.zoom = core::clampViewZoom(view.zoom);
    layoutSettings.availableWidth = static_cast<double>(width);

    // While a page is on screen a burst of resizes is collapsed into one layout; a first layout starts at once.
    layoutService.request(score, layoutSettings, fonts.metrics(), debounce && layoutService.getResult() != nullptr);
}

core::EditorChrome PluginEditor::sizeChrome() const
{
    core::EditorChrome chrome;
    chrome.toolbarHeight = kToolbarHeight;
    chrome.statusBarHeight = StatusBar::kHeight;
    chrome.infoHeight = kInfoHeight;
    chrome.infoVisible = infoShown;
    chrome.fallbackScoreHeight = kFallbackScoreHeight;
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
                                         "\n\nPress \"Load from network\" to open it. It is never opened automatically.",
                                     Tone::Warning);
        else
            scoreView.setPlaceholder("No score", "Press Open... or drop a .gp file here.", Tone::Neutral);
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
        scoreView.setPlaceholder("No tablature to show",
                                 "No track in this score can be shown as tablature (drum tracks are not supported).",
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
    settings = next; // show the change at once; the processor echoes it back asynchronously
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
    juce::Component::unfocusAllComponents();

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

    // The Standalone wrapper of JUCE reports a position that runs on with its audio clock although nothing
    // plays (the status line says "No host transport": the standalone transport comes in Phase 3d). It is not
    // a transport, so it is ignored; following it moved the cursor and repainted the status bar and the page
    // about 30 times a second for as long as the window was open.
    const bool hasHostPosition = !isStandalone && haveTransport && transport.hasPosition;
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

    std::optional<core::ScorePosition> position;
    if (score != nullptr && haveDisplayPpq)
    {
        const core::SyncMapper mapper(score->timeline(settings.expandRepeats), score->model, settings);
        const auto mapped = mapper.map(displayPpq);
        if (mapped.status != core::SyncStatus::NoScore)
            position = mapped;
    }

    statusBar.setModel(buildPositionModel(position));
    if (infoShown)
        infoPanel.setModel(buildInfoModel(position, nowNs));

    // Where the cursor goes on the page, and the scrolling that follows it. Auto-scroll that the user
    // suspended by scrolling resumes when the transport starts playing.
    const bool playing = hasHostPosition && transport.isPlaying;
    if (playing && !wasPlaying && scoreView.isAutoScrollSuspended())
        scoreView.resumeAutoScroll();
    wasPlaying = playing;

    std::optional<core::CursorPlacement> placement;
    if (layout != nullptr && position)
        placement = core::locateCursor(*layout, *position);
    scoreView.update(placement, steadySeconds());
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
        model.status = "No host transport (the standalone transport comes in Phase 3d)";
        model.statusTone = Tone::Warning;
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

    if (loadError.isNotEmpty())
    {
        model.detail = loadError;
        model.detailTone = Tone::Error;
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

    // Score.
    if (score != nullptr)
    {
        add("Score", scoreTitleText.isNotEmpty() ? scoreTitleText : juce::String("(untitled)"));
        add("File", scoreFileNameText);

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
        add("Score", "(none)");
        add("File", "-");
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
        add("Load", loadError, Tone::Error);
    else
        add("Load", score != nullptr ? "OK" : "-");

    // DAW transport.
    if (haveTransport && transport.hasPosition)
    {
        // These two values change every frame while playing. Refresh their text only every
        // kPositionTextIntervalNs then (and at once when stopped, where they hardly ever change), so
        // that the panel repaints these rows at about 10 Hz instead of at the frame rate.
        if (!transport.isPlaying || nowNs - lastPositionTextNs >= kPositionTextIntervalNs)
        {
            dawPositionText = formatPpq(liveDawPpq);
            scorePositionText = formatPpq(liveDawPpq - settings.anchorDawPpq);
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
            if (scoreSig.numerator != transport.timeSigNum || scoreSig.denominator != transport.timeSigDen)
            {
                timeSigText << "  (score bar is " << formatTimeSignature(scoreSig.numerator, scoreSig.denominator)
                            << ": mismatch)";
                timeSigTone = Tone::Warning;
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

    const auto dropped = processor.getDroppedStateCount();
    if (dropped > 0)
        add("State drops", juce::String(static_cast<juce::int64>(dropped)) + " saved state(s) could not be restored",
            Tone::Warning);

    return rows;
}

} // namespace tss::ui
