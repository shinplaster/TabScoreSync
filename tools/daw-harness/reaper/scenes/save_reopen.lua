-- SPDX-License-Identifier: AGPL-3.0-or-later
-- Copyright (C) 2026 Shin-plaster
--@project tempo=120 sig=4/4
-- Phase 1 of save/reopen: play briefly with TSS, save the project and quit. Run-ReaperScenes.ps1 then relaunches
-- the saved project with save_reopen.phase2.lua (phase 2).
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
  description = "phase 1: TSS on track, play bars 1-3, save, quit",
  tempo_map = { { bar = 1, beat = 1, bpm = 120, num = 4, den = 4, from_project = true } },
  plays = { { name = "phase1", from_bar = 1, to_bar = 3 } },
}

H.run_scene{ name = "save_reopen", model = model, body = function()
  H.apply_tempo_map(model.tempo_map)
  local tr = H.get_track(1)
  H.add_tss(tr)
  H.wait(2.0)
  H.seek_bar(1, 1)
  H.wait(0.5)
  H.play()
  H.wait_bar(3, 1, 20)
  H.stop()
  H.wait(1.0)
  H.save_project()
  H.wait(1.0)
end }
