# SPDX-License-Identifier: AGPL-3.0-or-later
# Copyright (C) 2026 Shin-plaster
# Unit tests for dawlog.py. They build small synthetic logs in memory (format version 1).
# Run: python -I tools/dawlog/test_dawlog.py   (standard library only)

import json
import random
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))
import dawlog  # noqa: E402

BASE_FLAGS = 1 | 2 | 4 | 16 | 32 | 64   # play head, position, ppq, bar start, bpm, signature


def num(x):
    return "" if x is None else repr(x) if isinstance(x, float) else str(x)


class Sim:
    """Generates B rows the way a well-behaved host would call the plugin."""

    def __init__(self, sr=48000.0, samples=256, bpm=120.0, sig=(4, 4), t0=1_000_000_000):
        self.sr, self.samples, self.bpm, self.sig = sr, samples, bpm, sig
        self.t, self.block_no, self.ppq = t0, 1, 0.0
        self.playing = False
        self.loop = None            # (start, end) or None; loop flag and points together
        self.bypass = False
        self.offline = False
        self.wall_ns = None         # override of the wall time per block (offline speed)
        self.lines = []
        self.sig_known = True
        self.bar_origin = 0.0       # PPQ where the current signature started (a bar line)

    def change_sig(self, sig, origin=None):
        """The host switches to a new signature at a bar line (`origin`, default: the current position)."""
        self.sig, self.bar_origin = sig, self.ppq if origin is None else origin

    def bar_start(self):
        bl = 4.0 * self.sig[0] / self.sig[1]
        return self.bar_origin + ((self.ppq - self.bar_origin) // bl) * bl

    def flags(self):
        f = BASE_FLAGS
        if not self.sig_known:
            f &= ~64
        if self.playing:
            f |= 128
        if self.loop:
            f |= 256 | 1024
        if self.bypass:
            f |= 2048
        if self.offline:
            f |= 4096
        return f

    def blocks(self, n=1, advance=True):
        for _ in range(n):
            ls, le = self.loop if self.loop else (None, None)
            self.lines.append("\t".join([
                "B", str(self.t), str(self.block_no), str(self.samples), num(self.sr), str(self.flags()),
                num(self.ppq), num(self.bar_start()), num(self.bpm), str(self.sig[0]), str(self.sig[1]),
                "", "", num(ls), num(le), ""]))
            if self.playing and advance:
                self.ppq += self.samples / self.sr * self.bpm / 60.0
                if self.loop and self.ppq >= self.loop[1]:
                    self.ppq = self.loop[0] + (self.ppq - self.loop[1])
            self.t += self.wall_ns if self.wall_ns else int(self.samples / self.sr * 1e9)
            self.block_no += 1
        return self

    def seconds(self, s):
        return self.blocks(int(round(s * self.sr / self.samples)))

    def skip_time(self, s, advance_ppq=False):
        """The host does not call the plugin for s seconds (block counter stays continuous)."""
        self.t += int(s * 1e9)
        if advance_ppq:
            self.ppq += s * self.bpm / 60.0

    def event(self, name, *args, dt=0):
        self.lines.append("\t".join(["E", str(self.t + dt), name, *[str(a) for a in args]]))

    def display(self, status=7, bar=None, warn=0, hint=0, entry=1, entries=8, ppq=None, sync=2):
        self.lines.append("\t".join([
            "D", str(self.t), str(status), str(sync), str(entry), str(entries), "" if bar is None else str(bar),
            "1", "1", "0.000", num(ppq if ppq is not None else self.ppq), "0.010", str(warn), str(hint), "1"]))

    def header(self):
        return "\t".join(["H", str(self.t), "1", "1.0.1", "abc1234 ? 2026-12-02 ? CI", "VST3", "REAPER x64",
                          "reaper", "Windows 11", "00-deadbeef", "2026-12-02T10:00:00"])

    def footer(self, reason="shutdown", ring=0, queue=0):
        return "\t".join(["X", str(self.t + 1000), reason, str(len(self.lines)), str(ring), str(queue), "5", "00-deadbeef"])

    def text(self, header=True, footer=True, **kw):
        out = ([self.header()] if header else []) + self.lines + ([self.footer(**kw)] if footer else [])
        return "\n".join(out) + "\n"


def analyze(text, **kw):
    log = dawlog.parse_text(text)
    return dawlog.Analysis(log, kw.pop("scores", {}), **kw)


def checks(a, exp=None, limit=400):
    return {c.num: c for c in [dawlog.check_integrity(a), dawlog.check_ppq(a, limit), dawlog.check_bars(a, limit),
                               dawlog.check_stopped(a, limit), dawlog.check_silence(a, limit),
                               dawlog.check_offline(a, limit), dawlog.check_timesig(a, limit),
                               dawlog.check_expect(a, exp, limit), dawlog.check_status(a, limit)]}


def kinds_all(a):
    return [p.kind for p in a.pr.pairs.values()]


def kinds(a):
    return [p.kind for p in a.pr.pairs.values() if p.kind in dawlog.DISCONTINUITIES]


class ParsingTests(unittest.TestCase):
    def test_malformed_unknown_extra_and_truncated(self):
        s = Sim()
        s.playing = True
        s.blocks(20)
        text = s.text()
        lines = text.split("\n")
        lines.insert(5, "B\tnot-a-number\t1")             # malformed
        lines.insert(6, "B\t5\t1\t2")                     # too few columns
        lines.insert(7, "Z\t1\t2")                        # unknown row type
        lines.insert(8, lines[10] + "\textra")            # extra column
        text = "\n".join(lines) + "B\t123\t4"             # truncated tail without LF
        log = dawlog.parse_text(text)
        self.assertEqual(log.malformed, 2)
        self.assertEqual(sum(log.unknown_kinds.values()), 1)
        self.assertEqual(log.extra_column_rows, 1)
        self.assertTrue(log.truncated_tail)
        self.assertEqual(log.row_counts["B"], 21)         # 20 + the row with an extra column
        c = dawlog.check_integrity(dawlog.Analysis(log, {}))
        self.assertEqual(c.verdict, dawlog.REVIEW)

    def test_unsorted_rows_are_sorted_stably(self):
        s = Sim()
        s.playing = True
        s.blocks(60)
        s.event("settings", 0.0, 1, 0, 1)
        sorted_text = s.text()
        rows = sorted_text.strip().split("\n")
        random.Random(7).shuffle(rows)
        a1 = analyze(sorted_text)
        a2 = analyze("\n".join(rows) + "\n")
        self.assertEqual([b.block for b in a1.blocks], [b.block for b in a2.blocks])
        self.assertGreater(a2.log.out_of_order_rows, 0)
        self.assertEqual(checks(a2)["1"].verdict, dawlog.OK)

    def test_equal_times_keep_file_order(self):
        text = "E\t5\tfirst\nE\t5\tsecond\nE\t3\tzero\n"
        log = dawlog.parse_text(text)
        self.assertEqual([e.name for e in log.events], ["zero", "first", "second"])

    def test_nan_ppq_is_absent(self):
        row = "B\t1\t1\t256\t48000.0\t135\tnan\t0\t120.0\t4\t4\t\t\t\t\t"
        log = dawlog.parse_text(row + "\n")
        self.assertIsNone(log.blocks[0].ppq)


class IntegrityTests(unittest.TestCase):
    def test_blocks_without_a_header_need_review(self):
        s = Sim()
        s.playing = True
        s.blocks(30)
        self.assertEqual(checks(analyze(s.text(header=True)))["0"].verdict, dawlog.OK)
        c = checks(analyze(s.text(header=False)))["0"]
        self.assertEqual(c.verdict, dawlog.REVIEW)
        self.assertIn("no H row", c.summary)


    def test_unknown_format_version_or_second_header_needs_review(self):
        s = Sim()
        s.playing = True
        s.blocks(30)
        rows = [("\t".join(["H", c[1], "2"] + c[3:]) if c[0] == "H" else "\t".join(c))
                for c in (l.split("\t") for l in s.text().split("\n"))]
        c = checks(analyze("\n".join(rows)))["0"]
        self.assertEqual(c.verdict, dawlog.REVIEW)
        self.assertIn("format version", " ".join(c.body))
        c = checks(analyze(s.header() + "\n" + s.text()))["0"]
        self.assertEqual(c.verdict, dawlog.REVIEW)
        self.assertIn("2 H rows", " ".join(c.body))


class PpqTests(unittest.TestCase):
    def test_steady_play(self):
        s = Sim()
        s.playing = True
        s.seconds(3)
        a = analyze(s.text())
        self.assertEqual(kinds(a), [])
        self.assertLess(a.pr.max_err, 1e-9)
        self.assertEqual(checks(a)["1"].verdict, dawlog.OK)
        self.assertFalse(a.gappy)
        self.assertEqual(checks(a)["0"].verdict, dawlog.OK)

    def test_seek_forward_and_back(self):
        s = Sim()
        s.playing = True
        s.blocks(100)
        s.ppq += 16.0
        s.blocks(100)
        s.ppq = 2.0
        s.blocks(100)
        a = analyze(s.text())
        self.assertEqual(kinds(a), ["seek-forward", "seek-back"])
        self.assertLess(a.pr.max_err, 1e-9)      # the jump blocks are excluded from the error statistics
        self.assertEqual(checks(a)["1"].verdict, dawlog.OK)

    def test_loop_wrap(self):
        s = Sim()
        s.playing = True
        s.ppq = 8.0
        s.loop = (8.0, 12.0)
        s.seconds(10)                            # 20 PPQ = 5 laps of 4 PPQ
        a = analyze(s.text())
        wraps = [p for p in a.pr.pairs.values() if p.kind == "loop-wrap"]
        self.assertGreaterEqual(len(wraps), 4)
        self.assertEqual(kinds(a), ["loop-wrap"] * len(wraps))

    def test_jump_back_with_loop_on_elsewhere_is_seek_back(self):
        s = Sim()
        s.playing = True
        s.loop = (8.0, 12.0)
        s.ppq = 9.0
        s.blocks(50)
        s.ppq = 1.0                              # far from the loop start
        s.blocks(50)
        a = analyze(s.text())
        self.assertEqual(kinds(a), ["seek-back"])

    def test_tempo_change_and_ramp_markers(self):
        s = Sim()
        s.playing = True
        s.blocks(100)
        s.bpm = 140.0
        s.blocks(100)
        a = analyze(s.text())
        bpm = [m for m in a.markers if m.feature == "bpm"]
        self.assertEqual(len(bpm), 1)
        self.assertEqual(bpm[0].new, 140.0)
        self.assertTrue(bpm[0].boundary)
        self.assertEqual(checks(a)["1"].verdict, dawlog.OK)
        # A ramp: many small steps are merged into one marker.
        r = Sim(bpm=80.0)
        r.playing = True
        r.blocks(50)
        for i in range(40):
            r.bpm = 80.0 + 2.0 * i
            r.blocks(10)
        a = analyze(r.text())
        ramps = [m for m in a.markers if m.feature == "bpm"]
        self.assertEqual(len(ramps), 1)
        self.assertIn("ramp", ramps[0].text)

    def test_large_block_tempo_change_is_classified(self):
        s = Sim(samples=4096)
        s.playing = True
        s.blocks(20)
        # The tempo changes at the start of the next block; the host's advance already reflects it.
        s.ppq += (140.0 - 120.0) / 60.0 * 4096 / 48000.0
        s.bpm = 140.0
        s.blocks(20)
        a = analyze(s.text())
        self.assertIn("tempo-change", [p.kind for p in a.pr.pairs.values()])
        self.assertEqual(kinds(a), [])

    def test_ppq_drift_is_a_difference(self):
        s = Sim()
        s.playing = True
        for _ in range(300):                     # each block advances 2% too little
            s.blocks(1)
            s.ppq -= 0.02 * s.samples / s.sr * s.bpm / 60.0
        a = analyze(s.text())
        self.assertEqual(checks(a)["1"].verdict, dawlog.DIFF)

    def test_ppq_derived_blocks_are_not_evidence(self):
        s = Sim()
        s.playing = True
        s.blocks(30)
        text = s.text()
        rows = []
        for line in text.split("\n"):
            c = line.split("\t")
            if c[0] == "B":
                c[5] = str(int(c[5]) | 8)
                line = "\t".join(c)
            rows.append(line)
        a = analyze("\n".join(rows))
        self.assertEqual(checks(a)["1"].verdict, dawlog.REVIEW)


class StateTests(unittest.TestCase):
    def test_stopped_blocks_and_stopped_seek(self):
        s = Sim()
        s.playing = True
        s.blocks(50)
        s.playing = False
        s.blocks(100)
        s.ppq = 16.0                             # seek while stopped
        s.blocks(20)
        s.display(status=7, ppq=16.0)            # TSS shows the new position
        s.blocks(80)
        s.playing = True
        s.blocks(50)
        a = analyze(s.text())
        c = checks(a)["3"]
        self.assertEqual(c.verdict, dawlog.OK)
        self.assertIn("Blocks keep arriving while stopped", " ".join(c.body))
        self.assertIn("PPQ changes while stopped (stopped seek): 1", " ".join(c.body))
        self.assertEqual([m.text for m in a.markers if m.feature == "playing"], ["stop", "play"])

    def _stopped_seek(self, display_ppq=None):
        s = Sim()
        s.playing = True
        s.blocks(20)
        s.playing = False
        s.blocks(100)
        s.ppq = 16.0
        s.blocks(20)
        if display_ppq is not None:
            s.display(status=7, ppq=display_ppq)
        s.blocks(80)
        return checks(analyze(s.text()))["3"]

    def test_stopped_seek_verdict_needs_the_display(self):
        self.assertEqual(self._stopped_seek(16.0).verdict, dawlog.OK)
        self.assertEqual(self._stopped_seek(None).verdict, dawlog.OBSERVED)        # no D row: nothing to compare
        self.assertEqual(self._stopped_seek(0.5).verdict, dawlog.REVIEW)           # D row still shows the old position

    def test_isolated_stopped_blocks_are_not_a_stream(self):
        s = Sim()
        s.playing = True
        s.blocks(30)
        s.playing = False
        s.blocks(1)
        s.skip_time(5.0)
        s.blocks(1)
        s.playing = True
        s.blocks(30)
        c = checks(analyze(s.text()))["3"]
        self.assertIn("Only isolated blocks arrive while stopped", " ".join(c.body))

    def test_no_stopped_blocks_needs_review(self):
        s = Sim()
        s.playing = True
        s.blocks(50)
        self.assertEqual(checks(analyze(s.text()))["3"].verdict, dawlog.REVIEW)

    def test_gap_while_playing_and_counter_continuous(self):
        s = Sim()
        s.playing = True
        s.blocks(100)
        s.skip_time(1.5, advance_ppq=True)       # host stops calling; the DAW keeps playing
        s.blocks(100)
        a = analyze(s.text())
        self.assertEqual(len(a.gaps), 1)
        g = a.gaps[0]
        self.assertTrue(g.host_silent)
        self.assertTrue(g.text.startswith("DAW kept playing"))
        self.assertAlmostEqual(g.seconds, 1.5, delta=0.02)
        self.assertFalse(a.gappy)
        # No D row: TSS's response cannot be judged.
        self.assertEqual(checks(a)["4"].verdict, dawlog.OBSERVED)

    def _silent_gap(self, status=None, hint=0):
        s = Sim()
        s.playing = True
        s.blocks(100)
        s.skip_time(1.3, advance_ppq=True)
        if status is not None:
            s.display(status=status, hint=hint)
        s.skip_time(0.5, advance_ppq=True)
        s.blocks(100)
        return checks(analyze(s.text()))["4"]

    def test_silence_needs_the_tss_response(self):
        self.assertEqual(self._silent_gap(status=3).verdict, dawlog.OK)               # "Host is not processing audio"
        self.assertEqual(self._silent_gap(status=7, hint=1).verdict, dawlog.OK)       # the silence hint
        self.assertEqual(self._silent_gap(status=7).verdict, dawlog.REVIEW)           # TSS kept showing Following
        self.assertEqual(self._silent_gap().verdict, dawlog.OBSERVED)                 # editor closed

    def test_responded_gap_with_an_unobserved_gap_is_not_verified(self):
        s = Sim()
        s.playing = True
        s.blocks(100)
        s.skip_time(1.3, advance_ppq=True)
        s.display(status=3)
        s.skip_time(0.5, advance_ppq=True)
        s.blocks(100)
        s.skip_time(2.5, advance_ppq=True)      # a second long gap with no D row
        s.blocks(100)
        s.skip_time(0.4, advance_ppq=True)      # a short gap: ignored
        s.blocks(100)
        c = checks(analyze(s.text()))["4"]
        self.assertEqual(c.verdict, dawlog.OBSERVED, c.summary)
        self.assertIn("not assessed", c.summary)
        self.assertIn("without a D row", c.summary)

    def test_short_gap_is_not_assessed(self):
        s = Sim()
        s.playing = True
        s.blocks(100)
        s.skip_time(0.5, advance_ppq=True)
        s.display(status=7)
        s.blocks(100)
        self.assertEqual(checks(analyze(s.text()))["4"].verdict, dawlog.OBSERVED)

    def test_gap_while_stopped(self):
        s = Sim()
        s.blocks(50)
        s.skip_time(2.0)
        s.blocks(50)
        a = analyze(s.text())
        self.assertIn("stopped", a.gaps[0].text)

    def test_block_counter_gap_marks_log_gappy(self):
        s = Sim()
        s.playing = True
        s.blocks(50)
        s.block_no += 30                         # records lost
        s.blocks(50)
        a = analyze(s.text())
        self.assertTrue(a.gappy)
        self.assertEqual(len(a.cgaps), 1)
        self.assertEqual(checks(a)["0"].verdict, dawlog.REVIEW)
        # a pair across the gap is skipped, not reported as a seek
        self.assertEqual(kinds(a), [])

    def test_ring_drops_in_footer_mark_log_gappy(self):
        s = Sim()
        s.blocks(10)
        a = analyze(s.text(ring=12))
        self.assertTrue(a.gappy)
        self.assertEqual(a.ring_drops, 12)

    def test_bypass_periods(self):
        s = Sim()
        s.playing = True
        s.blocks(50)
        s.bypass = True
        s.blocks(80)
        s.bypass = False
        s.blocks(50)
        a = analyze(s.text())
        self.assertEqual([m.text for m in a.markers if m.feature == "bypass"], ["bypass on", "bypass off"])
        c = checks(a)["4"]
        self.assertIn("Bypass periods", " ".join(c.body))
        self.assertEqual(c.verdict, dawlog.OBSERVED)       # bypass has no criterion: listed only

    def test_offline_render_speed(self):
        s = Sim()
        s.playing = True
        s.blocks(50)
        s.offline = True
        s.wall_ns = 1_000_000        # 1 ms of wall time per 5.33 ms of audio
        s.blocks(200)
        s.offline = False
        s.wall_ns = None
        s.playing = False
        s.blocks(20)
        a = analyze(s.text())
        c = checks(a)["5"]
        self.assertEqual(c.verdict, dawlog.OK)
        self.assertIn("5.3", " ".join(c.body))
        self.assertEqual([m.text for m in a.markers if m.feature == "offline"],
                         ["offline (non-realtime) on", "offline off"])
        self.assertEqual(kinds(a), [])    # offline blocks advance PPQ normally

    def test_segments_split_on_markers(self):
        s = Sim()
        s.playing = True
        s.blocks(100)
        s.sig = (3, 4)
        s.blocks(100)
        s.sr = 44100.0
        s.blocks(100)
        s.loop = (0.0, 4.0)
        s.blocks(100)
        a = analyze(s.text())
        feats = [m.feature for m in a.markers if m.segmenting]
        self.assertEqual(feats, ["sig", "sr", "loop"])
        rows = dawlog.build_segments(a)
        self.assertEqual(len(rows), 4)
        self.assertIn("3/4", rows[1][-1])

    def test_score_name_from_hash(self):
        s = Sim()
        s.blocks(5)
        s.event("score-loaded", "ok", 8, 8, 8, "0123456789ab")
        s.blocks(5)
        a = analyze(s.text(), scores={"0123456789ab": "simple_44"})
        self.assertIn("simple_44", [m.new for m in a.markers if m.feature == "score"])
        self.assertEqual(dawlog.build_segments(a)[-1][5], "simple_44")
        b = analyze(s.text())
        self.assertTrue(str([m.new for m in b.markers if m.feature == "score"][0]).startswith("unknown score"))


class BarTests(unittest.TestCase):
    def _session(self, tss_bar_offset=0, repeats=False, anchor=4.0, warn=0, licence=None, offset_ms=0, display_ppq=None,
                 n_blocks=240):
        s = Sim()
        s.playing = True
        if licence:
            s.event("license", licence, 10)
        s.event("score-loaded", "ok", 8, 9 if repeats else 8, 8, "0123456789ab")
        s.event("settings", anchor, 1, offset_ms, 1)
        for _ in range(n_blocks):
            s.blocks(1)
            if s.block_no % 6 == 0:
                daw_bar = int(s.ppq // 4) + 1
                s.display(bar=daw_bar - 1 + tss_bar_offset, warn=warn, ppq=display_ppq)
        return s

    def test_tss_bar_matches_daw_bar_with_anchor(self):
        c = checks(analyze(self._session().text()))["2"]
        self.assertEqual(c.verdict, dawlog.OK, c.body)

    def test_tss_bar_mismatch(self):
        c = checks(analyze(self._session(tss_bar_offset=2).text()))["2"]
        self.assertEqual(c.verdict, dawlog.DIFF)

    def test_frozen_display_is_not_verified_by_its_own_ppq(self):
        # The display stays at bar 1 (display ppq 4.0 = the anchor) while the DAW plays on to bar 11.
        rows = []
        for line in self._session(display_ppq=4.0, n_blocks=3800).text().split("\n"):
            c = line.split("\t")
            if c[0] == "D":
                c[6] = "1"
            rows.append("\t".join(c))
        c = checks(analyze("\n".join(rows)))["2"]
        self.assertEqual(c.verdict, dawlog.DIFF, "\n".join(c.body))

    def test_display_ppq_shifted_by_the_offset_is_accepted(self):
        # Offset 1000 ms at 120 bpm = 2 PPQ: a display ppq 1.5 PPQ behind the host still counts, 5 PPQ behind does not.
        s = Sim()
        s.playing = True
        s.event("score-loaded", "ok", 8, 8, 8, "0123456789ab")
        s.event("settings", 0.0, 1, 1000, 1)
        for _ in range(240):
            s.blocks(1)
            if s.block_no % 6 == 0:
                s.display(bar=int((s.ppq - 1.5) // 4) + 1, ppq=s.ppq - 1.5)
        self.assertEqual(checks(analyze(s.text()))["2"].verdict, dawlog.OK)

    def test_one_bar_shift_is_review_not_a_difference(self):
        c = checks(analyze(self._session(tss_bar_offset=1).text()))["2"]
        self.assertEqual(c.verdict, dawlog.REVIEW, "\n".join(c.body))
        self.assertIn("exactly one bar", " ".join(c.body))

    @staticmethod
    def _long_session(licence, bars=40, sig=(4, 4), tss_bar=None, warn_first=False):
        """Plays `bars` bars from PPQ 0 (anchor 0). TSS holds at bar 32 (Limited) unless `tss_bar(ppq)` says otherwise."""
        s = Sim(samples=4096, bpm=240.0, sig=sig)
        s.playing = True
        if licence:
            s.event("license", licence, 10)
        s.event("score-loaded", "ok", 8, 8, 8, "0123456789ab")
        s.event("settings", 0.0, 1, 0, 1)
        bl = 4.0 * sig[0] / sig[1]
        first = True
        while s.ppq < bars * bl - bl:
            s.blocks(1)
            if s.block_no % 3 == 0:
                bar = tss_bar(s.ppq) if tss_bar else min(32, int(s.ppq // bl) + 1)
                s.display(bar=bar, ppq=s.ppq, warn=1 if (warn_first and first) else 0)
                first = False
        return s

    def test_limited_licence_rows_past_bar_32_are_skipped(self):
        # The cursor is held at the end of bar 32: Limited rows past it cannot be judged; Trial is unlimited.
        limited = checks(analyze(self._long_session("Limited").text()))["2"]
        self.assertEqual(limited.verdict, dawlog.OK, "\n".join(limited.body))
        self.assertIn("Limited licence", " ".join(limited.body))
        trial = checks(analyze(self._long_session("Trial").text()))["2"]
        self.assertEqual(trial.verdict, dawlog.DIFF, "\n".join(trial.body))
        self.assertEqual(checks(analyze(self._long_session("Pro").text()))["2"].verdict, dawlog.DIFF)

    def test_limited_rows_before_bar_32_are_still_judged(self):
        text = self._long_session("Limited", tss_bar=lambda ppq: int(ppq // 4) + 3).text()   # two bars off from the start
        self.assertEqual(checks(analyze(text))["2"].verdict, dawlog.DIFF)

    def test_trial_bars_past_32_are_judged(self):
        self.assertEqual(checks(analyze(self._session(tss_bar_offset=40, licence="Trial").text()))["2"].verdict, dawlog.DIFF)

    def test_mismatches_after_a_signature_warning_are_observed(self):
        # The DAW plays 5 bars of 3/4; the score is in 4/4. The warning is on for the first row only; the bar numbers
        # then drift apart, which must not be called a difference.
        text = self._long_session(None, bars=6, sig=(3, 4), tss_bar=lambda ppq: int(ppq // 4) + 1, warn_first=True).text()
        c = checks(analyze(text))["2"]
        self.assertEqual(c.verdict, dawlog.OBSERVED, "\n".join(c.body))
        self.assertIn("after such a warning", " ".join(c.body))
        # without the warning the same mismatches are a difference
        text = self._long_session(None, bars=12, sig=(3, 4), tss_bar=lambda ppq: int(ppq // 4) + 1).text()
        self.assertEqual(checks(analyze(text))["2"].verdict, dawlog.DIFF)

    def test_signature_warning_before_an_anchor_change_does_not_explain_later_rows(self):
        text = self._long_session(None, bars=12, sig=(3, 4), tss_bar=lambda ppq: int(ppq // 4) + 1, warn_first=True).text()
        lines = text.split("\n")
        # A new anchor event just before the last third of the rows resets the explanation.
        d_idx = [i for i, l in enumerate(lines) if l.startswith("D\t")]
        cut = d_idx[len(d_idx) * 2 // 3]
        ns = lines[cut].split("\t")[1]
        lines.insert(cut, "\t".join(["E", str(int(ns) - 1), "settings", "0.0", "1", "0", "1"]).replace("0.0", "0.001", 1))
        c = checks(analyze("\n".join(lines)))["2"]
        self.assertEqual(c.verdict, dawlog.DIFF, "\n".join(c.body))

    def test_mismatches_explained_by_the_signature_warning_are_only_observed(self):
        c = checks(analyze(self._session(tss_bar_offset=2, warn=1).text()))["2"]
        self.assertEqual(c.verdict, dawlog.OBSERVED, "\n".join(c.body))
        self.assertIn("explained", " ".join(c.body))

    def test_not_applicable_with_repeats(self):
        c = checks(analyze(self._session(repeats=True).text()))["2"]
        self.assertEqual(c.verdict, dawlog.REVIEW)
        self.assertIn("not linear", " ".join(c.body))

    def test_not_applicable_without_anchor(self):
        text = "\n".join(l for l in self._session().text().split("\n") if "\tsettings\t" not in l)
        c = checks(analyze(text))["2"]
        self.assertEqual(c.verdict, dawlog.REVIEW)
        self.assertEqual(checks(analyze(text, anchor_override=4.0))["2"].verdict, dawlog.OK)

    def test_bar_start_inconsistency(self):
        s = Sim()
        s.playing = True
        s.blocks(20)
        rows = []
        for line in s.text().split("\n"):
            c = line.split("\t")
            if c[0] == "B":
                c[7] = "100.0"
            rows.append("\t".join(c))
        self.assertEqual(checks(analyze("\n".join(rows)))["2"].verdict, dawlog.DIFF)


class TimesigTests(unittest.TestCase):
    def test_warning_observations(self):
        s = Sim()
        s.playing = True
        for i in range(300):
            s.blocks(1)
            if i == 100:
                s.sig = (3, 4)
            if i == 200:
                s.sig = (4, 4)
            if i % 10 == 0:
                warn = 1 if 130 <= i < 220 else 0
                s.display(bar=1, warn=warn)
        c = checks(analyze(s.text()))["6"]
        self.assertEqual(c.verdict, dawlog.REVIEW)
        self.assertIn("3/4", " ".join(c.body))

    def test_constant_signature_without_warning_is_only_observed(self):
        s = Sim()
        s.playing = True
        for i in range(50):
            s.blocks(1)
            s.display(bar=1)
        c = checks(analyze(s.text()))["6"]
        self.assertEqual(c.verdict, dawlog.OBSERVED)
        self.assertIn("no score signature", " ".join(c.body))

    def test_no_signature_data_is_only_observed(self):
        s = Sim()
        s.playing = True
        s.sig_known = False
        for _ in range(50):
            s.blocks(1)
            s.display(bar=1)
        self.assertEqual(checks(analyze(s.text()))["6"].verdict, dawlog.OBSERVED)


class StatusTests(unittest.TestCase):
    def test_transitions_and_time(self):
        s = Sim()
        s.playing = True
        seq = [0] * 3 + [1] * 3 + [5] * 5 + [7] * 10
        s.event("score-loaded", "ok", 8, 8, 8, "")
        for st in seq:
            s.blocks(20)
            s.display(status=st)
        a = analyze(s.text())
        c = checks(a)["8"]
        self.assertEqual(c.verdict, dawlog.OK)
        self.assertIn("3 transition(s)", c.summary)
        body = " ".join(c.body)
        self.assertIn("5 Waiting for bar 1", body)
        self.assertIn("7 Following", body)

    def test_never_following_is_a_difference(self):
        s = Sim()
        s.playing = True
        s.event("score-loaded", "ok", 8, 8, 8, "")
        for _ in range(10):
            s.blocks(20)
            s.display(status=5)
        self.assertEqual(checks(analyze(s.text()))["8"].verdict, dawlog.DIFF)

    def _status_run(self, before, after, playing_after=True):
        """D rows with the given statuses before and after the first successful score load."""
        s = Sim()
        s.playing = True
        for st in before:
            s.blocks(20)
            s.display(status=st)
        s.blocks(1)
        s.event("score-loaded", "ok", 8, 8, 8, "")
        s.playing = playing_after
        for st in after:
            s.blocks(20)
            s.display(status=st)
        return s

    def test_following_only_before_the_load_is_not_ok(self):
        c = checks(analyze(self._status_run([7] * 5, [5] * 5).text()))["8"]
        self.assertEqual(c.verdict, dawlog.DIFF, "\n".join(c.body))

    def test_rows_only_before_the_load_are_only_observed(self):
        c = checks(analyze(self._status_run([5] * 5, []).text()))["8"]
        self.assertEqual(c.verdict, dawlog.OBSERVED, "\n".join(c.body))

    def test_rows_while_stopped_do_not_count(self):
        # Following (7) shown while the DAW is stopped does not make the playing rows fine.
        s = self._status_run([], [5] * 5)
        s.playing = False
        s.blocks(5)
        for _ in range(5):
            s.blocks(20)
            s.display(status=7)
        c = checks(analyze(s.text()))["8"]
        self.assertEqual(c.verdict, dawlog.DIFF, "\n".join(c.body))
        self.assertEqual(checks(analyze(self._status_run([], [5] * 3 + [7] * 3).text()))["8"].verdict, dawlog.OK)

    def test_no_display_rows(self):
        s = Sim()
        s.blocks(5)
        self.assertEqual(checks(analyze(s.text()))["8"].verdict, dawlog.REVIEW)

    def test_display_rows_only_before_play_do_not_prove_a_difference(self):
        s = Sim()
        s.event("score-loaded", "ok", 8, 8, 8, "")
        for _ in range(5):
            s.blocks(10)
            s.display(status=5)       # stopped: waiting
        s.skip_time(0.5)
        s.playing = True
        s.blocks(200)                 # no D row while playing (editor closed)
        c = checks(analyze(s.text()))["8"]
        self.assertEqual(c.verdict, dawlog.OBSERVED, "\n".join(c.body))
        self.assertIn("no difference is claimed", " ".join(c.body))


class ExpectTests(unittest.TestCase):
    TEMPO = [{"bar": 1, "beat": 1, "bpm": 100.0, "ramp": False}, {"bar": 4, "beat": 1, "bpm": 140.0, "ramp": False},
             {"bar": 6, "beat": 3, "bpm": 80.0, "ramp": False}, {"bar": 7, "beat": 1, "bpm": 80.0, "ramp": True},
             {"bar": 9, "beat": 1, "bpm": 160.0, "ramp": False}]

    def _tempo_run(self, change_bar4=140.0, upto_bar=11, flat_ramp=False, step_ramp=False):
        s = Sim(bpm=100.0)
        s.playing = True
        while s.ppq < 4 * (upto_bar - 1):
            bar = s.ppq / 4 + 1
            if bar >= 9:
                s.bpm = 160.0
            elif bar >= 7:
                s.bpm = (80.0 if bar < 8 else 160.0) if step_ramp else 80.0 if flat_ramp else 80.0 + 80.0 * (bar - 7) / 2     # linear ramp 80 -> 160
            elif bar >= 6.5:
                s.bpm = 80.0
            elif bar >= 4:
                s.bpm = change_bar4
            else:
                s.bpm = 100.0
            s.blocks(1)
        return s

    def test_tempo_map_matches(self):
        a = analyze(self._tempo_run().text())
        c = dawlog.check_expect(a, {"tempo": self.TEMPO, "sigs": []}, 400)
        self.assertEqual(c.verdict, dawlog.OK, "\n".join(c.body))
        self.assertTrue(any(m.text.startswith("bpm ramp") for m in a.markers))

    def test_tempo_map_mismatch(self):
        a = analyze(self._tempo_run(change_bar4=130.0).text())
        c = dawlog.check_expect(a, {"tempo": self.TEMPO, "sigs": []}, 400)
        self.assertEqual(c.verdict, dawlog.DIFF)

    def test_flat_tempo_for_an_expected_ramp_is_a_difference(self):
        a = analyze(self._tempo_run(flat_ramp=True).text())
        c = dawlog.check_expect(a, {"tempo": self.TEMPO, "sigs": []}, 400)
        self.assertEqual(c.verdict, dawlog.DIFF, "\n".join(c.body))
        self.assertIn("shape does not follow the ramp", "\n".join(c.body))

    def test_step_for_an_expected_ramp_is_a_difference(self):
        a = analyze(self._tempo_run(step_ramp=True).text())
        c = dawlog.check_expect(a, {"tempo": self.TEMPO, "sigs": []}, 400)
        self.assertEqual(c.verdict, dawlog.DIFF, "\n".join(c.body))
        self.assertIn("shape does not follow the ramp", "\n".join(c.body))

    ONE = {"tempo": [{"bar": 1, "beat": 1, "bpm": 100.0, "ramp": False}], "sigs": []}

    def test_stale_block_after_a_seek_is_not_evidence(self):
        exp = {"tempo": [{"bar": 1, "beat": 1, "bpm": 100.0, "ramp": False},
                         {"bar": 4, "beat": 1, "bpm": 140.0, "ramp": False}], "sigs": []}
        s = Sim(bpm=100.0)
        s.playing = True
        while s.ppq < 12.0:
            s.blocks(1)
        s.bpm = 140.0
        while s.ppq < 20.0:
            s.blocks(1)
        s.ppq = 28.0                 # seek forward; the first block there still reports the old tempo
        s.bpm = 100.0
        s.blocks(1)
        s.bpm = 140.0
        while s.ppq < 36.0:
            s.blocks(1)
        a = analyze(s.text())
        self.assertIn("seek-forward", kinds_all(a))
        c = dawlog.check_expect(a, exp, 400)
        self.assertEqual(c.verdict, dawlog.OK, "\n".join(c.body))

    def test_parked_stopped_host_is_not_evidence(self):
        s = Sim(bpm=100.0)
        s.playing = True
        while s.ppq < 8.0:
            s.blocks(1)
        s.playing = False
        s.bpm = 60.0                 # a stopped host may report anything
        s.blocks(60)
        s.playing = True
        s.bpm = 100.0
        while s.ppq < 16.0:
            s.blocks(1)
        c = dawlog.check_expect(analyze(s.text()), self.ONE, 400)
        self.assertEqual(c.verdict, dawlog.OK, "\n".join(c.body))

    def test_only_stopped_blocks_cannot_be_judged(self):
        s = Sim(bpm=60.0)
        s.blocks(200)                # never plays; its tempo differs from the expectation
        c = dawlog.check_expect(analyze(s.text()), self.ONE, 400)
        self.assertEqual(c.verdict, dawlog.REVIEW, "\n".join(c.body))

    def test_too_few_steady_samples_are_only_observed(self):
        s = Sim(bpm=90.0)            # differs from the expected 100
        s.playing = True
        s.ppq = 0.99
        s.blocks(3)                  # only a few samples past the 1-beat margin
        a = analyze(s.text())
        c = dawlog.check_expect(a, self.ONE, 400)
        self.assertEqual(c.verdict, dawlog.OBSERVED, "\n".join(c.body))
        self.assertIn("not judged", "\n".join(c.body))

    def test_tempo_map_partially_covered_needs_review(self):
        a = analyze(self._tempo_run(upto_bar=5).text())
        c = dawlog.check_expect(a, {"tempo": self.TEMPO, "sigs": []}, 400)
        self.assertEqual(c.verdict, dawlog.REVIEW)

    def test_no_expectation_file(self):
        a = analyze(self._tempo_run(upto_bar=3).text())
        self.assertEqual(dawlog.check_expect(a, None, 10).verdict, dawlog.REVIEW)

    SIGS = [(1, 4, 4), (4, 3, 4), (5, 6, 8)]

    def _sig_run(self, actual_sigs):
        s = Sim()
        s.playing = True
        s.sig = (4, 4)
        by_bar = {b: (n, d) for b, n, d in actual_sigs}
        cur_bar, pos = 1, 0.0
        for bar in range(1, 8):
            if bar in by_bar:
                s.sig = by_bar[bar]
            bl = 4.0 * s.sig[0] / s.sig[1]
            s.ppq = pos
            while s.ppq < pos + bl - 1e-9:
                s.blocks(1)
            pos += bl
        return s

    def test_signature_map_matches_and_mismatches(self):
        exp = {"tempo": [], "sigs": self.SIGS}
        a = analyze(self._sig_run(self.SIGS).text())
        self.assertEqual(dawlog.check_expect(a, exp, 400).verdict, dawlog.OK)
        self.assertEqual(a.barmap.bar_of(a.barmap.to_ppq(5)), 5)
        wrong = analyze(self._sig_run([(1, 4, 4), (4, 3, 4), (5, 7, 8)]).text())
        self.assertEqual(dawlog.check_expect(wrong, exp, 400).verdict, dawlog.DIFF)

    def test_expectation_files_load(self):
        d = Path(__file__).resolve().parent / "expect"
        t = dawlog.load_expectations(d / "tempo-tempomap.json")
        self.assertEqual([(x["bar"], x["bpm"]) for x in t["tempo"]],
                         [(1, 100.0), (4, 140.0), (6, 80.0), (7, 80.0), (9, 160.0)])
        self.assertEqual(t["tempo"][2]["beat"], 3.0)
        self.assertTrue(t["tempo"][3]["ramp"])
        r = dawlog.load_expectations(d / "rhythm-tempomap.json")
        self.assertEqual(r["sigs"], [(1, 4, 4), (4, 3, 4), (5, 6, 8), (6, 7, 8), (7, 4, 4), (9, 2, 4), (10, 4, 4)])
        self.assertEqual(r["tempo"][0]["bpm"], 120.0)


class ExactPpqTests(unittest.TestCase):
    def test_formula_counts_are_reported(self):
        s = Sim()
        s.playing = True
        s.blocks(60)
        a = analyze(s.text())
        self.assertEqual(a.pr.formulas["start"], 59)
        self.assertIn("start 59, trapezoid 0, end 0", " ".join(checks(a)["1"].body))

    def test_ramp_with_large_blocks_uses_the_trapezoid(self):
        s = Sim(samples=2048, bpm=60.0)
        s.playing = True
        s.blocks(20)
        for i in range(100):                     # the tempo moves 2.4 BPM per block: 60 -> 300
            nxt = 60.0 + 2.4 * (i + 1)
            s.blocks(1, advance=False)
            s.ppq += s.samples / s.sr * (s.bpm + nxt) / 120.0   # the host integrates the ramp
            s.bpm = nxt
        s.blocks(20)
        a = analyze(s.text())
        self.assertEqual(kinds(a), [])
        self.assertLess(a.pr.max_err, 1e-6)
        self.assertEqual(checks(a)["1"].verdict, dawlog.OK, checks(a)["1"].body)
        # The same ramp judged at the block-start tempo alone would drift past the tolerance.
        start_only = sum(0.5 * 2.4 * (2048 / 48000.0) / 60.0 for _ in range(100))
        self.assertGreater(start_only, 2 * dawlog.DEFAULT_PPQ_TOL)

    def test_loop_wrap_with_overshoot_and_large_blocks(self):
        s = Sim(samples=4096)
        s.playing = True
        s.ppq = 8.0
        s.loop = (8.0, 12.0)
        s.seconds(20)
        a = analyze(s.text())
        wraps = [p for p in a.pr.pairs.values() if p.kind == "loop-wrap"]
        self.assertGreaterEqual(len(wraps), 8)
        self.assertEqual(kinds(a), ["loop-wrap"] * len(wraps))
        self.assertEqual(checks(a)["1"].verdict, dawlog.OK)

    def test_loop_flag_without_points_is_unclassified(self):
        s = Sim()
        s.playing = True
        s.ppq = 9.0
        s.blocks(60)
        s.ppq = 1.0
        s.blocks(60)
        rows = []
        for line in s.text().split("\n"):
            c = line.split("\t")
            if c[0] == "B":
                c[5] = str(int(c[5]) | 256)       # loop flag on, no loop points
            rows.append("\t".join(c))
        a = analyze("\n".join(rows))
        self.assertEqual(a.pr.n_unclassified, 1)
        self.assertEqual(checks(a)["1"].verdict, dawlog.REVIEW)

    def test_stalled_ppq_is_a_difference(self):
        s = Sim()
        s.playing = True
        s.blocks(40)
        s.blocks(30, advance=False)              # playing, but the position stays put
        s.blocks(40)
        a = analyze(s.text())
        self.assertEqual(a.pr.n_stalled, 30)
        c = checks(a)["1"]
        self.assertEqual(c.verdict, dawlog.DIFF)
        self.assertIn("ppq-stalled", " ".join(c.body) + c.summary + "Stalled PPQ")
        self.assertEqual(kinds(a), [])           # not a seek: no discontinuity is reported

    def test_single_outlier_block_is_review(self):
        s = Sim()
        s.playing = True
        s.blocks(100)
        s.ppq += 0.03                            # one block reports a position 0.03 PPQ ahead, then recovers
        s.blocks(1)
        s.ppq -= 0.03
        s.blocks(100)
        a = analyze(s.text())
        self.assertEqual(a.pr.n_over, 1)
        self.assertEqual(checks(a)["1"].verdict, dawlog.REVIEW)

    def test_single_stalled_pair_is_review(self):
        s = Sim()
        s.playing = True
        s.blocks(40)
        s.blocks(1, advance=False)
        s.blocks(40)
        a = analyze(s.text())
        self.assertEqual(a.pr.n_stalled, 1)
        self.assertEqual(checks(a)["1"].verdict, dawlog.REVIEW)

    @staticmethod
    def _seeky(n, every):
        s = Sim()
        s.playing = True
        for k in range(n):
            if k and k % every == 0:
                s.ppq += 10.0                 # a seek forward right before this block
            s.blocks(1)
        return s

    def test_frequent_unexplained_jumps_need_review(self):
        for every in (3, 4):
            a = analyze(self._seeky(240, every).text())
            c = checks(a)["1"]
            self.assertEqual(c.verdict, dawlog.REVIEW, f"every {every}: " + "\n".join(c.body))
            self.assertIn("unexplained jump", " ".join(c.body))

    def test_a_few_seeks_are_fine(self):
        s = Sim()
        s.playing = True
        for k in range(300):
            if k in (100, 200):
                s.ppq += 10.0
            s.blocks(1)
        c = checks(analyze(s.text()))["1"]
        self.assertEqual(c.verdict, dawlog.OK, "\n".join(c.body))

    def test_coverage_counts_compared_pairs_only(self):
        a = analyze(self._seeky(240, 2).text())     # half of the pairs are seeks or follow one
        self.assertLess(a.pr.n_steady / a.pr.n_playing, dawlog.MIN_COVERAGE)
        self.assertEqual(checks(a)["1"].verdict, dawlog.REVIEW)

    def test_few_pairs_cannot_be_verified(self):
        s = Sim()
        s.playing = True
        s.blocks(10)
        c = checks(analyze(s.text()))["1"]
        self.assertEqual(c.verdict, dawlog.REVIEW)
        self.assertIn("not verified", c.summary)

    def test_low_coverage_cannot_be_verified(self):
        s = Sim()
        s.playing = True
        s.blocks(120)
        rows = []
        for i, line in enumerate(s.text().split("\n")):
            c = line.split("\t")
            if c[0] == "B" and i % 3 == 0:
                c[5] = str(int(c[5]) | 8)         # every third block has a derived PPQ: two thirds of the pairs skip
            rows.append("\t".join(c))
        c = checks(analyze("\n".join(rows)))["1"]
        self.assertEqual(c.verdict, dawlog.REVIEW)
        self.assertIn("playing pairs", " ".join(c.body))

    def test_skip_reasons(self):
        one = checks(analyze(Sim().blocks(1).text()))["1"]
        self.assertIn("fewer than 2 blocks", one.summary)
        s = Sim()
        s.blocks(5)
        stopped = checks(analyze(s.text()))["1"]
        self.assertIn("not playing", stopped.summary)
        t = Sim()
        t.playing = True
        t.blocks(5)
        rows = []
        for line in t.text().split("\n"):
            c = line.split("\t")
            if c[0] == "B":
                c[4] = "0.0"
            rows.append("\t".join(c))
        a = analyze("\n".join(rows))
        self.assertIn("sample rate not positive", a.pr.skipped)
        self.assertNotIn("bpm not reported by host", a.pr.skipped)


class RobustnessTests(unittest.TestCase):
    def test_non_finite_values_in_rows(self):
        s = Sim()
        s.playing = True
        s.blocks(30)
        lines = s.text().split("\n")
        lines.insert(3, "B\t5\t1\t256\tnan\t135\t0\t0\t120\t4\t4\t\t\t\t\t")        # nan sample rate: malformed
        lines.insert(4, "B\t6\t2\t256\tinf\t135\t0\t0\t120\t4\t4\t\t\t\t\t")        # inf sample rate: malformed
        lines.insert(5, "B\t7\t3\t256\t48000\t135\tinf\t-inf\tnan\t4\t4\tnan\t\t\t\t")
        lines.insert(6, "D\t8\t7\t2\t1\t8\t1\t1\t1\tnan\tinf\tnan\t0\t0\t1")
        a = analyze("\n".join(lines))
        self.assertEqual(a.log.malformed, 2)
        for c in checks(a).values():
            self.assertIn(c.verdict, (dawlog.OK, dawlog.OBSERVED, dawlog.REVIEW, dawlog.DIFF))

    def test_non_finite_anchor_is_ignored(self):
        for bad in ("nan", "inf", "-inf"):
            s = Sim()
            s.playing = True
            s.event("score-loaded", "ok", 8, 8, 8, "0123456789ab")
            s.event("settings", bad, 1, 0, 1)
            for _ in range(60):
                s.blocks(1)
                s.display(bar=1)
            c = checks(analyze(s.text()))["2"]
            self.assertEqual(c.verdict, dawlog.REVIEW, bad)
            self.assertIn("anchor", " ".join(c.body))
        # An earlier finite anchor survives a later broken one.
        s = Sim()
        s.playing = True
        s.event("score-loaded", "ok", 8, 8, 8, "0123456789ab")
        s.event("settings", 0.0, 1, 0, 1)
        s.blocks(5)
        s.event("settings", "nan", 1, 0, 1)
        a = analyze(s.text())
        self.assertEqual(dawlog._anchor_at(a, s.t), 0.0)
        self.assertIsNone(dawlog._anchor_at(analyze(s.text(), anchor_override=float("inf")), s.t))

    def test_cli_rejects_non_finite_numbers(self):
        for flag, value in (("--anchor-ppq", "nan"), ("--anchor-ppq", "inf"), ("--ppq-tol", "nan"),
                            ("--disc-ppq", "-1"), ("--max-rows", "0")):
            with self.assertRaises(SystemExit) as cm, mock.patch("sys.stderr"):
                dawlog.main(["report", "x.log", flag, value])
            self.assertEqual(cm.exception.code, 2, (flag, value))

    def test_log_starting_with_display_rows_and_without_x(self):
        s = Sim()
        s.display(status=2)                      # D rows before any block, event or header
        s.display(status=2)
        s.playing = True
        s.blocks(40)
        s.display(status=7)
        text = s.text(header=False, footer=False)
        self.assertTrue(text.startswith("D\t"))
        a = analyze(text)
        cs = checks(a)
        self.assertEqual(cs["0"].verdict, dawlog.REVIEW)           # no X row
        self.assertIn("no X row", cs["0"].summary)
        self.assertEqual(len(dawlog.build_timeline(a)) >= 0, True)
        with tempfile.TemporaryDirectory() as td:
            log = Path(td) / "d-first.log"
            log.write_text(text, encoding="utf-8", newline="\n")
            self.assertIn("d-first.log", dawlog.build_report([log], {}, None))

    def test_a_failing_check_becomes_review(self):
        s = Sim()
        s.playing = True
        s.blocks(60)
        a = analyze(s.text())
        with mock.patch.object(dawlog, "check_stopped", side_effect=RuntimeError("boom")):
            lines, cs, _ = dawlog.render_log(a.log, {}, None, 50, 0.01, 0.05, None)
        by = {c.num: c for c in cs}
        self.assertEqual(by["3"].verdict, dawlog.REVIEW)
        self.assertIn("boom", by["3"].summary)
        self.assertEqual(by["1"].verdict, dawlog.OK)               # the other checks still ran
        self.assertIn("RuntimeError: boom", "\n".join(lines))

    def test_a_failing_log_does_not_abort_the_others(self):
        s = Sim()
        s.playing = True
        s.blocks(60)
        with tempfile.TemporaryDirectory() as td:
            td = Path(td)
            one, two = td / "one.log", td / "two.log"
            for f in (one, two):
                f.write_text(s.text(), encoding="utf-8", newline="\n")
            real = dawlog.Analysis.__init__
            calls = []

            def flaky(self, *args, **kw):
                calls.append(1)
                if len(calls) == 1:
                    raise RuntimeError("analysis broke")
                real(self, *args, **kw)
            with mock.patch.object(dawlog.Analysis, "__init__", flaky):
                text = dawlog.build_report([one, two], {}, None)
        self.assertIn("analysis broke", text)
        self.assertIn("## two.log", text)
        self.assertIn("### 1.", text)


class ScoreLoadedTests(unittest.TestCase):
    def test_ok_embedded_counts_as_loaded(self):
        s = Sim()
        s.playing = True
        s.event("score-loaded", "ok-embedded", 8, 8, 8, "0123456789ab")
        s.event("settings", 4.0, 1, 0, 1)
        for _ in range(240):
            s.blocks(1)
            if s.block_no % 6 == 0:
                s.display(bar=int(s.ppq // 4))
        a = analyze(s.text(), scores={"0123456789ab": "simple_44"})
        score = [m for m in a.markers if m.feature == "score"]
        self.assertEqual(score[0].new, "simple_44")
        self.assertIn("embedded", score[0].text)
        c = checks(a)
        self.assertEqual(c["2"].verdict, dawlog.OK, c["2"].body)
        self.assertEqual(c["8"].verdict, dawlog.OK)
        self.assertEqual(dawlog.build_segments(a)[-1][5], "simple_44")

    def test_failed_load_is_still_a_failure(self):
        s = Sim()
        s.playing = True
        s.event("score-loaded", "FileNotFound", "", "", "", "")
        for _ in range(10):
            s.blocks(20)
            s.display(status=5)
        a = analyze(s.text())
        self.assertTrue(str([m.new for m in a.markers if m.feature == "score"][0]).startswith("failed:"))
        self.assertEqual(checks(a)["8"].verdict, dawlog.OBSERVED)   # no score: no criterion for Following

    def test_loaded_ok_helper_and_trial_warning(self):
        self.assertTrue(dawlog.loaded_ok(dawlog.Event(1, "score-loaded", ["ok-embedded"])))
        self.assertFalse(dawlog.loaded_ok(dawlog.Event(1, "score-loaded", ["ok-embedded-x"])))
        self.assertFalse(dawlog.loaded_ok(dawlog.Event(1, "score-loaded", [])))
        s = Sim()
        s.playing = True
        s.event("license", "Trial", 5)
        s.event("score-loaded", "ok-embedded", 40, 40, 40, "")
        s.blocks(30)
        log = dawlog.parse_text(s.text())
        lines, _, _ = dawlog.render_log(log, {}, None, 50, 0.01, 0.05, None)
        self.assertIn("32-bar limit", "\n".join(lines))


class BarMapTests(unittest.TestCase):
    def _play(self, s, until, bars):
        """Plays to PPQ `until`; `bars(ppq)` gives the true DAW bar. Writes a D row every 6th block."""
        while s.ppq < until:
            s.blocks(1)
            if s.block_no % 6 == 0:
                s.display(bar=bars(s.ppq) - 1, ppq=s.ppq)

    @staticmethod
    def _bars_44_then_34(ppq):
        return int(ppq // 4) + 1 if ppq < 8 else 3 + int((ppq - 8) // 3)

    def test_signature_change_seen_during_steady_play(self):
        s = Sim()
        s.playing = True
        s.event("score-loaded", "ok", 8, 8, 8, "0123456789ab")
        s.event("settings", 4.0, 1, 0, 1)         # score bar 1 = DAW bar 2
        while s.ppq < 8.0:
            s.blocks(1)
            if s.block_no % 6 == 0:
                s.display(bar=int(s.ppq // 4), ppq=s.ppq)
        s.change_sig((3, 4), origin=8.0)
        self._play(s, 30.0, self._bars_44_then_34)
        a = analyze(s.text())
        self.assertIsNone(a.barmap_problem)
        self.assertEqual(a.barmap.bar_of(7.9), 2)
        self.assertEqual(a.barmap.bar_of(8.1), 3)
        self.assertEqual(a.barmap.bar_of(11.1), 4)
        c = checks(a)["2"]
        self.assertEqual(c.verdict, dawlog.OK, "\n".join(c.body))

    def test_change_not_seen_in_steady_play_is_review_not_a_difference(self):
        s = Sim()
        s.playing = True
        s.event("score-loaded", "ok", 8, 8, 8, "0123456789ab")
        s.event("settings", 8.0, 1, 0, 1)          # score bar 1 = DAW bar 3
        s.blocks(60)
        s.ppq = 12.0                               # seek into the 3/4 part; the host's 3/4 starts at 12 here
        s.change_sig((3, 4))
        self._play(s, 40.0, lambda ppq: 4 + int((ppq - 12.0) // 3))
        a = analyze(s.text())
        self.assertIsNotNone(a.barmap_problem)
        c = checks(a)["2"]
        self.assertEqual(c.verdict, dawlog.REVIEW, "\n".join(c.body))
        self.assertIn("bar map unreliable", " ".join(c.body))

    def test_first_observation_away_from_zero_is_review(self):
        s = Sim()
        s.playing = True
        s.ppq = 12.0
        s.change_sig((3, 4))
        s.event("score-loaded", "ok", 8, 8, 8, "0123456789ab")
        s.event("settings", 8.0, 1, 0, 1)
        self._play(s, 40.0, lambda ppq: 4 + int((ppq - 12.0) // 3))
        a = analyze(s.text())
        self.assertIn("not near 0", a.barmap_problem)
        self.assertEqual(checks(a)["2"].verdict, dawlog.REVIEW)

    def test_too_few_rows_cannot_be_verified(self):
        s = Sim()
        s.playing = True
        s.event("score-loaded", "ok", 8, 8, 8, "0123456789ab")
        s.event("settings", 0.0, 1, 0, 1)
        s.blocks(30)
        s.display(bar=1)
        s.display(bar=1)
        c = checks(analyze(s.text()))["2"]
        self.assertEqual(c.verdict, dawlog.REVIEW)
        self.assertIn("too few", " ".join(c.body))

    def test_low_share_of_eligible_rows_cannot_be_verified(self):
        s = Sim()
        s.playing = True
        s.event("score-loaded", "ok", 8, 8, 8, "0123456789ab")
        s.event("settings", 0.0, 1, 0, 1)
        for i in range(60):
            s.blocks(1)
            s.display(bar=1)
        for i in range(120):                       # many Following rows with no block within 200 ms
            s.skip_time(0.3)
            s.display(bar=1)
        c = checks(analyze(s.text()))["2"]
        self.assertEqual(c.verdict, dawlog.REVIEW)


class OfflineTests(unittest.TestCase):
    def _offline(self, missing=0, ring=0):
        s = Sim()
        s.playing = True
        s.blocks(50)
        s.offline = True
        s.wall_ns = 1_000_000
        s.blocks(100)
        if missing:
            s.block_no += missing
        s.blocks(100)
        s.offline = False
        s.wall_ns = None
        s.blocks(20)
        return checks(analyze(s.text(ring=ring)))["5"]

    def test_offline_needs_a_complete_log(self):
        self.assertEqual(self._offline().verdict, dawlog.OK)
        self.assertEqual(self._offline(missing=5).verdict, dawlog.REVIEW)
        self.assertEqual(self._offline(ring=3).verdict, dawlog.REVIEW)

    def test_offline_with_few_pairs_is_only_observed(self):
        s = Sim()
        s.offline = True
        s.wall_ns = 1_000_000
        s.blocks(8)
        self.assertEqual(checks(analyze(s.text()))["5"].verdict, dawlog.OBSERVED)


class RenderingTests(unittest.TestCase):
    def test_tables_say_how_many_rows_were_left_out(self):
        s = Sim()
        s.playing = True
        for _ in range(6):
            s.blocks(20)
            s.skip_time(1.0, advance_ppq=True)     # six gaps
        a = analyze(s.text())
        c = dawlog.check_silence(a, 2)
        self.assertIn("... 3 more", c.body)
        lines = dawlog.capped_table(["a"], [[i] for i in range(5)], 3)
        self.assertEqual(lines[-1], "... 2 more")
        self.assertEqual(dawlog.capped_table(["a"], [[1]], 3)[-1], "| 1 |")

    def test_stopped_and_bypass_tables_are_capped(self):
        s = Sim()
        s.playing = True
        for _ in range(5):
            s.blocks(10)
            s.playing = False
            s.ppq += 8.0
            s.blocks(10)
            s.ppq += 8.0
            s.blocks(10)
            s.playing = True
        a = analyze(s.text())
        c = dawlog.check_stopped(a, 2)
        self.assertIn("... 3 more", c.body)

    def test_prepare_events_are_shown(self):
        s = Sim()
        s.event("prepare", 96000, 1024, 32)
        s.event("release", 2)
        s.event("prepare", 48000, 512, 0)
        s.blocks(10)
        a = analyze(s.text())
        timeline = " ".join(t for _, _, t in dawlog.build_timeline(a))
        self.assertIn("prepare: sample rate 96000 Hz, max block 1024, calls lost to overlap 32", timeline)
        self.assertEqual(a.lifecycle, {"prepare": 2, "release": 1, "lost": 34})
        self.assertIn("calls lost to overlap", " ".join(checks(a)["0"].body))
        lines, _, _ = dawlog.render_log(a.log, {}, None, 50, 0.01, 0.05, None)
        self.assertIn("prepare x 2, release x 1, calls lost to overlap 34", "\n".join(lines))

    def test_legend_lists_the_four_verdicts(self):
        s = Sim()
        s.blocks(5)
        a = analyze(s.text())
        lines, _, _ = dawlog.render_log(a.log, {}, None, 50, 0.01, 0.05, None)
        text = "\n".join(lines)
        for label in (dawlog.OK, dawlog.OBSERVED, dawlog.REVIEW, dawlog.DIFF):
            self.assertIn(label, text)
        self.assertEqual(dawlog.OBSERVED, "観測")


class RoundFourTests(unittest.TestCase):
    def test_signature_inserted_before_a_replay_makes_the_map_unreliable(self):
        s = Sim()
        s.playing = True
        s.event("score-loaded", "ok", 10, 10, 10, "0123456789ab")
        s.event("settings", 0.0, 1, 0, 1)
        BarMapTests._play(None, s, 40.0, lambda ppq: int(ppq // 4) + 1)       # 4/4 to bar 10
        s.ppq, s.bar_origin = 0.0, 0.0
        s.blocks(1)                                                              # replay from 0
        BarMapTests._play(None, s, 12.0, lambda ppq: int(ppq // 4) + 1)
        s.change_sig((3, 4), origin=12.0)                                        # 3/4 inserted at bar 4
        BarMapTests._play(None, s, 40.0, lambda ppq: 4 + int((ppq - 12.0) // 3))
        a = analyze(s.text())
        self.assertIn("signature map changed", a.barmap_problem or "")
        c = checks(a)["2"]
        self.assertEqual(c.verdict, dawlog.REVIEW, "\n".join(c.body))

    def test_stale_tempo_after_a_stopped_seek_is_not_evidence(self):
        s = Sim(bpm=100.0)
        s.playing = True
        s.blocks(100)
        s.playing = False
        s.blocks(20)
        s.ppq = 40.0                    # seek while stopped
        s.playing = True
        s.bpm = 60.0                    # the first block still reports the old tempo
        s.blocks(1)
        s.bpm = 100.0
        s.blocks(200)
        a = analyze(s.text())
        c = dawlog.check_expect(a, ExpectTests.ONE, 400)
        self.assertNotEqual(c.verdict, dawlog.DIFF, "\n".join(c.body))

    def test_two_stray_samples_are_review_many_are_a_difference(self):
        def run(bad_blocks):
            s = Sim(bpm=100.0)
            s.playing = True
            s.blocks(300)
            s.bpm = 140.0
            s.blocks(bad_blocks)
            s.bpm = 100.0
            s.blocks(300)
            return dawlog.check_expect(analyze(s.text()), ExpectTests.ONE, 400)
        self.assertEqual(run(2).verdict, dawlog.REVIEW)
        self.assertEqual(run(60).verdict, dawlog.DIFF)

    def _bad_bar_start_run(self, n_bad, stopped=False):
        s = Sim()
        s.playing = not stopped
        s.blocks(100)
        good = s.bar_start
        s.bar_start = lambda: s.ppq + 10.0      # outside the bar
        s.blocks(n_bad)
        s.bar_start = good
        s.blocks(100)
        return checks(analyze(s.text()))["2"]

    def test_bar_start_outside_the_bar_needs_two_blocks(self):
        self.assertNotEqual(self._bad_bar_start_run(1).verdict, dawlog.DIFF)
        self.assertEqual(self._bad_bar_start_run(3).verdict, dawlog.DIFF)
        self.assertNotEqual(self._bad_bar_start_run(3, stopped=True).verdict, dawlog.DIFF)

    def test_signature_check_of_a_short_two_four_bar(self):
        exp = dawlog.load_expectations(Path(__file__).resolve().parent / "expect" / "rhythm-tempomap.json")
        s = Sim()
        s.playing = True
        pos = 0.0
        bar_sig = {b: (n, d) for b, n, d in exp["sigs"]}
        for bar in range(1, 11):
            if bar in bar_sig:
                s.sig = bar_sig[bar]
            bl = 4.0 * s.sig[0] / s.sig[1]
            s.ppq, s.bar_origin = pos, pos
            while s.ppq < pos + bl - 1e-9:
                s.blocks(1)
            pos += bl
        s.blocks(60)
        c = dawlog.check_expect(analyze(s.text()), exp, 400)
        row = [ln for ln in c.body if ln.startswith("| 9 |")]
        self.assertEqual(len(row), 1, "\n".join(c.body))
        self.assertIn("short segment", row[0])
        self.assertIn(dawlog.OK, row[0])

    def test_stopped_idle_gap_cannot_confirm_the_silence_handling(self):
        s = Sim()
        s.blocks(50)
        s.skip_time(1.3)
        s.display(status=3)
        s.skip_time(0.5)
        s.blocks(50)
        self.assertEqual(checks(analyze(s.text()))["4"].verdict, dawlog.OBSERVED)

    def test_mid_block_tempo_step_is_within_the_widened_tolerance(self):
        s = Sim(sr=44100.0, samples=4096, bpm=100.0)
        s.playing = True
        s.blocks(40)
        s.ppq += 4096 / 44100.0 * 30.0 / 60.0       # the step to 140 happened a quarter into the next block
        s.bpm = 140.0
        s.blocks(40)
        a = analyze(s.text())
        self.assertLessEqual(a.pr.max_err, a.tol)
        self.assertEqual(checks(a)["1"].verdict, dawlog.OK, "\n".join(checks(a)["1"].body))


class RoundFiveTests(unittest.TestCase):
    def test_seek_while_the_host_idled_cannot_confirm_the_silence_handling(self):
        def run(advance):
            s = Sim()
            s.playing = True
            s.ppq = 50.0
            s.blocks(50)
            s.skip_time(1.3, advance_ppq=advance)
            if not advance:
                s.ppq -= 10.0                     # play, stop, seek back, play: PPQ jumped while the host did not call
            s.display(status=3)
            s.skip_time(0.5, advance_ppq=advance)
            s.blocks(50)
            a = analyze(s.text())
            return a, checks(a)["4"]
        a, c = run(False)
        self.assertEqual([g.playing_both for g in a.gaps], [False], "\n".join(c.body))
        self.assertEqual(c.verdict, dawlog.OBSERVED, "\n".join(c.body))
        a, c = run(True)           # the DAW really kept playing through the silence
        self.assertEqual([g.playing_both for g in a.gaps], [True])
        self.assertEqual(c.verdict, dawlog.OK, "\n".join(c.body))

    @staticmethod
    def _bar_session(bad=(), seek_row=None, n_rows=352):
        """D rows every 6th block (anchor 4.0). Rows listed in `bad` show a wrong bar; at row `seek_row` the host seeks
        forward by 5 bars and the row right after the seek still shows the old bar."""
        s = Sim()
        s.playing = True
        s.event("score-loaded", "ok", 8, 8, 8, "0123456789ab")
        s.event("settings", 4.0, 1, 0, 1)
        row = 0
        while row < n_rows:
            s.blocks(1)
            if s.block_no % 6 == 0:
                bar = int(s.ppq // 4)
                if row == seek_row:
                    s.ppq += 20.0
                    s.blocks(1)
                    s.display(bar=bar, ppq=s.ppq)       # stale: the editor has not caught up yet
                    row += 1
                    continue
                s.display(bar=bar + (7 if row in bad else 0), ppq=s.ppq)
                row += 1
        return s

    def test_one_stale_row_right_after_a_seek_is_not_a_difference(self):
        c = checks(analyze(self._bar_session(seek_row=100).text()))["2"]
        self.assertNotEqual(c.verdict, dawlog.DIFF, "\n".join(c.body))
        self.assertEqual(c.verdict, dawlog.OK, "\n".join(c.body))
        self.assertIn("after a seek", " ".join(c.body))

    def test_a_bar_difference_needs_two_rows_and_a_share(self):
        self.assertEqual(checks(analyze(self._bar_session(bad={150}).text()))["2"].verdict, dawlog.REVIEW)
        self.assertEqual(checks(analyze(self._bar_session(bad={150, 200}).text()))["2"].verdict, dawlog.REVIEW)
        c = checks(analyze(self._bar_session(bad=set(range(100, 125))).text()))["2"]
        self.assertEqual(c.verdict, dawlog.DIFF, "\n".join(c.body))

    def test_rows_before_an_unreliable_bar_map_are_still_judged(self):
        def run(early_bad):
            s = Sim()
            s.playing = True
            s.event("score-loaded", "ok", 8, 8, 8, "0123456789ab")
            s.event("settings", 0.0, 1, 0, 1)
            row = 0
            while s.ppq < 80.0:                     # 20 bars of 4/4
                s.blocks(1)
                if s.block_no % 6 == 0:
                    s.display(bar=int(s.ppq // 4) + 1 + (3 if early_bad and 300 <= row < 400 else 0), ppq=s.ppq)
                    row += 1
            s.playing = False
            s.blocks(5)
            s.change_sig((3, 4), origin=80.0)       # the meter changes while stopped: its bar position is unknown
            s.blocks(5)
            s.playing = True
            while s.ppq < 104.0:
                s.blocks(1)
                if s.block_no % 6 == 0:
                    s.display(bar=21 + int((s.ppq - 80.0) // 3), ppq=s.ppq)
            return analyze(s.text())
        a = run(False)
        self.assertIsNotNone(a.barmap_problem)
        c = checks(a)["2"]
        self.assertEqual(c.verdict, dawlog.OK, "\n".join(c.body))
        self.assertIn("excluded", " ".join(c.body))
        c = checks(run(True))["2"]
        self.assertEqual(c.verdict, dawlog.DIFF, "\n".join(c.body))

    def test_a_single_jitter_pair_is_review_two_are_a_difference(self):
        def run(n_jumps):
            s = Sim()
            s.playing = True
            for _ in range(n_jumps):
                s.blocks(100)
                s.ppq += 0.03                       # above the tolerance, below the discontinuity threshold
            s.blocks(100)
            return checks(analyze(s.text()))["1"]
        self.assertEqual(run(1).verdict, dawlog.REVIEW)
        self.assertEqual(run(2).verdict, dawlog.DIFF)

    def test_the_gap_limit_scales_with_the_block_length(self):
        def gaps(wall_ms):
            s = Sim(sr=44100.0, samples=8192)       # a 186 ms block
            s.playing = True
            s.wall_ns = wall_ms * 1_000_000
            s.blocks(50)
            return analyze(s.text()).gaps
        self.assertEqual(gaps(300), [])             # 300 ms between blocks is normal for 186 ms blocks
        self.assertEqual(len(gaps(600)), 49)


class ReportTests(unittest.TestCase):
    def test_cli_end_to_end(self):
        s = Sim()
        s.playing = True
        s.event("score-loaded", "ok", 8, 8, 8, "0123456789ab")
        s.event("license", "Trial", 12)
        s.event("settings", 0.0, 1, 0, 1)
        for i in range(400):
            s.blocks(1)
            if i % 20 == 0:
                s.display(bar=int(s.ppq // 4) + 1)
        with tempfile.TemporaryDirectory() as td:
            td = Path(td)
            log = td / "tss-test.log"
            log.write_text(s.text(), encoding="utf-8", newline="\n")
            scores = td / "scores.json"
            scores.write_text(json.dumps({"0123456789ab": "simple_44"}), encoding="utf-8")
            out = td / "report.md"
            rc = dawlog.main(["report", str(log), "-o", str(out), "--scores", str(scores)])
            self.assertEqual(rc, 0)
            text = out.read_text(encoding="utf-8")
            for needle in ("simple_44", dawlog.OK, "セグメント", "タイムライン", "REAPER x64", "Trial"):
                self.assertIn(needle, text)
            self.assertEqual(dawlog.main(["report", str(td / "missing.log")]), 2)


if __name__ == "__main__":
    unittest.main()
