// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "ui/LayoutService.h"

#include <utility>

namespace tss::ui
{

namespace
{

// Upper bound for the wait in the destructor; the layout polls its token, so a running job ends
// within milliseconds.
constexpr int kShutdownWaitMs = 5000;

/** Tells the message thread that the layout of `generation` failed. Best effort: never throws. */
void postFailure(const juce::WeakReference<LayoutService>& weakThis, std::uint64_t generation,
                 void (*deliver)(LayoutService&, std::uint64_t)) noexcept
{
    try
    {
        juce::MessageManager::callAsync(
            [weakThis, generation, deliver]()
            {
                if (auto* service = weakThis.get())
                    deliver(*service, generation);
            });
    }
    catch (...)
    {
        // Out of memory even for this: the view stays on "Laying out" until the next request.
    }
}

} // namespace

LayoutService::LayoutService()
    : latestGeneration(std::make_shared<std::atomic<std::uint64_t>>(0))
    , pool(juce::ThreadPool::Options().withThreadName("TabScoreSync layout").withNumberOfThreads(1))
{
}

LayoutService::~LayoutService()
{
    stopTimer();
    latestGeneration->fetch_add(1);
    cancelRunningJob();
    pool.removeAllJobs(true, kShutdownWaitMs);
}

void LayoutService::cancelRunningJob()
{
    if (runningToken != nullptr)
        runningToken->cancel();
    runningToken.reset();
}

void LayoutService::request(std::shared_ptr<const core::LoadedScore> score, const core::LayoutSettings& settings,
                            const core::FontMetrics& metrics, bool debounce)
{
    jassert(juce::MessageManager::existsAndIsCurrentThread());

    if (score == nullptr)
    {
        clear();
        return;
    }

    const bool sameScore = score == currentScore;
    const bool unchanged = sameScore && settings == requestedSettings && !failed && (busy || result != nullptr);
    if (unchanged)
        return;

    // The recent-widths cache: back to the settings of the current result (a layout for others is running), or to
    // those of a result before it.
    if (sameScore && result != nullptr && settings == resultSettings)
    {
        adoptCached(result, resultSettings);
        return;
    }
    if (sameScore)
    {
        if (auto kept = recent.take(settings))
        {
            recent.remember(std::move(result), resultSettings); // the page shown now becomes a recent one
            adoptCached(std::move(kept), settings);
            return;
        }
    }

    // Whatever is running or queued is outdated now.
    stopTimer();
    latestGeneration->fetch_add(1);
    cancelRunningJob();

    if (!sameScore)
        recent.clear();
    if (!sameScore && result != nullptr)
    {
        result.reset(); // a layout of another score must never be shown
        sendChangeMessage();
    }

    failed = false;
    currentScore = std::move(score);
    requestedSettings = settings;
    requestedMetrics = metrics;
    if (!busy)
    {
        busy = true;
        sendChangeMessage();
    }

    if (debounce)
        startTimer(kDebounceMs);
    else
        startJob();
}

void LayoutService::timerCallback()
{
    stopTimer();
    startJob();
}

void LayoutService::startJob()
{
    cancelRunningJob();
    runningToken = std::make_shared<core::CancellationToken>();
    auto token = runningToken;
    auto generationCounter = latestGeneration;
    const std::uint64_t generation = generationCounter->fetch_add(1) + 1;

    // The weak reference must be created here, on the message thread; the job only copies it.
    juce::WeakReference<LayoutService> weakThis(this);

    pool.addJob(
        [weakThis, generationCounter, generation, token, score = currentScore, settings = requestedSettings,
         metrics = requestedMetrics]()
        {
            // Nothing may escape a pool thread (std::terminate): out of memory is reported, not thrown.
            const auto fail = [&weakThis, generation]
            {
                postFailure(weakThis, generation, [](LayoutService& s, std::uint64_t g) { s.finishFailed(g); });
            };
            try
            {
                if (generationCounter->load() != generation)
                    return; // superseded while queued

                auto layout = core::layoutScore(score->model, settings, metrics, token.get());
                if (generationCounter->load() != generation || token->isCancelled())
                    return; // superseded or cancelled: nobody wants it
                if (!layout)
                {
                    fail(); // not cancelled: the layout ran out of memory
                    return;
                }

                auto shared = std::make_shared<const core::LayoutResult>(std::move(*layout));
                juce::MessageManager::callAsync(
                    [weakThis, generation, shared, settings]()
                    {
                        if (auto* service = weakThis.get())
                            service->finish(generation, shared, settings);
                    });
            }
            catch (...)
            {
                if (generationCounter->load() == generation)
                    fail();
            }
        });
}

void LayoutService::finish(std::uint64_t generation, std::shared_ptr<const core::LayoutResult> outcome,
                           const core::LayoutSettings& settings)
{
    if (latestGeneration->load() != generation)
        return;

    // The result that this one replaces stays as a recent one (the score has not changed: request() clears the result
    // when it does). One with the same settings as the new result is outdated (dropped first, so that it never pushes
    // out an older one that is still useful).
    recent.take(settings);
    if (result != nullptr && !(resultSettings == settings))
        recent.remember(std::move(result), resultSettings);
    result = std::move(outcome);
    resultSettings = settings;
    busy = false;
    failed = false;
    runningToken.reset();
    sendChangeMessage();
}

void LayoutService::adoptCached(std::shared_ptr<const core::LayoutResult> layout, const core::LayoutSettings& settings)
{
    stopTimer();
    latestGeneration->fetch_add(1);
    cancelRunningJob();
    result = std::move(layout);
    resultSettings = settings;
    requestedSettings = settings;
    busy = false;
    failed = false;
    sendChangeMessage();
}

void LayoutService::finishFailed(std::uint64_t generation)
{
    if (latestGeneration->load() != generation)
        return;

    busy = false;
    failed = true;
    runningToken.reset();
    sendChangeMessage();
}

void LayoutService::clear()
{
    jassert(juce::MessageManager::existsAndIsCurrentThread());

    stopTimer();
    latestGeneration->fetch_add(1);
    cancelRunningJob();
    const bool changed = result != nullptr || busy || currentScore != nullptr;
    result.reset();
    recent.clear();
    currentScore.reset();
    busy = false;
    failed = false;
    if (changed)
        sendChangeMessage();
}

} // namespace tss::ui
