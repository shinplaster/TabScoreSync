// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <cstddef>
#include <cstdint>

// The code path of every fuzz target, shared by the libFuzzer executables (tests/fuzz/CMakeLists.txt) and the
// regression test that replays committed crash inputs (tests/unit/FuzzRegressionTests.cpp). Each function takes
// arbitrary bytes and must never crash, hang or run out of memory; they mirror what a real load does
// (ScoreLoadService::runRestore, PluginProcessor::applyStateBytes) without touching the file system or the GUI.
namespace tss::fuzz
{

/** False for a fuzz run (two layouts per input, chosen by the input); true replays every layout (the regression test). */
extern bool exhaustiveLayouts;

/**
 * The time, in seconds, of the practice stage (bar ranges, the keys, the count-in, the speed trainer, the trial limit) of the
 * last fuzzGpArchive / fuzzGpifXml call; 0 when the input did not load. Those run on the message thread, so the fuzz targets
 * treat more than a second as a finding (like fuzz_plugin_state).
 */
extern double practiceStageSeconds;

/** The bytes of a .gp file: loadScore() and, on success, the stages after it (see runDownstream). */
void fuzzGpArchive(const std::uint8_t* data, std::size_t size);

/** The bytes of a score.gpif: GpifParser::parse() and, on success, the stages after it. */
void fuzzGpifXml(const std::uint8_t* data, std::size_t size);

/** The bytes of a saved plugin state: parseStateBytes(), the restore helpers and, when it carries a score, the load. */
/**
 * `restoreSeconds` (may be null) receives the time of the part that the host waits for: parseStateBytes up to serializeState.
 * The load and the layout of the embedded score come after it (the product runs them on a worker thread).
 */
void fuzzPluginState(const std::uint8_t* data, std::size_t size, double* restoreSeconds = nullptr);

} // namespace tss::fuzz
