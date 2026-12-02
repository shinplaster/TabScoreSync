-- SPDX-License-Identifier: AGPL-3.0-or-later
-- Copyright (C) 2026 Shin-plaster
--@project tempo=120 sig=3/4
-- A 3/4 project (a 4/4 score open in TSS would show the time-signature mismatch warning; the B rows record the
-- host's signature regardless). 1 bar = 1.5 s.
local dir = (debug.getinfo(1, "S").source:match("^@(.*)[/\\][^/\\]*$")) or "."
local H = dofile((os.getenv("TSS_HARNESS_LIB") or (dir .. "/../lib")) .. "/harness.lua")

local model = {
  description = "3/4 project at 120 BPM, play 8 bars",
  tempo_map = { { bar = 1, beat = 1, bpm = 120, num = 3, den = 4, from_project = true } },
  plays = { { name = "main", from_bar = 1, to_bar = 9 } },
}

H.run_scene{ name = "timesig_mismatch", model = model, body = function()
  H.apply_tempo_map(model.tempo_map)
  local tr = H.get_track(1)
  H.add_tss(tr)
  H.wait(2.0)
  H.seek_bar(1, 1)
  H.wait(0.5)
  H.play()
  H.wait_bar(9, 1, 40)
  H.stop()
  H.wait(2.0)
end }
