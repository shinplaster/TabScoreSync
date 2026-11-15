// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "ui/PluginEditor.h"

#include "core/Version.h"
#include "core/state/RestorePathPolicy.h"
#include "core/sync/SyncAnchor.h"
#include "core/text/DisplayText.h"
#include "plugin/PluginProcessor.h"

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

constexpr int kMargin = 16;
constexpr int kTitleHeight = 30;
constexpr int kPositionHeight = 210;
constexpr int kControlsHeight = 96;
constexpr int kSectionGap = 12;

// The smallest editor that shows every diagnostics row: the info panel needs two columns of
// kMaxRows / 2 rows each (see InfoPanel), so that nothing (Host, Plugin) is clipped at the bottom.
constexpr int kMinWidth = InfoPanel::kTwoColumnMinWidth + 2 * kMargin;
constexpr int kMinHeight = 2 * kMargin + kTitleHeight + kPositionHeight + kControlsHeight + 2 * kSectionGap +
                           (InfoPanel::kMaxRows / 2) * InfoPanel::kRowHeight;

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
    , hostDescription(plugin::PluginProcessor::getHostDescription())
    , pluginDescription(juce::String(JucePlugin_Name) + " " + core::versionString() + " (" +
                        juce::AudioProcessor::getWrapperTypeDescription(owner.wrapperType) + ")")
    , isStandalone(owner.wrapperType == juce::AudioProcessor::wrapperType_Standalone)
    , lastBlockChangeNs(steadyNowNs())
    , vblank(this, [this] { tick(); })
{
    // Never take keyboard focus: the host (DAW) must keep receiving its shortcuts, such as space to
    // play/stop. The only exception is the bar number field of the control panel.
    makeNonFocusable(*this);

    addAndMakeVisible(positionDisplay);
    addAndMakeVisible(controlPanel);
    addAndMakeVisible(infoPanel);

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
    refreshFromProcessor();

    setResizable(true, true);
    setResizeLimits(kMinWidth, kMinHeight, kMaxWidth, kMaxHeight);
    const auto saved = processor.getSavedEditorSize();
    setSize(saved.x > 0 ? juce::jlimit(kMinWidth, kMaxWidth, saved.x) : kDefaultWidth,
            saved.y > 0 ? juce::jlimit(kMinHeight, kMaxHeight, saved.y) : kDefaultHeight);

    tick();
}

PluginEditor::~PluginEditor()
{
    processor.removeChangeListener(this);
}

void PluginEditor::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xff1e1e24));

    auto area = getLocalBounds().reduced(kMargin);
    g.setColour(juce::Colours::white);
    g.setFont(juce::FontOptions(22.0f, juce::Font::bold));
    g.drawText(JucePlugin_Name, area.removeFromTop(kTitleHeight), juce::Justification::centredLeft);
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
    auto area = getLocalBounds().reduced(kMargin);
    area.removeFromTop(kTitleHeight);
    positionDisplay.setBounds(area.removeFromTop(kPositionHeight));
    area.removeFromTop(kSectionGap);
    controlPanel.setBounds(area.removeFromTop(kControlsHeight));
    area.removeFromTop(kSectionGap);
    infoPanel.setBounds(area);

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

void PluginEditor::changeListenerCallback(juce::ChangeBroadcaster*)
{
    refreshFromProcessor();
}

void PluginEditor::refreshFromProcessor()
{
    settings = processor.getSyncSettings();
    score = processor.getScore();
    loading = processor.isLoadingScore();
    loadError = processor.getLoadErrorText();
    pendingNetworkPath = processor.getPendingNetworkPath();
    controlPanel.setNetworkLoadVisible(pendingNetworkPath.isNotEmpty() && !loading);

    controlPanel.setExpandRepeats(settings.expandRepeats);
    controlPanel.setFollow(settings.followEnabled);
    updateBarNumberField();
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

    const bool hasHostPosition = haveTransport && transport.hasPosition;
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

    positionDisplay.setModel(buildPositionModel(position));
    infoPanel.setModel(buildInfoModel(position, nowNs));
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
        model.status = "No host transport (standalone transport comes in Phase 3)";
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
        model.detail = "The saved score is on a network location: " + core::makeDisplaySafe(pendingNetworkPath);
        model.detailTone = Tone::Warning;
    }
    else if (score != nullptr)
    {
        const auto& title = score->model.metadata.title;
        model.detail = juce::String::fromUTF8(title.c_str()).isNotEmpty()
                           ? juce::String::fromUTF8(title.c_str()) + "  (" + score->file.getFileName() + ")"
                           : score->file.getFileName();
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
        const auto title = juce::String::fromUTF8(score->model.metadata.title.c_str());
        add("Score", title.isNotEmpty() ? title : juce::String("(untitled)"));
        add("File", score->file.getFileName());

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
