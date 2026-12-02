<!-- SPDX-License-Identifier: AGPL-3.0-or-later -->
<!-- Copyright (C) 2026 Shin-plaster -->
# REAPER unattended test harness

Drives an isolated, portable REAPER with ReaScript scenes (play, seek, loop, tempo and time-signature changes,
bypass, mute, offline render, save/reopen, ...) while TabScoreSync (TSS) runs in it with its opt-in diagnostic
log enabled. The result is, per scene, a CSV of every action with REAPER's own position, the expected model of the
scene (JSON), and the `tss-*.log` files TSS wrote. An analyser (`tools/dawlog`, separate PR) compares them.

Status: **first supervised run on 2026-12-03** (REAPER 7.86, Windows 11, Dummy Audio, TabScoreSync main 0d4a5cf): the
warm-up and all 14 scenes (15 phases) finished OK unattended in about 6 minutes; REAPER quit by itself every time,
no process had to be stopped, and the enable file was removed afterwards. See "Results of the first run" below.
The scenes do not open a score in TabScoreSync yet, so bar and display checks in `dawlog` stay "needs review";
opening a score needs the plug-in state chunk template (future work).

## Prerequisites

- **Owner approval before every real run.** REAPER opens windows and uses the audio subsystem. Run it when the
  owner is not using the PC. `-DryRun` is always safe: it prints what would happen and writes nothing.
- A REAPER evaluation licence is fine (60 days). The start-up nag ("Still evaluating") may need one click per start,
  see below. Do not use tricks to suppress it.
- **No ASIO, ever.** The runner uses Dummy Audio or WASAPI, refuses the ASIO mode number (3), removes **every
  `asio_*` key, the `mode` key and the `[asiochan]` section** from the copy's `reaper.ini` (so REAPER is not told to
  reopen the owner's ASIO driver), refuses to run any scene while `audio-modes.json` has no verified mode number
  (and `-AudioMode WASAPI` also while there is no verified shared-mode `wasapi_mode`), and the Lua harness aborts
  when the open device reports ASIO or any `MODE` string other than the one recorded in `audio-modes.json`
  (`Dummy_device_mode` / `WASAPI_device_mode`; unknown until the first run, which then aborts and prints the
  actual string). The copy's `ks_*` keys are removed as well. `-AudioModeValue` must equal the number recorded in
  `audio-modes.json`; a number that is not recorded there is accepted only together with a recorded
  `*_device_mode` string (only `-PrepareCopyOnly` may run without them). While the device string is not recorded,
  at most one scene may run per run (use `-Scenes _warmup` first, then record the reported string).
- **Close every other program that uses TabScoreSync during a run** (other DAWs, a standalone TSS). Their diagnostic
  logs would be collected as if the harness had written them, and TSS prunes old logs, which can delete the owner's.
  Existing logs are copied to `<OutDir>\preexisting-logs` first, but the collected `tss-logs` would still be mixed.
- The tested build must be a TSS build that contains the diagnostic log (docs/design/diagnostic-log-plan.md).
- PowerShell 7, `robocopy`, a portable REAPER install (`reaper.ini` next to `reaper.exe`, default `D:\REAPER`).
- Free disk space: the logs go to `%LOCALAPPDATA%\TabScoreSync\diag` on C: (the runner stops below 3 GB free).
  TSS keeps only the newest 20 logs there (plus files changed in the last 10 minutes) and a full run creates about 18,
  so the runner first **copies** (never moves) every existing `tss-*.log` to `<OutDir>\preexisting-logs\` and prints
  how many. Collect results soon after a run anyway.

## One-time setup

1. Capture the audio mode number (never guessed, a wrong value could pick ASIO). **First close every application that
   uses the audio interface** (DAWs, the TabScoreSync standalone app, browsers playing audio); unplugging the
   interface is the safest option but was not needed on the first run (2026-12-03: with no `asio_*` and no `mode`
   key the copy did not open ASIO). The runner refuses `-PrepareCopyOnly` unless
   `-IHaveDisconnectedTheAudioInterface` is passed; the switch confirms that no other application uses the interface
   (or that it is unplugged). Create the isolated copy with
   `pwsh .\Run-ReaperScenes.ps1 -Vst3Folder <folder> -PrepareCopyOnly -IHaveDisconnectedTheAudioInterface` (copy and
   ini only; no scene, no enable file). The copy's `reaper.ini` has no `mode`, no `asio_*` key and no `[asiochan]`
   section. **What REAPER then defaults to is unverified.** The owner must look at
   Options > Preferences > Audio > Device immediately when the copy opens. The owner starts `D:\TabScoreSync-reaper-test\reaper\reaper.exe` once, chooses Dummy
   Audio (and/or WASAPI) in that dialog and closes REAPER. Read `[audioconfig] mode=` from the copy's
   `reaper.ini` and write the number into `audio-modes.json` (or pass `-AudioModeValue`). For WASAPI also choose
   shared mode and record the resulting `wasapi_mode=` as `WASAPI_wasapi_mode` (or pass `-WasapiModeValue`);
   `-AudioMode WASAPI` is refused until that is done (also with `-PrepareCopyOnly`). Also note the keys REAPER
   wrote for the chosen device (`dummy_srate`, `dummy_blocksize`, `wasapi_*`) and fix `Get-ConfiguredIni` if they
   differ. Plug the interface back in only after REAPER is closed.
2. First real run: `-Scenes _warmup` (inserts TSS, waits, checks that a log appears) to let REAPER scan the plugin
   folder and to see whether the evaluation dialog blocks scripts.

## Usage

```powershell
# Dry run (nothing is written or started)
pwsh .\Run-ReaperScenes.ps1 -Vst3Folder D:\TabScoreSync-build\diag-log\...\VST3 -Scenes all -DryRun

