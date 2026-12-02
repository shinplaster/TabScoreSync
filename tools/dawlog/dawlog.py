# SPDX-License-Identifier: AGPL-3.0-or-later
# Copyright (C) 2026 Shin-plaster
# Analyses the TabScoreSync diagnostic log (format version 1) and writes a Markdown report.
# Python standard library only. Usage: python dawlog.py report <log>... [-o out.md] [--scores scores.json]
#   [--expect-tempo expect.json] [--anchor-ppq X]. See README.md.
#
# One log file = one plugin instance. Rows are tab separated: H (header), B (block), E (event),
# D (display), X (end). Rows of different kinds may be written out of order, so every reader
# stable-sorts them by column 2 (steady-clock ns) before use.

from __future__ import annotations

import argparse
import bisect
import collections
import dataclasses
import json
import math
import sys
from pathlib import Path
from typing import Any, Callable, Optional

FORMAT_VERSION = "1"

# Verdict labels (kept in Japanese because the owner reads the report).
OK = "確認済み"      # verified from the log against a stated criterion
OBSERVED = "観測"    # measured and listed, but no pass/fail criterion applies
REVIEW = "要確認"    # needs eyes (or more data)
DIFF = "差あり"      # difference found
_SEVERITY = {OK: 0, OBSERVED: 1, REVIEW: 2, DIFF: 3}

# B row flag bits.
F_PLAYHEAD, F_POSITION, F_PPQ, F_PPQ_DERIVED, F_BARSTART = 1, 2, 4, 8, 16
F_BPM, F_SIG, F_PLAYING, F_LOOP, F_RECORDING = 32, 64, 128, 256, 512
F_LOOP_POINTS, F_BYPASS, F_OFFLINE = 1024, 2048, 4096

STATUS_LABELS = {
    0: "No score", 1: "Loading...", 2: "No host transport", 3: "Host is not processing audio",
    4: "Follow paused", 5: "Waiting for bar 1 (before start)", 6: "End of score", 7: "Following",
    8: "Other",
}
SYNC_LABELS = {0: "NoScore", 1: "BeforeStart", 2: "Inside", 3: "AfterEnd"}

GAP_NS = 200_000_000          # a silence between two blocks longer than this is reported (at least; see gap_limit_ns)
GAP_BLOCKS = 2.5              # ... or longer than this many block durations, when that is more (large blocks)
SETTLE_NS = 100_000_000       # D rows this soon after a seek / anchor change / score load are not judged by check 2
MIN_BAD_BAR_SHARE = 0.05      # check 2: bad rows / compared rows above this (and at least 2 rows) is a difference
BPM_TOL = 0.5                 # BPM change threshold of the markers
DEFAULT_PPQ_TOL = 0.01        # steady advance tolerance (PPQ)
DEFAULT_DISC_PPQ = 0.05       # error above this is a discontinuity (PPQ)
STALE_GAP_S = 1.0             # D rows are written at least every 100 ms; a longer gap = editor closed
HOST_STALE_S = 1.0            # TSS shows "Host is not processing audio" after this long without blocks
MIN_COMPARED_PAIRS = 20       # fewer compared block pairs cannot give a verified verdict
MIN_COVERAGE = 0.5            # compared pairs / playing pairs (check 1), checked D rows / eligible (check 2)
MIN_BAR_ROWS = 5              # fewest D rows check 2 needs for a verified verdict
MAX_SEEK_SHARE = 0.02         # non-loop seeks / playing pairs above this: check 1 needs review
STALL_FRACTION = 0.1          # an advance below this fraction of the expected one is a stalled PPQ


def gap_limit_ns(b: "Block") -> int:
    """A wall-clock silence after block b longer than this is a gap: 200 ms, or 2.5 block durations if more."""
    dur = b.samples / b.sr if b.sr > 0 else 0.0
    return max(GAP_NS, int(GAP_BLOCKS * dur * 1e9))


# --------------------------------------------------------------------------------------
# Parsing
# --------------------------------------------------------------------------------------

@dataclasses.dataclass
class Block:
    ns: int
    block: int
    samples: int
    sr: float
    flags: int
    ppq: Optional[float]
    bar_start: Optional[float]
    bpm: Optional[float]
    num: Optional[int]
    den: Optional[int]
    time_samples: Optional[float]
    time_seconds: Optional[float]
    loop_start: Optional[float]
    loop_end: Optional[float]
    host_time_ns: Optional[int]

    playing = property(lambda s: bool(s.flags & F_PLAYING))
    loop = property(lambda s: bool(s.flags & F_LOOP))
    bypass = property(lambda s: bool(s.flags & F_BYPASS))
    offline = property(lambda s: bool(s.flags & F_OFFLINE))
    bpm_known = property(lambda s: bool(s.flags & F_BPM) and s.bpm is not None and s.bpm > 0)
    ppq_derived = property(lambda s: bool(s.flags & F_PPQ_DERIVED))
    sig_known = property(lambda s: bool(s.flags & F_SIG) and bool(s.num) and bool(s.den)
                         and s.num > 0 and s.den > 0)

    @property
    def sig(self) -> Optional[tuple[int, int]]:
        return (self.num, self.den) if self.sig_known else None

    @property
    def has_loop_points(self) -> bool:
        return self.loop_start is not None and self.loop_end is not None


@dataclasses.dataclass
class Display:
    ns: int
    status: Optional[int]
    sync_status: Optional[int]
    entry: Optional[int]
    entries: Optional[int]
    bar: Optional[int]
    pass_: Optional[int]
    beat: Optional[int]
    beat_fraction: Optional[float]
    display_ppq: Optional[float]
    stale_s: Optional[float]
    warn_timesig: bool
    hint_silence: bool
    follow: bool


@dataclasses.dataclass
class Event:
    ns: int
    name: str
    args: list[str]


LOAD_OK_RESULTS = ("ok", "ok-embedded")   # ok-embedded: the embedded copy was shown (design 6.8)


def loaded_ok(ev: Event) -> bool:
    """True for a score-loaded event whose result is a success (ok or ok-embedded)."""
    return ev.name == "score-loaded" and bool(ev.args) and ev.args[0] in LOAD_OK_RESULTS


@dataclasses.dataclass
class ParsedLog:
    name: str
    header: dict[str, str] = dataclasses.field(default_factory=dict)
    header_count: int = 0
    footer: dict[str, str] = dataclasses.field(default_factory=dict)
    footer_count: int = 0
    blocks: list[Block] = dataclasses.field(default_factory=list)
    displays: list[Display] = dataclasses.field(default_factory=list)
    events: list[Event] = dataclasses.field(default_factory=list)
    first_ns: int = 0
    last_ns: int = 0
    row_counts: collections.Counter = dataclasses.field(default_factory=collections.Counter)
    unknown_kinds: collections.Counter = dataclasses.field(default_factory=collections.Counter)
    extra_column_rows: int = 0
    malformed: int = 0
    malformed_examples: list[str] = dataclasses.field(default_factory=list)
    truncated_tail: bool = False
    out_of_order_rows: int = 0
    warnings: list[str] = dataclasses.field(default_factory=list)


def _f(s: str) -> Optional[float]:
    s = s.strip()
    return None if s == "" else float(s)


def _finite(x: Optional[float]) -> Optional[float]:
    return x if x is not None and math.isfinite(x) else None


def _i(s: str) -> Optional[int]:
    s = s.strip()
    return None if s == "" else int(s)


def _b(s: str) -> bool:
    return s.strip() == "1"


def _pad(cols: list[str], n: int) -> list[str]:
    return cols + [""] * (n - len(cols))


_H_NAMES = ["format", "plugin_version", "build", "wrapper", "host_description", "host_kind", "os",
            "instance", "started_local"]
_X_NAMES = ["reason", "rows", "ring_drops", "queue_drops", "shutdown_ms", "instance"]


def _parse_block(c: list[str], ns: int) -> Block:
    if len(c) < 16:
        raise ValueError("B row needs 16 columns")
    sr = _f(c[4])
    if sr is None or not math.isfinite(sr):
        raise ValueError("B row without a finite sample rate")
    return Block(
        ns=ns, block=int(c[2]), samples=int(c[3]), sr=sr, flags=int(c[5]),
        ppq=_finite(_f(c[6])), bar_start=_finite(_f(c[7])), bpm=_finite(_f(c[8])),
        num=_i(c[9]), den=_i(c[10]), time_samples=_finite(_f(c[11])),
        time_seconds=_finite(_f(c[12])), loop_start=_finite(_f(c[13])),
        loop_end=_finite(_f(c[14])), host_time_ns=_i(c[15]))


def _parse_display(c: list[str], ns: int) -> Display:
    if len(c) < 15:
        raise ValueError("D row needs 15 columns")
    return Display(
        ns=ns, status=_i(c[2]), sync_status=_i(c[3]), entry=_i(c[4]), entries=_i(c[5]),
        bar=_i(c[6]), pass_=_i(c[7]), beat=_i(c[8]), beat_fraction=_finite(_f(c[9])),
        display_ppq=_finite(_f(c[10])), stale_s=_finite(_f(c[11])),
        warn_timesig=_b(c[12]), hint_silence=_b(c[13]), follow=_b(c[14]))


def parse_text(text: str, name: str = "<memory>") -> ParsedLog:
    """Parses a whole log. Tolerant: bad lines are counted, never raised."""
    log = ParsedLog(name=name)
    if text.startswith("\ufeff"):
        text = text[1:]
    pieces = text.split("\n")
    tail = pieces.pop()           # text after the last LF (empty for a complete file)
    if tail.strip() != "":
        log.truncated_tail = True  # a line without its LF is not trusted (crash / still running)
    rows: list[tuple[int, str, Any]] = []
    prev_ns: Optional[int] = None
    for line in pieces:
        line = line.rstrip("\r")
        if line == "":
            continue
        cols = line.split("\t")
        kind = cols[0]
        if kind not in ("H", "B", "E", "D", "X"):
            log.unknown_kinds[kind[:12]] += 1
            continue
        try:
            ns = int(cols[1])
            if kind == "B":
                obj: Any = _parse_block(cols, ns)
                expected = 16
            elif kind == "D":
                obj = _parse_display(cols, ns)
                expected = 15
            elif kind == "E":
                if len(cols) < 3:
                    raise ValueError("E row without event name")
                obj = Event(ns, cols[2], cols[3:])
                expected = 0
            elif kind == "H":
                obj = dict(zip(_H_NAMES, _pad(cols[2:], len(_H_NAMES))))
                expected = 11
            else:
                obj = dict(zip(_X_NAMES, _pad(cols[2:], len(_X_NAMES))))
                expected = 8
        except (ValueError, IndexError) as exc:
            log.malformed += 1
            if len(log.malformed_examples) < 5:
                log.malformed_examples.append(f"{kind}: {exc}: {line[:80]!r}")
            continue
        if expected and len(cols) > expected:
            log.extra_column_rows += 1
        if prev_ns is not None and ns < prev_ns:
            log.out_of_order_rows += 1
        prev_ns = ns
        log.row_counts[kind] += 1
        rows.append((ns, kind, obj))
    rows.sort(key=lambda r: r[0])   # stable: equal times keep the file order
    for ns, kind, obj in rows:
        if kind == "B":
            log.blocks.append(obj)
        elif kind == "D":
            log.displays.append(obj)
        elif kind == "E":
            log.events.append(obj)
        elif kind == "H":
            log.header_count += 1
            if not log.header:
                log.header = obj
        else:
            log.footer_count += 1
            log.footer = obj
    if rows:
        log.first_ns, log.last_ns = rows[0][0], rows[-1][0]
    if log.header and log.header.get("format") != FORMAT_VERSION:
        log.warnings.append(f"format version {log.header.get('format')!r} (this tool reads {FORMAT_VERSION})")
    if log.header_count > 1:
        log.warnings.append(f"{log.header_count} H rows (one log should hold one instance)")
    return log


def parse_file(path: Path) -> ParsedLog:
    return parse_text(path.read_bytes().decode("utf-8", errors="replace"), name=path.name)


# --------------------------------------------------------------------------------------
# Bars
# --------------------------------------------------------------------------------------

def bar_len(num: int, den: int) -> float:
    return 4.0 * num / den


def beat_len(den: int) -> float:
    return 4.0 / den


@dataclasses.dataclass
class _Seg:
    start: float
    num: int
    den: int
    bars_before: int


