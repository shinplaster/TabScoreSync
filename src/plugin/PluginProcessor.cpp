// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "plugin/PluginProcessor.h"

#include "core/HostIdentity.h"
#include "core/Version.h"
#include "core/diag/DiagLogFormat.h"
#include "core/diag/DiagLogPaths.h"
#include "core/gpif/LoadResult.h"
#include "core/state/PluginStateBytes.h"
#include "core/state/RestoreDecision.h"
#include "core/state/RestorePathPolicy.h"
#include "core/sync/OutputLatency.h"
#include "core/text/ExternalText.h"
#include "ui/PluginEditor.h"

#include <algorithm>
#include <cmath>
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

/** The home folder of the current user; paths below it are saved as "~/..." (never logged or shown). */
juce::String userHomePath()
{
    return juce::File::getSpecialLocation(juce::File::userHomeDirectory).getFullPathName();
}

/** Added to a notice when the copy saved in the project is shown instead of the file. */
constexpr const char* kShowingSavedCopy = " Showing the copy saved in the project.";

/** The text of the notice about a score that is too large to be saved in the project. */
constexpr const char* kTooLargeToEmbedNotice = "The score file is larger than 64 MiB and is not saved in the project.";

/**
 * The diagnostic log of a plugin instance (design 6.8), or null when it cannot be made. Called from the constructor only,
 * and only when the enable file exists. Nothing here may throw: a failure just leaves the log off.
 */
std::unique_ptr<core::DiagLogWriter> makeDiagnosticLog(juce::AudioProcessor::WrapperType wrapper) noexcept
{
    try
    {
        core::DiagLogOptions options;
        options.pluginVersion = core::versionString().toStdString();
        options.buildLine = core::formatBuildLine(core::buildStamp()).toStdString();
        options.wrapper = wrapper == juce::AudioProcessor::wrapperType_VST3        ? "VST3"
                          : wrapper == juce::AudioProcessor::wrapperType_AudioUnit ? "AU"
                                                                                    : juce::AudioProcessor::getWrapperTypeDescription(wrapper);
        options.hostDescription = juce::PluginHostType().getHostDescription();
        options.hostKind = core::shortName(PluginProcessor::getHostIdentity().kind);
        options.os = juce::SystemStats::getOperatingSystemName().toStdString();
        options.startedLocal = juce::Time::getCurrentTime();
        options.outputFolder = core::diagLogOutputFolder();
        return std::make_unique<core::DiagLogWriter>(std::move(options));
    }
    catch (...)
    {
        return nullptr;
    }
}

} // namespace

/**
 * The buses of the processor. The plugin formats get a stereo input and a stereo output (audio passes through). The
 * standalone app gets no input bus at all: it must never open an audio input (opening one makes macOS ask for the
 * microphone), and a processor without an input bus is what makes the JUCE standalone wrapper request no input channels
 * and hide the input selector.
 *
 * This runs before the AudioProcessor base is constructed, so wrapperType is not available yet. JUCE sets
 * PluginHostType::getPluginLoadedAs() in createPluginFilterOfType(), which every wrapper (VST3, AU, Standalone) calls
 * right before createPluginFilter(). In any other context (it is Undefined) the plugin layout is used.
 */
PluginProcessor::BusesProperties PluginProcessor::makeBusesProperties()
{
    BusesProperties buses;
    if (juce::PluginHostType::getPluginLoadedAs() != wrapperType_Standalone)
        buses = buses.withInput("Input", juce::AudioChannelSet::stereo(), true);
    return buses.withOutput("Output", juce::AudioChannelSet::stereo(), true);
}

PluginProcessor::PluginProcessor()
    : AudioProcessor(makeBusesProperties())
    , isStandaloneWrapper(wrapperType == wrapperType_Standalone)
{
    getHostIdentity(); // resolve the host early (the function-local static is initialised once, thread-safely)
    // The enable file is looked at once, here; the audio thread reads `diagLog` without synchronisation, so it never changes.
    if (!isStandaloneWrapper && core::isDiagLogEnabled())
        diagLog = makeDiagnosticLog(wrapperType);
    metronome.setAudioRunning(false); // until the first prepareToPlay()
    audioTrack.setAudioRunning(false);
    if (isStandaloneWrapper)
        audioService = std::make_unique<AudioTrackService>(audioTrack);
    loadService.addChangeListener(this);
    startTimerHz(kStatePickupHz);
}

PluginProcessor::~PluginProcessor()
{
    stopTimer();
    loadService.removeChangeListener(this);
    // Last: the timer and the load notifications, which post rows to the log, have stopped.
    diagLog.reset();
}

void PluginProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    if (auto* log = diagLog.get())
        log->notePrepare(sampleRate, samplesPerBlock); // atomics only (any thread)
    // Before any processBlock() of this run (the standalone player calls this under the lock of its audio callback).
    metronome.setAudioRunning(true);
    audioTrack.setAudioRunning(true);
    // The message thread notices a new rate (timerCallback) and has the audio track converted for it.
    deviceSampleRate.store(std::isfinite(sampleRate) && sampleRate > 0.0 ? sampleRate : 0.0, std::memory_order_relaxed);
}

void PluginProcessor::releaseResources()
{
    if (auto* log = diagLog.get())
        log->noteRelease(); // atomics only (any thread)
    // No processBlock() runs until the next prepareToPlay(): the metronome may release its retired click arrays.
    metronome.setAudioRunning(false);
    audioTrack.setAudioRunning(false);
}

bool PluginProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto& mainOutput = layouts.getMainOutputChannelSet();
    if (mainOutput != juce::AudioChannelSet::mono() && mainOutput != juce::AudioChannelSet::stereo())
    {
        return false;
    }

    // The standalone app has no input bus (see makeBusesProperties()): the input must stay absent.
    if (isStandaloneWrapper)
        return layouts.getMainInputChannelSet().isDisabled();

    // Pure pass-through: the input layout must match the output layout.
    return mainOutput == layouts.getMainInputChannelSet();
}

void PluginProcessor::publishTransport(int numSamples, bool bypassed) noexcept
{
    // Everything here is allocation-free, lock-free and does not touch the score: PositionInfo and
    // its juce::Optional members are plain values. The diagnostic log (only when it is on) adds reads of a few more
    // PositionInfo fields into the plain-value record below and one copy into the log's pre-allocated ring.
    core::TransportState transport;
    // Read once. The record (a plain value) is only made when the log is on: with it off this costs one branch.
    auto* const log = diagLog.get();
    std::optional<core::DiagBlockRecord> recordStorage;
    core::DiagBlockRecord* const record = log != nullptr ? &recordStorage.emplace() : nullptr;
    if (isStandaloneWrapper)
    {
        // No host: move the internal play head (score seconds) along. The JUCE standalone play head is ignored: it
        // runs on with the audio clock although nothing plays.
        standaloneBlock = standaloneTransport.advanceBlock(numSamples, getSampleRate());
        transport = standaloneBlock.state;
    }
    else if (auto* hostPlayHead = getPlayHead())
    {
        if (record != nullptr)
            record->flags |= core::DiagFlags::kHasPlayHead;

        if (const auto position = hostPlayHead->getPosition())
        {
            if (record != nullptr)
                record->flags |= core::DiagFlags::kHasPositionInfo;

            if (const auto bpm = position->getBpm())
            {
                transport.bpm = *bpm;
                if (record != nullptr)
                    record->flags |= core::DiagFlags::kHostGaveBpm;
            }

            if (const auto timeSignature = position->getTimeSignature())
            {
                transport.timeSigNum = timeSignature->numerator;
                transport.timeSigDen = timeSignature->denominator;
                if (record != nullptr)
                    record->flags |= core::DiagFlags::kHostGaveTimeSig;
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
                if (record != nullptr)
                    record->flags |= core::DiagFlags::kPpqFromSeconds;
            }

            if (const auto lastBarStart = position->getPpqPositionOfLastBarStart())
            {
                transport.ppqLastBarStart = *lastBarStart;
                transport.hasLastBarStart = true;
            }

            transport.isPlaying = position->getIsPlaying();
            transport.isLooping = position->getIsLooping();

            if (const auto hostTime = position->getHostTimeNs())
            {
                transport.hostTimeNs = static_cast<std::int64_t>(*hostTime);
                if (record != nullptr)
                {
                    record->hostTimeNs = transport.hostTimeNs;
                    record->present |= core::DiagPresent::kHostTimeNs;
                }
            }

            if (record != nullptr)
            {
                if (position->getIsRecording())
                    record->flags |= core::DiagFlags::kRecording;
                if (const auto timeInSamples = position->getTimeInSamples())
                {
                    record->timeSamples = static_cast<std::int64_t>(*timeInSamples);
                    record->present |= core::DiagPresent::kTimeSamples;
                }
                if (const auto timeInSeconds = position->getTimeInSeconds())
                {
                    record->timeSeconds = *timeInSeconds;
                    record->present |= core::DiagPresent::kTimeSeconds;
                }
                if (const auto loopPoints = position->getLoopPoints())
                {
                    record->loopStartPpq = loopPoints->ppqStart;
                    record->loopEndPpq = loopPoints->ppqEnd;
                    record->flags |= core::DiagFlags::kHasLoopPoints;
                    record->present |= core::DiagPresent::kLoopPoints;
                }
            }
        }
    }

    transport.wallTimeNs =
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
            .count();
    transport.blockCounter = ++blockCounter;
    transportSnapshot.write(transport);

    if (record != nullptr)
    {
        // One record per call, also without a play head or a position (the flags say what the host gave).
        record->wallNs = transport.wallTimeNs;
        record->block = transport.blockCounter;
        record->samples = numSamples;
        record->sampleRate = getSampleRate();
        if (transport.hasPosition)
        {
            record->flags |= core::DiagFlags::kHasPpq;
            record->present |= core::DiagPresent::kPpq;
            record->ppq = transport.ppq;
        }
        if (transport.hasLastBarStart)
        {
            record->flags |= core::DiagFlags::kHasBarStart;
            record->present |= core::DiagPresent::kBarStartPpq;
            record->barStartPpq = transport.ppqLastBarStart;
        }
        record->bpm = transport.bpm;
        record->sigNum = transport.timeSigNum;
        record->sigDen = transport.timeSigDen;
        if (transport.isPlaying)
            record->flags |= core::DiagFlags::kPlaying;
        if (transport.isLooping)
            record->flags |= core::DiagFlags::kLooping;
        if (bypassed)
            record->flags |= core::DiagFlags::kBypassed;
        if (isNonRealtime())
            record->flags |= core::DiagFlags::kOffline;
        log->pushBlock(*record); // copies into the ring, or counts a drop; never blocks
    }
}

void PluginProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    publishTransport(buffer.getNumSamples(), false);

    // The host hands us one buffer that holds the input and is used as the output (in-place), so
    // pass-through needs no work. Only channels that have no matching input must be silenced (in the standalone
    // app there is no input at all, so every output channel is cleared).
    const auto numInputChannels = getTotalNumInputChannels();
    const auto numOutputChannels = getTotalNumOutputChannels();
    for (int channel = numInputChannels; channel < numOutputChannels; ++channel)
    {
        buffer.clear(channel, 0, buffer.getNumSamples());
    }

    // The metronome and the audio track belong to the standalone app alone: the plugin formats stay a pass-through.
    if (isStandaloneWrapper)
    {
        addMetronome(buffer);
        addAudioTrack(buffer);
    }
}

void PluginProcessor::addAudioTrack(juce::AudioBuffer<float>& buffer) noexcept
{
    const auto block = core::MetronomeBlock::fromTransport(standaloneBlock);
    const int channels = std::min(buffer.getNumChannels(), getTotalNumOutputChannels());
    const int samples = buffer.getNumSamples();
    audioTrack.process(block, buffer.getArrayOfWritePointers(), channels, samples, getSampleRate());

    // The audio and the click add up: keep the sum inside the range the device takes.
    for (int channel = 0; channel < channels; ++channel)
        juce::FloatVectorOperations::clip(buffer.getWritePointer(channel), buffer.getReadPointer(channel), -1.0f, 1.0f,
                                          samples);
}

void PluginProcessor::addMetronome(juce::AudioBuffer<float>& buffer) noexcept
{
    const auto block = core::MetronomeBlock::fromTransport(standaloneBlock);
    // getArrayOfWritePointers() only hands out the pointers that the buffer already has (no allocation).
    metronome.process(block, buffer.getArrayOfWritePointers(),
                      std::min(buffer.getNumChannels(), getTotalNumOutputChannels()), buffer.getNumSamples(),
                      getSampleRate());
}

void PluginProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    // A bypassed plugin is still called by most hosts, and the editor must keep following the
    // transport (otherwise it would show "host is not processing audio"). The base class does the
    // bypass pass-through exactly as JUCE expects; it neither allocates nor locks.
    juce::ScopedNoDenormals noDenormals;

    publishTransport(buffer.getNumSamples(), true);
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
    // Hosts may call this on any non-audio thread, and nothing may escape to the host: a failure (out of memory)
    // hands it empty data, as before (the host keeps the state it stored earlier).
    //
    // Under the lock only shared pointers are copied (the in-flight block, or the state with its embedded score, which
    // is a shared pointer too) plus a pending slot block, which is short-lived; the byte copy and the serialisation,
    // up to 64 MiB, happen outside it so that the message thread is never held up by them.
    //
    // Ordering. A state that setStateInformation received on the audio thread but that has not been applied yet is
    // still the most recent one and is handed back unchanged. It is in exactly one of three places at any time, and
    // every move between them happens under this same lock: the hand-off slot (peek), the timer's in-flight block
    // (taken from the slot but still being parsed, see timerCallback()), or applied (currentState). So there is no
    // moment in which this function can miss it. A block whose sequence is not newer than lastAppliedSequence is
    // stale (see applyStateBytes()) and is never handed back.
    try
    {
        std::shared_ptr<const juce::MemoryBlock> inFlight;
        core::PluginState snapshot;
        {
            const juce::ScopedLock lock(stateLock);

            std::uint64_t pendingSequence = 0;
            if (stateHandoff.peek(destData, &pendingSequence))
            {
                if (pendingSequence > lastAppliedSequence)
                    return;
                destData.reset();
            }
            if (inFlightBlock != nullptr && inFlightSequence > lastAppliedSequence)
                inFlight = inFlightBlock;
            else
                snapshot = currentState;
        }

        if (inFlight != nullptr)
        {
            destData = *inFlight;
            return;
        }

        core::StateWriteOptions options;
        options.homePath = userHomePath();
        options.allowEmbedding = !isStandaloneWrapper; // the standalone app saves the path only
        if (auto bytes = core::serializeState(snapshot, options))
            destData = std::move(*bytes);
        else
            destData.reset();
    }
    catch (...)
    {
        destData.reset();
    }
}

void PluginProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    if (data == nullptr || sizeInBytes <= 0)
        return;
    const auto size = static_cast<std::size_t>(sizeInBytes);

    if (juce::MessageManager::existsAndIsCurrentThread())
    {
        // Message thread: safe to parse and to start loading right away. Nothing may escape to the host (out of
        // memory while parsing or applying): the state that was in effect before stays, or what was applied stays.
        try
        {
            applyStateBytes(data, size);
        }
        catch (...)
        {
        }
        return;
    }

    // Any other thread may be the audio thread: no parsing, no allocation, no locks. Copy the bytes
    // into the pre-allocated slot; the timer applies them on the message thread. A block that does
    // not fit or arrives while the slot is busy is dropped and counted (getDroppedStateCount()).
    if (auto* log = diagLog.get())
        log->noteSetStateOffThread(size); // atomics only
    stateHandoff.offer(data, size);
}

void PluginProcessor::timerCallback()
{
    // Standalone: let go of the click schedules and audio buffers that the audio thread has left behind (usually
    // nothing: no allocation), and follow a new sample rate of the device with the audio track.
    if (isStandaloneWrapper)
    {
        metronome.collectRetired();
        audioTrack.collectRetired();
        refreshAudioTrack();
    }

    // Nothing pending (almost every tick): no allocation at all.
    if (!stateHandoff.hasPending())
        return;

    // Three steps, so that the lock is not held while a state (up to 64 MiB, with a SHA-256) is parsed:
    //  1. under the lock: take the block, check its sequence, and keep it as the in-flight block (getStateInformation()
    //     returns it while it is not applied yet, so a host save in this window still sees the newest state);
    //  2. outside the lock: parse and hash;
    //  3. under the lock again: install the state only if its sequence is still newer than lastAppliedSequence (the
    //     same check as in step 1, repeated because applyStateBytes() may have installed a newer state meanwhile; it
    //     discards pending blocks and takes a newer sequence number, so a stale block can never overwrite it).
    // A timer callback must not let an exception out (out of memory while taking, parsing or installing): the state is
    // dropped then, and the in-flight block is released.
    std::shared_ptr<juce::MemoryBlock> block;
    try
    {
        block = std::make_shared<juce::MemoryBlock>();
        std::uint64_t sequence = 0;
        {
            const juce::ScopedLock lock(stateLock);
            if (!stateHandoff.take(*block, &sequence))
                return;

            // A block that is not newer than the last applied state is a leftover that applyStateBytes()
            // could not discard; applying it would overwrite the newer state.
            if (sequence <= lastAppliedSequence)
                return;
            inFlightBlock = block;
            inFlightSequence = sequence;
        }

        auto parsed = core::parseStateBytes(block->getData(), block->getSize(), userHomePath());
        if (parsed)
            forceStandaloneFollow(parsed->sync);

        bool installed = false;
        {
            const juce::ScopedLock lock(stateLock);
            if (inFlightBlock == block)
            {
                inFlightBlock.reset();
                inFlightSequence = 0;
            }
            if (parsed && sequence > lastAppliedSequence)
            {
                currentState = *parsed;
                lastAppliedSequence = sequence;
                installed = true;
            }
        }

        if (installed)
            applyRuntimeState(*parsed);
    }
    catch (...)
    {
        const juce::ScopedLock lock(stateLock);
        if (block != nullptr && inFlightBlock == block)
        {
            inFlightBlock.reset();
            inFlightSequence = 0;
        }
    }
}

