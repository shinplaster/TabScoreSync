// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "plugin/ScoreLoadService.h"

#include "core/gpif/ScoreFileLoader.h"
#include "core/gpif/ScoreLoader.h"
#include "core/state/RestoreDecision.h"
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

/** What the user calls the score in a message: the file name, or "the saved copy" when the state gave no name. */
juce::String scoreName(const juce::File& file)
{
    // The name and the path of a file can hold anything (and be thousands of characters long): they are made
    // safe and short here, and again where they are drawn.
    return file == juce::File() ? juce::String("the saved copy") : core::safeExternalText(file.getFileName());
}

juce::String friendlyErrorText(const juce::File& file, const core::LoadResult& result)
{
    const auto name = scoreName(file);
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

/** A few words for why a file could not be opened, for the notice that the saved copy is shown instead. */
juce::String shortReason(core::LoadError error)
{
    switch (error)
    {
    case core::LoadError::NotAZip:
        return "not a supported .gp file";
    case core::LoadError::MissingScoreEntry:
    case core::LoadError::NotGpif:
    case core::LoadError::MalformedXml:
        return "the score data is not readable";
    case core::LoadError::TooLarge:
    case core::LoadError::TooComplex:
        return "too large or too complex";
    case core::LoadError::EmptyScore:
        return "no bars";
    case core::LoadError::OutOfMemory:
        return "out of memory";
    case core::LoadError::FileNotFound:
    case core::LoadError::Cancelled:
    case core::LoadError::None:
    case core::LoadError::InternalError:
        break;
    }
    return "unexpected error";
}

juce::String noticeFor(core::RestoreNotice notice, const juce::File& file, core::LoadError fileError)
{
    switch (notice)
    {
    case core::RestoreNotice::FileNotFound:
        return "Score file not found: " + core::safeExternalPath(file.getFullPathName()) +
               ". Showing the copy saved in the project.";
    case core::RestoreNotice::FileUnreadable:
        return "Could not open " + scoreName(file) + " (" + shortReason(fileError) +
               "). Showing the copy saved in the project.";
    case core::RestoreNotice::None:
        break;
    }
    return {};
}

} // namespace

ScoreLoadService::ScoreLoadService(bool shouldBuildTempoMaps, bool shouldKeepFileBytes)
    : latestGeneration(std::make_shared<std::atomic<std::uint64_t>>(0))
    , buildTempoMaps(shouldBuildTempoMaps)
    , keepFileBytes(shouldKeepFileBytes)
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

ScoreLoadService::Outcome ScoreLoadService::runRestore(const RestoreRequest& request,
                                                       const core::CancellationToken& cancel, bool withTempoMaps,
                                                       bool keepBytes)
{
    Outcome outcome;
    const bool embeddedAvailable = request.embeddedBytes != nullptr && request.embeddedBytes->getSize() > 0;

    // Sets outcome.score or outcome.errorText. `name` is the file that the failure texts talk about.
    const auto finishBuild = [&](const juce::File& name, core::LoadResult&& result, core::ScoreSource source)
    {
        if (!result.ok())
        {
            outcome.errorText = friendlyErrorText(name, result);
            outcome.errorKind = result.error;
            return;
        }
        outcome.score = core::buildLoadedScore(name, std::move(result), &cancel, withTempoMaps, std::move(source));
        if (outcome.score == nullptr)
        {
            // A cancelled build also returns nullptr; its outcome is dropped as stale anyway.
            outcome.errorText = cancel.isCancelled() ? "Loading " + scoreName(name) + " was cancelled."
                                                     : "Could not open " + scoreName(name) + ": out of memory.";
            outcome.errorKind = cancel.isCancelled() ? core::LoadError::Cancelled : core::LoadError::OutOfMemory;
        }
    };

    const auto showEmbedded = [&]
    {
        core::ScoreSource source;
        source.origin = core::ScoreOrigin::Embedded;
        source.requestKind = request.kind;
        source.bytes = request.embeddedBytes;
        source.sha256 = request.embeddedSha256;
        source.displayName = request.embeddedDisplayName;
        finishBuild(juce::File(),
                    core::loadScore(request.embeddedBytes->getData(), request.embeddedBytes->getSize(), &cancel),
                    std::move(source));
    };

    if (!request.tryFile)
    {
        if (embeddedAvailable)
        {
            showEmbedded();
            outcome.noticeText = request.embeddedNotice;
        }
        return outcome;
    }

    auto fileResult = core::loadScoreFile(request.file, keepBytes, &cancel);
    const auto fileError = fileResult.load.error;
    const bool canFallBack = request.fallbackToEmbedded && embeddedAvailable;
    const auto decision = core::decideAfterFileLoad(fileError, canFallBack);

    switch (decision.choice)
    {
    case core::RestoreChoice::UseFile:
    {
        core::ScoreSource source;
        source.origin = core::ScoreOrigin::File;
        source.requestKind = request.kind;
        source.bytes = std::move(fileResult.bytes);
        source.sha256 = std::move(fileResult.sha256);
        finishBuild(request.file, std::move(fileResult.load), std::move(source));
        if (outcome.score != nullptr)
            outcome.noticeText = noticeFor(decision.notice, request.file, fileError);
        break;
    }
    case core::RestoreChoice::UseEmbedded:
        showEmbedded();
        if (outcome.score != nullptr)
            outcome.noticeText = noticeFor(decision.notice, request.file, fileError);
        break;
    case core::RestoreChoice::ReportFileError:
        outcome.errorText = friendlyErrorText(request.file, fileResult.load);
        outcome.errorKind = fileResult.load.error;
        break;
    }
    return outcome;
}