class BarMap:
    """DAW bar <-> PPQ for a piecewise-constant time signature. DAW bar 1 starts at PPQ 0."""

    def __init__(self, sigs: list[tuple[float, int, int]]):
        self.segs: list[_Seg] = []
        bars = 0
        for start, num, den in sigs:
            if self.segs:
                p = self.segs[-1]
                bars += max(0, round((start - p.start) / bar_len(p.num, p.den)))
            self.segs.append(_Seg(start, num, den, bars))
        if not self.segs:
            self.segs.append(_Seg(0.0, 4, 4, 0))

    @classmethod
    def from_bar_sigs(cls, items: list[tuple[int, int, int]]) -> "BarMap":
        """Builds from (DAW bar, num, den) entries, e.g. an expectation file."""
        items = sorted(items)
        if not items or items[0][0] != 1:
            items.insert(0, (1, 4, 4))
        sigs: list[tuple[float, int, int]] = []
        start = 0.0
        prev_bar, prev_len = 1, bar_len(items[0][1], items[0][2])
        for bar, num, den in items:
            start += (bar - prev_bar) * prev_len
            sigs.append((start, num, den))
            prev_bar, prev_len = bar, bar_len(num, den)
        return cls(sigs)

    def _seg(self, ppq: float) -> _Seg:
        found = self.segs[0]
        for s in self.segs:
            if s.start <= ppq + 1e-6:
                found = s
        return found

    def bar_of(self, ppq: float) -> int:
        s = self._seg(ppq)
        return s.bars_before + math.floor((ppq - s.start) / bar_len(s.num, s.den) + 1e-9) + 1

    def beat_len_at(self, ppq: float) -> float:
        return beat_len(self._seg(ppq).den)

    def label(self, ppq: float) -> str:
        s = self._seg(ppq)
        rem = (ppq - s.start) % bar_len(s.num, s.den)
        beat = math.floor(rem / beat_len(s.den) + 1e-9) + 1
        return f"{self.bar_of(ppq)}.{beat}"

    def to_ppq(self, bar: int, beat: float = 1.0) -> float:
        s = self.segs[0]
        for seg in self.segs:
            if seg.bars_before + 1 <= bar:
                s = seg
        return s.start + (bar - s.bars_before - 1) * bar_len(s.num, s.den) + (beat - 1) * beat_len(s.den)


# --------------------------------------------------------------------------------------
# Analysis
# --------------------------------------------------------------------------------------

@dataclasses.dataclass
class Pair:
    idx: int                 # index of the current block
    kind: str                # steady | jitter | tempo-change | ppq-stalled | seek-forward | seek-back | loop-wrap
    expected: float
    actual: float
    err: float
    excluded: bool = False   # right after a discontinuity: not counted in the error statistics
    note: str = ""


DISCONTINUITIES = ("seek-forward", "seek-back", "loop-wrap")


@dataclasses.dataclass
class PairResult:
    pairs: dict[int, Pair]
    skipped: collections.Counter
    max_err: float
    max_err_idx: Optional[int]
    mean_err: float
    n_steady: int
    max_cum: float
    max_cum_idx: Optional[int]
    n_tempo_change: int
    n_derived: int
    n_playing: int = 0        # consecutive block pairs with both blocks playing
    n_stalled: int = 0        # playing pairs whose PPQ did not advance
    n_unclassified: int = 0   # backward jumps with the loop flag on that are not a loop wrap
    formulas: collections.Counter = dataclasses.field(default_factory=collections.Counter)
    # which expected-advance formula matched each compared pair: start | trapezoid | end
    n_over: int = 0           # compared pairs (not stalled) whose error exceeds the tolerance


def analyze_pairs(blocks: list[Block], tol: float, disc: float) -> PairResult:
    pairs: dict[int, Pair] = {}
    skipped: collections.Counter = collections.Counter()
    errs: list[float] = []
    max_err, max_err_idx = 0.0, None
    max_cum, max_cum_idx, cum = 0.0, None, 0.0
    n_tempo, n_derived, n_playing, n_stalled, n_unclassified = 0, 0, 0, 0, 0
    n_over = 0
    prev_over: Optional[tuple[int, float]] = None   # (pair index, error) of the last over-tolerance pair
    formulas: collections.Counter = collections.Counter()
    exclude = 0
    for i in range(1, len(blocks)):
        p, c = blocks[i - 1], blocks[i]
        if p.playing and c.playing:
            n_playing += 1
        if c.block != p.block + 1:
            skipped["block counter gap"] += 1
            cum, exclude = 0.0, 0
            continue
        if not (p.playing and c.playing):
            skipped["not playing"] += 1
            cum, exclude = 0.0, 0
            continue
        if p.ppq is None or c.ppq is None:
            skipped["no ppq"] += 1
            cum, exclude = 0.0, 0
            continue
        if p.ppq_derived or c.ppq_derived:
            n_derived += 1
            skipped["ppq derived from seconds and bpm"] += 1
            cum, exclude = 0.0, 0
            continue
        if p.sr <= 0:
            skipped["sample rate not positive"] += 1
            cum, exclude = 0.0, 0
            continue
        if not p.bpm_known:
            skipped["bpm not reported by host"] += 1
            cum, exclude = 0.0, 0
            continue
        if c.ns - p.ns > gap_limit_ns(p) and not (p.offline and c.offline):
            skipped["wall-clock gap (see check 4)"] += 1
            cum, exclude = 0.0, 0
            continue
        dur = p.samples / p.sr
        expected = dur * p.bpm / 60.0
        actual = c.ppq - p.ppq
        # Hypotheses for the advance: the tempo at the block start; for a block where the tempo changes, also the
        # trapezoid (a ramp: the tempo moves linearly across the block) and the tempo at the next block.
        cands = [("start", expected)]
        bpm_differs = c.bpm_known and c.bpm != p.bpm
        if bpm_differs:
            cands += [("ramp", dur * (p.bpm + c.bpm) / 120.0), ("end", dur * c.bpm / 60.0)]
        best_name, best_exp = min(cands, key=lambda ce: abs(actual - ce[1]))
        err = actual - best_exp
        kind, note = "steady", ""
        used = "start"
        if abs(err) <= tol:
            used = best_name
            if best_name != "start" and abs(c.bpm - p.bpm) > BPM_TOL:
                kind, note = "tempo-change", f"bpm {p.bpm:g} -> {c.bpm:g}"
        else:
            err = actual - expected
            bpm_changed = c.bpm_known and abs(c.bpm - p.bpm) > BPM_TOL
            lo, hi = min(e for _, e in cands) - tol, max(e for _, e in cands) + tol
            if expected > tol and abs(actual) <= STALL_FRACTION * expected:
                kind = "ppq-stalled"
                note = f"advanced {actual:+.5f} PPQ, expected {expected:.5f}"
            elif bpm_changed and lo <= actual <= hi:
                kind = "tempo-change"
                err = actual - best_exp
                used = best_name
                note = f"bpm {p.bpm:g} -> {c.bpm:g}"
                # The tempo may step anywhere inside the block, so the advance can lie anywhere between the start and
                # end hypotheses: widen the tolerance by half that span (the error beyond it is what counts).
                widen = abs(p.bpm - c.bpm) * dur / 60.0 * 0.5
                err = math.copysign(max(0.0, abs(err) - widen), err)
            elif abs(err) <= disc:
                kind = "jitter"
            else:
                kind = "seek-forward" if err > 0 else "seek-back"
                if err < 0 and (c.loop or p.loop):
                    ls = c.loop_start if c.loop_start is not None else p.loop_start
                    le = c.loop_end if c.loop_end is not None else p.loop_end
                    if ls is not None and le is not None:
                        end_gap = le - (p.ppq + expected)
                        if ls - disc <= c.ppq <= ls + expected + disc:
                            kind = "loop-wrap"
                            note = (f"landed {c.ppq - ls:+.4f} PPQ from loop start; "
                                    f"previous block ended {end_gap:+.4f} PPQ before loop end")
                        else:
                            n_unclassified += 1
                            note = (f"loop flag on, landed {c.ppq - ls:+.3f} PPQ from loop start "
                                    f"({ls:g}..{le:g})")
                    else:
                        n_unclassified += 1
                        note = "loop flag on but the host gave no loop points"
        pair = Pair(i, kind, expected, actual, err, False, note)
        if kind in DISCONTINUITIES:
            pairs[i] = pair
            cum, exclude = 0.0, 1
            continue
        if exclude > 0:
            pair.excluded = True
            exclude -= 1
            pairs[i] = pair
            continue
        pairs[i] = pair
        if kind == "tempo-change":
            n_tempo += 1
        if kind == "ppq-stalled":
            n_stalled += 1
        errs.append(abs(err))
        if kind != "ppq-stalled":
            formulas["trapezoid" if used == "ramp" else used] += 1
            if abs(err) > tol:
                # One outlier block gives two adjacent errors of opposite sign (+d then -d): count them as one event.
                if (prev_over is not None and prev_over[0] == i - 1 and prev_over[1] * err < 0
                        and abs(prev_over[1] + err) <= tol):
                    prev_over = None
                else:
                    n_over += 1
                    prev_over = (i, err)
        if abs(err) > max_err:
            max_err, max_err_idx = abs(err), i
        cum += err
        if abs(cum) > max_cum:
            max_cum, max_cum_idx = abs(cum), i
    return PairResult(pairs, skipped, max_err, max_err_idx, sum(errs) / len(errs) if errs else 0.0,
                      len(errs), max_cum, max_cum_idx, n_tempo, n_derived, n_playing, n_stalled, n_unclassified,
                      formulas, n_over)


@dataclasses.dataclass
class Gap:
    idx: int            # index of the block after the gap
    seconds: float
    text: str
    host_silent: bool   # block counter continuous across the gap (host did not call us)
    playing_both: bool = False   # the DAW kept playing: PPQ advanced with the wall clock across the gap


def find_gaps(blocks: list[Block]) -> list[Gap]:
    gaps = []
    for i in range(1, len(blocks)):
        p, c = blocks[i - 1], blocks[i]
        dt = c.ns - p.ns
        if dt <= gap_limit_ns(p) or (p.offline and c.offline):
            continue
        sec = dt / 1e9
        continuous = c.block == p.block + 1
        kept = False
        if p.playing and c.playing:
            if p.ppq is not None and c.ppq is not None and p.bpm_known:
                adv = c.ppq - p.ppq
                exp = sec * p.bpm / 60.0
                if abs(adv - exp) <= 0.1 + 0.03 * exp:
                    what = "DAW kept playing (PPQ followed the wall clock)"
                    kept = True
                else:
                    what = f"playing before and after, PPQ moved {adv:g} (wall clock predicts {exp:.3g}): seek or loop"
            else:
                what = "playing before and after (no PPQ to compare)"
        elif p.playing:
            what = "playing, then stopped during the gap"
        elif c.playing:
            what = "stopped, then playing after the gap"
        else:
            what = "stopped (host did not call the plugin while stopped)"
        gaps.append(Gap(i, sec, what, continuous, kept))
    return gaps


def counter_gaps(blocks: list[Block]) -> list[tuple[int, int, int]]:
    """(index after the gap, previous block no., block no.) where block numbers are not consecutive."""
    return [(i, blocks[i - 1].block, blocks[i].block) for i in range(1, len(blocks))
            if blocks[i].block != blocks[i - 1].block + 1]


@dataclasses.dataclass
class Marker:
    ns: int
    feature: str          # score | playing | loop | bypass | offline | sig | bpm | sr | bs | event
    text: str
    new: Any = None
    segmenting: bool = True
    ppq: Optional[float] = None
    boundary: bool = False   # observed while playing steadily (position is trustworthy)


def _changes(blocks: list[Block], value_of: Callable, differs: Callable, persist: int,
             same: Optional[Callable] = None) -> list[tuple[int, Any, Any]]:
    """Yields (first row index, old, new) when a value differs and stays different for `persist` rows."""
    out = []
    cur = None
    cand, cand_idx, cnt = None, 0, 0
    for i, b in enumerate(blocks):
        v = value_of(b)
        if v is None:
            continue
        if cur is None:
            cur = v
            continue
        if not differs(v, cur):
            cnt = 0
            continue
        if cnt > 0 and (same(v, cand) if same is not None else v == cand):
            cnt += 1
        else:
            cand, cand_idx, cnt = v, i, 1
        if cnt >= persist:
            out.append((cand_idx, cur, cand))
            cur, cnt = cand, 0
    return out


