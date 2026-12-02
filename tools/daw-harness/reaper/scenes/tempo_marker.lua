-- SPDX-License-Identifier: AGPL-3.0-or-later
-- Copyright (C) 2026 Shin-plaster
--@project tempo=100 sig=4/4
-- Tempo change 100 -> 140 at bar 3 (marker), played through, then looped across the change.
local dir = (debug.getinfo(1, "S").source:match("^@(.*)[/\\][^/\\]*$")) or "."
local okLib, H = pcall(dofile, (os.getenv("TSS_HARNESS_LIB") or (dir .. "/../lib")) .. "/harness.lua")
if not okLib then
  -- The library did not load: leave a fatal marker for the runner (only when a config path is known) and return
  -- without touching the project or REAPER (this may not be the test copy's REAPER).
  local cp = os.getenv("TSS_HARNESS_CONFIG")
  if cp and cp ~= "" then
    local f = io.open(cp .. ".fatal.txt", "wb")
    if f then f:write("harness library failed to load: " .. tostring(H) .. "\n") f:close() end
  end
  return
end

local model = {
  description = "100 BPM, 140 BPM from bar 3; play 1-5; loop bars 2-3 across the change x3",
  tempo_map = {
    { bar = 1, beat = 1, bpm = 100, num = 4, den = 4, from_project = true },
    { bar = 3, beat = 1, bpm = 140, num = 4, den = 4, linear = false },
  },
  plays = { { name = "through", from_bar = 1, to_bar = 6 } },
  loops = { { name = "across_change", start_bar = 2, start_beat = 1, end_bar = 4, end_beat = 1, wraps = 3 } },
}

H.run_scene{ name = "tempo_marker", model = model, body = function()
  H.apply_tempo_map(model.tempo_map)
  local tr = H.get_track(1)
  H.add_tss(tr)
  H.wait(2.0)
  H.seek_bar(1, 1)
  H.wait(0.5)
  H.play()
  H.wait_bar(6, 1, 40)
  H.stop()
  H.wait(1.5)
  local lp = model.loops[1]
  H.set_loop(lp.start_bar, lp.start_beat, lp.end_bar, lp.end_beat)
  H.set_repeat(true)
  H.seek_bar(lp.start_bar, lp.start_beat)
  H.wait(0.5)
  H.reset_wraps()
  H.play()
  H.wait_wraps(lp.wraps, 60)
  H.wait(1.0)
  H.stop()
  H.set_repeat(false)
  H.wait(2.0)
end }
