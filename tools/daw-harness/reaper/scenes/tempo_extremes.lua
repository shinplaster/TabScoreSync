-- SPDX-License-Identifier: AGPL-3.0-or-later
-- Copyright (C) 2026 Shin-plaster
--@project tempo=40 sig=4/4
-- Extreme tempi: 40 BPM (bar = 6 s) for 2 bars, then 240 BPM (bar = 1 s) for 8 bars. The tempo is changed while
-- stopped through SetCurrentBPM; the CSV records the change time (action set_project_tempo).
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
  description = "40 BPM bars 1-2, then project tempo 240 (change applied while stopped), bars 1-8",
  tempo_map = { { bar = 1, beat = 1, bpm = 40, num = 4, den = 4, from_project = true } },
  -- Changes that are not tempo-map markers: applied by H.apply_tempo_change in order; "plays" after the change
  -- (here the "fast" play) use the new tempo for the whole play.
  tempo_changes = { { name = "to_fast", project_bpm = 240, while_stopped = true } },
  plays = {
    { name = "slow", bpm = 40, from_bar = 1, to_bar = 3 },
    { name = "fast", bpm = 240, after_change = "to_fast", from_bar = 1, to_bar = 9 },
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
  H.wait_bar(model.plays[1].to_bar, 1, 30)
  H.stop()
  H.wait(1.5)
  H.apply_tempo_change(model.tempo_changes[1])
  H.wait(1.0)
  H.seek_bar(1, 1)
  H.wait(0.5)
  H.play()
  H.wait_bar(model.plays[2].to_bar, 1, 30)
  H.stop()
  H.wait(2.0)
end }