def _merge_bpm(changes: list[tuple[int, Any, Any]], blocks: list[Block]) -> list[tuple[list, bool]]:
    """Groups consecutive same-direction changes less than 1 s apart; 3+ changes form a ramp."""
    groups: list[list] = []
    for ch in changes:
        if groups:
            last = groups[-1][-1]
            same_dir = (ch[2] - ch[1]) * (last[2] - last[1]) > 0
            if same_dir and blocks[ch[0]].ns - blocks[last[0]].ns < 1_000_000_000:
                groups[-1].append(ch)
                continue
        groups.append([ch])
    return [(g, len(g) >= 3) for g in groups]


class Analysis:
    """Everything derived from one parsed log."""

    def __init__(self, log: ParsedLog, scores: dict[str, str], tol: float = DEFAULT_PPQ_TOL,
                 disc: float = DEFAULT_DISC_PPQ, anchor_override: Optional[float] = None):
        self.log, self.scores, self.tol, self.disc = log, scores, tol, disc
        self.anchor_override = anchor_override
        self.blocks = log.blocks
        self.t0 = log.first_ns
        self.bns = [b.ns for b in self.blocks]
        self.dns = [d.ns for d in log.displays]
        self.pr = analyze_pairs(self.blocks, tol, disc)
        self.gaps = find_gaps(self.blocks)
        self.cgaps = counter_gaps(self.blocks)
        self.ring_drops = _int_or(log.footer.get("ring_drops"))
        self.queue_drops = _int_or(log.footer.get("queue_drops"))
        self.gappy = bool(self.ring_drops) or bool(self.cgaps)
        self.markers: list[Marker] = []
        self._build_markers()
        self.barmap_problem: Optional[str] = None
        self.barmap_bad_from: Optional[int] = None   # D rows at or after this time cannot be judged by the bar map
        self.barmap = self._observed_barmap()
        self.lifecycle = self._lifecycle_summary()
        self._index_events()

    # -- helpers
    def rel(self, ns: int) -> float:
        return (ns - self.t0) / 1e9

    def block_at(self, ns: int) -> Optional[int]:
        i = bisect.bisect_right(self.bns, ns) - 1
        return i if i >= 0 else None

    def score_name(self, h12: str) -> str:
        if not h12:
            return "no hash"
        return self.scores.get(h12.lower()[:12], f"unknown score ({h12})")

    # -- markers
    def _build_markers(self) -> None:
        blocks, pr = self.blocks, self.pr
        mk = self.markers

        def steady(idx: int) -> bool:
            p = pr.pairs.get(idx)
            return p is not None and p.kind in ("steady", "jitter", "tempo-change") and not p.excluded

        for ev in self.log.events:
            if ev.name == "score-loaded":
                result = ev.args[0] if ev.args else ""
                h12 = ev.args[4] if len(ev.args) > 4 else ""
                if loaded_ok(ev):
                    name = self.score_name(h12)
                    bars = ev.args[1] if len(ev.args) > 1 else "?"
                    how = " from the embedded copy" if result == "ok-embedded" else ""
                    mk.append(Marker(ev.ns, "score", f"score loaded{how}: {name} ({bars} bars)", name))
                else:
                    mk.append(Marker(ev.ns, "score", f"score load failed: {result}", f"failed:{result}"))
            elif ev.name in ("prepare", "release", "set-state-offthread"):
                mk.append(Marker(ev.ns, "event", _lifecycle_text(ev), segmenting=False))
            else:
                mk.append(Marker(ev.ns, "event", f"E {ev.name} {' '.join(ev.args)}".strip(), segmenting=False))

        def flag_feature(feature: str, bit: int, on: str, off: str, persist: int = 2) -> None:
            for idx, _old, new in _changes(blocks, lambda b: bool(b.flags & bit), lambda a, b_: a != b_, persist):
                b = blocks[idx]
                mk.append(Marker(b.ns, feature, on if new else off, new, ppq=b.ppq))

        flag_feature("playing", F_PLAYING, "play", "stop", persist=1)
        flag_feature("loop", F_LOOP, "loop on", "loop off")
        flag_feature("bypass", F_BYPASS, "bypass on", "bypass off")
        flag_feature("offline", F_OFFLINE, "offline (non-realtime) on", "offline off")

        for idx, old, new in _changes(blocks, lambda b: b.sr if b.sr > 0 else None,
                                      lambda a, b_: abs(a - b_) > 0.5, 2):
            mk.append(Marker(blocks[idx].ns, "sr", f"sample rate {old:g} -> {new:g} Hz", new))
        for idx, old, new in _changes(blocks, lambda b: b.samples, lambda a, b_: a != b_, 5):
            mk.append(Marker(blocks[idx].ns, "bs", f"block size {old} -> {new}", new))
        for idx, old, new in _changes(blocks, lambda b: b.sig, lambda a, b_: a != b_, 2):
            b = blocks[idx]
            mk.append(Marker(b.ns, "sig", f"time signature {old[0]}/{old[1]} -> {new[0]}/{new[1]}", new,
                             ppq=b.bar_start if b.bar_start is not None else b.ppq, boundary=steady(idx)))
        bpm_changes = _changes(blocks, lambda b: b.bpm if b.bpm_known else None,
                               lambda a, b_: abs(a - b_) > BPM_TOL, 2, same=lambda a, b_: True)
        for group, ramp in _merge_bpm(bpm_changes, blocks):
            first, last = group[0], group[-1]
            b = blocks[first[0]]
            if ramp:
                mk.append(Marker(b.ns, "bpm", f"bpm ramp {first[1]:g} -> {last[2]:g} ({len(group)} steps)",
                                 last[2], ppq=b.ppq, boundary=all(steady(g[0]) for g in group)))
            else:
                for idx, old, new in group:
                    bb = blocks[idx]
                    mk.append(Marker(bb.ns, "bpm", f"bpm {old:g} -> {new:g}", new, ppq=bb.ppq,
                                     boundary=steady(idx)))
        mk.sort(key=lambda m: m.ns)

    def _index_events(self) -> None:
        """Time-sorted lookup tables for the per-D-row event queries (anchor, offset, licence mode)."""
        self.anchor_times: list[int] = []
        self.anchor_values: list[float] = []
        self.offset_times: list[int] = []
        self.offset_values: list[float] = []
        self.licence_times: list[int] = []
        self.licence_values: list[str] = []
        for ev in self.log.events:
            if ev.name in ("settings", "state-applied"):
                for idx, times, values in ((0, self.anchor_times, self.anchor_values),
                                           (2, self.offset_times, self.offset_values)):
                    if len(ev.args) > idx:
                        try:
                            v = float(ev.args[idx])
                        except ValueError:
                            continue
                        if math.isfinite(v):
                            times.append(ev.ns)
                            values.append(v)
            elif ev.name == "license" and ev.args:
                self.licence_times.append(ev.ns)
                self.licence_values.append(ev.args[0])

    def _lifecycle_summary(self) -> dict[str, int]:
        out = {"prepare": 0, "release": 0, "lost": 0}
        for ev in self.log.events:
            if ev.name in ("prepare", "release"):
                out[ev.name] += 1
                idx = 2 if ev.name == "prepare" else 0
                if len(ev.args) > idx:
                    out["lost"] += _int_or(ev.args[idx])
        return out

    def _observed_barmap(self) -> BarMap:
        """Bars assume the first observed signature from PPQ 0 and every change seen while playing steadily.
        When that cannot be trusted, self.barmap_problem says why (check 2 then cannot report a difference)."""
        first_blk = next((b for b in self.blocks if b.sig and b.ppq is not None), None)
        first = first_blk.sig if first_blk else next((b.sig for b in self.blocks if b.sig), None)
        if first is None:
            return BarMap([])
        problems: list[tuple[int, str]] = []    # (D rows from this time on are not judged, why)
        if first_blk is not None and first_blk.ppq > bar_len(*first_blk.sig) + 1e-6:
            problems.append((0, f"the first observed position is PPQ {first_blk.ppq:g}, not near 0, "
                                "so the signatures before it are unknown"))
        loose = [m for m in self.markers if m.feature == "sig" and not m.boundary]
        if loose:
            problems.append((loose[0].ns, f"{len(loose)} signature change(s) were not seen during steady play "
                                          f"(first at {self.rel(loose[0].ns):.3f} s), so their bar position is unknown"))
        sigs = {0.0: first}
        for m in sorted((m for m in self.markers if m.feature == "sig" and m.boundary and m.ppq is not None),
                        key=lambda m: m.ns):
            sigs[round(m.ppq, 3)] = m.new
        bm = BarMap([(k, v[0], v[1]) for k, v in sorted(sigs.items())])
        conflict = self._barmap_conflict(bm)
        if conflict is not None:
            problems.append(conflict)
        if problems:
            self.barmap_bad_from, self.barmap_problem = min(problems, key=lambda p: p[0])
        return bm

    def _barmap_conflict(self, bm: BarMap) -> Optional[tuple[int, str]]:
        """The map is keyed by PPQ, so it ignores when a signature was seen: replaying the same PPQ range after the
        meter changed would judge the earlier pass against the later map. Every playing block must agree with the map
        at its position (signature and bar start); the first one that does not makes the map unreliable."""
        for b in self.blocks:
            if not b.playing or b.ppq is None or not b.sig:
                continue
            lookups = [b.ppq] + ([b.bar_start + 1e-3] if b.bar_start is not None else [])
            ok = False
            for pos in lookups:
                seg = bm._seg(pos)
                if (seg.num, seg.den) != b.sig:
                    continue
                if b.bar_start is not None:
                    bars = (b.bar_start - seg.start) / bar_len(seg.num, seg.den)
                    if abs(bars - round(bars)) * bar_len(seg.num, seg.den) > 0.01:
                        continue
                ok = True
                break
            if not ok:
                return (b.ns, f"signature map changed during the log (at {self.rel(b.ns):.3f} s the host reported "
                              f"{b.num}/{b.den}, bar start {_fmt(b.bar_start, 3)} at PPQ {b.ppq:g}, which the signatures "
                              "seen elsewhere in the log do not match)")
        return None


def _lifecycle_text(ev: Event) -> str:
    """Readable text for prepare / release / set-state-offthread rows (columns per the plan, 3.5)."""
    a = ev.args
    if ev.name == "prepare":
        sr = a[0] if len(a) > 0 else "?"
        mb = a[1] if len(a) > 1 else "?"
        lost = a[2] if len(a) > 2 else "?"
        return f"prepare: sample rate {sr} Hz, max block {mb}, calls lost to overlap {lost}"
    if ev.name == "release":
        return f"release: calls lost to overlap {a[0] if a else '?'}"
    return f"set-state-offthread: count {a[0] if a else '?'}, last size {a[1] if len(a) > 1 else '?'} bytes"


def _int_or(s: Optional[str]) -> int:
    try:
        return int(s) if s not in (None, "") else 0
    except ValueError:
        return 0


# --------------------------------------------------------------------------------------
# Markdown helpers
# --------------------------------------------------------------------------------------

def _cell(x: Any) -> str:
    return str(x).replace("|", "\\|").replace("\n", " ")


def md_table(headers: list[str], rows: list[list[Any]]) -> list[str]:
    out = ["| " + " | ".join(headers) + " |", "|" + "|".join("---" for _ in headers) + "|"]
    for r in rows:
        out.append("| " + " | ".join(_cell(x) for x in r) + " |")
    return out


def _fmt(x: Optional[float], digits: int = 4) -> str:
    return "" if x is None else f"{x:.{digits}f}"


@dataclasses.dataclass
class Check:
    num: str
    title: str
    verdict: str
    summary: str
    body: list[str] = dataclasses.field(default_factory=list)


def _cap(rows: list, limit: int) -> tuple[list, int]:
    return (rows[:limit], len(rows) - limit) if len(rows) > limit else (rows, 0)


def capped_table(headers: list[str], rows: list[list[Any]], limit: int) -> list[str]:
    """A table of at most `limit` rows, followed by '... N more' when rows were left out."""
    shown, more = _cap(rows, limit)
    out = md_table(headers, shown)
    if more:
        out.append(f"... {more} more")
    return out


TITLES = {
    "0": "ログの健全性 / log integrity",
    "1": "PPQ の進み / PPQ advance",
    "2": "DAW の小節と TSS の小節 / DAW bar vs TSS bar",
    "3": "停止中の動き / stopped behaviour",
    "4": "無音・ミュート・バイパス / silence, mute, bypass",
    "5": "オフラインの書き出し / offline render",
    "6": "拍子の警告 / time-signature warning",
    "7": "テンポマップ / tempo map (S9)",
    "8": "表示の状態 / status transitions",
}


