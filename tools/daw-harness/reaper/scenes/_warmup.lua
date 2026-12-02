-- SPDX-License-Identifier: AGPL-3.0-or-later
-- Copyright (C) 2026 Shin-plaster
--@project tempo=120 sig=4/4
-- Not part of "all". Plugin scan check for the first run: inserts TSS, waits a few seconds, quits. Useful to
-- let REAPER scan the isolated plugin folder and to check that the diagnostic log appears without playing.
local dir = (debug.getinfo(1, "S").source:match("^@(.*)[/\\][^/\\]*$")) or "."
local H = dofile((os.getenv("TSS_HARNESS_LIB") or (dir .. "/../lib")) .. "/harness.lua")

local model = { description = "warm-up: insert TSS, wait 6 s, quit" }

H.run_scene{ name = "_warmup", model = model, body = function()
  local tr = H.get_track(1)
  H.add_tss(tr)
  H.wait(6.0)
  H.expect_logs(1, 20)
end }
