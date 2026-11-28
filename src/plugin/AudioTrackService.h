// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/CancellationToken.h"
#include "core/score/LoadedScore.h"
#include "core/sync/AudioTrackStatus.h"
#include "core/sync/StandaloneAudioTrack.h"

#include <atomic>
#include <cstdint>
#include <memory>

#include <juce_events/juce_events.h>

namespace tss::plugin
{

/**
 * Whether the audio track may be decoded (standalone polish, decision D1: the audio track is part of the full version).
 * Pending while the license records have not been read yet: nothing is decoded until they say.
 */
enum class AudioTrackAccess
{
    Allowed,
    Pending,
    Locked
};

/**
 * Loads the audio track of the standalone app's score in the background (embedded audio, PR 6): reads the audio entry
 * of the .gp archive (Assets/EmbeddedFilePath), decodes it (WAV or MP3) and converts it to the sample rate of the audio
 * device (tss::audio::decodeEmbeddedAudio), then hands it to the core::StandaloneAudioTrack of the processor
 * (setBuffer, on the message thread). The whole file is decoded up front and kept in memory, so playback never reads
 * a file and a repeat can jump at once.
 *
 * When. request() for every new score and whenever the device's sample rate changes (the buffer must be at the device
 * rate to play). A score without audio, or one whose audio is not an embedded file, is settled at once (no job).
 *
 * Threading: everything except the destructor is for the message thread. A job only reads its own copies (the score
 * is held by a shared pointer), polls its own cancellation token, and hands the result back with
 * MessageManager::callAsync; a result for an older request is dropped (generation counter). The destructor cancels the
 * job and waits for it (bounded).
 *
 * The token that ties a buffer to the editor's mapping is the score's LoadedScore::loadId (see
 * core::AudioTrackBuffer::scoreToken): unique per load, never reused. The buffer keeps its score alive as well.
 *
 * The service broadcasts a change message whenever its status changes.
 */
class AudioTrackService final : public juce::ChangeBroadcaster
{
public:
    /** Largest audio entry that is read (bytes, uncompressed): above every file Guitar Pro can fit in 256 MiB. */
    static constexpr std::int64_t kMaxAudioEntryBytes = 320LL * 1024 * 1024;

    explicit AudioTrackService(core::StandaloneAudioTrack& track);
    ~AudioTrackService() override;

    /**
     * Loads the audio of `score` (may be null) for `deviceSampleRate` (0 while no device runs: then nothing is decoded
     * until a rate is known). The same score at the same rate and access again does nothing.
     *
     * Without `access` Allowed nothing is decoded, and a buffer that was published is released (retired: the memory
     * goes once the audio thread has left it). A score with an embedded audio track then reports NeedsLicense (Locked)
     * or Loading "Checking the license" (Pending); the other states (no track, not embedded) are reported as always.
     */
    void request(std::shared_ptr<const core::LoadedScore> score, double deviceSampleRate,
                 AudioTrackAccess access = AudioTrackAccess::Allowed);

    const core::AudioLoadStatus& status() const noexcept
    {
        return currentStatus;
    }

private:
    void setStatus(core::AudioLoadStatus status);
    void cancelRunningJob();

    core::StandaloneAudioTrack& track;
    std::shared_ptr<const core::LoadedScore> requestedScore;
    double requestedRate = 0.0;
    AudioTrackAccess requestedAccess = AudioTrackAccess::Allowed;
    core::AudioLoadStatus currentStatus;
    // The status of the buffer that was last published (shown again when that buffer is kept for a rate).
    core::AudioLoadStatus readyStatus;
    std::shared_ptr<std::atomic<std::uint64_t>> latestGeneration = std::make_shared<std::atomic<std::uint64_t>>(0);
    std::shared_ptr<core::CancellationToken> runningToken;

    // Declared last so the pool is destroyed (and its job finished) before the members above.
    juce::ThreadPool pool{juce::ThreadPool::Options().withThreadName("TabScoreSync audio").withNumberOfThreads(1)};

    JUCE_DECLARE_WEAK_REFERENCEABLE(AudioTrackService)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AudioTrackService)
};

} // namespace tss::plugin