void PluginProcessor::applyStateBytes(const void* data, std::size_t size)
{
    // Parsing needs no lock and unreadable data is ignored: the previous state stays in effect.
    auto parsed = core::parseStateBytes(data, size, userHomePath());
    if (!parsed)
        return;
    forceStandaloneFollow(parsed->sync);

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
    // compared or shown from here on. Which score comes back (the file, or the copy embedded in the state) is
    // decided by core/state/RestoreDecision.h: the file wins, the copy is the fallback.
    const bool pathIsEmpty = state.filePath.isEmpty();
    const auto checked = pathIsEmpty ? core::CheckedRestorePath{} : core::checkRestorePath(state.filePath);
    const bool rejected = !pathIsEmpty && checked.pathClass == core::RestorePathClass::Rejected;
    const bool hasEmbedded = state.embeddedBytes != nullptr && state.embeddedBytes->getSize() > 0;

    // Rule A: the path that is saved again is decided by its text alone, now, before and whatever the outcome of the
    // load (core::persistedRestorePath: the normalised path, or nothing for a rejected one, which is forgotten so that it
    // is not saved again). If it were normalised only when the file loads, a hostile project could read from its own
    // saved state whether a guessed file exists (a "/" path coming back with backslashes).
    if (!pathIsEmpty)
    {
        const auto persisted = core::persistedRestorePath(state.filePath);
        const juce::ScopedLock lock(stateLock);
        if (currentState.filePath == state.filePath)
            currentState.filePath = persisted;
    }

    juce::String rejectedMessage;
    if (rejected)
    {
        // The path is untrusted text: make it display-safe and keep the message short.
        rejectedMessage = "Ignored an invalid saved file path: " + displayPath(state.filePath);
    }

    // What the load service gets when the embedded copy is to be shown. The file name that the state gives the copy
    // is the saved path (only a name: it is not opened for this).
    const auto embeddedRequest = [&]
    {
        RestoreRequest request;
        request.embeddedBytes = state.embeddedBytes;
        request.embeddedSha256 = state.embeddedSha256;
        request.kind = core::ScoreRequestKind::Restore;
        // Only a file name for the status bar (never the path itself: see LoadedScore::displayName).
        request.embeddedDisplayName = checked.path.isNotEmpty() ? juce::File(checked.path).getFileName() : juce::String();
        return request;
    };

    const auto current = loadService.getScore();
    const bool currentIsFile = current != nullptr && current->origin == core::ScoreOrigin::File;

    const auto restoreStart = core::planRestoreStart(checked.pathClass, pathIsEmpty, hasEmbedded);
    switch (restoreStart)
    {
    case core::RestoreStart::Clear:
        if (pathIsEmpty)
        {
            loadService.clear();
        }
        else if (rejected)
        {
            loadService.fail(rejectedMessage);
        }
        else
        {
            // Network: keep the path in the state but do not open it: the user decides (see
            // getPendingNetworkPath()). A score that is already loaded from it stays.
            if (!currentIsFile || current->file.getFullPathName() != checked.path)
                loadService.clear();
            else
                markRestored(current); // the same network file is loaded already (the user asked for it)
        }
        break;

    case core::RestoreStart::LoadFile:
    case core::RestoreStart::LoadFileOrEmbedded:
    {
        const juce::File file(checked.path);
        if (!currentIsFile || current->file != file)
        {
            loadService.clear();
            auto request = embeddedRequest();
            request.tryFile = true;
            request.file = file;
            request.fallbackToEmbedded = hasEmbedded;
            request.kind = core::ScoreRequestKind::Restore;
            loadService.requestRestore(std::move(request));
        }
        else
        {
            // The same file is loaded already (maybe opened by the user before this state came). It now counts as a
            // restored one: nothing is adopted into the copy by itself, and the button and notice are worked out from
            // the loaded file's digest and the new state's copy whenever they are asked for (see getNoticeText()).
            markRestored(current);
        }
        break;
    }

    case core::RestoreStart::ShowEmbedded:
    {
        // The path is never opened here (a network path, an invalid one or none): the copy is all there is. A score
        // that is already loaded from the network file itself stays.
        if (!pathIsEmpty && !rejected && currentIsFile && current->file.getFullPathName() == checked.path)
        {
            markRestored(current);
            break;
        }
        loadService.clear();
        auto request = embeddedRequest();
        request.embeddedNotice = rejected ? rejectedMessage + kShowingSavedCopy : juce::String();
        loadService.requestRestore(std::move(request));
        break;
    }
    }

    if (isStandaloneWrapper)
        metronome.setSettings(state.metronome);

    if (auto* const log = diagLog.get())
    {
        // The enum order is the number in the log (Clear 0, LoadFile 1, LoadFileOrEmbedded 2, ShowEmbedded 3).
        core::DiagStateApplied applied;
        applied.anchorPpq = state.sync.anchorDawPpq;
        applied.expandRepeats = state.sync.expandRepeats;
        applied.offsetMs = state.sync.displayOffsetMs;
        applied.follow = state.sync.followEnabled;
        applied.restoreStart = static_cast<int>(restoreStart);
        applied.visibleTracks = static_cast<int>(state.view.shownTracks.size()); // as saved (0: the default track)
        applied.zoom = state.view.zoom;
        applied.paper = state.view.paper == core::PaperMode::Dark ? "dark" : "light";
        applied.stateDrops = stateHandoff.droppedCount();
        log->postTimedLine([&applied](std::int64_t ns) { return core::formatStateAppliedEvent(ns, applied); });
    }

    sendChangeMessage();
}

