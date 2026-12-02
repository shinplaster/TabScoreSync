-- SPDX-License-Identifier: AGPL-3.0-or-later
-- Copyright (C) 2026 Shin-plaster
--@project tempo=120 sig=4/4
-- Realtime play of bar 1 (self-check, proves TSS logs), then an offline (full-speed) render of bars 1-4 (range
-- [1,5)) with TSS on the track, then a short realtime play of bars 1-2 to see recovery.
-- The rendered WAV is written to <OutDir>/offline_render/render/. TSS log flag 4096 (isNonRealtime) tells whether
-- REAPER really rendered offline. The scene blocks (no CSV samples) while the render runs.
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
  description = "realtime play bar 1 (to bar 2); offline render of bars 1-4 (custom bounds [1,5)); realtime play bars 1-2 (to bar 3)",
  tempo_map = { { bar = 1, beat = 1, bpm = 120, num = 4, den = 4, from_project = true } },
  render = { start_bar = 1, end_bar = 5 },
  plays = {
    { name = "before_render", from_bar = 1, to_bar = 2, realtime = true },
    { name = "after_render", from_bar = 1, to_bar = 3, realtime = true },
  },
}

H.run_scene{ name = "offline_render", model = model, body = function()
  H.apply_tempo_map(model.tempo_map)
  local tr = H.get_track(1)
  H.add_tss(tr)
  H.wait(2.0)
  -- One bar of realtime playback first: proves (self-check) that the TSS log works before the render starts.
  H.seek_bar(1, 1)
  H.wait(0.5)
  H.play()
  H.wait_bar(model.plays[1].to_bar, 1, 20)
  H.stop()
  H.wait(1.0)
  H.render_offline(model.render.start_bar, model.render.end_bar, "offline_render")
  H.wait(3.0)
  H.seek_bar(1, 1)
  H.wait(0.5)
  H.play()
  H.wait_bar(model.plays[2].to_bar, 1, 20)
  H.stop()
  H.wait(2.0)
end }