def _worst(*verdicts: str) -> str:
    return max(verdicts, key=lambda v: _SEVERITY[v])


# --------------------------------------------------------------------------------------
# Checks
# --------------------------------------------------------------------------------------

def check_integrity(a: Analysis) -> Check:
    log = a.log
    notes = []
    verdict = OK
    if not log.blocks:
        notes.append("no B rows")
        verdict = REVIEW
    elif not log.header:
        verdict = REVIEW
        notes.append("B rows but no H row (the plugin version, build and host are unknown)")
    if a.gappy:
        verdict = REVIEW
        notes.append(f"gappy: ring drops {a.ring_drops}, block-counter gaps {len(a.cgaps)}")
    if a.queue_drops:
        verdict = REVIEW
        notes.append(f"{a.queue_drops} event/display rows dropped (queue overflow)")
    if not log.footer:
        verdict = REVIEW
        notes.append("no X row (log truncated, instance still running, or the host crashed)")
    elif log.footer.get("reason") != "shutdown":
        verdict = REVIEW
        notes.append(f"writer stopped early: {log.footer.get('reason')}")
    if log.malformed or log.truncated_tail:
        verdict = REVIEW
        notes.append(f"{log.malformed} malformed line(s)" + (", truncated last line" if log.truncated_tail else ""))
    if log.unknown_kinds or log.extra_column_rows:
        notes.append(f"{sum(log.unknown_kinds.values())} unknown row(s), {log.extra_column_rows} row(s) with extra columns (ignored)")
    if log.warnings:
        verdict = REVIEW   # unknown format version or a second H row: the columns may not mean what this tool assumes
        notes += log.warnings
    info = []
    if log.out_of_order_rows:
        info.append(f"{log.out_of_order_rows} row(s) were out of order in the file (sorted by ns)")
    lc = a.lifecycle
    if lc["prepare"] or lc["release"]:
        info.append(f"prepare x {lc['prepare']}, release x {lc['release']}; calls lost to overlap (rows keep only the last "
                    f"call, values may be mixed): {lc['lost']}")
    body = [f"- {n}" for n in notes + info] or ["- no problems found"]
    if log.malformed_examples:
        body += ["", "Malformed examples:"] + [f"- `{e}`" for e in log.malformed_examples]
    if a.cgaps:
        rows = [[f"{a.rel(a.blocks[i].ns):.3f}", f"{p}", f"{n}", f"{n - p - 1}"] for i, p, n in a.cgaps]
        body += ["", "Block-counter gaps (the log is gappy across these spans):", ""]
        body += capped_table(["t (s)", "block before", "block after", "missing"], rows, 20)
    return Check("0", TITLES["0"], verdict,
                 "; ".join(notes[:2]) if notes else "complete", body)  # info notes stay out of the summary


def check_ppq(a: Analysis, limit: int) -> Check:
    pr = a.pr
    body = []
    if pr.n_steady == 0:
        if pr.skipped:
            reason = ", ".join(f"{k}: {v}" for k, v in pr.skipped.items())
        elif len(a.blocks) < 2:
            reason = "fewer than 2 blocks"
        elif not any(b.playing for b in a.blocks):
            reason = "no playing blocks"
        else:
            reason = "every pair was a discontinuity or followed one"
        return Check("1", TITLES["1"], REVIEW, f"no comparable block pairs ({reason})",
                     [f"- skipped pairs: {reason}"])
    evaluated = pr.n_steady     # compared pairs only: discontinuities and the pair after one are not evidence
    coverage = evaluated / pr.n_playing if pr.n_playing else 0.0
    n_seeks = sum(1 for p in pr.pairs.values() if p.kind in ("seek-forward", "seek-back")) - pr.n_unclassified
    seek_share = n_seeks / pr.n_playing if pr.n_playing else 0.0
    problems = []
    # One pair over the tolerance is a hiccup (REVIEW); a difference needs 2, or a drift beyond one outlier's share.
    drift = pr.max_cum > 2 * a.tol and (pr.n_over != 1 or pr.max_cum > pr.max_err + 2 * a.tol)
    if pr.n_over >= 2 or drift or pr.n_stalled >= 2:
        verdict = DIFF
    else:
        if pr.n_over == 1:
            problems.append(f"a single block pair with an error of {pr.max_err:.5f} PPQ over the tolerance "
                            "(at least 2 are needed to call it a difference)")
        if pr.n_stalled == 1:
            problems.append("a single block pair whose PPQ did not advance (at least 2 are needed to call it a "
                            "difference)")
        verdict = OK
        if pr.n_steady < MIN_COMPARED_PAIRS:
            problems.append(f"only {pr.n_steady} compared pair(s) (at least {MIN_COMPARED_PAIRS} needed)")
        if coverage < MIN_COVERAGE:
            problems.append(f"only {evaluated}/{pr.n_playing} playing pairs could be compared ({coverage:.0%}; "
                            f"at least {MIN_COVERAGE:.0%} needed)")
        if pr.n_unclassified:
            problems.append(f"{pr.n_unclassified} backward jump(s) with the loop flag on are not a loop wrap")
        if seek_share > MAX_SEEK_SHARE:
            problems.append(f"{n_seeks} unexplained jump(s) outside a loop in {pr.n_playing} playing pairs "
                            f"({seek_share:.1%}; more than {MAX_SEEK_SHARE:.0%} is too many to call the advance verified)")
        if problems:
            verdict = REVIEW
    disc = [p for p in pr.pairs.values() if p.kind in DISCONTINUITIES]
    counts = collections.Counter(p.kind for p in disc)
    body.append(f"- compared pairs: {pr.n_steady}; max |error| {pr.max_err:.6f} PPQ"
                f"{' at t=%.3f s' % a.rel(a.blocks[pr.max_err_idx].ns) if pr.max_err_idx else ''}; "
                f"mean {pr.mean_err:.6f}; tolerance {a.tol:g}")
    body.append(f"- coverage: {evaluated} of {pr.n_playing} playing pairs compared ({coverage:.0%}); "
                f"non-loop seeks: {n_seeks}")
    body.append(f"- max cumulative drift over steady runs: {pr.max_cum:.6f} PPQ (tolerance {2 * a.tol:g})")
    body.append(f"- tempo-change blocks (advance consistent with the new tempo): {pr.n_tempo_change}")
    body.append("- expected-advance formula that matched (start = tempo at the block start, trapezoid = linear ramp "
                "across the block, end = tempo of the next block): "
                + ", ".join(f"{k} {pr.formulas.get(k, 0)}" for k in ("start", "trapezoid", "end")))
    if pr.n_stalled:
        body.append(f"- STALLED: PPQ did not advance in {pr.n_stalled} playing block pair(s) (class ppq-stalled)")
    body.append("- discontinuities: " + (", ".join(f"{k} {v}" for k, v in sorted(counts.items())) or "none"))
    if pr.skipped:
        body.append("- pairs not compared: " + ", ".join(f"{k} {v}" for k, v in pr.skipped.items()))
    body.append("- the block right after each discontinuity is excluded from the error statistics")
    body += [f"- not verified: {p}" for p in problems]
    if disc:
        rows = [[f"{a.rel(a.blocks[p.idx].ns):.3f}", p.kind, _fmt(a.blocks[p.idx - 1].ppq), _fmt(a.blocks[p.idx].ppq),
                 f"{p.actual - p.expected:+.4f}", p.note] for p in disc]
        body += ["", "Discontinuities:", ""]
        body += capped_table(["t (s)", "class", "ppq before", "ppq after", "jump vs expected", "note"], rows, limit)
    stalls = [p for p in pr.pairs.values() if p.kind == "ppq-stalled"]
    if stalls:
        rows = [[f"{a.rel(a.blocks[p.idx].ns):.3f}", _fmt(a.blocks[p.idx].ppq), p.note] for p in stalls]
        body += ["", "Stalled PPQ:", ""] + capped_table(["t (s)", "ppq", "note"], rows, limit)
    return Check("1", TITLES["1"], verdict,
                 f"{pr.n_steady} pairs, max error {pr.max_err:.5f} PPQ, discontinuities: "
                 + (", ".join(f"{k} {v}" for k, v in sorted(counts.items())) or "none")
                 + (f", stalled {pr.n_stalled}" if pr.n_stalled else "")
                 + (f"; not verified: {'; '.join(problems)}" if problems else ""), body)


def _latest_at(times: list[int], values: list[Any], ns: int, default: Any) -> Any:
    """The value of the last entry at or before ns (times is sorted), else the default."""
    i = bisect.bisect_right(times, ns) - 1
    return values[i] if i >= 0 else default


def _anchor_at(a: Analysis, ns: int) -> Optional[float]:
    if a.anchor_override is not None:
        return a.anchor_override if math.isfinite(a.anchor_override) else None
    return _latest_at(a.anchor_times, a.anchor_values, ns, None)


def _offset_ms_at(a: Analysis, ns: int) -> float:
    """The Offset (ms) of the latest settings / state-applied event at or before ns (column 3); 0 when unknown."""
    return _latest_at(a.offset_times, a.offset_values, ns, 0.0)


def _licence_mode_at(a: Analysis, ns: int) -> Optional[str]:
    """The mode of the latest licence event at or before ns, if any."""
    return _latest_at(a.licence_times, a.licence_values, ns, None)


ALT_BAR_SLACK_PPQ = 0.1      # extrapolation slack when the displayed PPQ is compared with the DAW position
TRIAL_BAR_LIMIT = 32         # the Trial / Limited licence shows 32 bars


