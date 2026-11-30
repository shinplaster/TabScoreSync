# Fuzzing TabScoreSync

Coverage-guided fuzzing with libFuzzer and AddressSanitizer, both bundled with MSVC (Visual Studio 2022 17.7 or later).
Everything here is behind the CMake option `TSS_BUILD_FUZZERS` (OFF by default); normal builds, the unit tests and CI
are not affected.

## What is fuzzed

| Target | Input | Code |
| --- | --- | --- |
| `fuzz_gp_archive` | bytes of a `.gp` file | `loadScore` (ZIP reader, XML pre-scan, GPIF parser), then `buildLoadedScore` (repeat expansion, playback timelines, the sync points of an audio track, tempo maps, click schedules) and `layoutScore` for page and horizontal mode, tab / standard / both, one and several tracks, several zoom and width values, then the practice stage of the standalone app (below) |
| `fuzz_gpif_xml` | bytes of a `score.gpif` | `GpifParser::parse`, then the same stages (including the practice stage) |
| `fuzz_plugin_state` | bytes of a saved plugin state | `parseStateBytes` (the `setStateInformation` path), the restore helpers (`checkRestorePath`, `persistedRestorePath`, `planRestoreStart`, `sanitizedView`, `resolveShownTracks`, `trackViewsFor`, ...), a save and re-read, and, when the state carries an embedded `.gp`, the load and layout of it |
| `fuzz_audio_decode` | three kinds, by the first bytes: a `.gp` file (`PK`), an audio-track call sequence (`TSST`), or the bytes of an embedded audio file | `.gp`: `loadScore`, `GpArchiveReader::readEntry` and the decoder (the path of `AudioTrackService`). `TSST`: `core::StandaloneAudioTrack` with real Signalsmith stretchers (buffers, mappings with NaN/infinite values, blocks of 0 to 4096 samples with segments, rates 0 to 2.55, one or two channels, device stops); the output must stay finite and bounded. Audio bytes: `audio::decodeEmbeddedAudio` (sniffing, JUCE's WAV and MP3 decoders, the conversion to a device rate of 8 to 384 kHz). Inputs up to 64 KiB, dictionary `audio.dict`; seeds: small WAV variants and a call sequence from `fuzz_seedgen`, the fixtures with an audio track and their audio. Resource bombs that need big inputs (the WAV metadata of the security review of 2026-11-28) are unit tests in `tests/audio` |

The code path of the targets is shared (`FuzzPipeline.cpp`) with the regression test (`tests/unit/FuzzRegressionTests.cpp`).
Only `src/core` (and, for `fuzz_audio_decode`, `src/audio` with JUCE's audio formats) is fuzzed (no GUI, no file system). `gpif.dict` is the libFuzzer dictionary for the two GPIF targets
(ZIP magic, XML syntax and the element, attribute and enum names of `GpifParser.cpp`); `fuzz_seedgen` writes valid state
blobs as seeds for `fuzz_plugin_state`.

The practice stage (`runPracticeStage` in `FuzzPipeline.cpp`) runs after the layouts on every loaded score and on both playback orders, with numbers that the input picks (a hash of the input seeds them, so the same input does the same work): `barRangeFromPrinted`, `placeBarRange` and `limitBarRange` (bar numbers from the score and from anywhere, the trial's limit and others), the keys of `BarNavigation` (next / previous bar and section, End, the head tolerance) at positions in and around the entries, `planCountIn`, the speed trainer over many passes, `trialLimitEntry` and `applyTrialLimit`. The results must stay inside the score (bars and entries in range, finite and ordered PPQ, the clamped range really before the limit, the trainer's rate inside its range and rising); a broken one aborts and is saved as a crash. For `fuzz_gp_archive` and `fuzz_gpif_xml` more than 1 s for the stage on one input is a failure too (the same false alarm applies).

Three checks go beyond "does not crash": the audio track of every loaded score must keep its promises (an embedded
path is a plain name below `Content/Assets/`; the kept sync points move forward and are reproduced by the `AudioSyncMap`;
a broken one aborts and is saved as a crash), `fuzz_gpif_xml` (and `fuzz_gp_archive`, after unzipping) compares the XML pre-scan
with `juce::XmlDocument` (when the pre-scan accepts a text and juce parses it, the tree must stay inside the `XmlLimits`
and inside what the text can hold; a disagreement aborts and is saved as a crash), and `fuzz_plugin_state` treats more than 1 s
for one input as a failure (a loaded machine can cause a false alarm: re-run the input alone before believing it).

`fuzz_gp_archive` mutates raw bytes. Mutating compressed ZIP bytes rarely reaches the XML, so that target mostly exercises the
ZIP reader; the XML and everything after it is covered by `fuzz_gpif_xml`. A structure-aware mutator (unzip, mutate the
XML, zip again) would be a worthwhile later addition.

## How the instrumentation works

`ScoreSyncCore` is an INTERFACE library, so the core sources and the `juce_core` sources are compiled into each fuzz
executable. The flags `/fsanitize=address /fsanitize=fuzzer` on the executable therefore instrument the harness, the
core and `juce_core` alike (see `CMakeLists.txt` in this folder). The MSVC runtime stays static (`/MT`). A run that works
prints `cov:` and `ft:` numbers that grow.

## Run locally

Drive C: is small, so **everything goes to a work directory that you choose, on another drive**. The script refuses a
work directory on the system drive (unless `-AllowSystemDrive`), and stops the fuzzers when free space on C: or on the
work directory drive drops below `-MinFreeGB` (default 3).

```powershell
pwsh tests/fuzz/run-fuzz.ps1 -WorkDir D:\TabScoreSync-fuzz\local -SecondsPerTarget 3600 -Jobs 4
```

Parameters: `-Targets` (default all four: `fuzz_gp_archive`, `fuzz_gpif_xml`, `fuzz_plugin_state`, `fuzz_audio_decode`), `-SecondsPerTarget`
(default 600), `-Jobs` (default 4; more than 1 uses libFuzzer's `-fork=N`), `-MinFreeGB`, `-SkipBuild`, `-MaxArtifacts`.
The script enters the VS 2022 developer shell itself, configures with the `windows-fuzz` preset into `<WorkDir>\build`,
builds, regenerates the seeds, and runs the targets one after the other.

Do NOT run `cmake --preset windows-fuzz` without `-B <folder on a big drive>`: the preset's own folder is on the drive of
the source tree. The script always passes `-B`.

Layout of the work directory:

```
build\       the fuzz tree (RelWithDebInfo + ASan)
seeds\       gp\ (copies of tests/fixtures/*.gp), gpif\ (their score.gpif), state\ (fuzz_seedgen)   - regenerated every run
corpus\<target>\      the corpus; PERSISTS between runs and keeps growing
artifacts\<target>\   crash-*, timeout-*, oom-* inputs
logs\                 one log per target, configure.log, build.log
```

Seeds are never committed.

## Run in CI

The workflow `.github/workflows/fuzz.yml` is started by hand only (`workflow_dispatch`: Actions, "Fuzz", Run workflow, or
`gh workflow run fuzz.yml -f seconds_per_target=600 -f targets=all -f jobs=4`). It runs on the self-hosted Windows runner
(`["self-hosted","tss-win"]`) with the work directory `D:\TabScoreSync-fuzz\ci`, so the corpus persists between runs. It
calls `run-fuzz.ps1`, so the same free-space guard applies. Crash, timeout and oom inputs and the log tails are uploaded as
workflow artifacts (also when the run fails). Two fuzz runs never overlap (concurrency group).

## Findings

1. A finding is a file `crash-<hash>`, `timeout-<hash>` or `oom-<hash>` in `artifacts\<target>\` (and in the workflow
   artifact); the log has the stack trace.
2. Reproduce: `<WorkDir>\build\tests\fuzz\fuzz_gp_archive.exe <file>`.
3. Minimise: `fuzz_gp_archive.exe -minimize_crash=1 -runs=10000 -exact_artifact_path=<out> <file>`.
4. Fix the bug (a separate change), then copy the minimised input into `tests/fixtures/fuzz/<gp_archive|gpif_xml|plugin_state>/`
   with a descriptive name. `FuzzRegressionTests` replays every file there in the normal unit-test build. Keep the files
   small and derived from our own fixtures (see the README.txt in that folder).

## Disk usage

Plan for about 1 GB for the build tree (three executables with ASan and debug info, plus JUCE and its object files), 10 to
200 MB of corpus per target after long runs, and small logs. The fuzzers keep every file they write inside the work
directory; temporary files of the compiler may use the temp folder of the user, so keep a few GB free on C: as well (the
guard watches both drives).
