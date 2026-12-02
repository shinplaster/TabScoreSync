-- SPDX-License-Identifier: AGPL-3.0-or-later
-- Copyright (C) 2026 Shin-plaster
--@project tempo=40 sig=4/4
-- Extreme tempi: 40 BPM (bar = 6 s) for 2 bars, then 240 BPM (bar = 1 s) for 8 bars. The tempo is changed while
-- stopped through SetCurrentBPM; the CSV records the change time (action set_project_tempo).
local dir = (debug.getinfo(1, "S").source:match("^@(.*)[/\\][^/\\]*$")) or "."
local H = dofile((os.getenv("TSS_HARNESS_LIB") or (dir .. "/../lib")) .. "/harness.lua")

local model = {
  description = "40 BPM bars 1-2, then project tempo 240 (while stopped), bars 1-8",
  tempo_map = { { bar = 1, beat = 1, bpm = 40, num = 4, den = 4, from_project = true } },
  phases = {
    { name = "slow", bpm = 40, from_bar = 1, to_bar = 3 },
    { name = "fast", bpm = 240, from_bar = 1, to_bar = 9 },
  },
}

H.run_scene{ name = "tempo_extremes", model = model, body = function()
  H.apply_tempo_map(model.tempo_map)
  local tr = H.get_track(1)
  H.add_tss(tr)
  H.wait(2.0)
  H.seek_bar(1, 1)
  H.wait(0.5)
  H.play()
  H.wait_bar(3, 1, 30)
  H.stop()
  H.wait(1.5)
  H.set_project_tempo(240)
  H.wait(1.0)
  H.seek_bar(1, 1)
  H.wait(0.5)
  H.play()
  H.wait_bar(9, 1, 30)
  H.stop()
  H.wait(2.0)
end }