def check_bars(a: Analysis, limit: int) -> Check:
    body = []
    # Part A: DAW-side consistency of the bar start.
    # Not evidence: stopped blocks (a parked host reports whatever it likes), the first two blocks after a
    # discontinuity (the host may still report the old position's bar), and the block where the signature changes.
    bad_start, tested = [], 0
    for i, b in enumerate(a.blocks):
        if b.ppq is None or b.bar_start is None or not b.sig or not b.playing:
            continue
        pair = a.pr.pairs.get(i)
        if pair is not None and (pair.kind in DISCONTINUITIES or pair.excluded):
            continue
        if i > 0 and a.blocks[i - 1].sig != b.sig:
            continue
        tested += 1
        rel = b.ppq - b.bar_start
        if not (-a.tol <= rel < bar_len(*b.sig) + a.tol):
            bad_start.append(i)
    body.append(f"- bar start consistency (0 <= ppq - bar_start_ppq < bar length): {tested - len(bad_start)}/{tested} blocks")
    # One odd block is a host hiccup, not a difference: at least 2 are needed.
    verdict_a = DIFF if len(bad_start) >= 2 else REVIEW if bad_start else OK
    if len(bad_start) == 1:
        body.append("- not verified: a single block with the bar start outside its bar (at least 2 are needed to "
                    "call it a difference)")
    for i in bad_start[:3]:
        b = a.blocks[i]
        body.append(f"  - t={a.rel(b.ns):.3f}: ppq {b.ppq:g}, bar_start {b.bar_start:g}, sig {b.num}/{b.den}")

    # Part B: TSS bar (D rows) vs DAW bar (B rows).
    displays = a.log.displays
    skip: collections.Counter = collections.Counter()
    results = []
    eligible = 0
    scored = [e for e in a.log.events if e.name == "score-loaded"]
    if not displays:
        skip["no D rows (editor was never open)"] += 1
    if not scored:
        skip["no score-loaded event"] += 1
    # Moments after which a D row is still settling: a seek or loop wrap, an anchor change, a score load. A row within
    # SETTLE_NS after one of them can show the old position (the editor catches up on its next timer tick).
    settle = [a.blocks[i].ns for i, p in a.pr.pairs.items() if p.kind in DISCONTINUITIES]
    settle += [e.ns for e in scored]
    settle += [t for k, t in enumerate(a.anchor_times) if k == 0 or a.anchor_values[k] != a.anchor_values[k - 1]]
    settle.sort()
    bad_from = a.barmap_bad_from
    tail_excluded = 0         # D rows after the bar map became unreliable (not judged)
    sig_warned = False        # a time-signature warning was shown since the last anchor change
    last_anchor: Any = object()
    late_ids: set[int] = set()   # rows after such a warning: their bar numbers are shifted by the signature mismatch
    for d in displays:
        anchor_now = _anchor_at(a, d.ns)
        if anchor_now != last_anchor:
            last_anchor, sig_warned = anchor_now, False
        if d.warn_timesig:
            sig_warned = True
        if not scored or scored[0].ns > d.ns:
            skip["no score loaded yet"] += 1
            continue
        ev = [e for e in scored if e.ns <= d.ns][-1]
        if not (loaded_ok(ev) and len(ev.args) >= 4):
            skip["score load failed"] += 1
            continue
        if ev.args[2] != ev.args[3]:
            skip["score has repeats/jumps (expanded != unexpanded entries): not linear"] += 1
            continue
        if d.status != 7 or d.bar is None:
            skip["status is not Following"] += 1
            continue
        if bad_from is not None and d.ns >= bad_from:
            skip["bar map unreliable from this row on"] += 1
            tail_excluded += 1
            continue
        k = bisect.bisect_right(settle, d.ns) - 1
        if k >= 0 and d.ns - settle[k] < SETTLE_NS:
            skip[f"within {SETTLE_NS // 1_000_000} ms after a seek, anchor change or score load"] += 1
            continue
        eligible += 1
        anchor = _anchor_at(a, d.ns)
        if anchor is None:
            skip["no settings/state-applied anchor before the row (use --anchor-ppq)"] += 1
            continue
        bi = a.block_at(d.ns)
        if bi is None or d.ns - a.blocks[bi].ns > 200_000_000:
            skip["no block within 200 ms"] += 1
            continue
        b = a.blocks[bi]
        if b.bar_start is None or not b.sig or not b.sig_known:
            skip["block has no bar start / signature"] += 1
            continue
        daw_bar = a.barmap.bar_of(b.bar_start + 1e-3)
        anchor_bar = a.barmap.bar_of(anchor + 1e-3)
        expected = daw_bar - anchor_bar + 1
        if _licence_mode_at(a, d.ns) == "Limited" and (
                expected > TRIAL_BAR_LIMIT or (d.bar >= TRIAL_BAR_LIMIT and expected >= TRIAL_BAR_LIMIT)):
            # Limited shows the first 32 played bars only: the cursor is held at the end of bar 32 (Trial is unlimited)
            skip[f"bar past {TRIAL_BAR_LIMIT} under a Limited licence (cursor held at the end of bar {TRIAL_BAR_LIMIT})"] += 1
            eligible -= 1
            continue
        alt = None
        if d.display_ppq is not None and b.ppq is not None and b.bpm_known:
            # Accept the bar of the displayed PPQ too (extrapolation, Offset), but only when that PPQ is where the
            # DAW is now (block position + elapsed time) within the Offset: a frozen display must not match.
            elapsed = (d.ns - b.ns) / 1e9 if b.playing else 0.0
            host_now = b.ppq + elapsed * b.bpm / 60.0
            offset_ppq = abs(_offset_ms_at(a, d.ns)) / 1000.0 * b.bpm / 60.0
            if abs(d.display_ppq - host_now) <= offset_ppq + ALT_BAR_SLACK_PPQ:
                alt = a.barmap.bar_of(d.display_ppq + 1e-3) - anchor_bar + 1
        match = d.bar == expected or (alt is not None and d.bar == alt)
        if sig_warned and not d.warn_timesig:
            late_ids.add(id(d))
        results.append((d, b, daw_bar, expected, alt, match))
    problem = a.barmap_problem
    if results:
        bad = [r for r in results if not r[5]]
        explained = [r for r in bad if r[0].warn_timesig]
        late = [r for r in bad if not r[0].warn_timesig and id(r[0]) in late_ids]
        real = [r for r in bad if not r[0].warn_timesig and id(r[0]) not in late_ids]
        coverage = len(results) / (eligible + tail_excluded) if eligible + tail_excluded else 0.0
        body.append(f"- TSS bar vs DAW bar: {len(results) - len(bad)}/{len(results)} D rows match; "
                    f"{len(explained)} mismatch(es) while the time-signature warning was on; {len(late)} after such a warning "
                    f"(since the last anchor change); {len(real)} other")
        body.append(f"- coverage: {len(results)} of {eligible + tail_excluded} eligible D rows (Following, linear score) "
                    f"compared ({coverage:.0%})")
        if problem and tail_excluded:
            body.append(f"- bar map unreliable from t={a.rel(bad_from):.3f} s: {problem}; the {tail_excluded} D row(s) "
                        "from then on are excluded, the rows before it are judged")
        if real:
            rows = [[f"{a.rel(d.ns):.3f}", daw, exp, alt if alt is not None else "", d.bar, f"{b.num}/{b.den}"]
                    for d, b, daw, exp, alt, _ in real]
            body += ["", "Mismatches:", ""]
            body += capped_table(["t (s)", "DAW bar", "expected TSS bar", "from display ppq", "TSS bar", "sig"], rows, limit)
        if late:
            rows = [[f"{a.rel(d.ns):.3f}", daw, exp, alt if alt is not None else "", d.bar, f"{b.num}/{b.den}"]
                    for d, b, daw, exp, alt, _ in late]
            body += ["", "Mismatches after a time-signature warning (a DAW/score signature mismatch shifts the bar "
                         "numbers; observed, not a difference):", ""]
            body += capped_table(["t (s)", "DAW bar", "expected TSS bar", "from display ppq", "TSS bar", "sig"], rows, limit)
        shifts = {d.bar - exp for d, _b, _daw, exp, _alt, _m in real}
        n_real_min = max(2, math.floor(MIN_BAD_BAR_SHARE * len(results)) + 1)   # at least 2 and above the share
        if real and len(shifts) == 1 and shifts <= {1, -1}:
            verdict_b = REVIEW
            body.append(f"- every mismatch is the same shift of exactly one bar ({next(iter(shifts)):+d}): the score may "
                        "have a pickup bar numbered 0, or the anchor may be off by one bar; check by eye before "
                        "calling it a difference")
        elif len(real) >= n_real_min:
            verdict_b = DIFF
        elif real:
            verdict_b = REVIEW
            body.append(f"- not verified: {len(real)} mismatching D row(s) of {len(results)} compared; a difference needs "
                        f"at least 2 and more than {MIN_BAD_BAR_SHARE:.0%} of the compared rows (one stray row can be "
                        "the editor catching up)")
        elif len(results) < MIN_BAR_ROWS or coverage < MIN_COVERAGE:
            verdict_b = REVIEW
            body.append(f"- not verified: too few D rows compared (need {MIN_BAR_ROWS} and {MIN_COVERAGE:.0%} of the eligible rows)")
        elif explained or late:
            verdict_b = OBSERVED
            body.append(f"- all {len(explained) + len(late)} mismatch(es) happened while or after the time-signature "
                        "warning was on, so they are explained by it (TSS knows the signature differs, and a DAW/score "
                        "signature mismatch shifts the bar numbers) and no bar difference is claimed")
        else:
            verdict_b = OK
        summary = (f"bar start consistent {tested - len(bad_start)}/{tested}; TSS bar matched "
                   f"{len(results) - len(bad)}/{len(results)} of {eligible + tail_excluded} eligible"
                   + (f"; {tail_excluded} row(s) after the bar map became unreliable excluded" if tail_excluded else ""))
    else:
        verdict_b = REVIEW
        body.append("- TSS bar vs DAW bar: not applicable: " + "; ".join(f"{k} ({v})" for k, v in skip.items()))
        if problem and tail_excluded:
            body.append(f"- bar map unreliable: {problem}")
        summary = "TSS bar comparison not applicable (" + "; ".join(skip) + ")"
    if results and skip:
        body.append("- skipped D rows: " + "; ".join(f"{k} ({v})" for k, v in skip.items()))
    return Check("2", TITLES["2"], _worst(verdict_a, verdict_b), summary, body)


def _runs(blocks: list[Block], pred: Callable[[Block], bool]) -> list[tuple[int, int]]:
    runs, start = [], None
    for i, b in enumerate(blocks):
        if pred(b):
            if start is None:
                start = i
        elif start is not None:
            runs.append((start, i - 1))
            start = None
    if start is not None:
        runs.append((start, len(blocks) - 1))
    return runs


def _display_response(a: Analysis, t0: int, t1: int, pred: Callable[[Display], bool]) -> tuple[int, int]:
    """(D rows in [t0, t1], rows among them satisfying pred)."""
    lo = bisect.bisect_left(a.dns, t0)
    hi = bisect.bisect_right(a.dns, t1)
    rows = a.log.displays[lo:hi]
    return len(rows), sum(1 for d in rows if pred(d))


def check_stopped(a: Analysis, limit: int) -> Check:
    runs = _runs(a.blocks, lambda b: not b.playing and not b.offline)
    if not runs:
        return Check("3", TITLES["3"], REVIEW, "no blocks while stopped", ["- no stopped blocks in the log"])
    rows, seeks, total_blocks, total_dur, intervals = [], [], 0, 0.0, 0
    for s, e in runs:
        bl = a.blocks[s:e + 1]
        total_blocks += len(bl)
        dur = (bl[-1].ns - bl[0].ns) / 1e9
        total_dur += dur
        intervals += len(bl) - 1
        rate = (len(bl) - 1) / dur if dur > 0 and len(bl) > 1 else None
        ppqs = [b.ppq for b in bl if b.ppq is not None]
        run_seeks = 0
        prev = None
        for k, b in enumerate(bl):
            if b.ppq is None:
                continue
            if prev is not None and abs(b.ppq - prev) > a.tol:
                run_seeks += 1
                seeks.append((b.ns, prev, b.ppq))
            prev = b.ppq
        big_gaps = sum(1 for g in a.gaps if s < g.idx <= e)
        rows.append([f"{a.rel(bl[0].ns):.3f}", f"{dur:.3f}", len(bl), f"{rate:.1f}" if rate else "",
                     f"{min(ppqs):g}..{max(ppqs):g}" if ppqs else "", run_seeks, big_gaps])
    rate_all = intervals / total_dur if total_dur > 0 else 0.0
    keep_arriving = intervals >= 5 and rate_all >= 5.0
    body = [f"- {len(runs)} stopped run(s), {total_blocks} blocks, {rate_all:.1f} blocks/s over the stopped spans. "
            + ("Blocks keep arriving while stopped." if keep_arriving else "Only isolated blocks arrive while stopped."),
            f"- PPQ changes while stopped (stopped seek): {len(seeks)}", ""]
    body += capped_table(["start t (s)", "span (s)", "blocks", "blocks/s", "ppq range", "ppq changes", ">200 ms gaps"],
                         rows, limit)
    confirmed = missed = unobserved = 0
    seek_rows = []
    for ns, x, y in seeks:
        n_d, n_ok = _display_response(
            a, ns, ns + 1_000_000_000,
            lambda d, x=x, y=y: d.display_ppq is not None and abs(d.display_ppq - y) <= 1.0
            and abs(d.display_ppq - y) < abs(d.display_ppq - x))
        if n_ok:
            confirmed += 1
            what = "TSS display moved"
        elif n_d:
            missed += 1
            what = "TSS display did not move"
        else:
            unobserved += 1
            what = "no D row within 1 s"
        seek_rows.append([f"{a.rel(ns):.3f}", f"{x:g}", f"{y:g}", what])
    if seeks:
        body += ["", "Stopped seeks (display: a D row within 1 s whose display_ppq is within 1 PPQ of the new position "
                     "and closer to it than to the old one):", ""]
        body += capped_table(["t (s)", "from ppq", "to ppq", "display"], seek_rows, limit)
    summary = f"{len(runs)} stopped run(s), {total_blocks} blocks, {len(seeks)} PPQ change(s) while stopped"
    if not seeks:
        verdict = REVIEW
        body.append("- no PPQ change while stopped: either no seek was made, or the host does not report it (check the script step)")
    elif missed:
        verdict = REVIEW
        summary += f"; the display did not show {missed} of them"
    elif unobserved:
        verdict = OBSERVED
        summary += f"; display not observed for {unobserved} of them (editor closed?)"
    else:
        verdict = OK
        summary += f"; the display moved for all {confirmed}"
    return Check("3", TITLES["3"], verdict, summary, body)


