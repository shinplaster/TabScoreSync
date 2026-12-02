<!--
SPDX-License-Identifier: AGPL-3.0-or-later
Copyright (C) 2026 Shin-plaster
-->
# dawlog

A small analysis tool for the TabScoreSync diagnostic log. It turns one or more log files into a
Markdown report that says, check by check, what the host did and whether TabScoreSync followed it.
Python 3, standard library only.

## Format it reads

Diagnostic log **format version 1** (the `H` row, column 3). It is the format described in the
"Diagnostic log" section of the design document (design section 6.8): UTF-8, one record per line,
tab-separated, LF line ends; row kinds `H` (header), `B` (block), `E` (event), `D` (display) and
`X` (end). One log file is one plugin instance.

Rows of different kinds can be written slightly out of order, so the tool stable-sorts all rows by
column 2 (steady-clock ns) first. Unknown row kinds and extra trailing columns are ignored (and
counted); malformed lines and a last line without its LF are counted and skipped.

## Usage

```
python -I tools/dawlog/dawlog.py report LOG [LOG ...] [-o report.md]
        [--scores scores.json] [--expect-tempo tools/dawlog/expect/tempo-tempomap.json]
        [--anchor-ppq X] [--max-rows N] [--ppq-tol 0.01] [--disc-ppq 0.05]
python -I tools/dawlog/test_dawlog.py
```

- `--scores`: JSON object mapping the 12-character score hash (from the `score-loaded` event) to a
  fixture name, e.g. `{"0123456789ab": "simple_44"}`. Without it a score is shown as `unknown score (<hash>)`.
- `--expect-tempo`: expectations for the tempo and time-signature map of an imported `.mid`
  (check 7). A JSON list of `{"bar": 4, "beat": 1, "bpm": 140}` (add `"ramp": true` for a linear
  change that runs to the next entry) and `{"bar": 4, "sig": "3/4"}`. Bars are **DAW** bar numbers
  (DAW bar 1 = PPQ 0). Ready-made files are in `expect/`.
- `--anchor-ppq`: anchor (score bar 1) PPQ to use for check 2 when the log has no `settings` or
  `state-applied` event.
- Output goes to stdout (UTF-8) when `-o` is omitted. Exit code 2 means an unreadable input.

## What the report contains

Header summary (plugin, host, OS, instance, licence state, `X` reason, rows written, ring and queue
drops), a verdict table, **segments** (the log is cut at: score load, time signature, BPM (steady
change over 0.5), sample rate, block size, loop on/off, bypass on/off, offline on/off, play/stop) and
a **timeline** (relative seconds from the first row; markers, seeks, loop wraps, gaps, counter gaps).

Each check ends in one of three verdicts: `確認済み` (verified from the log), `要確認` (needs eyes, or the
log does not cover it) or `差あり` (a difference was found).

0. Log integrity: ring drops, block-counter gaps (the log is marked *gappy*), missing `X`, malformed lines.
1. PPQ advance per block against `samples / sampleRate * bpm / 60` (max error, cumulative drift);
   discontinuities classed as seek-forward, seek-back, loop-wrap (landing near the loop start) or
   tempo-change.
2. DAW bar (from `bar_start_ppq` and the signature) against the TSS bar in `D` rows, using the anchor
   from the latest `settings` / `state-applied` event; plus a consistency check of `bar_start_ppq`.
3. Stopped behaviour: do blocks keep arriving, does PPQ change while stopped (stopped seek).
4. Gaps longer than 200 ms between blocks (host not calling: mute, suspend, silence), told apart from
   dropped records by the block counter; bypass periods; silence hints.
5. Offline (`isNonRealtime`) spans: speed relative to real time, missing blocks, state afterwards.
6. Time-signature warning: observations of `D` `warn_timesig` against the host signature.
7. Tempo map expectations (only with `--expect-tempo`): samples inside each expected segment are
   compared (tolerance 1 beat in position, 0.5 BPM).
8. `D` status transitions with counts and time spent; "Following" never reached is flagged.

## Limitations and assumptions

- DAW bar 1 is assumed to start at PPQ 0 (a project start offset is not visible in the log).
- A signature change is placed on the bar grid only when it was seen while playing steadily; after a
  seek or while stopped the position is not trusted for the bar map.
- Check 2 only applies to linear scores (expanded and unexpanded entry counts equal), status
  `Following`, and a `D` row within 200 ms after a block. The bar of the displayed PPQ is accepted as
  well, to tolerate extrapolation and the Offset setting near bar lines.
- The tempo check cannot see where the DAW placed a change finer than the log's coverage: segments that
  were never played or sought into are reported as `要確認`. A segment too short for the 1-beat margins
  is checked with a margin of a quarter of its length.
- The block-size marker needs five consecutive blocks of the new size.
- The 200 ms gap, 0.01 PPQ steady tolerance and 0.05 PPQ discontinuity threshold are heuristics.
- The tool never edits logs and ignores personal data (the format contains none).
