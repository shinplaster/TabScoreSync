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

Each check ends in one of four verdicts: `確認済み` (verified from the log against a stated criterion),
`観測` (measured and listed, but no criterion applies, so nothing is claimed), `要確認` (needs eyes, or the
log does not cover it) or `差あり` (a difference was found). A `確認済み` also needs enough data: at least
20 compared block pairs covering at least half of the playing pairs (check 1), and at least 5 D rows
covering at least half of the eligible ones (check 2). An unexpected error inside one check, or inside
the analysis of one log, is reported as `要確認` with the error text; the rest of the report is still written.

0. Log integrity: ring drops, block-counter gaps (the log is marked *gappy*), missing `X`, malformed lines.
1. PPQ advance per block against `samples / sampleRate * bpm / 60` (max error, cumulative drift);
   discontinuities classed as seek-forward, seek-back, loop-wrap (landing near the loop start) or
   tempo-change. A block where the tempo changes is judged against the tempo at its start, the trapezoid
   `(bpm before + bpm after) / 2` (a ramp) and the tempo at the next block, whichever fits best. A playing
   pair whose PPQ does not advance is `ppq-stalled` (`差あり`). A backward jump with the loop flag on that
   is not a loop wrap makes the verdict `要確認`. One pair over the tolerance is `要確認`; `差あり` needs two.
2. DAW bar (from `bar_start_ppq` and the signature) against the TSS bar in `D` rows, using the anchor
   from the latest `settings` / `state-applied` event; plus a consistency check of `bar_start_ppq`.
   The bar map is unreliable from the first signature change that was not seen during steady play (or
   from the start when the first observed position is not near PPQ 0): `D` rows from then on are excluded,
   earlier rows are still judged. `D` rows within 100 ms after a seek, anchor change or score load are not
   judged. `差あり` needs at least 2 mismatching rows and more than 5% of the compared rows; fewer is `要確認`.
3. Stopped behaviour: do blocks keep arriving (block rate over the stopped spans), does PPQ change while
   stopped (stopped seek). `確認済み` only when a `D` row within 1 s shows the moved position; `観測`
   when no `D` row could show it; `要確認` when the display did not move or no seek was seen.
4. Gaps longer than 200 ms (or 2.5 block durations, if more) between blocks (host not calling: mute, suspend, silence), told apart from
   dropped records by the block counter; bypass periods (listed only); silence hints. `確認済み` only
   when a `D` row during a host-silent gap (longer than 1.5 s) shows status 3 ("Host is not
   processing audio") or the silence hint, and the PPQ advance across the gap matched the wall clock (the DAW
   kept playing; a stop and seek while the host idled cannot confirm it); `要確認` when the display stayed on another state; otherwise `観測`.
5. Offline (`isNonRealtime`) spans: speed relative to real time, missing blocks, state afterwards.
   `確認済み` when no block is missing, the log is not gappy and at least 20 pairs advanced PPQ correctly;
   `要確認` for missing blocks, a gappy log or a discontinuity inside a span; `観測` with fewer pairs.
6. Time-signature warning: observations of `D` `warn_timesig` against the host signature.
7. Tempo map expectations (only with `--expect-tempo`): samples inside each expected segment are
   compared (tolerance 1 beat in position, 0.5 BPM).
8. `D` status transitions with counts and time spent; "Following" never reached is flagged (`差あり`).
   Without a loaded score or without playback there is no criterion (`観測`).

`prepare`, `release` and `set-state-offthread` events are shown in readable form in the timeline, and the
header table sums them, including the calls lost to overlap (their rows keep only the last call, so
the values can be mixed). A score loaded as `ok-embedded` counts as loaded.

## Limitations and assumptions

- DAW bar 1 is assumed to start at PPQ 0 (a project start offset is not visible in the log), and the
  first signature seen is assumed to hold from there; see check 2 for when that makes the check `要確認`.
- Non-finite numbers (`nan`, `inf`) in a row are treated as absent; a `B` row with a non-finite sample
  rate is counted as malformed. `--anchor-ppq`, `--ppq-tol` and `--disc-ppq` must be finite.
- A signature change is placed on the bar grid only when it was seen while playing steadily; after a
  seek or while stopped the position is not trusted for the bar map.
- Check 2 only applies to linear scores (expanded and unexpanded entry counts equal), status
  `Following`, and a `D` row within 200 ms after a block. The bar of the displayed PPQ is accepted as
  well, to tolerate extrapolation and the Offset setting near bar lines.
- The tempo check cannot see where the DAW placed a change finer than the log's coverage: segments that
  were never played or sought into are reported as `要確認`. A segment too short for the 1-beat margins
  is checked with a margin of a quarter of its length.
- A seek to exactly the loop start while the loop is on looks the same as a loop wrap, so the report
  cannot tell them apart.
- The block-size marker needs five consecutive blocks of the new size.
- The 200 ms gap (2.5 block durations for large blocks), 0.01 PPQ steady tolerance and 0.05 PPQ discontinuity threshold are heuristics.
- The tool never edits logs and ignores personal data (the format contains none).