# Real run (after owner approval)
pwsh .\Run-ReaperScenes.ps1 -Vst3Folder <folder containing TabScoreSync.vst3> -Scenes basic_play,loop_bars `
  -AudioMode Dummy -SampleRate 48000 -BlockSize 256 -TimeoutSec 180
```

Main parameters: `-ReaperSource` (default `D:\REAPER`), `-TestRoot` (default `D:\TabScoreSync-reaper-test`),
`-Vst3Folder` (required), `-Scenes` (names or `all`), `-OutDir` (default
`D:\TabScoreSync-diag\reaper-auto\<timestamp>`), `-TimeoutSec`, `-AudioMode Dummy|WASAPI`, `-SampleRate`,
`-BlockSize`, `-RefreshCopy` (redo the robocopy), `-PrepareCopyOnly` with `-IHaveDisconnectedTheAudioInterface` (setup), `-LuaViaStartupScript` (fallback launch method),
`-AutoClickNag` (UI Automation click, off by default), `-AllowOtherReaper`, `-WasapiModeValue`, `-DryRun`.

What the runner does:

1. Copies the portable install once to `<TestRoot>\reaper` (robocopy; excludes `REAPER Media`, `Docs`,
   `QueuedRenders`, `MetadataCaches`, backups, logs, window positions and recent lists). `reaper.ini` is **not**
   copied by robocopy: the owner's ini goes directly to `reaper.ini.pristine`, and the cleaned `reaper.ini` is
   written in the same step, so the owner's raw ini (ASIO settings, recent list) never exists as `reaper.ini` in the
   copy. `reaper.ini` is rewritten from the pristine copy at every run **and again just before every launch
   (every phase)**, because REAPER rewrites its whole config on quit (device keys, `[Recent]`). Right after that, before every launch
   the copy's `reaper.ini` is verified again (no `asio_*`/`ks_*`, no `mode=3`, no `[asiochan]`, no `[Recent]` keys).
2. Sets `[REAPER] vstpath64` to `-Vst3Folder` only, empties `reaper-vstplugins64.ini` (forces a rescan), removes
   `mode` and all `asio_*` keys from `[audioconfig]`, drops the `[asiochan]` section and writes the verified mode, rate and block size. All path
   parameters are resolved once at the start (relative paths are relative to the PowerShell location).
3. Creates the TSS enable file `%LOCALAPPDATA%\TabScoreSync\diagnostic-log.txt` if it does not exist. An existing
   one is left as it is (a safety copy goes to `OutDir`). A `finally` block deletes only a file this run created.
   **If the PowerShell window is closed mid-run the `finally` block does not run and the enable file stays.** Every
   run prints a one-line command at its start that deletes it (only if it still holds the harness's own marker
   text); the next run also takes over such a leftover file.
