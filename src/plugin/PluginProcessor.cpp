// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "plugin/PluginProcessor.h"

#include "core/HostName.h"
#include "core/state/PluginStateBytes.h"
#include "core/state/RestorePathPolicy.h"
#include "core/text/ExternalText.h"
#include "ui/PluginEditor.h"

#include <chrono>
#include <optional>
#include <utility>

namespace tss::plugin
{

namespace
{

/** Untrusted path text made safe to show: the allowlist of characters and a cap on the length (core::safeExternalPath). */
juce::String displayPath(const juce::String& path)
{
    return core::safeExternalPath(path);
}

} // namespace

PluginProcessor::PluginProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true))
    , isStandaloneWrapper(wrapperType == wrapperType_Standalone)
{
    loadService.addChangeListener(this);
    startTimerHz(kStatePickupHz);
}

PluginProcessor::~PluginProcessor()
{
    stopTimer();
    loadService.removeChangeListener(this);
}

void PluginProcessor::prepareToPlay(double, int)
{
}

void PluginProcessor::releaseResources()
{
}

bool PluginProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto& mainOutput = layouts.getMainOutputChannelSet();
    if (mainOutput != juce::AudioChannelSet::mono() && mainOutput != juce::AudioChannelSet::stereo())
    {
        return false;
    }

    // Pure pass-through: the input layout must match the output layout.
    return mainOutput == layouts.getMainInputChannelSet();
}

void PluginProcessor::publishTransport(int numSamples) noexcept
{
    // Everything here is allocation-free, lock-free and does not touch the score: PositionInfo and
    // its juce::Optional members are plain values.
    core::TransportState transport;
    if (isStandaloneWrapper)
    {
        // No host: move the internal play head (score seconds) along. The JUCE standalone play head is ignored: it
        // runs on with the audio clock although nothing plays.
        transport = standaloneTransport.advance(numSamples, getSampleRate());
    }
    else if (auto* hostPlayHead = getPlayHead())
    {
        if (const auto position = hostPlayHead->getPosition())
        {
            if (const auto bpm = position->getBpm())
                transport.bpm = *bpm;

            if (const auto timeSignature = position->getTimeSignature())
            {
                transport.timeSigNum = timeSignature->numerator;
                transport.timeSigDen = timeSignature->denominator;
            }

            if (const auto ppq = position->getPpqPosition())
            {
                transport.ppq = *ppq;
                transport.hasPosition = true;
            }
            else if (const auto seconds = position->getTimeInSeconds())
            {
                // The host gives no PPQ: derive it from the time and the tempo.
                transport.ppq = *seconds * transport.bpm / 60.0;
                transport.hasPosition = true;
            }

            if (const auto lastBarStart = position->getPpqPositionOfLastBarStart())
            {
                transport.ppqLastBarStart = *lastBarStart;
                transport.hasLastBarStart = true;
            }

            transport.isPlaying = position->getIsPlaying();
            transport.isLooping = position->getIsLooping();

            if (const auto hostTime = position->getHostTimeNs())
                transport.hostTimeNs = static_cast<std::int64_t>(*hostTime);
        }
    }

    transport.wallTimeNs =
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
            .count();
    transport.blockCounter = ++blockCounter;
    transportSnapshot.write(transport);
}

void PluginProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    publishTransport(buffer.getNumSamples());

    // The host hands us one buffer that holds the input and is used as the output (in-place), so
    // pass-through needs no work. Only channels that have no matching input must be silenced.
    const auto numInputChannels = getTotalNumInputChannels();
    const auto numOutputChannels = getTotalNumOutputChannels();
    for (int channel = numInputChannels; channel < numOutputChannels; ++channel)
    {
        buffer.clear(channel, 0, buffer.getNumSamples());
    }
}

void PluginProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    // A bypassed plugin is still called by most hosts, and the editor must keep following the
    // transport (otherwise it would show "host is not processing audio"). The base class does the
    // bypass pass-through exactly as JUCE expects; it neither allocates nor locks.
    juce::ScopedNoDenormals noDenormals;

    publishTransport(buffer.getNumSamples());
    juce::AudioProcessor::processBlockBypassed(buffer, midiMessages);
}

juce::AudioProcessorEditor* PluginProcessor::createEditor()
{
    // JUCE takes ownership of the returned editor.
    return new ui::PluginEditor(*this);
}

bool PluginProcessor::hasEditor() const
{
    return true;
}

const juce::String PluginProcessor::getName() const
{
    return JucePlugin_Name;
}

bool PluginProcessor::acceptsMidi() const
{
    return false;
}

bool PluginProcessor::producesMidi() const
{
    return false;
}

bool PluginProcessor::isMidiEffect() const
{
    return false;
}

double PluginProcessor::getTailLengthSeconds() const
{
    return 0.0;
}

int PluginProcessor::getNumPrograms()
{
    // Some hosts misbehave when a plugin reports zero programs, so always report one.
    return 1;
}

int PluginProcessor::getCurrentProgram()
{
    return 0;
}

void PluginProcessor::setCurrentProgram(int)
{
}

const juce::String PluginProcessor::getProgramName(int)
{
    return {};
}

void PluginProcessor::changeProgramName(int, const juce::String&)
{
}

// ------------------------------------------------------------------------------------------------
// State
// ------------------------------------------------------------------------------------------------

void PluginProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    // Hosts may call this on any non-audio thread. Holding the lock also keeps the timer from
    // moving a pending state between "pending" and "applied" while we look.
    const juce::ScopedLock lock(stateLock);

    // A state that setStateInformation received on the audio thread but the timer has not applied
    // yet is still the most recent one: hand it back unchanged so that nothing is lost. A pending
    // block that is not newer than the last applied state is stale (see applyStateBytes()) and is
    // not handed back.
    std::uint64_t pendingSequence = 0;
    if (stateHandoff.peek(destData, &pendingSequence))
    {
        if (pendingSequence > lastAppliedSequence)
            return;
        destData.reset();
    }

    // Serialisation fails only when memory runs out; then the host gets no data instead of an
    // exception (the previous saved state of the host project stays as it is).
    if (auto bytes = core::serializeState(currentState))
        destData = std::move(*bytes);
    else
        destData.reset();
}

void PluginProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    if (data == nullptr || sizeInBytes <= 0)
        return;
    const auto size = static_cast<std::size_t>(sizeInBytes);

    if (juce::MessageManager::existsAndIsCurrentThread())
    {
        // Message thread: safe to parse and to start loading right away.
        applyStateBytes(data, size);
        return;
    }

    // Any other thread may be the audio thread: no parsing, no allocation, no locks. Copy the bytes
    // into the pre-allocated slot; the timer applies them on the message thread. A block that does
    // not fit or arrives while the slot is busy is dropped and counted (getDroppedStateCount()).
    stateHandoff.offer(data, size);
}

void PluginProcessor::timerCallback()
{
    juce::MemoryBlock bytes;
    std::optional<core::PluginState> parsed;
    {
        const juce::ScopedLock lock(stateLock);
        std::uint64_t sequence = 0;
        if (!stateHandoff.take(bytes, &sequence))
            return;

        // A block that is not newer than the last applied state is a leftover that applyStateBytes()
        // could not discard; applying it would overwrite the newer state.
        if (sequence <= lastAppliedSequence)
            return;

        parsed = core::parseStateBytes(bytes.getData(), bytes.getSize());
        if (parsed)
        {
            currentState = *parsed;
            lastAppliedSequence = sequence;
        }
    }

    if (parsed)
        applyRuntimeState(*parsed);
}