def check_silence(a: Analysis, limit: int) -> Check:
    body = []
    title = TITLES["4"]
    byp = _runs(a.blocks, lambda b: b.bypass)
    hint_rows = [d for d in a.log.displays if d.hint_silence]
    if a.log.blocks and a.log.last_ns - a.log.blocks[-1].ns > gap_limit_ns(a.log.blocks[-1]) and a.log.footer:
        body.append(f"- tail: no block in the last {(a.log.last_ns - a.log.blocks[-1].ns) / 1e9:.3f} s before the end of the log")
    # TSS's response: status 3 "Host is not processing audio" (blocks stale for HOST_STALE_S) or the silence hint.
    responded = unresponded = unobserved = 0
    responded_playing = 0       # responses to gaps with the DAW playing before and after: the only ones that can confirm
    gap_rows = []
    for g in a.gaps:
        t0, t1 = a.blocks[g.idx - 1].ns, a.blocks[g.idx].ns
        verdict_text = "not assessed"
        if g.host_silent and g.seconds > HOST_STALE_S + 0.5:
            n_d, n_ok = _display_response(a, t0 + int(HOST_STALE_S * 1e9), t1 + 100_000_000,
                                          lambda d: d.status == 3 or d.hint_silence)
            if n_ok:
                responded += 1
                responded_playing += g.playing_both
                verdict_text = "TSS showed the silence state"
            elif n_d:
                unresponded += 1
                verdict_text = "TSS did not show it"
            else:
                unobserved += 1
                verdict_text = "no D row (editor closed?)"
        gap_rows.append([f"{a.rel(t0):.3f}", f"{g.seconds:.3f}", g.text,
                         "yes (host did not call)" if g.host_silent else "no (counter jumped: records dropped)",
                         verdict_text])
    if a.gaps:
        body += [f"- {len(a.gaps)} gap(s) longer than {GAP_NS // 1_000_000} ms "
                f"(or {GAP_BLOCKS:g} block durations) between blocks", ""]
        body += capped_table(["gap starts (s)", "length (s)", "what happened", "block counter continuous",
                              "TSS response (status 3 / hint)"], gap_rows, limit)
        body.append(f"- assessed gaps (host silent for more than {HOST_STALE_S + 0.5:g} s): "
                    f"{responded} responded, {unresponded} not, {unobserved} without D rows")
    else:
        body.append("- no gaps longer than 200 ms between blocks")
    if byp:
        body += ["", "Bypass periods (B flag 2048; listed, no criterion):", ""]
        rows = []
        for s, e in byp:
            bl = a.blocks[s:e + 1]
            play = sum(1 for b in bl if b.playing)
            have = sum(1 for b in bl if b.ppq is not None)
            errs = [abs(a.pr.pairs[i].err) for i in range(s + 1, e + 1) if i in a.pr.pairs
                    and a.pr.pairs[i].kind in ("steady", "jitter") and not a.pr.pairs[i].excluded]
            rows.append([f"{a.rel(bl[0].ns):.3f}", f"{(bl[-1].ns - bl[0].ns) / 1e9:.3f}", len(bl),
                         f"{play}/{len(bl)}", f"{have}/{len(bl)}", f"{max(errs):.6f}" if errs else ""])
        body += capped_table(["start t (s)", "span (s)", "blocks", "playing", "with ppq", "max ppq error"], rows, limit)
    else:
        body.append("- no bypass periods")
    if hint_rows:
        body.append(f"- D rows with the silence hint on: {len(hint_rows)} (first at {a.rel(hint_rows[0].ns):.3f} s)")
    if not a.gaps and not byp and not hint_rows:
        return Check("4", title, REVIEW, "no gaps, bypass periods or silence hints in this log", body)
    played = sum(1 for g in a.gaps if g.text.startswith("DAW kept playing"))
    short = sum(1 for g in a.gaps if g.host_silent and g.seconds <= HOST_STALE_S + 0.5)
    jumps = sum(1 for g in a.gaps if not g.host_silent)
    summary = (f"{len(a.gaps)} gap(s) ({played} while the DAW kept playing), {len(byp)} bypass period(s); "
               f"TSS responded to {responded} of {responded + unresponded + unobserved} assessed gap(s)")
    if short or jumps:
        ignored = (f"{short} short gap(s) not assessed (host silent for at most {HOST_STALE_S + 0.5:g} s)" if short else "")
        ignored += ("; " if short and jumps else "") + (f"{jumps} gap(s) with a block-counter jump not assessed" if jumps else "")
        summary += "; " + ignored
        body.append(f"- ignored: {ignored}")
    if unresponded:
        return Check("4", title, REVIEW, summary + f", did not respond to {unresponded}", body)
    if responded and not responded_playing:
        body.append("- not verified: the host was idle (stopped) around every gap that TSS responded to; only a gap "
                    "with the DAW playing before and after can confirm the silence handling")
        return Check("4", title, OBSERVED, summary + " (only gaps while stopped: observed, not verified)", body)
    if responded and not unobserved:
        return Check("4", title, OK, summary, body)
    if responded:
        return Check("4", title, OBSERVED, summary + f" ({unobserved} assessed gap(s) without a D row: not verified)", body)
    return Check("4", title, OBSERVED, summary + " (no gap with a D-row response to judge)", body)


def check_offline(a: Analysis, limit: int) -> Check:
    title = TITLES["5"]
    runs = _runs(a.blocks, lambda b: b.offline)
    if not runs:
        return Check("5", title, REVIEW, "no offline (isNonRealtime) blocks", ["- no offline blocks in the log"])
    rows = []
    total_missing = total_disc = compared = total_bad = 0
    for s, e in runs:
        bl = a.blocks[s:e + 1]
        audio = sum(b.samples / b.sr for b in bl if b.sr > 0)
        wall = (bl[-1].ns - bl[0].ns) / 1e9
        ratio = f"{audio / wall:.2f}x" if wall > 0 else "n/a"
        ppqs = [b.ppq for b in bl if b.ppq is not None]
        miss = sum(1 for i in range(s + 1, e + 1) if a.blocks[i].block != a.blocks[i - 1].block + 1)
        total_missing += miss
        for i in range(s + 1, e + 1):
            p = a.pr.pairs.get(i)
            if p is None:
                continue
            if p.kind in DISCONTINUITIES:
                total_disc += 1
            elif not p.excluded:
                compared += 1
                if abs(p.err) > a.tol:
                    total_bad += 1
        after = ""
        if e + 1 < len(a.blocks):
            nb = a.blocks[e + 1]
            after = f"{'playing' if nb.playing else 'stopped'}, ppq {_fmt(nb.ppq, 3)}"
            di = [d for d in a.log.displays if d.ns >= nb.ns and d.ns <= nb.ns + 2_000_000_000]
            if di:
                after += f", display: {STATUS_LABELS.get(di[0].status, di[0].status)}"
        else:
            after = "end of log"
        rows.append([f"{a.rel(bl[0].ns):.3f}", f"{wall:.3f}", len(bl), f"{audio:.3f}", ratio,
                     f"{ppqs[0]:g}..{ppqs[-1]:g}" if ppqs else "", miss, after])
    body = capped_table(["start t (s)", "wall (s)", "blocks", "audio (s)", "speed vs real time", "ppq", "missing blocks",
                         "state after"], rows, limit)
    body.append(f"- inside offline spans: {total_missing} missing block(s), {total_disc} discontinuity(ies), "
                f"{compared} PPQ pair(s) compared")
    summary = f"{len(runs)} offline span(s), {sum(e - s + 1 for s, e in runs)} blocks"
    reasons = []
    if a.gappy:
        body.append("- the log is gappy: fast offline blocks can overflow the ring (see check 0)")
        reasons.append("the log is gappy")
    if total_missing:
        reasons.append(f"{total_missing} block(s) missing inside offline spans")
    if total_disc:
        reasons.append(f"{total_disc} PPQ discontinuity(ies) inside offline spans")
    if total_bad:
        reasons.append(f"{total_bad} offline pair(s) with a PPQ error above {a.tol:g}")
    if reasons:
        return Check("5", title, REVIEW, summary + "; " + "; ".join(reasons), body)
    if compared < MIN_COMPARED_PAIRS:
        return Check("5", title, OBSERVED, summary + f"; only {compared} PPQ pair(s) to compare (speed is listed, "
                                                     "no criterion)", body)
    return Check("5", title, OK, summary + f"; no missing block, PPQ advanced consistently over {compared} pairs", body)


def check_timesig(a: Analysis, limit: int) -> Check:
    ds = a.log.displays
    if not ds:
        return Check("6", TITLES["6"], REVIEW, "no D rows (editor was never open)", ["- no D rows"])
    sig_with: dict[bool, collections.Counter] = {True: collections.Counter(), False: collections.Counter()}
    for d in ds:
        bi = a.block_at(d.ns)
        if bi is not None and a.blocks[bi].sig and d.ns - a.blocks[bi].ns <= 500_000_000:
            sig_with[d.warn_timesig][a.blocks[bi].sig] += 1
    spans = []
    start = None
    for d in ds:
        if d.warn_timesig and start is None:
            start = d.ns
        elif not d.warn_timesig and start is not None:
            spans.append((start, d.ns))
            start = None
    if start is not None:
        spans.append((start, ds[-1].ns))
    body = []

    def fmt(c: collections.Counter) -> str:
        return ", ".join(f"{n}/{d} (x{k})" for (n, d), k in c.most_common()) or "-"
    body.append(f"- D rows: {len(ds)}; warning on in {sum(1 for d in ds if d.warn_timesig)}")
    body.append(f"- host signatures seen with the warning off: {fmt(sig_with[False])}")
    body.append(f"- host signatures seen with the warning on: {fmt(sig_with[True])}")
    sig_events = [m for m in a.markers if m.feature == "sig"]
    rows = []
    for s, e in spans:
        bi = a.block_at(s)
        on_sig = a.blocks[bi].sig if bi is not None else None
        prior = [m for m in sig_events if m.ns <= s]
        delay = f"{(s - prior[-1].ns) / 1e9:.3f}" if prior else ""
        nxt = [m for m in sig_events if m.ns >= s]
        clear = f"{(e - nxt[0].ns) / 1e9:.3f}" if nxt and nxt[0].ns <= e else ""
        rows.append([f"{a.rel(s):.3f}", f"{(e - s) / 1e9:.3f}", f"{on_sig[0]}/{on_sig[1]}" if on_sig else "", delay, clear])
    if rows:
        body += ["", "Warning spans (delays are observations; the fake-host tests expect about 0.5 s on, 0.25 s off):", ""]
        body += capped_table(["on at (s)", "length (s)", "host sig", "s since last sig change",
                              "s from sig change to clear"], rows, limit)
    seen = sorted({f"{n}/{d}" for c in sig_with.values() for (n, d) in c})
    if not spans and len(seen) <= 1:
        body.append("- not covered: the log has no score signature, so whether the host signature matches the score "
                    "cannot be judged; only the absence of the warning is observed")
        return Check("6", TITLES["6"], OBSERVED,
                     f"no warning, {'a constant host signature ' + seen[0] if seen else 'no host signature'}; "
                     "the log has no score signature to compare", body)
    return Check("6", TITLES["6"], REVIEW,
                 f"{len(spans)} warning span(s), host signatures seen: {', '.join(seen) or '-'}; "
                 "compare with the score's signature by eye", body)


def _within_play(a: Analysis, ns: int) -> bool:
    """True when ns lies in a playing span: from a playing block to the next block that is not playing."""
    i = bisect.bisect_right(a.bns, ns) - 1
    return i >= 0 and a.blocks[i].playing


