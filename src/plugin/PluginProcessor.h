// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/HostIdentity.h"
#include "core/diag/DiagLogWriter.h"
#include "core/layout/EditorSize.h"
#include "core/state/EmbedPolicy.h"
#include "core/state/PluginState.h"
#include "core/state/PluginStateBytes.h"
#include "core/state/StateHandoff.h"
#include "core/sync/AudioTrackSettings.h"
#include "core/sync/MetronomeSettings.h"
#include "core/sync/PracticeSettings.h"
#include "core/sync/StandaloneAudioTrack.h"
#include "core/sync/StandaloneMetronome.h"
#include "core/sync/StandaloneSettings.h"
#include "core/sync/StandaloneTransport.h"
#include "core/sync/SyncSettings.h"
#include "core/sync/TransportSnapshot.h"
#include "plugin/AudioTrackService.h"
#include "plugin/LicenseService.h"
#include "plugin/OutputLatencySink.h"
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
    transport. The standalone app has no input bus (it never opens an audio input) and outputs silence.

    Standalone. In the standalone app (wrapperType_Standalone) there is no host transport: processBlock moves the
    internal StandaloneTransport along instead and publishes that. It advances "score seconds" only and never
    touches the score or the tempo map; the editor (message thread) turns the seconds into PPQ.

    Metronome. Only the standalone app plays a click (Phase 6d; FR-SA-4): processBlock adds it to the cleared output,
    from the block that the internal transport has just advanced. The plugin formats never reach that code (they
    pass the audio through unchanged, see processBlock()). The click array comes from the loaded score through a
    core::StandaloneMetronome (a SeqLock record plus a retire list, see its class comment).

    Audio track. The standalone app also plays the audio embedded in the score (embedded audio, PR 6): an
    AudioTrackService decodes it in the background for the device's sample rate and hands it to `audioTrack`, which
    processBlock reads at the transport position (the editor publishes how the score maps to the audio). The plugin
    formats never reach that code either. The sum of the audio and the click is limited to [-1, 1].

    Threading. The audio thread touches only `transportSnapshot`, `blockCounter`, the audio side of
    `standaloneTransport`, of `metronome` and of `audioTrack`, `deviceSampleRate` (and, through setStateInformation, the
    lock-free StateHandoff). When the diagnostic log is on (`diagLog`, plugin build only; see core::DiagLogWriter), the
    audio thread also copies one fixed-size record per block into the log's pre-allocated ring (pushBlock) and, in
    prepareToPlay, releaseResources and a setStateInformation call from a thread other than the message thread, writes a
    few atomics (notePrepare, noteRelease, noteSetStateOffThread); the log's own thread does all the file I/O. Everything
    else below "message thread" is for the message thread; `stateLock` guards `currentState` because hosts may call
    getStateInformation on other threads.

    The processor is a ChangeBroadcaster: it sends a change message whenever the score, the load
    status or the sync settings change, so an open editor can refresh itself.
