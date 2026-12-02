-- SPDX-License-Identifier: AGPL-3.0-or-later
-- Copyright (C) 2026 Shin-plaster
--@project tempo=120 sig=4/4
-- Loops: (1) bars 3-4 (loop 3.1 -> 5.1), (2) mid-bar loop 3.3 -> 5.2, three wraps each, then repeat off and play
-- across the old loop end. Wraps are counted from REAPER's own position decreases (auxiliary), the analyser should
-- use the TSS log.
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
  description = "loop 3.1-5.1 x3, mid-bar loop 3.3-5.2 x3, repeat off, play 4.1 -> 7.1",
  tempo_map = { { bar = 1, beat = 1, bpm = 120, num = 4, den = 4, from_project = true } },
  loops = {
    { name = "bars", start_bar = 3, start_beat = 1, end_bar = 5, end_beat = 1, wraps = 3 },
    { name = "midbar", start_bar = 3, start_beat = 3, end_bar = 5, end_beat = 2, wraps = 3 },
  },
  plays = { { name = "repeat_off", from_bar = 4, to_bar = 7, repeat_on = false } },
}

H.run_scene{ name = "loop_bars", model = model, body = function()
  H.apply_tempo_map(model.tempo_map)
  local tr = H.get_track(1)
  H.add_tss(tr)
  H.wait(2.0)
  for _, lp in ipairs(model.loops) do
    H.set_loop(lp.start_bar, lp.start_beat, lp.end_bar, lp.end_beat)
    H.set_repeat(true)
    H.seek_bar(lp.start_bar, lp.start_beat)
    H.wait(0.5)
    H.reset_wraps()
    H.play()
    H.wait_wraps(lp.wraps, 60)
    H.wait(1.0)
    H.stop()
    H.wait(1.5)
  end
  H.set_repeat(false)
  H.seek_bar(4, 1)
  H.wait(0.5)
  H.play()
  H.wait_bar(7, 1, 30)
  H.stop()
  H.wait(2.0)
end }