def check_status(a: Analysis, limit: int) -> Check:
    ds = a.log.displays
    if not ds:
        return Check("8", TITLES["8"], REVIEW, "no D rows (editor was never open)", ["- no D rows"])
    counts: collections.Counter = collections.Counter(d.status for d in ds)
    spent: collections.Counter = collections.Counter()
    closed = 0.0
    trans = []
    for i, d in enumerate(ds):
        if i + 1 < len(ds):
            dt = (ds[i + 1].ns - d.ns) / 1e9
            if dt <= STALE_GAP_S:
                spent[d.status] += dt
            else:
                closed += dt
        if i == 0 or d.status != ds[i - 1].status:
            trans.append((d.ns, ds[i - 1].status if i else None, d.status))

    def lab(n: Optional[int]) -> str:
        return "(start)" if n is None else f"{n} {STATUS_LABELS.get(n, 'unknown')}"
    body = md_table(["status", "D rows", "time (s)"],
                    [[lab(k), counts[k], f"{spent[k]:.2f}"] for k in sorted(counts, key=lambda x: (x is None, x))])
    body.append(f"- time without D rows longer than {STALE_GAP_S:g} s (editor closed): {closed:.2f} s")
    body += ["", "Transitions:", ""] + capped_table(
        ["t (s)", "from", "to"], [[f"{a.rel(ns):.3f}", lab(f), lab(t)] for ns, f, t in trans], limit)
    summary = f"{len(trans) - 1} transition(s); " + ", ".join(f"{STATUS_LABELS.get(k, k)} x{v}" for k, v in counts.most_common(3))
    scored = any(loaded_ok(e) for e in a.log.events)
    played = any(b.playing for b in a.blocks)
    if scored and played:
        first_ok = min((e.ns for e in a.log.events if loaded_ok(e)), default=None)
        judged = [d for d in ds if first_ok is not None and d.ns >= first_ok and _within_play(a, d.ns)]
        if any(d.status == 7 for d in judged):
            verdict = OK
        elif judged:
            verdict = DIFF
            body.append(f"- Following (7) never appeared in the {len(judged)} D row(s) written while the DAW was "
                        "playing with a score loaded")
        else:
            verdict = OBSERVED
            body.append("- no D row was written while the DAW was playing with a score loaded (editor closed during "
                        "play, or the score was loaded after it), so Following (7) cannot be judged and no difference "
                        "is claimed")
    else:
        verdict = OBSERVED
        body.append("- no criterion: " + ("no score was loaded" if not scored else "the DAW never played")
                    + " in this log, so the transitions are only listed")
    return Check("8", TITLES["8"], verdict, summary, body)


# -- expectations (check 7)

def load_expectations(path: Path) -> dict[str, list]:
    data = json.loads(Path(path).read_text(encoding="utf-8"))
    if isinstance(data, dict):
        data = data.get("entries", [])
    tempo, sigs = [], []
    for e in data:
        if "sig" in e:
            num, den = (int(x) for x in str(e["sig"]).split("/"))
            sigs.append((int(e["bar"]), num, den))
        elif "bpm" in e:
            tempo.append({"bar": int(e["bar"]), "beat": float(e.get("beat", 1)), "bpm": float(e["bpm"]),
                          "ramp": bool(e.get("ramp", False))})
        else:
            raise ValueError(f"expectation entry needs 'bpm' or 'sig': {e}")
    tempo.sort(key=lambda t: (t["bar"], t["beat"]))
    sigs.sort()
    return {"tempo": tempo, "sigs": sigs}


RAMP_TOL_FRACTION = 0.10   # a ramp sample may be off the straight line by this fraction of the BPM delta ...
RAMP_TOL_BPM = 2.0         # ... or by this many BPM, whichever is larger
RAMP_MIN_FIT = 0.8         # at least this share of the samples must lie within that tolerance of the line
EVIDENCE_KINDS = ("steady", "jitter", "tempo-change")
MIN_BAD_SAMPLES = 2         # a segment needs more than one disagreeing sample to be a difference
MAX_BAD_SHARE = 0.05        # ... and more than this share of its samples
MIN_EXPECT_SAMPLES = 5     # fewest steady samples a tempo / signature segment needs to be judged


def _ramp_problems(inside: list, start: float, end: float, bpm0: float, bpm1: float) -> tuple[list, str]:
    """Checks the samples (ppq, bpm, ns) of an expected ramp bpm0 -> bpm1 over [start, end]: every value in range,
    no reversal, and the shape really follows the straight line between the expected ends (a flat tempo or a step
    must not pass). Returns (bad samples, note)."""
    if not inside:
        return [], ""
    delta = bpm1 - bpm0
    vmin, vmax = min(bpm0, bpm1) - BPM_TOL, max(bpm0, bpm1) + BPM_TOL
    bad = [s for s in inside if not vmin <= s[1] <= vmax]
    note = ""
    step = 1 if delta >= 0 else -1
    seq = [s[1] for s in inside]
    mono_bad = sum(1 for x, y in zip(seq, seq[1:]) if (y - x) * step < -0.05)
    if mono_bad:
        bad = bad or [inside[0]]
        note += f" (not monotonic: {mono_bad} reversals)"
    if end > start and math.isfinite(end) and abs(delta) > 2 * BPM_TOL:
        tol = max(RAMP_TOL_FRACTION * abs(delta), RAMP_TOL_BPM)

        def along(sample: tuple) -> float:     # the expected value of the straight ramp at the sample position
            return bpm0 + delta * min(1.0, max(0.0, (sample[0] - start) / (end - start)))
        fit = sum(1 for x in inside if abs(x[1] - along(x)) <= tol) / len(inside)
        if fit < RAMP_MIN_FIT:
            bad = bad or [inside[0]]
            note += (f" (shape does not follow the ramp: {fit:.0%} of the samples are within {tol:g} BPM of the "
                     f"straight line, at least {RAMP_MIN_FIT:.0%} needed; first {inside[0][1]:g} / last "
                     f"{inside[-1][1]:g} BPM, expected about {along(inside[0]):g} / {along(inside[-1]):g})")
    return bad, note


def _bad_is_difference(bad: list, inside: list, shape_failed: bool = False) -> bool:
    """Whether disagreeing samples are enough for a difference: a failed ramp shape always is; otherwise there must
    be more than one bad sample and more than MAX_BAD_SHARE of the segment's samples."""
    if shape_failed:
        return True
    return len(bad) >= MIN_BAD_SAMPLES and len(bad) / max(1, len(inside)) > MAX_BAD_SHARE


def check_expect(a: Analysis, exp: Optional[dict[str, list]], limit: int) -> Check:
    title = TITLES["7"]
    if exp is None:
        return Check("7", TITLES["7"], REVIEW, "not checked (no --expect-tempo file)", ["- no expectation file given"])
    emap = BarMap.from_bar_sigs(exp["sigs"]) if exp["sigs"] else BarMap([(0.0, 4, 4)])
    # Only blocks with a compared steady / jitter / tempo-change pair are evidence: not stopped blocks (a parked host
    # reports whatever it likes), not blocks without a pair, and not the first blocks after a discontinuity (the host
    # may still report the tempo or signature of the old position).
    pos = []
    for i, b in enumerate(a.blocks):
        pair = a.pr.pairs.get(i)
        if b.ppq is None or not b.playing or pair is None or pair.excluded or pair.kind not in EVIDENCE_KINDS:
            continue
        pos.append((b.ppq, b))
    body, worst = [], OK
    covered_any = False

    def bump(v: str) -> None:
        nonlocal worst
        if _SEVERITY[v] > _SEVERITY[worst]:
            worst = v

    if exp["tempo"]:
        samples = sorted((p, b.bpm, b.ns) for p, b in pos if b.bpm_known)
        rows = []
        tempo = exp["tempo"]
        for i, t in enumerate(tempo):
            start = emap.to_ppq(t["bar"], t["beat"])
            end = emap.to_ppq(tempo[i + 1]["bar"], tempo[i + 1]["beat"]) if i + 1 < len(tempo) else math.inf
            margin = emap.beat_len_at(start)
            lo, hi = start + margin, end - margin
            inside = [s for s in samples if lo <= s[0] <= hi]
            nxt = tempo[i + 1]["bpm"] if i + 1 < len(tempo) else None
            shape = False
            if t["ramp"] and nxt is not None:
                bad, extra = _ramp_problems(inside, start, end, t["bpm"], nxt)
                desc = f"ramp {t['bpm']:g}..{nxt:g}" + extra
                shape = bool(extra)
            else:
                bad = [s for s in inside if abs(s[1] - t["bpm"]) > BPM_TOL]
                desc = f"{t['bpm']:g}"
            short = ""
            if not inside and end - start <= 2 * margin + 1e-9:
                # Short segment: nothing is left after the 1-beat margins, so use a quarter of its length.
                m2 = (end - start) / 4
                lo, hi = start + m2, end - m2
                inside = [s for s in samples if lo <= s[0] <= hi]
                if t["ramp"] and nxt is not None:
                    bad, extra = _ramp_problems(inside, start, end, t["bpm"], nxt)
                    desc += extra
                    shape = bool(extra)
                else:
                    bad = [s for s in inside if abs(s[1] - t["bpm"]) > BPM_TOL]
                short = f"short segment, margin reduced to {m2 / margin:.2g} beat: "
            if not inside:
                verdict, note = REVIEW, short + "not covered by the log"
            elif len(inside) < MIN_EXPECT_SAMPLES:
                verdict = OBSERVED
                note = f"{short}only {len(inside)} steady sample(s) (at least {MIN_EXPECT_SAMPLES} needed): not judged"
            elif bad and not _bad_is_difference(bad, inside, shape):
                verdict = REVIEW
                s = bad[0]
                note = (f"{short}{len(bad)}/{len(inside)} samples differ (first at {emap.label(s[0])}, ppq {s[0]:.3f}, "
                        f"bpm {s[1]:g}), too few to call a difference (at least {MIN_BAD_SAMPLES} samples and more than "
                        f"{MAX_BAD_SHARE:.0%} needed)")
            elif bad:
                verdict = DIFF
                s = bad[0]
                note = f"{short}{len(bad)}/{len(inside)} samples differ; first at {emap.label(s[0])} (ppq {s[0]:.3f}) bpm {s[1]:g}"
            else:
                verdict, note = OK, f"{short}{len(inside)} samples agree"
                covered_any = True
            bump(verdict)
            near = [m for m in a.markers if m.feature == "bpm" and m.boundary and m.ppq is not None
                    and abs(m.ppq - start) <= margin]
            obs = f"observed change at {emap.label(near[0].ppq)} ({near[0].ppq - start:+.3f} PPQ)" if near else ""
            rows.append([f"{t['bar']}.{t['beat']:g}", desc, verdict, note, obs])
        body += ["Tempo (tolerance: 1 beat in position, 0.5 BPM):", ""]
        body += capped_table(["DAW bar.beat", "expected bpm", "verdict", "evidence", "boundary"], rows, limit) + [""]
        changes = [[f"{a.rel(m.ns):.3f}", emap.label(m.ppq) if m.ppq is not None else "", m.text]
                   for m in a.markers if m.feature == "bpm"]
        if changes:
            body += ["Observed tempo changes:", ""] + capped_table(["t (s)", "DAW bar.beat", "change"], changes, limit) + [""]
        else:
            body += ["Observed tempo changes: none", ""]
    if exp["sigs"]:
        samples = [(p, b.sig, b.ns) for p, b in pos if b.sig]
        rows = []
        for i, (bar, num, den) in enumerate(exp["sigs"]):
            start = emap.to_ppq(bar)
            end = emap.to_ppq(exp["sigs"][i + 1][0]) if i + 1 < len(exp["sigs"]) else math.inf
            margin = beat_len(den)
            inside = [s for s in samples if start + margin <= s[0] <= end - margin]
            short = ""
            if not inside and end - start <= 2 * margin + 1e-9:
                # Short segment (e.g. one 2/4 bar): use a quarter of its length, as the tempo check does.
                m2 = (end - start) / 4
                inside = [s for s in samples if start + m2 <= s[0] <= end - m2]
                short = f"short segment, margin reduced to {m2 / margin:.2g} beat: "
            bad = [s for s in inside if s[1] != (num, den)]
            if not inside:
                verdict, note = REVIEW, short + "not covered by the log"
            elif len(inside) < MIN_EXPECT_SAMPLES:
                verdict = OBSERVED
                note = f"{short}only {len(inside)} steady sample(s) (at least {MIN_EXPECT_SAMPLES} needed): not judged"
            elif bad and not _bad_is_difference(bad, inside):
                verdict = REVIEW
                s = bad[0]
                note = (f"{short}{len(bad)}/{len(inside)} samples differ (first {s[1][0]}/{s[1][1]} at ppq {s[0]:.3f}), "
                        f"too few to call a difference (at least {MIN_BAD_SAMPLES} samples and more than "
                        f"{MAX_BAD_SHARE:.0%} needed)")
            elif bad:
                verdict = DIFF
                s = bad[0]
                note = f"{short}{len(bad)}/{len(inside)} samples differ; first {s[1][0]}/{s[1][1]} at ppq {s[0]:.3f}"
            else:
                verdict, note = OK, f"{short}{len(inside)} samples agree"
                covered_any = True
            bump(verdict)
            near = [m for m in a.markers if m.feature == "sig" and m.boundary and m.ppq is not None
                    and abs(m.ppq - start) <= margin]
            obs = f"observed change at ppq {near[0].ppq:g} ({near[0].ppq - start:+.3f})" if near else ""
            rows.append([bar, f"{num}/{den}", verdict, note, obs])
        body += ["Time signature (tolerance: 1 beat in position):", ""]
        body += capped_table(["DAW bar", "expected", "verdict", "evidence", "boundary"], rows, limit) + [""]
    if not covered_any and worst == OK:
        worst = REVIEW
    return Check("7", title, worst, f"{sum(len(v) for v in exp.values())} expectation entries, overall {worst}", body)