void PluginProcessor::applyStateBytes(const void* data, std::size_t size)
{
    // Parsing needs no lock and unreadable data is ignored: the previous state stays in effect.
    auto parsed = core::parseStateBytes(data, size);
    if (!parsed)
        return;

    {
        // A block that is still pending from an earlier audio-thread call is older than this one and
        // must never be applied after it. Discarding it and installing the new state happen under
        // the same lock that the timer (take) and getStateInformation (peek) hold, so neither can
        // be in the middle of reading the old block, and no stale state survives the discard.
        const juce::ScopedLock lock(stateLock);

        // discard() gives up (false) only when a producer or consumer keeps the slot busy for a very
        // long time, which should not happen. Retry once; if it still fails, count the failure (no
        // logging here: this may run on a thread that must not block on I/O). A block that survives
        // is harmless: this state takes a sequence number that is newer than everything stamped so
        // far, and the timer and getStateInformation() ignore blocks that are not newer than the
        // last applied state.
        if (!stateHandoff.discard() && !stateHandoff.discard())
            discardFailures.fetch_add(1, std::memory_order_relaxed);
        lastAppliedSequence = stateHandoff.nextSequence();
        currentState = *parsed;
    }

    applyRuntimeState(*parsed);
}

void PluginProcessor::applyRuntimeState(const core::PluginState& state)
{
    // Message thread: act on the restored file path and refresh an open editor. The path comes from
    // an untrusted project file, so it is checked by its text only (nothing touches the file system
    // until the policy has decided, see core/state/RestorePathPolicy.h). The check looks at the raw
    // text AND at what juce::File makes of it; only the normalised path in `checked` may be opened,
    // compared or shown from here on.
    if (state.filePath.isEmpty())
    {
        loadService.clear();
    }
    else
    {
        const auto checked = core::checkRestorePath(state.filePath);
        switch (checked.pathClass)
        {
        case core::RestorePathClass::Rejected:
        {
            // Forget the path so that it is not saved again.
            {
                const juce::ScopedLock lock(stateLock);
                if (currentState.filePath == state.filePath)
                    currentState.filePath = {};
            }
            // The path is untrusted text: make it display-safe and keep the message short.
            loadService.fail("Ignored an invalid saved file path: " + displayPath(state.filePath));
            break;
        }

        case core::RestorePathClass::Network:
        {
            // Keep the path in the state but do not open it: the user decides (see
            // getPendingNetworkPath()). A score that is already loaded from it stays.
            const auto current = loadService.getScore();
            if (current == nullptr || current->file.getFullPathName() != checked.path)
                loadService.clear();
            break;
        }

        case core::RestorePathClass::Local:
        {
            const juce::File file(checked.path);
            const auto current = loadService.getScore();
            if (current == nullptr || current->file != file)
            {
                loadService.clear();
                loadService.requestLoad(file);
            }
            break;
        }
        }
    }

    sendChangeMessage();
}

void PluginProcessor::adoptLoadedScore()
{
    const auto score = loadService.getScore();
    if (score == nullptr)
        return;

    const auto path = score->file.getFullPathName();
    const juce::ScopedLock lock(stateLock);
    if (currentState.filePath == path)
        return;

    // A score that the user opened (not the one a restored state points to) starts on the first track with
    // tablature; the zoom and the scroll mode carry over to it (see core::viewAfterLoadingFile).
    currentState.view = core::viewAfterLoadingFile(currentState.view, currentState.filePath, score->file);
    currentState.filePath = path;
    hostNotificationPending = true;
}

std::shared_ptr<const core::LoadedScore> PluginProcessor::getScore()
{
    // The state follows the loaded score at once, before the (asynchronous) change message of the load service
    // gets here: an editor that asks for the score never pairs the new one with the track of the old one.
    adoptLoadedScore();
    return loadService.getScore();
}

void PluginProcessor::changeListenerCallback(juce::ChangeBroadcaster* source)
{
    if (source != &loadService)
        return;

    // Remember a successfully loaded file in the state (usually done already by getScore() or here, whichever
    // came first).
    adoptLoadedScore();
    bool pathChanged = false;
    {
        const juce::ScopedLock lock(stateLock);
        pathChanged = hostNotificationPending;
        hostNotificationPending = false;
    }

    sendChangeMessage();

    // The saved state differs from what the host stored: let it know so that the project is marked
    // as modified (a restore of the same path does not get here).
    if (pathChanged)
        updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true));
}