void PluginProcessor::refreshAudioTrack()
{
    if (audioService == nullptr)
        return;
    // The audio track is part of the full version (standalone polish, decision D1): after the trial it is not decoded,
    // and until the license records are read it waits. The timer asks again, so a change of the license reaches it.
    const auto limited = licenseService->limited();
    const auto access = !limited   ? AudioTrackAccess::Pending
                        : *limited ? AudioTrackAccess::Locked
                                   : AudioTrackAccess::Allowed;
    // request() does nothing when neither the score, the rate nor the access changed (the usual case of the timer).
    audioService->request(loadService.getScore(), deviceSampleRate.load(std::memory_order_relaxed), access);
}

void PluginProcessor::markRestored(const std::shared_ptr<const core::LoadedScore>& score)
{
    if (score == nullptr)
        return;
    // The score may have arrived without having been adopted yet. It is marked as adopted (as a restored one) without
    // adopting it: its bytes, path and view must not reach the state (a user-opened score X that arrived just before a
    // state naming X was applied would otherwise overwrite the state's copy).
    const juce::ScopedLock lock(stateLock);
    adoptedScore = score;
    adoptedKind = core::ScoreRequestKind::Restore;
}

void PluginProcessor::adoptPayloadLocked(const core::LoadedScore& score)
{
    // The file's bytes become the copy that the next save embeds. A file too large to keep leaves no copy: an old one
    // would bring back another score.
    currentState.embeddedBytes = score.fileBytes;
    currentState.embeddedSha256 = score.fileBytes != nullptr ? score.fileSha256 : juce::String();
}

void PluginProcessor::adoptLoadedScore()
{
    const auto score = loadService.getScore();
    if (score == nullptr)
        return;

    const juce::ScopedLock lock(stateLock);
    if (adoptedScore.lock() == score)
        return;
    const auto kind = score->requestKind;

    // Rule A: only a score that the user opened changes anything that is serialised. A restored score, one loaded
    // with the "Load from network" consent, and one shown from the embedded copy leave the path, the view, the copy
    // and the host notification alone: what happens to a file that a saved state names must not show in the state
    // that is saved again (the path is normalised when the state is applied, see applyRuntimeState()).
    if (!core::shouldAdoptLoadedFile(kind) || score->origin == core::ScoreOrigin::Embedded)
    {
        adoptedScore = score; // nothing to copy into the state (these assignments cannot throw)
        adoptedKind = kind;
        return;
    }

    // The score is marked as adopted only after the state has been updated: if an allocation throws half way (and the
    // caller swallows it), the score is not adopted and the next call tries again.

    bool changed = false;
    const auto path = score->file.getFullPathName();
    if (currentState.filePath != path)
    {
        // A score that the user opened starts on the first track with tablature; the zoom and the scroll mode carry
        // over to it (see core::viewAfterLoadingFile).
        currentState.view = core::viewAfterLoadingFile(currentState.view, currentState.filePath, score->file);
        currentState.practice = core::practiceAfterLoadingFile(currentState.practice, currentState.filePath, score->file);
        currentState.filePath = path;
        changed = true;
    }

    // The user's file is copied into the payload (security: see core/state/EmbedPolicy.h; for a restored file the
    // user is offered "Save in project" instead, an explicit action).
    const auto previousSha = currentState.embeddedSha256;
    adoptPayloadLocked(*score);
    // The saved state now holds another file (or other content under the same path) than the host has stored.
    if (previousSha.isNotEmpty() && previousSha != currentState.embeddedSha256)
        changed = true;

    if (changed)
        hostNotificationPending = true;

    adoptedScore = score;
    adoptedKind = kind;
}

std::shared_ptr<const core::LoadedScore> PluginProcessor::getScore()
{
    // Out of memory while the state follows the score: the score is still handed out, the state stays as it is.
    try
    {
        adoptLoadedScore();
    }
    catch (...)
    {
    }
    return loadService.getScore();
}