# --------------------------------------------------------------------------------------
# Report
# --------------------------------------------------------------------------------------

def build_segments(a: Analysis) -> list[list[Any]]:
    blocks = a.blocks
    if not blocks:
        return []
    first = blocks[0]
    state = {"playing": first.playing, "loop": first.loop, "bypass": first.bypass, "offline": first.offline,
             "sig": first.sig, "bpm": first.bpm if first.bpm_known else None, "sr": first.sr,
             "bs": first.samples, "score": "none"}
    merged: dict[int, str] = {a.t0: "start"}
    for m in sorted((m for m in a.markers if m.segmenting), key=lambda m: m.ns):
        merged[m.ns] = f"{merged[m.ns]} + {m.text}" if m.ns in merged else m.text
    cuts = sorted(merged.items())
    # Apply markers lazily in order, so each segment shows the state at its start.
    seg_markers = sorted((m for m in a.markers if m.segmenting), key=lambda m: m.ns)
    rows, mi = [], 0
    ends = [c[0] for c in cuts[1:]] + [a.log.last_ns]
    for k, (start, trigger) in enumerate(cuts):
        end = ends[k]
        while mi < len(seg_markers) and seg_markers[mi].ns <= start:
            state[seg_markers[mi].feature] = seg_markers[mi].new
            mi += 1
        lo_i = bisect.bisect_left(a.bns, start)
        n = bisect.bisect_left(a.bns, end) - lo_i if end > start else 0
        if k == len(cuts) - 1:
            n = bisect.bisect_right(a.bns, end) - lo_i
        s = state
        desc = ", ".join([
            "playing" if s["playing"] else "stopped",
            *(["loop"] if s["loop"] else []), *(["bypass"] if s["bypass"] else []),
            *(["offline"] if s["offline"] else []),
            f"{s['sig'][0]}/{s['sig'][1]}" if s["sig"] else "sig ?",
            f"{s['bpm']:g} bpm" if s["bpm"] else "bpm ?", f"{s['sr']:g} Hz", f"bs {s['bs']}"])
        score = s["score"]
        rows.append([k + 1, f"{a.rel(start):.3f}", f"{(end - start) / 1e9:.3f}", n, trigger, score, desc])
    return rows


def build_timeline(a: Analysis) -> list[tuple[int, str, str]]:
    items = [(m.ns, m.feature, m.text) for m in a.markers]
    for p in a.pr.pairs.values():
        if p.kind in DISCONTINUITIES:
            b = a.blocks[p.idx]
            items.append((b.ns, p.kind, f"ppq {a.blocks[p.idx - 1].ppq:g} -> {b.ppq:g}" + (f"; {p.note}" if p.note else "")))
    for g in a.gaps:
        items.append((a.blocks[g.idx - 1].ns, "gap", f"{g.seconds:.3f} s without blocks: {g.text}"))
    for i, pb, nb in a.cgaps:
        items.append((a.blocks[i].ns, "counter-gap", f"block {pb} -> {nb} ({nb - pb - 1} missing)"))
    if a.log.footer:
        items.append((a.log.last_ns, "log", f"X {a.log.footer.get('reason')}"))
    items.sort(key=lambda x: x[0])
    return items


def run_check(num: str, fn: Callable[[], Check]) -> Check:
    """Runs one check; an unexpected exception becomes a REVIEW verdict with the error text."""
    try:
        return fn()
    except Exception as exc:  # noqa: BLE001 - a broken check must not abort the report
        text = f"{type(exc).__name__}: {exc}"
        return Check(num, TITLES[num], REVIEW, f"check failed ({text})",
                     [f"- internal error while running this check: {text}", "- the check is not evaluated; "
                      "please report the log"])


def render_log(log: ParsedLog, scores: dict[str, str], exp: Optional[dict[str, list]], limit: int,
               tol: float, disc: float, anchor: Optional[float]) -> tuple[list[str], list[Check], Analysis]:
    a = Analysis(log, scores, tol, disc, anchor)
    checks = [run_check("0", lambda: check_integrity(a)), run_check("1", lambda: check_ppq(a, limit)),
              run_check("2", lambda: check_bars(a, limit)), run_check("3", lambda: check_stopped(a, limit)),
              run_check("4", lambda: check_silence(a, limit)), run_check("5", lambda: check_offline(a, limit)),
              run_check("6", lambda: check_timesig(a, limit)), run_check("7", lambda: check_expect(a, exp, limit)),
              run_check("8", lambda: check_status(a, limit))]
    h, x = log.header, log.footer
    lic = [e for e in log.events if e.name == "license"]
    lic_text = "not recorded (editor never open)"
    trial_warn = None
    if lic:
        mode = lic[-1].args[0] if lic[-1].args else "?"
        days = lic[-1].args[1] if len(lic[-1].args) > 1 else ""
        lic_text = f"{mode}" + (f" ({days} days left)" if days else "")
        if mode in ("Trial", "Limited"):
            bars = [int(e.args[2]) for e in log.events if loaded_ok(e) and len(e.args) > 3
                    and e.args[2].isascii() and e.args[2].isdigit()]
            if mode == "Limited" or any(n > 32 for n in bars):
                trial_warn = "Trial/Limited licence: the 32-bar limit may affect this log (cursor stops at bar 32)."
    out = [f"## {log.name}", ""]
    duration = (log.last_ns - log.first_ns) / 1e9 if log.blocks or log.displays or log.events else 0.0
    kv = [
        ("plugin", f"{h.get('plugin_version', '?')} ({h.get('wrapper', '?')}), build {h.get('build', '?')}"),
        ("host", f"{h.get('host_kind', '?')}: {h.get('host_description', '?')}"),
        ("OS", h.get("os", "?")), ("instance", h.get("instance", "?")),
        ("started (local)", h.get("started_local", "?")),
        ("rows", ", ".join(f"{k} {log.row_counts[k]}" for k in "HBEDX") + f"; span {duration:.1f} s"),
        ("end of log", (f"X {x.get('reason')}: {x.get('rows')} rows written, ring drops {x.get('ring_drops')}, "
                        f"queue drops {x.get('queue_drops')}, shutdown {x.get('shutdown_ms') or '-'} ms") if x else "no X row"),
        ("licence", lic_text),
        ("prepare / release", f"prepare x {a.lifecycle['prepare']}, release x {a.lifecycle['release']}, "
                              f"calls lost to overlap {a.lifecycle['lost']}"),
        ("completeness", ("GAPPY (欠けあり): " + f"ring drops {a.ring_drops}, {len(a.cgaps)} block-counter gap(s)") if a.gappy else "complete (no ring drops, no counter gaps)"),
    ]
    out += md_table(["item", "value"], [list(p) for p in kv]) + [""]
    if trial_warn:
        out += [f"> **警告**: {trial_warn}", ""]
    out += ["### 判定の一覧 / verdicts", "",
            f"{OK} = verified against a stated criterion; {OBSERVED} = measured and listed, no criterion applies; "
            f"{REVIEW} = needs eyes or more data; {DIFF} = difference found.", ""]
    out += md_table(["#", "check", "verdict", "summary"], [[c.num, c.title, c.verdict, c.summary] for c in checks]) + [""]
    segs = build_segments(a)
    out += ["### セグメント / segments", ""]
    if segs:
        rows, more = _cap(segs, limit)
        out += md_table(["#", "start (s)", "length (s)", "blocks", "starts with", "score", "state"], rows)
        if more:
            out.append(f"... {more} more segments (use --max-rows)")
    else:
        out.append("no blocks")
    out += ["", "### タイムライン / timeline", ""]
    tl = build_timeline(a)
    rows, more = _cap([[f"{a.rel(ns):.3f}", k, t] for ns, k, t in tl], limit)
    out += md_table(["t (s)", "type", "detail"], rows)
    if more:
        out.append(f"... {more} more rows (use --max-rows)")
    out.append("")
    for c in checks:
        out += [f"### {c.num}. {c.title} — {c.verdict}", ""] + c.body + [""]
    return out, checks, a


def build_report(paths: list[Path], scores: dict[str, str], exp: Optional[dict[str, list]], limit: int = 400,
                 tol: float = DEFAULT_PPQ_TOL, disc: float = DEFAULT_DISC_PPQ,
                 anchor: Optional[float] = None) -> str:
    out = ["# TSS diagnostic log report", ""]
    sections, summary = [], []
    for p in paths:
        log = parse_file(p)
        try:
            lines, checks, a = render_log(log, scores, exp, limit, tol, disc, anchor)
        except Exception as exc:  # noqa: BLE001 - one broken log must not abort the others
            text = f"{type(exc).__name__}: {exc}"
            sections += [f"## {log.name}", "", f"> **解析に失敗 / analysis failed**: {text}", ""]
            summary.append([log.name, log.header.get("host_kind", "?"), log.header.get("instance", "?"), "?", REVIEW])
            continue
        sections += lines
        worst = _worst(*(c.verdict for c in checks))
        summary.append([log.name, log.header.get("host_kind", "?"), log.header.get("instance", "?"),
                        "gappy" if a.gappy else "complete", worst])
    out += md_table(["log", "host", "instance", "completeness", "worst verdict"], summary) + [""]
    return "\n".join(out + sections) + "\n"


def _finite_float(text: str) -> float:
    try:
        v = float(text)
    except ValueError:
        raise argparse.ArgumentTypeError(f"not a number: {text!r}") from None
    if not math.isfinite(v):
        raise argparse.ArgumentTypeError(f"must be a finite number: {text!r}")
    return v


def _positive_float(text: str) -> float:
    v = _finite_float(text)
    if v <= 0:
        raise argparse.ArgumentTypeError(f"must be positive: {text!r}")
    return v


def _positive_int(text: str) -> int:
    try:
        v = int(text)
    except ValueError:
        raise argparse.ArgumentTypeError(f"not an integer: {text!r}") from None
    if v < 1:
        raise argparse.ArgumentTypeError(f"must be at least 1: {text!r}")
    return v


def main(argv: Optional[list[str]] = None) -> int:
    ap = argparse.ArgumentParser(prog="dawlog", description="Analyse TabScoreSync diagnostic logs.")
    sub = ap.add_subparsers(dest="cmd", required=True)
    rp = sub.add_parser("report", help="write a Markdown report")
    rp.add_argument("logs", nargs="+", type=Path)
    rp.add_argument("-o", "--output", type=Path, help="output .md (default: stdout)")
    rp.add_argument("--scores", type=Path, help="JSON mapping 12-char score hash -> fixture name")
    rp.add_argument("--expect-tempo", type=Path, help="JSON tempo/time-signature expectations (DAW bars)")
    rp.add_argument("--anchor-ppq", type=_finite_float, help="anchor PPQ to use when the log has no settings/state-applied row")
    rp.add_argument("--max-rows", type=_positive_int, default=400, help="rows per table before truncating (default 400)")
    rp.add_argument("--ppq-tol", type=_positive_float, default=DEFAULT_PPQ_TOL, help="steady PPQ error tolerance")
    rp.add_argument("--disc-ppq", type=_positive_float, default=DEFAULT_DISC_PPQ, help="PPQ error that counts as a discontinuity")
    args = ap.parse_args(argv)
    try:
        scores = {}
        if args.scores:
            raw = json.loads(args.scores.read_text(encoding="utf-8"))
            scores = {str(k).lower()[:12]: str(v) for k, v in raw.items()}
        exp = load_expectations(args.expect_tempo) if args.expect_tempo else None
        text = build_report(args.logs, scores, exp, args.max_rows, args.ppq_tol, args.disc_ppq, args.anchor_ppq)
    except (OSError, ValueError, KeyError) as exc:
        print(f"dawlog: {exc}", file=sys.stderr)
        return 2
    if args.output:
        args.output.write_text(text, encoding="utf-8", newline="\n")
    else:
        sys.stdout.buffer.write(text.encode("utf-8"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
