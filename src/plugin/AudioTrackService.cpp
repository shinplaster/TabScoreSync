// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "plugin/AudioTrackService.h"

#include "audio/EmbeddedAudioDecoder.h"
#include "audio/SignalsmithTimeStretcher.h"
#include "core/gpif/GpArchiveReader.h"

#include <cmath>
#include <cstdio>
#include <new>
#include <utility>

namespace tss::plugin
{

namespace
{

constexpr int kShutdownWaitMs = 4000;

/** The decoded audio and the score it belongs to, kept alive together while the audio thread may read them. */
struct BufferOwner
{
    std::shared_ptr<const audio::DecodedAudio> audio;
    std::shared_ptr<const core::LoadedScore> score;
    /** The stretchers for other speeds (only the audio thread uses them once published); may be null. */
    std::shared_ptr<core::AudioStretchKit> stretch;
};

struct JobOutcome
{
    core::AudioLoadStatus status;
    std::shared_ptr<const audio::DecodedAudio> audio;
    std::shared_ptr<core::AudioStretchKit> stretch;
};

std::string rateText(double rate)
{
    const double khz = rate / 1000.0;
    char text[32];
    if (std::abs(khz - std::round(khz)) < 0.05)
        std::snprintf(text, sizeof(text), "%.0f kHz", khz);
    else
        std::snprintf(text, sizeof(text), "%.1f kHz", khz);
    return text;
}

JobOutcome runJob(const core::LoadedScore& score, double deviceRate, const core::CancellationToken& cancel)
{
    JobOutcome outcome;
    const auto& entryName = score.model.backingTrack->embeddedFilePath;
    // The bytes the score was read from when they were kept (the plugin build), otherwise the file again.
    core::EntryResult entry =
        score.fileBytes != nullptr
            ? core::GpArchiveReader::readEntry(score.fileBytes->getData(), score.fileBytes->getSize(), entryName,
                                               AudioTrackService::kMaxAudioEntryBytes, &cancel)
            : core::GpArchiveReader::readEntry(score.file, entryName, AudioTrackService::kMaxAudioEntryBytes, &cancel);
    if (entry.error == core::LoadError::Cancelled)
        return outcome;
    if (!entry.ok())
    {
        outcome.status.state = core::AudioLoadState::Failed;
        outcome.status.detail = entry.error == core::LoadError::TooLarge
                                    ? "The audio track is too large"
                                    : "The audio track cannot be read from the file";
        return outcome;
    }

    const auto decoded =
        audio::decodeEmbeddedAudio(entry.bytes->getData(), entry.bytes->getSize(), deviceRate, &cancel);
    if (decoded.status == audio::DecodeStatus::Cancelled)
        return outcome;
    if (decoded.status != audio::DecodeStatus::Ok || decoded.audio == nullptr)
    {
        outcome.status.state = core::AudioLoadState::Failed;
        outcome.status.detail = decoded.message;
        return outcome;
    }
    outcome.status.state = core::AudioLoadState::Ready;
    outcome.status.detail = std::string(audio::audioFileKindName(decoded.kind)) + " \xC2\xB7 " +
                            rateText(decoded.audio->sourceSampleRate) + " \xC2\xB7 " +
                            core::formatAudioDuration(decoded.audio->durationSeconds);
    outcome.audio = decoded.audio;
    // The stretchers for speeds other than 100 % (allocated here, not on the audio thread). Without them (out of memory)
    // the audio plays at 100 % only.
    outcome.stretch = audio::makeStretchKit(deviceRate);
    return outcome;
}

} // namespace

AudioTrackService::AudioTrackService(core::StandaloneAudioTrack& audioTrack)
    : track(audioTrack)
{
}

AudioTrackService::~AudioTrackService()
{
    latestGeneration->fetch_add(1);
    cancelRunningJob();
    pool.removeAllJobs(true, kShutdownWaitMs);
}

void AudioTrackService::cancelRunningJob()
{
    if (runningToken != nullptr)
        runningToken->cancel();
    runningToken.reset();
}

void AudioTrackService::setStatus(core::AudioLoadStatus status)
{
    if (status == currentStatus)
        return;
    currentStatus = std::move(status);
    sendChangeMessage();
}

void AudioTrackService::request(std::shared_ptr<const core::LoadedScore> score, double deviceSampleRate,
                                AudioTrackAccess access)
{
    jassert(juce::MessageManager::existsAndIsCurrentThread());
    const double rate = std::isfinite(deviceSampleRate) && deviceSampleRate > 0.0 ? deviceSampleRate : 0.0;
    if (score == requestedScore && rate == requestedRate && access == requestedAccess)
        return;
    const bool scoreChanges = score != requestedScore;
    const bool allowed = access == AudioTrackAccess::Allowed;
    // Back to the rate the published buffer already has (the device went to another rate and back before the job for it
    // finished, or a rate of 0 while the device restarted): keep it, nothing to decode.
    const auto& published = track.buffer();
    if (allowed && requestedAccess == AudioTrackAccess::Allowed && !scoreChanges && score != nullptr && rate > 0.0 &&
        published.samples != nullptr && published.scoreToken == score->loadId && published.sampleRate == rate)
    {
        latestGeneration->fetch_add(1);
        cancelRunningJob();
        requestedRate = rate;
        if (currentStatus.state == core::AudioLoadState::Loading)
            setStatus(readyStatus);
        return;
    }
    requestedScore = score;
    requestedRate = rate;
    requestedAccess = access;

    // A new request supersedes the running job.
    const std::uint64_t generation = latestGeneration->fetch_add(1) + 1;
    cancelRunningJob();

    // The old buffer stops at once for another score (its token no longer matches anyway); for a new device rate it
    // stays until the new one is ready (it cannot play at the wrong rate: the audio thread checks the rate).
    // Without access nothing may play or stay in memory: released at once (retired; collectRetired() frees it).
    if (scoreChanges || !allowed)
        track.setBuffer({});

    const auto* backing = score != nullptr && score->model.backingTrack ? &*score->model.backingTrack : nullptr;
    if (backing == nullptr)
    {
        setStatus({core::AudioLoadState::NoTrack, {}});
        return;
    }
    if (backing->source != core::BackingTrackSource::Local)
    {
        setStatus({core::AudioLoadState::NotLocal, {}});
        return;
    }
    if (backing->embeddedFilePath.empty() || (score->fileBytes == nullptr && score->file == juce::File()))
    {
        setStatus({core::AudioLoadState::NotEmbedded, {}});
        return;
    }
    if (access == AudioTrackAccess::Locked)
    {
        setStatus({core::AudioLoadState::NeedsLicense, {}});
        return;
    }
    if (access == AudioTrackAccess::Pending)
    {
        setStatus({core::AudioLoadState::Loading, "Checking the license"});
        return;
    }
    if (rate <= 0.0)
    {
        // No device yet: decode as soon as its rate is known (request() again).
        setStatus({core::AudioLoadState::Loading, "Waiting for the audio device"});
        return;
    }

    try
    {
        runningToken = std::make_shared<core::CancellationToken>();
        auto token = runningToken;
        setStatus({core::AudioLoadState::Loading, {}});

        juce::WeakReference<AudioTrackService> weakThis(this);
        auto generationCounter = latestGeneration;
        pool.addJob(
            [weakThis, generationCounter, generation, score, rate, token]()
            {
                // Nothing may escape a pool thread (std::terminate).
                auto outcome = std::make_shared<JobOutcome>();
                try
                {
                    if (generationCounter->load() != generation)
                        return;
                    *outcome = runJob(*score, rate, *token);
                }
                catch (const std::bad_alloc&)
                {
                    outcome->status = {core::AudioLoadState::Failed, "Not enough memory for the audio track"};
                    outcome->audio.reset();
                }
                catch (...)
                {
                    outcome->status = {core::AudioLoadState::Failed, "The audio track cannot be read"};
                    outcome->audio.reset();
                }
                if (generationCounter->load() != generation || token->isCancelled())
                    return;
                juce::MessageManager::callAsync(
                    [weakThis, generation, score, rate, outcome]()
                    {
                        auto* self = weakThis.get();
                        if (self == nullptr || self->latestGeneration->load() != generation)
                            return;
                        self->runningToken.reset();
                        if (outcome->status.state == core::AudioLoadState::Ready)
                            self->readyStatus = outcome->status;
                        if (outcome->audio != nullptr)
                        {
                            core::AudioTrackBuffer buffer;
                            auto owner =
                                std::make_shared<BufferOwner>(BufferOwner{outcome->audio, score, outcome->stretch});
                            buffer.samples = outcome->audio->samples.data();
                            buffer.frames = outcome->audio->frames;
                            buffer.sampleRate = outcome->audio->sampleRate;
                            buffer.scoreToken = score->loadId;
                            buffer.stretch = owner->stretch.get();
                            buffer.owner = std::move(owner);
                            self->track.setBuffer(std::move(buffer));
                        }
                        else
                        {
                            self->track.setBuffer({});
                        }
                        self->setStatus(outcome->status);
                    });
            });
    }
    catch (const std::bad_alloc&)
    {
        runningToken.reset();
        setStatus({core::AudioLoadState::Failed, "Not enough memory for the audio track"});
    }
}

} // namespace tss::plugin