void PluginProcessor::changeListenerCallback(juce::ChangeBroadcaster* source)
{
    // A message-thread entry point: nothing may escape to the host (out of memory); the state stays as it is.
    try
    {
    if (source != &loadService)
        return;

    // Remember a successfully loaded file in the state (usually done already by getScore() or here, whichever
    // came first).
    adoptLoadedScore();
    logScoreOutcome();
    refreshAudioTrack(); // a new score (or none): its audio track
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
    catch (...)
    {
    }
}

void PluginProcessor::logScoreOutcome()
{
    auto* const log = diagLog.get();
    if (log == nullptr)
        return;

    try
    {
        // The broadcaster folds change messages together, so each outcome is recognised by what it changed: a score with
        // a loadId not reported yet, or a failure count that went up. Each is reported once.
        if (const auto score = loadService.getScore(); score != nullptr && score->loadId != loggedLoadId)
        {
            loggedLoadId = score->loadId;
            core::DiagScoreLoaded loaded;
            // "ok-embedded": the file was not used and the copy saved in the project is shown.
            loaded.result = score->origin == core::ScoreOrigin::Embedded ? "ok-embedded" : "ok";
            loaded.bars = static_cast<int>(score->model.masterBars.size());
            loaded.expandedBars = static_cast<int>(score->expandedTimeline.entries().size());
            loaded.unexpandedBars = static_cast<int>(score->flatTimeline.entries().size());
            loaded.sha12 = score->fileSha256.substring(0, 12).toStdString(); // the digest that the load already made
            log->postTimedLine([&loaded](std::int64_t ns) { return core::formatScoreLoadedEvent(ns, loaded); });
        }

        if (const auto failures = loadService.getFailureCount(); failures != loggedFailureCount)
        {
            loggedFailureCount = failures;
            core::DiagScoreLoaded failed; // the bar counts stay empty
            failed.result = core::toString(loadService.getErrorKind()); // the name only, never the text of the error
            log->postTimedLine([&failed](std::int64_t ns) { return core::formatScoreLoadedEvent(ns, failed); });
        }
    }
    catch (...)
    {
        // Out of memory while making a row: the row is lost, nothing else changes.
    }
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

    // A score that is only the copy saved in the project does not count: the file itself is still unread.
    const auto current = loadService.getScore();
    if (current != nullptr && current->origin == core::ScoreOrigin::File &&
        current->file.getFullPathName() == checked.path)
        return {}; // already loaded
    return checked.path;
}

void PluginProcessor::loadPendingNetworkScore()
{
    // A message-thread entry point: nothing may escape to the host (out of memory); the state stays as it is.
    try
    {
    // The user asked for it: this is the only place where a restored network path is opened. The
    // path is already normalised (see getPendingNetworkPath()), so File(path) opens exactly it.
    const auto path = getPendingNetworkPath();
    if (path.isEmpty())
        return;

    // The copy saved in the project (if it is shown) stays until the file has loaded. A failed load keeps the shown score and reports the error.
    RestoreRequest request;
    request.tryFile = true;
    request.file = juce::File(path);
    request.kind = core::ScoreRequestKind::NetworkConsent; // consent to load is not consent to embed
    loadService.requestRestore(std::move(request));
    }
    catch (...)
    {
    }
}

core::SaveOffer PluginProcessor::currentSaveOffer()
{
    if (isStandaloneWrapper)
        return core::SaveOffer::None;
    const auto score = getScore(); // adopts a score that has just arrived, so adoptedKind is its kind
    if (score == nullptr)
        return core::SaveOffer::None;

    const juce::ScopedLock lock(stateLock);
    return core::decideSaveOffer(adoptedKind, score->origin == core::ScoreOrigin::File, currentState.embedEnabled,
                                 score->fileBytes != nullptr, score->fileSha256, currentState.embeddedSha256);
}

bool PluginProcessor::canSaveLoadedVersionInProject()
{
    return currentSaveOffer() != core::SaveOffer::None;
}

void PluginProcessor::saveLoadedVersionInProject()
{
    // A message-thread entry point: nothing may escape to the host (out of memory); the state stays as it is.
    try
    {
    if (currentSaveOffer() == core::SaveOffer::None)
        return;
    const auto score = loadService.getScore();
    if (score == nullptr)
        return;

    {
        const juce::ScopedLock lock(stateLock);
        adoptPayloadLocked(*score); // the explicit action that is allowed to copy the file into the project
    }
    sendChangeMessage();
    updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true));
    }
    catch (...)
    {
    }
}

juce::String PluginProcessor::getNoticeText()
{
    if (auto notice = loadService.getNoticeText(); notice.isNotEmpty())
        return notice;

    // A restored file whose version the project does not have (the digests are compared against the state as it is
    // now, so this follows a re-applied state and the button). The file name says what the button would copy.
    const auto loaded = loadService.getScore();
    const auto name = loaded != nullptr ? core::safeExternalText(loaded->file.getFileName()) : juce::String();
    switch (currentSaveOffer())
    {
    case core::SaveOffer::FileChanged:
        return "The score file " + name + " has changed since the project was saved.";
    case core::SaveOffer::NotSavedYet:
        return name + " is not saved in the project yet.";
    case core::SaveOffer::None:
        break;
    }

    // A score read from a file that was too large to keep: nothing of it is saved in the project.
    const auto score = loadService.getScore();
    if (!isStandaloneWrapper && getEmbedEnabled() && score != nullptr && score->origin == core::ScoreOrigin::File &&
        score->fileBytes == nullptr)
        return kTooLargeToEmbedNotice;
    return {};
}

bool PluginProcessor::getEmbedEnabled() const
{
    const juce::ScopedLock lock(stateLock);
    return currentState.embedEnabled;
}

