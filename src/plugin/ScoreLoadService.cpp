// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "plugin/ScoreLoadService.h"

#include "core/gpif/ScoreLoader.h"
#include "core/text/ExternalText.h"

#include <utility>

namespace tss::plugin
{

namespace
{

// Upper bound for the wait in the destructor. Loads poll a CancellationToken, so a running job normally
// ends within milliseconds. The only thing that cannot be cancelled is a file system call that is
// stuck on a slow volume; after this wait the thread pool gives up on such a job (it terminates the
// thread as a last resort) rather than hanging the host forever.
constexpr int kShutdownWaitMs = 5000;

juce::String friendlyErrorText(const juce::File& file, const core::LoadResult& result)
{
    // The name and the path of a file can hold anything (and be thousands of characters long): they are made
    // safe and short here, and again where they are drawn.
    const auto name = core::safeExternalText(file.getFileName());
    switch (result.error)
    {
    case core::LoadError::FileNotFound:
        return "File not found: " + core::safeExternalPath(file.getFullPathName()) + ". Please open it again.";
    case core::LoadError::NotAZip:
        return "Could not open " + name + ": this is not a supported .gp file (a GP7/GP8 file is required).";
    case core::LoadError::MissingScoreEntry:
    case core::LoadError::NotGpif:
    case core::LoadError::MalformedXml:
        return "Could not open " + name + ": the score data inside the file is not readable.";
    case core::LoadError::TooLarge:
    case core::LoadError::TooComplex:
        return "Could not open " + name + ": the file is too large or too complex.";
    case core::LoadError::EmptyScore:
        return "Could not open " + name + ": the file contains no bars.";
    case core::LoadError::OutOfMemory:
        return "Could not open " + name + ": out of memory.";
    case core::LoadError::Cancelled:
        return "Loading " + name + " was cancelled.";
    case core::LoadError::None:
    case core::LoadError::InternalError:
        break;
    }
    return "Could not open " + name + ": unexpected error (" + juce::String(core::toString(result.error)) + ").";
}

} // namespace

ScoreLoadService::ScoreLoadService(bool shouldBuildTempoMaps)
    : latestGeneration(std::make_shared<std::atomic<std::uint64_t>>(0))
    , buildTempoMaps(shouldBuildTempoMaps)
    , pool(juce::ThreadPool::Options().withThreadName("TabScoreSync loader").withNumberOfThreads(1))
{
}

ScoreLoadService::~ScoreLoadService()
{
    // Outdate every queued job and ask the running one to stop, then wait for it (bounded).
    latestGeneration->fetch_add(1);
    cancelRunningLoad();
    pool.removeAllJobs(true, kShutdownWaitMs);
}

void ScoreLoadService::cancelRunningLoad()
{
    if (runningToken != nullptr)
        runningToken->cancel();
    runningToken.reset();
}

ScoreLoadService::Outcome ScoreLoadService::runLoad(const juce::File& file, const core::CancellationToken& cancel,
                                                    bool buildTempoMaps)
{
    Outcome outcome;
    auto result = core::loadScore(file, &cancel);
    if (!result.ok())
    {
        outcome.errorText = friendlyErrorText(file, result);
        return outcome;
    }

    outcome.score = core::buildLoadedScore(file, std::move(result), &cancel, buildTempoMaps);
    if (outcome.score == nullptr)
    {
        // A cancelled build also returns nullptr; its outcome is dropped as stale anyway.
        const auto name = core::safeExternalText(file.getFileName());
        outcome.errorText = cancel.isCancelled() ? "Loading " + name + " was cancelled."
                                                 : "Could not open " + name + ": out of memory.";
    }
    return outcome;
}

void ScoreLoadService::requestLoad(const juce::File& file)
{
    jassert(juce::MessageManager::existsAndIsCurrentThread());

    // A new request supersedes the running one: stop it at its next poll instead of letting it finish.
    cancelRunningLoad();
    runningToken = std::make_shared<core::CancellationToken>();
    auto token = runningToken;

    const std::uint64_t generation = latestGeneration->fetch_add(1) + 1;
    loading = true;
    errorText = {};
    sendChangeMessage();

    // The weak reference must be created here, on the message thread; the job only copies it.
    juce::WeakReference<ScoreLoadService> weakThis(this);
    auto generationCounter = latestGeneration;

    pool.addJob(
        [weakThis, generationCounter, generation, file, token, withMaps = buildTempoMaps]()
        {
            // Nothing may escape a pool thread (std::terminate): out of memory is reported, not thrown.
            const auto post = [&weakThis, generation](Outcome outcome)
            {
                juce::MessageManager::callAsync(
                    [weakThis, generation, shared = std::make_shared<Outcome>(std::move(outcome))]()
                    {
                        if (auto* service = weakThis.get())
                            service->finishLoad(generation, std::move(*shared));
                    });
            };

            try
            {
                if (generationCounter->load() != generation)
                    return; // superseded while queued

                Outcome outcome = runLoad(file, *token, withMaps);

                if (generationCounter->load() != generation)
                    return; // superseded while loading; nobody wants the result

                post(std::move(outcome));
            }
            catch (...)
            {
                if (generationCounter->load() != generation)
                    return;
                try
                {
                    Outcome failure;
                    failure.errorText = "Could not open the score: out of memory.";
                    post(std::move(failure));
                }
                catch (...)
                {
                    // Out of memory even for the message: the status stays "Loading" until the next request.
                }
            }
        });
}

void ScoreLoadService::finishLoad(std::uint64_t generation, Outcome outcome)
{
    if (latestGeneration->load() != generation)
        return;

    loading = false;
    if (outcome.score != nullptr)
    {
        score = std::move(outcome.score);
        errorText = {};
    }
    else
    {
        // Keep the previous score, if any, so a mistaken drop does not blank the view.
        errorText = std::move(outcome.errorText);
    }
    sendChangeMessage();
}

void ScoreLoadService::clear()
{
    jassert(juce::MessageManager::existsAndIsCurrentThread());

    latestGeneration->fetch_add(1);
    cancelRunningLoad();
    score.reset();
    errorText = {};
    loading = false;
    sendChangeMessage();
}

void ScoreLoadService::fail(const juce::String& text)
{
    jassert(juce::MessageManager::existsAndIsCurrentThread());

    latestGeneration->fetch_add(1);
    cancelRunningLoad();
    score.reset();
    errorText = text;
    loading = false;
    sendChangeMessage();
}

} // namespace tss::plugin
