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

    def bar_start(self):
        bl = 4.0 * self.sig[0] / self.sig[1]
        return (self.ppq // bl) * bl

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
        text = s.text().replace("\t247\t", "\t247\t")   # no-op safeguard for readability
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
        s.blocks(100)
        s.playing = True
        s.blocks(50)
        a = analyze(s.text())
        c = checks(a)["3"]
        self.assertEqual(c.verdict, dawlog.OK)
        self.assertIn("Blocks keep arriving while stopped", " ".join(c.body))
        self.assertIn("PPQ changes while stopped (stopped seek): 1", " ".join(c.body))
        self.assertEqual([m.text for m in a.markers if m.feature == "playing"], ["play", "stop", "play"][1:] + [])\
            if False else None
        self.assertEqual([m.text for m in a.markers if m.feature == "playing"], ["stop", "play"])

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
        c = checks(a)["4"]
        self.assertEqual(c.verdict, dawlog.OK)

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
        self.assertEqual(c.verdict, dawlog.OK)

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
    def _session(self, tss_bar_offset=0, repeats=False, anchor=4.0, warn=0):
        s = Sim()
        s.playing = True
        s.event("score-loaded", "ok", 8, 9 if repeats else 8, 8, "0123456789ab")
        s.event("settings", anchor, 1, 0, 1)
        for _ in range(240):
            s.blocks(1)
            if s.block_no % 6 == 0:
                daw_bar = int(s.ppq // 4) + 1
                s.display(bar=daw_bar - 1 + tss_bar_offset, warn=warn)
        return s

    def test_tss_bar_matches_daw_bar_with_anchor(self):
        c = checks(analyze(self._session().text()))["2"]
        self.assertEqual(c.verdict, dawlog.OK, c.body)

    def test_tss_bar_mismatch(self):
        c = checks(analyze(self._session(tss_bar_offset=1).text()))["2"]
        self.assertEqual(c.verdict, dawlog.DIFF)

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

    def test_constant_signature_without_warning_is_ok(self):
        s = Sim()
        s.playing = True
        for i in range(50):
            s.blocks(1)
            s.display(bar=1)
        self.assertEqual(checks(analyze(s.text()))["6"].verdict, dawlog.OK)


class StatusTests(unittest.TestCase):
    def test_transitions_and_time(self):
        s = Sim()
        s.playing = True
        seq = [0] * 3 + [1] * 3 + [5] * 5 + [7] * 10
        for st in seq:
            s.blocks(20)
            s.display(status=st)
        s.event("score-loaded", "ok", 8, 8, 8, "")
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

    def test_no_display_rows(self):
        s = Sim()
        s.blocks(5)
        self.assertEqual(checks(analyze(s.text()))["8"].verdict, dawlog.REVIEW)


class ExpectTests(unittest.TestCase):
    TEMPO = [{"bar": 1, "beat": 1, "bpm": 100.0, "ramp": False}, {"bar": 4, "beat": 1, "bpm": 140.0, "ramp": False},
             {"bar": 6, "beat": 3, "bpm": 80.0, "ramp": False}, {"bar": 7, "beat": 1, "bpm": 80.0, "ramp": True},
             {"bar": 9, "beat": 1, "bpm": 160.0, "ramp": False}]

    def _tempo_run(self, change_bar4=140.0, upto_bar=11):
        s = Sim(bpm=100.0)
        s.playing = True
        while s.ppq < 4 * (upto_bar - 1):
            bar = s.ppq / 4 + 1
            if bar >= 9:
                s.bpm = 160.0
            elif bar >= 7:
                s.bpm = 80.0 + 80.0 * (bar - 7) / 2     # linear ramp 80 -> 160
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
