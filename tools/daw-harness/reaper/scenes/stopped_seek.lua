-- SPDX-License-Identifier: AGPL-3.0-or-later
-- Copyright (C) 2026 Shin-plaster
--@project tempo=120 sig=4/4
-- Seeks while stopped (does the host call the plugin and send the new PPQ?), then plays from the new position.
local dir = (debug.getinfo(1, "S").source:match("^@(.*)[/\\][^/\\]*$")) or "."
local H = dofile((os.getenv("TSS_HARNESS_LIB") or (dir .. "/../lib")) .. "/harness.lua")

local model = {
  description = "stopped: seek to bar 5, wait, seek to bar 5 beat 3, wait, play 2 bars, stop",
  tempo_map = { { bar = 1, beat = 1, bpm = 120, num = 4, den = 4, from_project = true } },
  seeks = {
    { name = "stopped_to_bar5", bar = 5, beat = 1, while_playing = false },
    { name = "stopped_to_bar5_beat3", bar = 5, beat = 3, while_playing = false },
  },
  plays = { { name = "from_bar5_beat3", from_bar = 5, from_beat = 3, to_bar = 7 } },
}

H.run_scene{ name = "stopped_seek", model = model, body = function()
  H.apply_tempo_map(model.tempo_map)
  local tr = H.get_track(1)
  H.add_tss(tr)
  H.wait(2.0)
  H.seek_bar(5, 1)
  H.wait(3.0)
  H.seek_bar(5, 3)
  H.wait(2.0)
  H.play()
  H.wait_bar(7, 1, 30)
  H.stop()
  H.wait(2.0)
end }
