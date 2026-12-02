-- SPDX-License-Identifier: AGPL-3.0-or-later
-- Copyright (C) 2026 Shin-plaster
--@project tempo=100 sig=4/4
-- Linear tempo ramp: the marker at bar 3 (100 BPM) has "gradually transition to next marker" set, the marker at
-- bar 5 is 160 BPM. The expected PPQ(t) must be integrated over the ramp by the analyser (see model.tempo_map).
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
  description = "100 BPM; linear ramp 100 -> 160 between bar 3 and bar 5; play bars 1-7",
  tempo_map = {
    { bar = 1, beat = 1, bpm = 100, num = 4, den = 4, from_project = true },
    { bar = 3, beat = 1, bpm = 100, num = 4, den = 4, linear = true },
    { bar = 5, beat = 1, bpm = 160, num = 4, den = 4, linear = false },
  },
  plays = { { name = "through", from_bar = 1, to_bar = 7 } },
}

H.run_scene{ name = "tempo_ramp", model = model, body = function()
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