void ScoreLoadService::requestLoad(const juce::File& file)
{
    RestoreRequest request;
    request.tryFile = true;
    request.file = file;
    request.kind = core::ScoreRequestKind::UserOpen;
    startJob(std::move(request));
}

void ScoreLoadService::requestRestore(RestoreRequest request)
{
    startJob(std::move(request));
}

void ScoreLoadService::startJob(RestoreRequest request)
{
    jassert(juce::MessageManager::existsAndIsCurrentThread());

    // Whatever fails below (out of memory while the request is prepared or queued) must not leave the service in
    // "loading" for ever: the state is made consistent again and the failure is shown as the error.
    try
    {
        // A new request supersedes the running one: stop it at its next poll instead of letting it finish.
        cancelRunningLoad();
        runningToken = std::make_shared<core::CancellationToken>();
        auto token = runningToken;

        const std::uint64_t generation = latestGeneration->fetch_add(1) + 1;
        loading = true;
        errorText = {};
        noticeText = {};
        sendChangeMessage();

        // The weak reference must be created here, on the message thread; the job only copies it.
        juce::WeakReference<ScoreLoadService> weakThis(this);
        auto generationCounter = latestGeneration;

        pool.addJob(
            [weakThis, generationCounter, generation, request = std::move(request), token, withMaps = buildTempoMaps,
             keepBytes = keepFileBytes]()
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

                    Outcome outcome = runRestore(request, *token, withMaps, keepBytes);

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
                        failure.errorKind = core::LoadError::OutOfMemory;
                        post(std::move(failure));
                    }
                    catch (...)
                    {
                        // Out of memory even for the message: the status stays "Loading" until the next request.
                    }
                }
            });
    }
    catch (...)
    {
        latestGeneration->fetch_add(1); // a job that may have been queued is outdated
        cancelRunningLoad();
        loading = false;
        try
        {
            errorText = "Could not open the score: out of memory.";
            errorKind = core::LoadError::OutOfMemory;
            ++failureCount;
            noticeText = {};
            sendChangeMessage();
        }
        catch (...)
        {
        }
    }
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
        noticeText = std::move(outcome.noticeText);
    }
    else
    {
        // Keep the previous score, if any, so a mistaken drop does not blank the view.
        errorText = std::move(outcome.errorText);
        if (errorText.isNotEmpty())
        {
            errorKind = outcome.errorKind != core::LoadError::None ? outcome.errorKind : core::LoadError::InternalError;
            ++failureCount;
        }
        noticeText = {};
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
    noticeText = {};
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
    errorKind = core::LoadError::InternalError; // no load result: the path was rejected before any load
    ++failureCount;
    noticeText = {};
    loading = false;
    sendChangeMessage();
}

} // namespace tss::plugin
