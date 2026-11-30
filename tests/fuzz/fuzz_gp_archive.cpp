// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "fuzz/FuzzPipeline.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    tss::fuzz::fuzzGpArchive(data, size);
    // The practice stage (bar ranges, the keys, the count-in, the trial limit) runs on the message thread: more than a second
    // for one input is a finding (a loaded machine can cause a false alarm: re-run the input alone before believing it). The
    // abort makes libFuzzer save the input.
    if (tss::fuzz::practiceStageSeconds > 1.0)
    {
        std::fprintf(stderr, "SLOW INPUT: the practice stage took %.0f ms", tss::fuzz::practiceStageSeconds * 1000.0);
        std::fputc(10, stderr);
        std::fflush(stderr);
        std::abort();
    }
    return 0;
}
