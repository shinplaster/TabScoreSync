-- SPDX-License-Identifier: AGPL-3.0-or-later
-- Copyright (C) 2026 Shin-plaster
--@project tempo=120 sig=4/4
-- Removes one of two TSS instances while playing; the other must keep logging and REAPER must not crash.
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
  description = "two TSS instances; play; delete the one on track 2 at bar 3; play on until bar 6",
  tempo_map = { { bar = 1, beat = 1, bpm = 120, num = 4, den = 4, from_project = true } },
  events = { delete_bar = 3, end_bar = 6 },
  expected_logs = 2,
}

H.run_scene{ name = "remove_fx_while_playing", model = model, body = function()
  local E = model.events
  H.apply_tempo_map(model.tempo_map)
  local tr1 = H.get_track(1)
  local tr2 = H.add_track("tss2")
  H.add_tss(tr1)
  local fx2 = H.add_tss(tr2)
  H.wait(2.0)
  H.seek_bar(1, 1)
  H.wait(0.5)
  H.play()
  H.wait_bar(E.delete_bar, 1, 30)
  H.delete_fx(tr2, fx2)
  H.wait_bar(E.end_bar, 1, 30)
  H.stop()
  H.wait(2.0)
end }