*/
class PluginProcessor final : public juce::AudioProcessor,
                              public juce::ChangeBroadcaster,
                              private juce::ChangeListener,
                              private juce::Timer,
                              public OutputLatencySink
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

    /**
     * Informational text about how the score was restored or saved ("The score file has changed since the project was
     * saved.", "Score file not found: ... Showing the copy saved in the project.", "The score file is larger than
     * 64 MiB and is not saved in the project."); empty when there is none. Message thread.
     */
    juce::String getNoticeText();

    /**
     * Whether to offer "Save in project": a score restored from a state's path (never one the user
     * opened) is shown, embedding is on and the project's copy is missing or has another SHA-256 (core::decideSaveOffer).
     * Plugin build only. Message thread.
     */
    bool canSaveLoadedVersionInProject();
    /** The user pressed the button: the loaded file's bytes become the project's copy and the host is told. */
    void saveLoadedVersionInProject();

    /** Whether this instance writes the score file into the saved project (Phase 3e; per instance, default on). */
    bool getEmbedEnabled() const;
    /** A change made by the user (message thread): stores it, tells the editor and the host. */
    void setEmbedEnabled(bool enabled);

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

    /**
     * The metronome of the standalone app: the editor publishes the click schedule through it (message thread only).
     * Nothing plays in the plugin build.
     */
    core::StandaloneMetronome& getStandaloneMetronome() noexcept
    {
        return metronome;
    }

    /**
     * The delay from the processing of a block to hearing it, in seconds (core::sanitizedOutputLatency). The standalone
     * app sets it from the audio device (StandaloneApp.cpp watches the device manager, on the message thread) and the
     * editor delays the cursor by it while playing (core::compensatedSeconds). 0 until a device reports one. The audio
     * thread never reads it. Message thread.
     */
    double getOutputLatencySeconds() const noexcept
    {
        return outputLatencySeconds.load(std::memory_order_relaxed);
    }
    void setOutputLatencySeconds(double seconds) noexcept override;

    /** The audio track of the standalone app: the editor publishes the mapping through it (message thread only). */
    core::StandaloneAudioTrack& getAudioTrack() noexcept
    {
        return audioTrack;
    }

    /** The loading of the audio track (status and change messages for the editor); null in the plugin build. */
    AudioTrackService* getAudioTrackService() noexcept
    {
        return audioService.get();
    }

    core::AudioTrackSettings getAudioTrackSettings() const;
    /** A change made by the user (message thread): stores it (forced into range) and tells the editor and the host. */
    void setAudioTrackSettings(const core::AudioTrackSettings& settings);

    core::MetronomeSettings getMetronomeSettings() const;
    /** A change made by the user (message thread): stores it (forced into range), applies it to the metronome and tells
        the editor and the host. */
    void setMetronomeSettings(const core::MetronomeSettings& settings);

    core::StandaloneSettings getStandaloneSettings() const;
    /** A change made by the user (message thread): stores it (forced into range) and tells the editor and the host. */
    void setStandaloneSettings(const core::StandaloneSettings& settings);

    core::PracticeSettings getPracticeSettings() const;
    /** A change made by the user (message thread, standalone app): stores it (sanitized) and tells the editor and the host. */
    void setPracticeSettings(const core::PracticeSettings& settings);

    core::SyncSettings getSyncSettings() const;
    /** In the standalone app Follow is always on, whatever `settings` says. */
    void setSyncSettings(const core::SyncSettings& settings);

    /** The track, zoom and auto-scroll mode of the view (message thread only, like getScore()). They live here, not in the editor, so they survive a
        closed editor and are saved with the project. */
    core::ViewState getViewState();
    /** A change made by the user (message thread): stores it (forced into range), tells the editor and the
        host that the saved state changed. The same value again does nothing. */
    void setViewState(const core::ViewState& view);

    /**
     * The heights that were forced on the editor (by the score-dependent minimum) rather than chosen by the user, since
     * the user last saved a height (core::ForcedHeights). Not saved: it only lets a reopened editor recognise them (see
     * core::decideEditorSizeSave). Message thread.
     */
    core::ForcedHeights getForcedEditorHeights() const;
    void setForcedEditorHeights(const core::ForcedHeights& heights);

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

    /** Who hosts the plugin (see core::identifyHost). Computed once; first called from the constructor. */
    static const core::HostIdentity& getHostIdentity();

    /** Host text for the Info panel, e.g. "Cakewalk Sonar" or "Bitwig Studio (identified from BitwigPluginHost64.exe)". */
    static juce::String getHostDescription();

    /** The diagnostic log of this instance, or null when it is off (no enable file when the processor was created, or the
        standalone app). Message thread callers post rows to it (core::DiagLogWriter::postLine); never the audio thread. */
    core::DiagLogWriter* getDiagnosticLog() const noexcept
    {
        return diagLog.get();
    }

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
    // Keeps the license state of the process alive while a plugin instance exists (an editor that is closed and
    // opened again finds it evaluated). Constructing it only reads the computer's identity and starts an idle thread;
    // the first editor starts the evaluation (LicenseService).
    // It never touches the audio thread, and the plugin state saved in projects knows nothing of it.
    juce::SharedResourcePointer<LicenseService> licenseService;

    // Room for a state without an embedded file (a few hundred bytes); never allocated again. A state that embeds a
    // score (up to core::kMaxStateBlockBytes) makes StateHandoff::offer allocate once (the documented exception).
    static constexpr std::size_t kStateHandoffCapacity = 64 * 1024;
    static constexpr int kStatePickupHz = 10;

    /** The buses for the wrapper that is creating the processor (callable before the base class exists). */
    static BusesProperties makeBusesProperties();

    void changeListenerCallback(juce::ChangeBroadcaster* source) override;
    void timerCallback() override;

    /** Parses and applies a state on the message thread. Ignores unreadable data. */
    void applyStateBytes(const void* data, std::size_t size);
    void applyRuntimeState(const core::PluginState& state);
    /**
     * Makes the saved state follow the score that the load service holds (once per score). Only a score that the user
     * opened changes the state: it sets the path, takes the file's bytes and SHA-256 as the embedded copy (replacing
     * the old one) and resets the track of the view (core::viewAfterLoadingFile). A restored, consented or embedded
     * score changes nothing that is serialised (rule A: what happens to a restored file must not show in the saved
     * state, see core/state/EmbedPolicy.h). Idempotent; message thread.
     */
    void adoptLoadedScore();
    /** What to offer for the loaded score right now (message thread). */
    core::SaveOffer currentSaveOffer();
    /** A state that names the file which is loaded already was applied: from now on that score counts as restored. */
    void markRestored(const std::shared_ptr<const core::LoadedScore>& score);
    /** Makes the payload of the state the bytes of `score` (a file). stateLock held. */
    void adoptPayloadLocked(const core::LoadedScore& score);
    /**
     * Publishes the host transport to transportSnapshot and, when the diagnostic log is on, one record of the block to its
     * ring (`bypassed`: called from processBlockBypassed). Audio thread only; no allocation, locks or I/O.
     */
    void publishTransport(int numSamples, bool bypassed) noexcept;
    /** Posts the score-loaded row for a newly adopted score or a load that failed for good (message thread). */
    void logScoreOutcome();
    /** Standalone app only: adds the click of the block that publishTransport() has just advanced. Audio thread. */
    void addMetronome(juce::AudioBuffer<float>& buffer) noexcept;
    /** Standalone app only: adds the audio track of that block, then limits the output to [-1, 1]. Audio thread. */
    void addAudioTrack(juce::AudioBuffer<float>& buffer) noexcept;
    /** Standalone app: asks the audio service for the current score at the current device rate (message thread). */
    void refreshAudioTrack();
    /** Standalone app: turns Follow on in `settings` (the app has no Follow toggle). Does nothing in the plugin. */
    void forceStandaloneFollow(core::SyncSettings& settings) const noexcept;

    const bool isStandaloneWrapper;

    // Written by the audio thread only.
    core::TransportSnapshot transportSnapshot;
    std::uint64_t blockCounter = 0;
    // Commands from the message thread (single writer), position kept by the audio thread.
    core::StandaloneTransport standaloneTransport;
    // The block that the last publishTransport() call advanced (standalone app; audio thread only).
    core::StandaloneBlock standaloneBlock;
    // The clicks (standalone app): settings and schedule from the message thread, voice on the audio thread.
    core::StandaloneMetronome metronome;
    // The embedded audio (standalone app): buffer and mapping from the message thread, reading on the audio thread.
    core::StandaloneAudioTrack audioTrack;
    // The sample rate of the audio device (prepareToPlay, any thread); the message thread polls it for the audio track.
    std::atomic<double> deviceSampleRate{0.0};
    // Output latency of the audio device (see getOutputLatencySeconds()); message thread only, an atomic only so that a
    // read from another thread is harmless.
    std::atomic<double> outputLatencySeconds{0.0};

    // Hand-off of setStateInformation data from any thread to the message thread.
    core::StateHandoff stateHandoff{kStateHandoffCapacity, core::kMaxStateBlockBytes};
    // Number of times a pending block could not be discarded (see applyStateBytes()); diagnostics only.
    std::atomic<std::uint64_t> discardFailures{0};
    // Sequence number of the last applied state (see StateHandoff); guarded by stateLock.
    std::uint64_t lastAppliedSequence = 0;

    mutable juce::CriticalSection stateLock;
    core::PluginState currentState; // guarded by stateLock
    core::ForcedHeights forcedEditorHeights; // not serialised; guarded by stateLock
    bool hostNotificationPending = false; // the saved path changed and the host has not been told; guarded by stateLock

    // The score that the saved state has last been made to follow (see adoptLoadedScore()); guarded by stateLock. Weak:
    // a dropped score (and its bytes) must not be kept alive by this.
    std::weak_ptr<const core::LoadedScore> adoptedScore;
    // How the adopted score is treated: the kind it was requested with (LoadedScore::requestKind, which travels with the
    // request, so a score is never adopted with the kind of a later request), except that a state that is applied
    // while the same file is loaded turns it into Restore (markRestored()). Guarded by stateLock.
    core::ScoreRequestKind adoptedKind = core::ScoreRequestKind::Restore;
    // The block that timerCallback() has taken from the hand-off and is still parsing, so that getStateInformation()
    // can return it meanwhile; guarded by stateLock, with its sequence number.
    std::shared_ptr<const juce::MemoryBlock> inFlightBlock;
    std::uint64_t inFlightSequence = 0;

    // Declared after isStandaloneWrapper (the tempo maps are built only for the standalone app; only the plugin build
    // keeps the bytes of a file, to embed them).
    ScoreLoadService loadService{isStandaloneWrapper, !isStandaloneWrapper};
    // Standalone app only (the plugin build gets no extra thread). After audioTrack: it hands buffers to it, and its
    // jobs end in its destructor, before audioTrack is destroyed.
    std::unique_ptr<AudioTrackService> audioService;

    // The diagnostic log (plugin build only, and only when the enable file existed when the processor was created; else
    // null, and never changed afterwards because the audio thread reads it without synchronisation). After loadService
    // and licenseService; the destructor resets it first of all (after stopping the timer and the load notifications).
    std::unique_ptr<core::DiagLogWriter> diagLog;
    // What logScoreOutcome() has reported (message thread): the loadId of the last adopted score and the failure count.
    std::uint64_t loggedLoadId = 0;
    std::uint64_t loggedFailureCount = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginProcessor)
};

} // namespace tss::plugin