// ------------------------------------------------------------------------------------------------
// Message thread API
// ------------------------------------------------------------------------------------------------

void PluginProcessor::openScore(const juce::File& file)
{
    loadService.requestLoad(file);
}

juce::String PluginProcessor::getPendingNetworkPath() const
{
    juce::String path;
    {
        const juce::ScopedLock lock(stateLock);
        path = currentState.filePath;
    }
    if (path.isEmpty())
        return {};

    // The normalised path is what is shown to the user and what the load button opens, so that
    // the consent covers exactly the file that is going to be touched.
    const auto checked = core::checkRestorePath(path);
    if (checked.pathClass != core::RestorePathClass::Network)
        return {};

    const auto current = loadService.getScore();
    if (current != nullptr && current->file.getFullPathName() == checked.path)
        return {}; // already loaded
    return checked.path;
}

void PluginProcessor::loadPendingNetworkScore()
{
    // The user asked for it: this is the only place where a restored network path is opened. The
    // path is already normalised (see getPendingNetworkPath()), so File(path) opens exactly it.
    const auto path = getPendingNetworkPath();
    if (path.isNotEmpty())
        loadService.requestLoad(juce::File(path));
}

core::StandaloneSettings PluginProcessor::getStandaloneSettings() const
{
    const juce::ScopedLock lock(stateLock);
    return currentState.standalone;
}

void PluginProcessor::setStandaloneSettings(const core::StandaloneSettings& settings)
{
    const auto clean = core::sanitizedStandalone(settings);
    {
        const juce::ScopedLock lock(stateLock);
        if (currentState.standalone == clean)
            return;
        currentState.standalone = clean;
    }

    sendChangeMessage();
    updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true));
}

core::SyncSettings PluginProcessor::getSyncSettings() const
{
    const juce::ScopedLock lock(stateLock);
    return currentState.sync;
}

void PluginProcessor::setSyncSettings(const core::SyncSettings& settings)
{
    {
        const juce::ScopedLock lock(stateLock);
        if (currentState.sync == settings)
            return;
        currentState.sync = settings;
    }

    sendChangeMessage();
    updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true));
}

core::ViewState PluginProcessor::getViewState()
{
    adoptLoadedScore(); // the view of a score that has just been loaded is the one for that score
    const juce::ScopedLock lock(stateLock);
    return currentState.view;
}

void PluginProcessor::setViewState(const core::ViewState& view)
{
    const auto clean = core::sanitizedView(view);
    {
        const juce::ScopedLock lock(stateLock);
        if (currentState.view == clean)
            return;
        currentState.view = clean;
    }

    sendChangeMessage();
    updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true));
}

void PluginProcessor::setEditorSize(int width, int height)
{
    const juce::ScopedLock lock(stateLock);
    currentState.editorWidth = width;
    currentState.editorHeight = height;
}

juce::Point<int> PluginProcessor::getSavedEditorSize() const
{
    const juce::ScopedLock lock(stateLock);
    return {currentState.editorWidth, currentState.editorHeight};
}

juce::String PluginProcessor::getStatePath() const
{
    const juce::ScopedLock lock(stateLock);
    return currentState.filePath;
}

juce::String PluginProcessor::getHostDescription()
{
    // Hosts that JUCE does not know report "Unknown"; their executable name still identifies them.
    return core::describeHost(juce::PluginHostType().getHostDescription(),
                              juce::File::getSpecialLocation(juce::File::hostApplicationPath).getFullPathName());
}

} // namespace tss::plugin

// Entry point required by the JUCE plugin wrappers; it must live in the global namespace.
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new tss::plugin::PluginProcessor();
}
