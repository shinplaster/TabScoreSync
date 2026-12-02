-- SPDX-License-Identifier: AGPL-3.0-or-later
-- Copyright (C) 2026 Shin-plaster
--@project tempo=120 sig=4/4
-- Bypass TSS (processBlockBypassed path), then un-bypass, then mute the track, then unmute, while playing.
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
  description = "play from bar 1 to the start of bar 10 (bars 1-9); bypass TSS from the start of bar 3 to the start of bar 5 (bars 3-4); mute the track from the start of bar 7 to the start of bar 9 (bars 7-8)",
  tempo_map = { { bar = 1, beat = 1, bpm = 120, num = 4, den = 4, from_project = true } },
  events = { bypass_on_bar = 3, bypass_off_bar = 5, mute_on_bar = 7, mute_off_bar = 9, end_bar = 10 },
}

H.run_scene{ name = "bypass_mute", model = model, body = function()
  local E = model.events
  H.apply_tempo_map(model.tempo_map)
  local tr = H.get_track(1)
  local fx = H.add_tss(tr)
  H.wait(2.0)
  H.seek_bar(1, 1)
  H.wait(0.5)
  H.play()
  H.wait_bar(E.bypass_on_bar, 1, 30)
  H.set_bypass(tr, fx, true)
  H.wait_bar(E.bypass_off_bar, 1, 30)
  H.set_bypass(tr, fx, false)
  H.wait_bar(E.mute_on_bar, 1, 30)
  H.set_mute(tr, true)
  H.wait_bar(E.mute_off_bar, 1, 30)
  H.set_mute(tr, false)
  H.wait_bar(E.end_bar, 1, 30)
  H.stop()
  H.wait(2.0)
end }
