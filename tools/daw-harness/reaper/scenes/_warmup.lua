-- SPDX-License-Identifier: AGPL-3.0-or-later
-- Copyright (C) 2026 Shin-plaster
--@project tempo=120 sig=4/4
-- Not part of "all". Plugin scan check for the first run: inserts TSS, waits a few seconds, quits. Useful to
-- let REAPER scan the isolated plugin folder and to check that the diagnostic log appears without playing.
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

local model = { description = "warm-up: insert TSS, wait 6 s, quit" }

H.run_scene{ name = "_warmup", model = model, body = function()
  local tr = H.get_track(1)
  H.add_tss(tr)
  H.wait(6.0)
  H.expect_logs(1, 20)
end }