4. Generates one `.rpp` per scene from `scenes/template.rpp` (`Make-SceneProjects.ps1`; tempo and signature from
   the scene's `--@project` header line).
5. Per scene and phase: writes `config.phaseN.lua`, starts
   `reaper.exe -nosplash -newinst <scene.rpp> <scene.lua>` with the environment variables
   `TSS_HARNESS_CONFIG` and `TSS_HARNESS_LIB`, waits for the done marker, a fatal marker or `-TimeoutSec`, then stops
   **only that PID** (not its process tree) if REAPER is still running, and copies the `tss-*.log` files that appeared
   during the phase. The config carries `logs_before` (the log names that existed before REAPER started).
   `save_reopen.phase2.lua` is run as a second launch of the saved project after phase 1 succeeded.
6. Prints a summary table (OK / ABORT / TIMEOUT / FAIL / FATAL / ERROR); exit code 1 if any phase did not end OK.

## Outputs (`OutDir`)

```
run-info.json                 REAPER version, TSS binary SHA-256, parameters, harness commit
<scene>/<scene>.csv           harness CSV (see below); phase 2: <scene>.phase2.csv
<scene>/<scene>.model.json    the scene's expected model (tempo map, tempo changes, loops, seeks, plays);
                              phase 2: <scene>.model.phase2.json
<scene>/config.phaseN.lua.fatal.txt  only if the Lua harness failed before it had a CSV (message for the runner)
preexisting-logs/tss-*.log    copies of the tss-*.log files that existed before the run
<scene>/done.phaseN.json      status ok|abort|error|timeout, message, row count, warnings
<scene>/config.phaseN.lua     config handed to Lua
<scene>/tss-logs/tss-*.log    TSS diagnostic logs written during the phase
<scene>/render/*.wav          offline_render only
```

CSV columns: `t_abs` (REAPER `time_precise`), `t_rel`, `kind` (`action`, `sample` ~30 Hz, `event`, `check`,
`warn`, `info`, `note`, `model`, `tempomap`), `name`, `arg`, then REAPER's own view: `play_state`, `play_pos`
(`GetPlayPosition2`), `play_pos_comp` (`GetPlayPosition`), `edit_cursor`, `qn`, `measure0`, `beat_in_measure`,
`full_beats`, `sig_num`, `sig_den`, `measure_qn_start`, `measure_qn_end`, `measure_tempo`, `bpm_divided`,
`loop_start`, `loop_end`, `repeat_on`. The ground truth for the analyser is the scene's model plus the action rows,
not REAPER's positions (they are the position of the next block / a latency-compensated one, sampled at ~30 Hz
from the defer loop). Clocks are aligned by events (play start, seek, loop on), not by timestamps: the harness
`time_precise` and TSS's monotonic clock have different origins. `info scene` also records `os.time()`.

## Scenes

`basic_play`, `stopped_seek`, `running_seek`, `loop_bars`, `tempo_marker`, `tempo_ramp`, `tempo_extremes`,
`timesig_mismatch`, `timesig_change`, `two_instances`, `bypass_mute`, `remove_fx_while_playing`, `offline_render`,
`save_reopen` (two phases), and `_warmup` (not in `all`). No score is needed in TSS: the `B` rows of the log
record the transport regardless. Each scene declares its model once (`model` table) and uses the same table to
drive the actions. Self-check: before each `play` that follows `add_tss` the harness waits up to 1 s (transport stopped; the floating
editor normally creates the log file) for new `tss-*.log` files; only if none exist it waits up to `-LogWaitSec`
after the play action (warning row `tss_log_wait_after_play_late` if that wait exceeded 0.2 s) and aborts the scene
with a clear message if none appear. Changes that are not tempo-map markers (project tempo while stopped, in
`tempo_extremes`) are listed in `model.tempo_changes` and applied from it by `H.apply_tempo_change`.

Adding a scene: copy a small one, change the `--@project` header and the model; `Make-SceneProjects.ps1` picks it
up by file name. Planned, not implemented: scenes that need a score open in TSS use a "chunk template" (the
owner saves a project during the rehearsal with the score loaded in TSS; the `<FXCHAIN>` block of that track is
cut out of the saved `.rpp` and substituted for the `{{TRACK_FXCHAIN}}` placeholder; the scene then uses
`H.find_tss` instead of `H.add_tss`).

## Safety rules

