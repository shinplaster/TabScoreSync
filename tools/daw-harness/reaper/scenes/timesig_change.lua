-- SPDX-License-Identifier: AGPL-3.0-or-later
-- Copyright (C) 2026 Shin-plaster
--@project tempo=120 sig=4/4
-- Mid-project time signature change: 4/4, bar 3 = 3/4, bar 4 back to 4/4 (tempo stays 120).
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
  description = "4/4; bar 3 is 3/4; from bar 4 4/4; play bars 1-7",
  tempo_map = {
    { bar = 1, beat = 1, bpm = 120, num = 4, den = 4, from_project = true },
    { bar = 3, beat = 1, bpm = 120, num = 3, den = 4, linear = false },
    { bar = 4, beat = 1, bpm = 120, num = 4, den = 4, linear = false },
  },
  plays = { { name = "through", from_bar = 1, to_bar = 7 } },
}

H.run_scene{ name = "timesig_change", model = model, body = function()
  H.apply_tempo_map(model.tempo_map)
  local tr = H.get_track(1)
  H.add_tss(tr)
  H.wait(2.0)
  H.seek_bar(1, 1)
  H.wait(0.5)
  H.play()
  H.wait_bar(7, 1, 40)
  H.stop()
  H.wait(2.0)
end }
