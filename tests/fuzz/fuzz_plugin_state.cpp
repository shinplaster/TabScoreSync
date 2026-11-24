// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "fuzz/FuzzPipeline.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    // Restoring a state happens on the message thread of the host: more than a second for the part it waits for (parsing and
    // saving again; the score is loaded on a worker thread) is a finding (libFuzzer's own -timeout=10 is far too lenient for
    // that). The abort makes libFuzzer save the input.
    double restoreSeconds = 0.0;
    tss::fuzz::fuzzPluginState(data, size, &restoreSeconds);
    if (restoreSeconds > 1.0)
    {
        std::fprintf(stderr, "SLOW INPUT: restoring this state took %.0f ms", restoreSeconds * 1000.0);
        std::fputc(10, stderr);
        std::fflush(stderr);
        std::abort();
    }
    return 0;
}