- Isolated copy only: the owner's `D:\REAPER` is read, never written. The copy folder carries a marker file
  `.tss-harness-copy` (GUID and source path, written before the first file is copied); every ini write, plugin cache
  reset, `Scripts` change and launch is refused when the marker is missing or was made from another source, when the
  copy folder equals, contains or is inside `D:\REAPER` or `-ReaperSource`, or when its `reaper.ini` is the source's.
  An existing, non-empty folder without the marker is never written into (delete it yourself). The copy's
  `reaper.ini` has `[Recent]`, `lastproj*` and `projecttab*` removed, so it cannot reopen the owner's projects, and
  the Lua harness saves only when the current project is the scene's own `.rpp` (otherwise the save is skipped). The runner refuses a `TestRoot`, `OutDir` or `Vst3Folder` that equals,
  contains or is inside `ReaperSource` or the fixed owner install `D:\REAPER`. The check compares the real targets of every
  parent folder (junctions and symlinks are resolved). A run holds an exclusive per-user lock file
  (`%LOCALAPPDATA%\TabScoreSync\.tss-harness.lock`, because the enable file and the diag folder are shared by all runs) for its whole
  duration, released last in a single `finally` (after REAPER is stopped and the enable file is restored); a second run is refused. The Lua harness first checks that the running REAPER's `reaper.ini` is the
  copy's; **only after that** does it ever save the project, stop the transport or quit REAPER. If the config is
  missing or the ini differs (e.g. a scene loaded in the owner's own REAPER), it only writes the fatal marker and
  returns; a failing library load in a scene does the same.
- Only the process the script started is stopped, by PID (`Process.Kill()` on the object it created, without its
  process tree). Nothing is ever stopped by image name. The script refuses to start while another `reaper.exe` runs (override: `-AllowOtherReaper`;
  it never stops that one) and always refuses while a `reaper.exe` runs from the copy's own path (close it yourself).
- The enable file is restored/deleted in a `finally` block, and only if this run created it (or it contains this
  harness's own marker text, i.e. an earlier run left it behind; a warning is printed).
- When the runner has to stop its REAPER it lists (never stops) any `reaper_host*` child of that PID that is still running.
- The Lua scenes save the (copied) project before quitting, so no "save changes?" prompt blocks REAPER.
- Not for CI: GitHub runners have no REAPER; run it locally. Results can later be turned into replay fixtures
  by `dawlog`.

## Results of the first run (2026-12-03)

- Evaluation dialog: did not block the unattended start (no click needed).
- Argument order `-nosplash -newinst <rpp> <lua>`: the scene ran after the project loaded; `__startup.lua` was not needed.
- Default device with no ASIO keys: not ASIO. Dummy Audio is `mode=4`; `GetAudioDeviceInfo("MODE")` returns `Dummy Audio`
  (both recorded in `audio-modes.json`). WASAPI was not set up.
- Quit through "File: Quit REAPER" and the offline render worked; `save_reopen` phase 2 reopened the saved project.
- REAPER calls the plug-in while the transport is stopped (Run FX when stopped is on by default): blocks kept arriving.
- A bypassed FX is not called at all (no `processBlockBypassed`): the log shows a gap while the DAW plays, the same as
  the owner's manual check ("STALE: no processBlock").
- PPQ advanced exactly (max error 0) in every scene; loop wraps, playing seeks and the offline span were detected by
  `dawlog`.

## Assumptions not yet checked

Launch and environment
1. **Evaluation nag**: may block start-up scripts. `-AutoClickNag` presses a button named "Still evaluating"
   with UI Automation (own PID only); untested. Otherwise the owner clicks it once per start.
2. **Argument order**: `-nosplash -newinst <rpp> <lua>`; whether the `.lua` runs after the project is loaded is
   unknown (the harness waits up to 30 s for the project). If the script is not run at all, use
   `-LuaViaStartupScript` (writes `Scripts\__startup.lua` in the copy only).
3. **Portable detection**: assumes `reaper.ini` next to `reaper.exe` makes REAPER use the copy's configuration; the
   harness verifies with `get_ini_file()` and aborts otherwise.
4. **Plugin scan**: VST3 paths are assumed to come from `vstpath64` (the owner's ini has the VST3 folder in that
   list); an empty `reaper-vstplugins64.ini` is assumed to trigger a rescan at start-up. Else run `_warmup` or
   press Re-scan once in the copy.
5. **Excluded folders** in the copy are assumed not to be needed.

Audio
6. **ASIO / default device.** `[audioconfig] mode=` numbers for Dummy/WASAPI are unknown (`audio-modes.json`, null
   until captured; the owner's ini has `mode=3` with an ASIO driver, which is refused). With `mode` and `asio_*`
   removed from the copy, what REAPER opens by default is unverified (it must not be the owner's interface). First
   run: look at Preferences > Audio > Device the moment the copy opens, and at the `info audio_device` row. The keys `dummy_srate`, `dummy_blocksize` exist in the
   owner's ini; `wasapi_srate`, `wasapi_bs` are inferred. The harness logs `GetAudioDeviceInfo` (MODE/SRATE/BSIZE)
   and warns on a rate/block mismatch. What MODE returns for Dummy Audio is unknown.

ReaScript
7. Marker positions: `SetTempoTimeSigMarker` with `measurepos`/`beatpos` assumed 0-based; marker bpm assumed per
   quarter note; the project start measure assumed to be 1 (bar N == measure index N-1). `H.bar_beat_to_time`
   cross-checks `TimeMap2_beatsToTime(proj, beat, measure)` against `TimeMap_GetMeasureInfo` + `TimeMap2_QNToTime`
   and writes a `beatsToTime_mismatch` warning (and uses the measure-info value) on a mismatch.
8. `GetSet_LoopTimeRange` (both the loop points and the time selection are set), `GetSetRepeat`, `SetEditCurPos`
   (`seekplay=true`) behave as documented; read-backs are logged as `check` rows.
9. **Action ids** are looked up by name at run time (`kbd_enumerateActions`): the exact text "File: Quit REAPER" (id 40004 is checked first; never a substring match) and
   "...most recent render settings, auto-close render dialog" (fallback 42230, unverified id). A numeric fallback is used only
   if `kbd_getTextFromCmd` confirms the text (exactly, for the quit action). The exact texts are unverified; the lookup result is logged
   (`info action_lookup`). If no quit action is found the runner stops the PID after a 20 s grace period.
10. **Offline render**: uses `RENDER_SETTINGS`, `RENDER_BOUNDSFLAG=0` (custom bounds, because an empty project has
    length 0), `RENDER_STARTPOS/ENDPOS`, `RENDER_SRATE`, `RENDER_CHANNELS`, `RENDER_FILE/PATTERN/FORMAT`
    (`"evaw"`). Whether the action blocks the script until the render ends is unknown. The render *speed* is not
    settable by API; the template has `RENDER_1X 0 0` (assumed full-speed offline). Check TSS log flag 4096
    (`isNonRealtime`) in the `B` rows; if the render was realtime, capture `RENDER_1X` from a project the owner
    saves with "Full-speed Offline" and update the template.
11. A minimal hand-written `.rpp` (template) is assumed to be accepted; if REAPER complains, replace the template
    by a project REAPER saved itself.
12. `defer` runs at ~30 Hz while REAPER is idle in the background and not minimised; `TrackFX_Show(...,3)` keeps
    the TSS editor open in a floating window (needed so the editor's `D` rows are written). Window focus stealing
    is possible; run unattended.
13. Run-as / dedicated process, "Run FX when stopped", "Anticipative FX" and other REAPER settings are left at the
    copy's values (the owner's). Changing them from scripts is not implemented.
14. **Run FX when stopped.** Unknown whether REAPER runs the FX (calls TSS `processBlock`) while the transport is
    stopped in the copy's settings. Look for: `B` rows in the TSS log between `stop` and the next `play` in the CSV.
    If there are none, stopped-state scenes (`stopped_seek`) only test what TSS does on the next play.
15. **Bypass.** Unknown whether a bypassed FX in REAPER gets `processBlockBypassed` or is skipped entirely. Look for:
    `B` rows during the bypass interval of `bypass_mute` (bars 3-4); none means skipped, rows means TSS keeps
    following (and the flags in the rows should show it).
16. **Muted tracks.** Unknown whether a muted track still runs its FX. Look for: `B` rows during the mute interval
    of `bypass_mute` (bars 7-8).
17. **Floating FX windows after reopen.** Unknown whether REAPER reopens the floating TSS window when the saved
    project is loaded (`save_reopen` phase 2 shows it explicitly with `show_tss`). Look for: `D` rows before the
    `show_tss` action in the phase 2 CSV/log.
18. **Render action id and blocking.** Fallback id 42230 for the auto-close render action is unverified; check the
    `info action_lookup` row says `enumerated` (or `fallback-confirmed`) and that `render/offline_render.wav` exists.
