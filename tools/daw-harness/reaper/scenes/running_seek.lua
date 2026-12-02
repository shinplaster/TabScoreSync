-- SPDX-License-Identifier: AGPL-3.0-or-later
-- Copyright (C) 2026 Shin-plaster
--@project tempo=120 sig=4/4
-- Seeks while playing (jump back to bar 2, then Home = go to project start), then stops.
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
  description = "play from bar 1; at bar 3 jump to bar 2 while playing; at bar 4 press Home while playing; stop",
  tempo_map = { { bar = 1, beat = 1, bpm = 120, num = 4, den = 4, from_project = true } },
  seeks = {
    { name = "running_to_bar2", bar = 2, beat = 1, while_playing = true, after_bar = 3 },
    { name = "running_home", bar = 1, beat = 1, while_playing = true, after_bar = 4, via = "CSurf_GoStart" },
  },
}

H.run_scene{ name = "running_seek", model = model, body = function()
  H.apply_tempo_map(model.tempo_map)
  local tr = H.get_track(1)
  H.add_tss(tr)
  H.wait(2.0)
  H.seek_bar(1, 1)
  H.wait(0.5)
  H.play()
  H.wait_bar(3, 1, 30)
  H.seek_bar(2, 1)          -- while playing
  H.wait(0.5)
  H.wait_bar(4, 1, 30)
  H.home()                  -- while playing
  H.wait(5.0)
  H.stop()
  H.wait(2.0)
end }
