// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "audio/SignalsmithTimeStretcher.h"

#include <new>

#if defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#include <signalsmith-stretch/signalsmith-stretch.h>
#if defined(_MSC_VER)
#pragma warning(pop)
#endif

namespace tss::audio
{

namespace
{
constexpr int kChannels = 2;
// A fixed seed: the stretcher's phase randomisation then gives the same output for the same input (tests, debugging).
constexpr long kSeed = 20261128;
} // namespace

struct SignalsmithTimeStretcher::Impl
{
    signalsmith::stretch::SignalsmithStretch<float> stretch{kSeed};
};

SignalsmithTimeStretcher::SignalsmithTimeStretcher(double sampleRate)
    : impl(std::make_unique<Impl>())
{
    impl->stretch.presetDefault(kChannels, static_cast<float>(sampleRate), true);
}

SignalsmithTimeStretcher::~SignalsmithTimeStretcher() = default;

int SignalsmithTimeStretcher::inputLatency() const noexcept
{
    return impl->stretch.inputLatency();
}

int SignalsmithTimeStretcher::outputLatency() const noexcept
{
    return impl->stretch.outputLatency();
}

int SignalsmithTimeStretcher::seekLength() const noexcept
{
    return impl->stretch.seekLength();
}

void SignalsmithTimeStretcher::seek(const float* const* input, int inputSamples, double rate) noexcept
{
    impl->stretch.seek(input, inputSamples, rate);
}

void SignalsmithTimeStretcher::process(const float* const* input, int inputSamples, float* const* output,
                                       int outputSamples) noexcept
{
    impl->stretch.process(input, inputSamples, output, outputSamples);
}

std::shared_ptr<core::AudioStretchKit> makeStretchKit(double sampleRate) noexcept
{
    if (!(sampleRate >= 8000.0 && sampleRate <= 384000.0))
        return nullptr;
    try
    {
        auto kit = std::make_shared<core::AudioStretchKit>();
        for (auto& stretcher : kit->stretchers)
            stretcher = std::make_unique<SignalsmithTimeStretcher>(sampleRate);
        if (!kit->prepare())
            return nullptr;
        return kit;
    }
    catch (...)
    {
        return nullptr;
    }
}

} // namespace tss::audio
