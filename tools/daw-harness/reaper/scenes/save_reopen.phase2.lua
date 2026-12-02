-- SPDX-License-Identifier: AGPL-3.0-or-later
-- Copyright (C) 2026 Shin-plaster
-- Phase 2 of save/reopen: the saved project is opened again; the TSS instance (with its restored state) must be
-- present on track 1 and must follow 4 bars. The scene name is the same as in phase 1; the config selects phase 2.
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
  description = "phase 2: reopened project, TSS restored on track 1, play bars 1-5",
  tempo_map = { { bar = 1, beat = 1, bpm = 120, num = 4, den = 4, from_project = true } },
  plays = { { name = "phase2", from_bar = 1, to_bar = 5 } },
}

H.run_scene{ name = "save_reopen", model = model, body = function()
  H.apply_tempo_map(model.tempo_map)
  local tr = H.get_track(1)
  local fx = H.find_tss(tr)
  if fx < 0 then H.abort("TSS was not restored from the saved project (no TabScoreSync FX on track 1)") end
  H.show_tss(tr, fx)
  H.wait(2.0)
  H.seek_bar(1, 1)
  H.wait(0.5)
  H.play()
  H.wait_bar(5, 1, 30)
  H.stop()
  H.wait(2.0)
end }