void PluginProcessor::setEmbedEnabled(bool enabled)
{
    // A message-thread entry point: nothing may escape to the host (out of memory); the state stays as it is.
    try
    {
    const auto score = loadService.getScore();
    {
        const juce::ScopedLock lock(stateLock);
        if (currentState.embedEnabled == enabled)
            return;
        currentState.embedEnabled = enabled;
        // Switching embedding on is an explicit user action: the loaded file (if there is one with bytes) becomes the
        // project's copy now. This also makes "off, open a file, on" work: the copy is the file on screen.
        if (enabled && !isStandaloneWrapper && score != nullptr &&
            core::shouldAdoptOnEmbedToggledOn(score->origin == core::ScoreOrigin::File, score->fileBytes != nullptr))
            adoptPayloadLocked(*score);
    }

    sendChangeMessage();
    updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true));
    }
    catch (...)
    {
    }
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

core::PracticeSettings PluginProcessor::getPracticeSettings() const
{
    const juce::ScopedLock lock(stateLock);
    return currentState.practice;
}

void PluginProcessor::setPracticeSettings(const core::PracticeSettings& settings)
{
    const auto clean = core::sanitizedPractice(settings);
    {
        const juce::ScopedLock lock(stateLock);
        if (currentState.practice == clean)
            return;
        currentState.practice = clean;
    }

    sendChangeMessage();
    updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true));
}

void PluginProcessor::setOutputLatencySeconds(double seconds) noexcept
{
    outputLatencySeconds.store(core::sanitizedOutputLatency(seconds), std::memory_order_relaxed);
}

core::AudioTrackSettings PluginProcessor::getAudioTrackSettings() const
{
    const juce::ScopedLock lock(stateLock);
    return currentState.audioTrack;
}

void PluginProcessor::setAudioTrackSettings(const core::AudioTrackSettings& settings)
{
    const auto clean = core::sanitizedAudioTrack(settings);
    {
        const juce::ScopedLock lock(stateLock);
        if (currentState.audioTrack == clean)
            return;
        currentState.audioTrack = clean;
    }
    sendChangeMessage();
    updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true));
}

core::MetronomeSettings PluginProcessor::getMetronomeSettings() const
{
    const juce::ScopedLock lock(stateLock);
    return currentState.metronome;
}

void PluginProcessor::setMetronomeSettings(const core::MetronomeSettings& settings)
{
    const auto clean = core::sanitizedMetronome(settings);
    {
        const juce::ScopedLock lock(stateLock);
        if (currentState.metronome == clean)
            return;
        currentState.metronome = clean;
    }

    if (isStandaloneWrapper)
        metronome.setSettings(clean);
    sendChangeMessage();
    updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true));
}

core::SyncSettings PluginProcessor::getSyncSettings() const
{
    const juce::ScopedLock lock(stateLock);
    return currentState.sync;
}

void PluginProcessor::forceStandaloneFollow(core::SyncSettings& settings) const noexcept
{
    // The standalone app has no Follow toggle and always follows its own playback (owner's decision, 2026-11-28): a
    // saved follow="0" (from a version that had the toggle) is ignored, and the state is saved with follow="1".
    if (isStandaloneWrapper)
        settings.followEnabled = true;
}

void PluginProcessor::setSyncSettings(const core::SyncSettings& requested)
{
    auto settings = requested;
    forceStandaloneFollow(settings);
    {
        const juce::ScopedLock lock(stateLock);
        if (currentState.sync == settings)
            return;
        currentState.sync = settings;
    }

    if (auto* const log = diagLog.get())
        log->postTimedLine(
            [&settings](std::int64_t ns) {
                return core::formatSettingsEvent(ns, settings.anchorDawPpq, settings.expandRepeats, settings.displayOffsetMs,
                                                 settings.followEnabled);
            });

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

core::ForcedHeights PluginProcessor::getForcedEditorHeights() const
{
    const juce::ScopedLock lock(stateLock);
    return forcedEditorHeights;
}

void PluginProcessor::setForcedEditorHeights(const core::ForcedHeights& heights)
{
    const juce::ScopedLock lock(stateLock);
    forcedEditorHeights = heights;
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

const core::HostIdentity& PluginProcessor::getHostIdentity()
{
    // Computed once: a function-local static is initialised thread-safely, whichever thread asks first.
    // Hosts that JUCE does not know report "Unknown"; their executable name still identifies them.
    static const core::HostIdentity identity = core::identifyHost(
        juce::PluginHostType().getHostDescription(),
        juce::File::getSpecialLocation(juce::File::hostApplicationPath).getFullPathName());
    return identity;
}

juce::String PluginProcessor::getHostDescription()
{
    return core::describeHost(getHostIdentity());
}

} // namespace tss::plugin

// Entry point required by the JUCE plugin wrappers; it must live in the global namespace.
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new tss::plugin::PluginProcessor();
}
