// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/state/PluginState.h"
#include "core/state/StateHandoff.h"
#include "core/sync/StandaloneSettings.h"
#include "core/sync/StandaloneTransport.h"
#include "core/sync/SyncSettings.h"
#include "core/sync/TransportSnapshot.h"
#include "plugin/ScoreLoadService.h"

#include <atomic>
#include <cstdint>
#include <memory>

#include <juce_audio_processors/juce_audio_processors.h>

namespace tss::plugin
{

/** Audio processor of TabScoreSync.

    The plugin never touches the audio: buffers are passed through unchanged. processBlock only
    publishes the host transport to a TransportSnapshot; the editor reads it and follows the
    transport.

    Standalone. In the standalone app (wrapperType_Standalone) there is no host transport: processBlock moves the
    internal StandaloneTransport along instead and publishes that. It advances "score seconds" only and never
    touches the score or the tempo map; the editor (message thread) turns the seconds into PPQ.

    Threading. The audio thread touches only `transportSnapshot`, `blockCounter`, the audio side of
    `standaloneTransport` (and, through setStateInformation, the lock-free StateHandoff). Everything else below "message thread" is
    for the message thread; `stateLock` guards `currentState` because hosts may call
    getStateInformation on other threads.

    The processor is a ChangeBroadcaster: it sends a change message whenever the score, the load
    status or the sync settings change, so an open editor can refresh itself.
*/
class PluginProcessor final : public juce::AudioProcessor,
                              public juce::ChangeBroadcaster,
                              private juce::ChangeListener,
                              private juce::Timer
{
public:
    PluginProcessor();
    ~PluginProcessor() override;

    // juce::AudioProcessor
    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;
    /** Bypassed hosts still deliver the transport; publish it and pass the audio through. */
    void processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;
    using juce::AudioProcessor::processBlockBypassed;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    const juce::String getName() const override;
    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    double getTailLengthSeconds() const override;

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int index, const juce::String& newName) override;

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    // ---- Message thread API (used by the editor) ----

    /** The transport as written by the last processBlock calls. Safe to read from any thread. */
    const core::TransportSnapshot& getTransportSnapshot() const noexcept
    {
        return transportSnapshot;
    }

    /** Starts loading a score file in the background and remembers it in the state when done. */
    void openScore(const juce::File& file);

    /** The loaded score, or null. Message thread only (it first lets the saved state follow a score that has just
        been loaded, see adoptLoadedScore()). */
    std::shared_ptr<const core::LoadedScore> getScore();

    bool isLoadingScore() const noexcept
    {
        return loadService.isLoading();
    }

    /** User-visible text of the last failed load; empty if there is none. */
    juce::String getLoadErrorText() const
    {
        return loadService.getErrorText();
    }

    /** True in the standalone app, where the editor drives the internal transport. */
    bool isStandaloneApp() const noexcept
    {
        return isStandaloneWrapper;
    }

    /**
     * The internal transport of the standalone app. The command methods (play, seek, rate) are for the message thread
     * only. Nothing moves it in the plugin build.
     */
    core::StandaloneTransport& getStandaloneTransport() noexcept
    {
        return standaloneTransport;
    }

    core::StandaloneSettings getStandaloneSettings() const;
    /** A change made by the user (message thread): stores it (forced into range) and tells the editor and the host. */
    void setStandaloneSettings(const core::StandaloneSettings& settings);

    core::SyncSettings getSyncSettings() const;
    void setSyncSettings(const core::SyncSettings& settings);

    /** The track, zoom and auto-scroll mode of the view (message thread only, like getScore()). They live here, not in the editor, so they survive a
        closed editor and are saved with the project. */
    core::ViewState getViewState();
    /** A change made by the user (message thread): stores it (forced into range), tells the editor and the
        host that the saved state changed. The same value again does nothing. */
    void setViewState(const core::ViewState& view);

    /** Remembers the editor size for the saved state. */
    void setEditorSize(int width, int height);
    /** Size from the saved state; {0, 0} when none was stored. */
    juce::Point<int> getSavedEditorSize() const;

    /** Path of the score in the saved state (may point to a file that failed to load). */
    juce::String getStatePath() const;

    /**
     * Path of a score that a restored state points to on a network location (UNC path) and that has
     * not been loaded; empty otherwise. Such a path is never opened automatically (it could leak
     * credentials or stall); the editor offers a button that calls loadPendingNetworkScore().
     */
    juce::String getPendingNetworkPath() const;

    /** Loads the score named by getPendingNetworkPath() (an explicit user action). */
    void loadPendingNetworkScore();

    /** Host name for diagnostics, e.g. "Cakewalk Sonar" or "Unknown (LUNA.exe)". */
    static juce::String getHostDescription();

    /** Number of states that setStateInformation had to drop (busy slot or too large). */
    std::uint64_t getDroppedStateCount() const noexcept
    {
        return stateHandoff.droppedCount();
    }

    /** Number of times an older pending state could not be discarded before a newer one was applied. */
    std::uint64_t getDiscardFailureCount() const noexcept
    {
        return discardFailures.load(std::memory_order_relaxed);
    }

private:
    // Room for a state without an embedded file (a few hundred bytes); never allocated again.
    static constexpr std::size_t kStateHandoffCapacity = 64 * 1024;
    static constexpr int kStatePickupHz = 10;

    void changeListenerCallback(juce::ChangeBroadcaster* source) override;
    void timerCallback() override;

    /** Parses and applies a state on the message thread. Ignores unreadable data. */
    void applyStateBytes(const void* data, std::size_t size);
    void applyRuntimeState(const core::PluginState& state);
    /**
     * Makes the saved state name the score that the load service holds: sets the path and, for a score the user
     * opened, resets the track of the view (core::viewAfterLoadingFile). Idempotent; message thread.
     */
    void adoptLoadedScore();
    /** Publishes the host transport to transportSnapshot. Audio thread only; no allocation or locks. */
    void publishTransport(int numSamples) noexcept;

    const bool isStandaloneWrapper;

    // Written by the audio thread only.
    core::TransportSnapshot transportSnapshot;
    std::uint64_t blockCounter = 0;
    // Commands from the message thread (single writer), position kept by the audio thread.
    core::StandaloneTransport standaloneTransport;

    // Hand-off of setStateInformation data from any thread to the message thread.
    core::StateHandoff stateHandoff{kStateHandoffCapacity};
    // Number of times a pending block could not be discarded (see applyStateBytes()); diagnostics only.
    std::atomic<std::uint64_t> discardFailures{0};
    // Sequence number of the last applied state (see StateHandoff); guarded by stateLock.
    std::uint64_t lastAppliedSequence = 0;

    mutable juce::CriticalSection stateLock;
    core::PluginState currentState; // guarded by stateLock
    bool hostNotificationPending = false; // the saved path changed and the host has not been told; guarded by stateLock

    // Declared after isStandaloneWrapper (the tempo maps are built only for the standalone app).
    ScoreLoadService loadService{isStandaloneWrapper};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginProcessor)
};

} // namespace tss::plugin
