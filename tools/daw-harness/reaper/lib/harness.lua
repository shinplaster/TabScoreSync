-- SPDX-License-Identifier: AGPL-3.0-or-later
-- Copyright (C) 2026 Shin-plaster
--
-- REAPER ReaScript helper library for the TabScoreSync unattended DAW harness (plain Lua 5.4).
-- See tools/daw-harness/reaper/README.md. It is loaded by every scene script (scenes/*.lua).
--
-- Model of operation
--   * A scene calls H.run_scene{ name=, model=, body= }. The body runs inside a coroutine that is resumed from a
--     reaper.defer() loop (about 30 Hz). H.wait*() functions yield, so the body reads like a straight script.
--   * Every action and every ~30 Hz tick is written to a CSV (see COLS) together with REAPER's own position
--     (GetPlayPosition2, TimeMap2_timeToBeats, TimeMap_GetMeasureInfo). The scene's expected model (tempo map,
--     loops, seeks) is written to <scene>.model.json and as one "model" CSV row, so the analyser can compute the
--     expected PPQ without trusting REAPER's numbers. REAPER's numbers are only an auxiliary cross-check.
--   * The runner (Run-ReaperScenes.ps1) passes everything through a Lua config file named by the environment
--     variable TSS_HARNESS_CONFIG. The scene ends by writing a done marker (atomic rename) and quitting REAPER.
--
-- Everything marked "UNVERIFIED" is an assumption about REAPER that the first real run must check.

local r = reaper
local H = {}

---------------------------------------------------------------------------------------------------------------
-- State
---------------------------------------------------------------------------------------------------------------
local cfg = nil           -- config table from Run-ReaperScenes.ps1
local csv = nil           -- open CSV file handle
local S = {
  t0 = 0,                 -- time_precise() at scene start
  rows = 0,
  warnings = 0,
  finished = false,
  verified = false,       -- true only after the config is present AND the running REAPER uses the test copy's ini
  no_save = false,        -- true after the audio device failed the allow-list: nothing may be saved any more
  last_sample = -1,
  last_flush = 0,
  last_pos = nil,
  ignore_decrease_until = 0,
  wraps = 0,
  tss_instances = 0,      -- TSS instances this scene inserted (or found after a reopen)
  logs_checked = 0,       -- instance count for which the log self-check already passed
  logs_before = {},       -- set of tss-*.log names present before REAPER started (listed by the runner, cfg.logs_before)
  co = nil,
  wake_at = 0,
  pred = nil,
  pred_ok = false,
  deadline = 0,
  pred_label = "",
  actions = {},           -- cache for action id lookups
  model = nil,
}

local COLS = {
  "t_abs", "t_rel", "kind", "name", "arg",
  "play_state", "play_pos", "play_pos_comp", "edit_cursor", "qn",
  "measure0", "beat_in_measure", "full_beats", "sig_num", "sig_den",
  "measure_qn_start", "measure_qn_end", "measure_tempo", "bpm_divided",
  "loop_start", "loop_end", "repeat_on",
}

---------------------------------------------------------------------------------------------------------------
-- Small utilities
---------------------------------------------------------------------------------------------------------------
local function norm_path(p)
  return (tostring(p or ""):gsub("\\", "/"):lower())
end

local function fnum(v, digits)
  if v == nil then return "" end
  if type(v) ~= "number" then return tostring(v) end
  if v ~= v then return "nan" end
  if v == math.huge then return "inf" end
  if v == -math.huge then return "-inf" end
  if math.type(v) == "integer" then return tostring(v) end
  return string.format("%." .. (digits or 9) .. "f", v)
end

local function csv_field(v)
  local s = (type(v) == "number") and fnum(v) or tostring(v == nil and "" or v)
  if s:find('[,"\r\n]') then s = '"' .. s:gsub('"', '""') .. '"' end
  return s
end

local json_encode
local function json_str(s)
  return '"' .. s:gsub('[%c"\\]', function(c)
    if c == '"' then return '\\"' end
    if c == "\\" then return "\\\\" end
    if c == "\n" then return "\\n" end
    if c == "\r" then return "\\r" end
    if c == "\t" then return "\\t" end
    return string.format("\\u%04x", c:byte())
  end) .. '"'
end

json_encode = function(v)
  local t = type(v)
  if t == "nil" then return "null" end
  if t == "boolean" then return tostring(v) end
  if t == "number" then
    if v ~= v or v == math.huge or v == -math.huge then return "null" end
    if math.type(v) == "integer" then return tostring(v) end
    return string.format("%.12g", v)
  end
  if t == "string" then return json_str(v) end
  if t == "table" then
    local n, count = #v, 0
    for _ in pairs(v) do count = count + 1 end
    if count == n then
      local out = {}
      for i = 1, n do out[i] = json_encode(v[i]) end
      return "[" .. table.concat(out, ",") .. "]"
    end
    local keys = {}
    for k in pairs(v) do keys[#keys + 1] = tostring(k) end
    table.sort(keys)
    local out = {}
    for _, k in ipairs(keys) do
      local val = v[k]
      if val == nil then val = v[tonumber(k)] end
      out[#out + 1] = json_str(k) .. ":" .. json_encode(val)
    end
    return "{" .. table.concat(out, ",") .. "}"
  end
  return "null"
end
H.json = json_encode

local function write_file_atomic(path, text)
  local tmp = path .. ".tmp"
  local f = io.open(tmp, "wb")
  if not f then return false end
  f:write(text)
  f:close()
  os.remove(path)
  return os.rename(tmp, path) and true or false
end

---------------------------------------------------------------------------------------------------------------
-- CSV logging
---------------------------------------------------------------------------------------------------------------
-- Snapshot of REAPER's own idea of the position. While playing, GetPlayPosition2 is the position of the next audio
-- block being processed (not latency compensated); GetPlayPosition is the "what you hear" position. Neither equals
-- the host PPQ that TSS receives for a block exactly, they are auxiliary only. UNVERIFIED: that measure0 returned by
-- TimeMap2_timeToBeats is the 0-based measure index (i.e. bar N == measure0 N-1 with the default project start
-- measure 1) and that TimeMap_GetMeasureInfo takes the same index.
local function snapshot()
  local ps = r.GetPlayStateEx(0)
  local playing = (math.floor(ps) % 2 == 1) or (math.floor(ps / 4) % 2 == 1)
  local pos2 = r.GetPlayPosition2()
  local posc = r.GetPlayPosition()
  local cur = r.GetCursorPosition()
  local t = playing and pos2 or cur
  local beats, measures, cml, fullbeats, cdenom = r.TimeMap2_timeToBeats(0, t)
  local qn = r.TimeMap2_timeToQN(0, t)
  local _, mqs, mqe, _, _, mtempo = r.TimeMap_GetMeasureInfo(0, measures or 0)
  local bpmd = r.TimeMap2_GetDividedBpmAtTime(0, t)
  local ls, le = r.GetSet_LoopTimeRange(false, true, 0, 0, false)
  local rep = r.GetSetRepeat(-1)
  return {
    ps, pos2, posc, cur, qn, measures, beats, fullbeats, cml, cdenom, mqs, mqe, mtempo, bpmd, ls, le, rep,
    playing = playing, pos2 = pos2,
  }
end

local function row(kind, name, arg, nosnap)
  if not csv then return end
  local now = r.time_precise()
  local f = { fnum(now, 6), fnum(now - S.t0, 6), kind, name or "", arg or "" }
  local s = nil
  if not nosnap then
    local ok, v = pcall(snapshot)
    if ok then s = v end
  end
  for i = 1, 17 do
    -- Fixed positions: a nil in the snapshot must not shift the columns.
    f[5 + i] = s and s[i] or ""
  end
  for i = 1, #f do f[i] = csv_field(f[i]) end
  csv:write(table.concat(f, ","), "\n")
  S.rows = S.rows + 1
  if kind ~= "sample" or (now - S.last_flush) > 0.5 then
    csv:flush()
    S.last_flush = now
  end
end

local function act(name, arg) row("action", name, arg) end
local function warn(name, arg)
  S.warnings = S.warnings + 1
  row("warn", name, arg)
end
function H.note(msg) row("note", "note", msg) end

---------------------------------------------------------------------------------------------------------------
-- Finishing, aborting
---------------------------------------------------------------------------------------------------------------
-- Find a main-section action by its displayed name. `substr` is matched as a substring unless `exact` is true (then
-- the whole text must be equal). A numeric fallback id is accepted only when kbd_getTextFromCmd confirms that the id
-- has the expected text (same rule). UNVERIFIED: the exact action texts.
local function action_id(key, substr, fallback_id, exact)
  if S.actions[key] ~= nil then return S.actions[key] or nil end
  local sec = r.SectionFromUniqueID(0)
  local function matches(text)
    if not text then return false end
    if exact then return text == substr end
    return text:find(substr, 1, true) ~= nil
  end
  local found, fname, how = nil, nil, "enumerated"
  local function try_fallback()
    local text = r.kbd_getTextFromCmd(fallback_id, sec) or ""
    if matches(text) then
      found, fname, how = fallback_id, text, "fallback-confirmed"
    else
      row("warn", "action_lookup_failed", string.format("%s: id %d has text '%s'", key, fallback_id, text))
    end
  end
  -- An exact match checks the numeric id first (its text must be exactly the expected one), then the action list.
  if exact and fallback_id then try_fallback() end
  if not found then
    local i = 0
    while true do
      local cmd, name = r.kbd_enumerateActions(sec, i)
      if not cmd or cmd == 0 then break end
      if matches(name) then found, fname, how = cmd, name, "enumerated" break end
      i = i + 1
    end
  end
  if not found and not exact and fallback_id then try_fallback() end
  S.actions[key] = found or false
  row("info", "action_lookup", string.format("%s -> %s (%s) '%s'", key, tostring(found), how, tostring(fname)))
  return found
end

-- Saves the current project ONLY when it is the scene's own project (cfg.project_path) and nothing disabled saving.
-- Main_SaveProject(0) saves whatever project is current, which must never be some other (owner's) project. When the
-- current project differs the save is skipped (the runner stops the process by PID if REAPER then waits for a prompt).
local function save_own_project()
  if S.no_save then
    row("warn", "save_skipped", "saving disabled (audio device check failed)")
    return false
  end
  local _, fn = r.EnumProjects(-1)
  if not cfg or not cfg.project_path or fn == nil or fn == "" or norm_path(fn) ~= norm_path(cfg.project_path) then
    row("warn", "save_skipped_foreign_project", string.format("current=%s expected=%s", tostring(fn), tostring(cfg and cfg.project_path)))
    return false
  end
  r.Main_SaveProject(0, false)
  return true
end

-- Save (if dirty) and ask REAPER to quit. ONLY when the environment was verified (S.verified: the config is present
-- and the running REAPER uses the test copy's ini); otherwise this REAPER may be the owner's and nothing is saved or
-- quit. The quit action must have exactly the text "File: Quit REAPER" (id 40004 is checked first, then the action
-- list; never a substring match). If nothing works the runner stops the process by PID after a grace period.
function H.quit()
  if not S.verified then return end
  if r.IsProjectDirty(0) ~= 0 then
    row("action", "save_before_quit")
    save_own_project()
  end
  local id = action_id("quit", "File: Quit REAPER", 40004, true)
  if id then
    r.Main_OnCommand(id, 0)
  else
    row("error", "no_quit_action", "runner will stop the process by PID")
  end
end

local function finish(status, message)
  if S.finished then return end
  S.finished = true
  if S.verified then
    pcall(function()
      local ps = math.floor(r.GetPlayStateEx(0))
      if ps % 2 == 1 then r.OnStopButton() end
    end)
  end
  pcall(row, "event", "finish", tostring(status) .. ": " .. tostring(message or ""))
  pcall(H.dump_tempo_map)
  local elapsed = r.time_precise() - S.t0
  local rows = S.rows
  if csv then csv:flush() end
  local marker = {
    scene = cfg and cfg.scene or "", phase = cfg and cfg.phase or 0,
    status = status, message = tostring(message or ""),
    rows = rows, warnings = S.warnings, elapsed_s = elapsed,
    tss_instances = S.tss_instances, wraps = S.wraps,
  }
  if csv then csv:close() csv = nil end
  if cfg and cfg.marker_path then write_file_atomic(cfg.marker_path, json_encode(marker) .. "\n") end
  if S.verified and cfg and cfg.quit_on_finish ~= false then pcall(H.quit) end
end

-- Abort the scene from inside the body with a clear message. The done marker records status "abort".
function H.abort(msg)
  error({ abort = msg }, 0)
end

local function fatal_before_init(msg)
  -- No csv yet. The runner watches for "<TSS_HARNESS_CONFIG>.fatal.txt" and prints the message instead of waiting for
  -- the timeout (it then stops its own REAPER PID). A trace in %TEMP% and a console message are left as well. REAPER
  -- is quit (and the project saved) ONLY when the environment is verified (S.verified); before that this may be some
  -- other REAPER (e.g. the owner's), so nothing but these marker files is written.
  r.ShowConsoleMsg("tss harness fatal: " .. tostring(msg) .. "\n")
  local text = os.date("%Y-%m-%d %H:%M:%S ") .. tostring(msg) .. "\n"
  local cfgpath = os.getenv("TSS_HARNESS_CONFIG")
  if cfgpath and cfgpath ~= "" then
    local mf = io.open(cfgpath .. ".fatal.txt", "wb")
    if mf then mf:write(text) mf:close() end
  end
  local base = os.getenv("TEMP") or "."
  local f = io.open(base .. "/tss-harness-fatal.txt", "ab")
  if f then f:write(text) f:close() end
  if S.verified then pcall(H.quit) end
end

---------------------------------------------------------------------------------------------------------------
-- Scheduler
---------------------------------------------------------------------------------------------------------------
local function sample(now)
  if now - S.last_sample < 0.030 then return end
  S.last_sample = now
  local s = snapshot()
  if s.playing and S.last_pos ~= nil and s.pos2 < S.last_pos - 0.2 and now >= S.ignore_decrease_until then
    S.wraps = S.wraps + 1
    row("event", "position_decrease", string.format("count=%d from=%s to=%s", S.wraps, fnum(S.last_pos, 6), fnum(s.pos2, 6)))
  end
  S.last_pos = s.playing and s.pos2 or nil
  row("sample", "", "")
end

local function tick_inner()
  local now = r.time_precise()
  if S.finished then return end
  sample(now)
  if cfg.max_runtime_s and (now - S.t0) > cfg.max_runtime_s then
    finish("timeout", "scene exceeded max_runtime_s=" .. tostring(cfg.max_runtime_s))
    return
  end
  local ready = false
  if S.pred then
    local ok, v = pcall(S.pred)
    if ok and v then
      ready, S.pred_ok = true, true
    elseif now >= S.deadline then
      ready, S.pred_ok = true, false
    end
  elseif now >= S.wake_at then
    ready = true
  end
  if ready then
    S.pred = nil
    local ok, err = coroutine.resume(S.co)
    if not ok then
      if type(err) == "table" and err.abort then
        finish("abort", err.abort)
      else
        finish("error", debug.traceback(S.co, tostring(err)))
      end
    elseif coroutine.status(S.co) == "dead" then
      finish("ok", "")
    end
  end
end

local function tick()
  local ok, err = pcall(tick_inner)
  if not ok then
    finish("error", "harness tick failed: " .. tostring(err))
  end
  if not S.finished then r.defer(tick) end
end

---------------------------------------------------------------------------------------------------------------
-- Waiting (call only from inside the scene body, which runs in a coroutine)
---------------------------------------------------------------------------------------------------------------
function H.wait(seconds)
  S.pred = nil
  S.wake_at = r.time_precise() + seconds
  coroutine.yield()
end

-- Waits until pred() is true or timeout_s elapsed. Returns true/false.
function H.wait_until(pred, timeout_s, label, quiet)
  S.pred = pred
  S.deadline = r.time_precise() + (timeout_s or 60)
  S.pred_label = label or ""
  coroutine.yield()
  if not S.pred_ok and not quiet then row("warn", "wait_timeout", label or "") S.warnings = S.warnings + 1 end
  return S.pred_ok
end

---------------------------------------------------------------------------------------------------------------
-- Time and bar helpers
---------------------------------------------------------------------------------------------------------------
-- bar/beat are 1-based; beat may be fractional and is counted in units of the time signature denominator.
-- Primary: TimeMap2_beatsToTime(proj, beat_in_measure, measure0). Cross-check: TimeMap_GetMeasureInfo + QNToTime.
-- On a mismatch the measure-info based value wins and a warning row is written. UNVERIFIED: argument semantics of
-- beatsToTime with the optional measures argument (assumed: beats since measure start, measure 0-based).
function H.bar_beat_to_time(bar, beat)
  beat = beat or 1
  local m0 = bar - 1
  local mt, qs, _, _, den = r.TimeMap_GetMeasureInfo(0, m0)
  local t_info = r.TimeMap2_QNToTime(0, qs + (beat - 1) * 4 / den)
  local t_beats = r.TimeMap2_beatsToTime(0, beat - 1, m0)
  if math.abs(t_info - t_beats) > 1e-6 then
    warn("beatsToTime_mismatch", string.format("bar=%s beat=%s beatsToTime=%s measureInfo=%s", bar, beat, fnum(t_beats, 6), fnum(t_info, 6)))
    return t_info
  end
  return t_beats
end

function H.wait_bar(bar, beat, timeout_s)
  local target = H.bar_beat_to_time(bar, beat or 1)
  return H.wait_until(function() return r.GetPlayPosition2() >= target end, timeout_s or 120,
    string.format("wait_bar %s.%s", tostring(bar), tostring(beat or 1)))
end

function H.reset_wraps() S.wraps = 0 end
function H.wraps() return S.wraps end
function H.wait_wraps(n, timeout_s)
  return H.wait_until(function() return S.wraps >= n end, timeout_s or 60, "wait_wraps " .. tostring(n))
end

---------------------------------------------------------------------------------------------------------------
-- Transport actions
---------------------------------------------------------------------------------------------------------------
local function list_tss_logs()
  local set, n = {}, 0
  r.EnumerateFiles(cfg.diag_dir, -1) -- invalidate the directory cache
  local i = 0
  while true do
    local f = r.EnumerateFiles(cfg.diag_dir, i)
    if not f then break end
    if f:match("^tss%-.*%.log$") then set[f] = true n = n + 1 end
    i = i + 1
  end
  return set, n
end

local function count_new_logs()
  local now_set = list_tss_logs()
  local c = 0
  for name in pairs(now_set) do if not S.logs_before[name] then c = c + 1 end end
  return c
end

-- Self-check: at least n new tss-*.log files appeared since REAPER started. Aborts the scene otherwise. Returns the
-- seconds waited (the caller records a "late" warning when this blocked a timed action).
function H.expect_logs(n, timeout_s)
  local t_start = r.time_precise()
  local ok = H.wait_until(function() return count_new_logs() >= n end, timeout_s or cfg.log_wait_sec or 15, "tss_log")
  local waited = r.time_precise() - t_start
  local found = count_new_logs()
  row("check", "tss_log_created", string.format("expected=%d found=%d ok=%s", n, found, tostring(ok)))
  if not ok then
    H.abort(string.format(
      "No new TSS diagnostic log (tss-*.log) in %s within %ss (expected %d, found %d). Check: enable file exists, "
      .. "the tested VST3 is a diagnostic-log build, vstpath64 points to it, audio device is running.",
      tostring(cfg.diag_dir), tostring(timeout_s or cfg.log_wait_sec or 15), n, found))
  end
  S.logs_checked = math.max(S.logs_checked, n)
  return waited
end

-- The log self-check must not delay playback timing. Normally the floating editor window (shown by add_tss) makes
-- TSS create its log file while the transport is still stopped, so the check is done here BEFORE the play action
-- (short, quiet wait). Only if the file is not there yet does the check run after the play action (the "B" rows
-- may be what creates it); that wait is recorded as a "tss_log_wait_after_play_late" warning when it exceeded 0.2 s.
function H.play()
  local need = S.tss_instances
  if need > S.logs_checked then
    local ok = H.wait_until(function() return count_new_logs() >= need end, 1.0, "tss_log_before_play", true)
    if ok then
      row("check", "tss_log_created", string.format("expected=%d found=%d ok=true phase=before_play", need, count_new_logs()))
      S.logs_checked = need
    end
  end
  act("play")
  r.OnPlayButton()
  S.ignore_decrease_until = r.time_precise() + 0.3
  if need > S.logs_checked then
    local waited = H.expect_logs(need)
    if waited > 0.2 then
      warn("tss_log_wait_after_play_late", string.format("log self-check blocked the scene for %.3f s after play", waited))
    end
  end
end

function H.stop()
  act("stop")
  r.OnStopButton()
end

function H.home()
  act("home")
  r.CSurf_GoStart()
  S.ignore_decrease_until = r.time_precise() + 0.3
end

function H.seek_time(t, label)
  act("seek", string.format("%s time=%s", label or "", fnum(t, 6)))
  S.ignore_decrease_until = r.time_precise() + 0.3
  r.SetEditCurPos(t, false, true) -- moveview=false, seekplay=true
end

function H.seek_bar(bar, beat)
  local t = H.bar_beat_to_time(bar, beat or 1)
  H.seek_time(t, string.format("bar=%s beat=%s", tostring(bar), tostring(beat or 1)))
end

---------------------------------------------------------------------------------------------------------------
-- Loop, tempo, time signature
---------------------------------------------------------------------------------------------------------------
-- Sets the loop points (and the time selection to the same range; harmless when the two are linked).
function H.set_loop(sb, sbeat, eb, ebeat)
  local s, e = H.bar_beat_to_time(sb, sbeat), H.bar_beat_to_time(eb, ebeat)
  act("set_loop", string.format("start=%s.%s end=%s.%s t=%s..%s", sb, sbeat, eb, ebeat, fnum(s, 6), fnum(e, 6)))
  r.GetSet_LoopTimeRange(true, true, s, e, false)
  r.GetSet_LoopTimeRange(true, false, s, e, false)
  local rs, re = r.GetSet_LoopTimeRange(false, true, 0, 0, false)
  row("check", "loop_readback", string.format("start=%s end=%s", fnum(rs, 6), fnum(re, 6)))
  if math.abs(rs - s) > 1e-4 or math.abs(re - e) > 1e-4 then warn("loop_readback_mismatch", "") end
end

function H.clear_loop()
  act("clear_loop")
  r.GetSet_LoopTimeRange(true, true, 0, 0, false)
  r.GetSet_LoopTimeRange(true, false, 0, 0, false)
end

function H.set_repeat(on)
  act("set_repeat", tostring(on))
  r.GetSetRepeat(on and 1 or 0)
  row("check", "repeat_readback", tostring(r.GetSetRepeat(-1)))
end

function H.set_project_tempo(bpm)
  act("set_project_tempo", tostring(bpm))
  r.SetCurrentBPM(0, bpm, false)
  r.UpdateTimeline()
  local _, _, _, _, _, tempo = r.TimeMap_GetMeasureInfo(0, 0)
  row("check", "project_tempo_readback", fnum(tempo, 6))
  if tempo and math.abs(tempo - bpm) > 1e-6 then warn("project_tempo_readback_mismatch", string.format("set=%s read=%s", tostring(bpm), fnum(tempo, 6))) end
end

-- Inserts a tempo/time-signature marker at bar/beat (1-based). linear=true means "gradually transition to the next
-- marker". num/den = 0 keeps the previous time signature. UNVERIFIED: that measurepos/beatpos are 0-based and that
-- bpm is per quarter note regardless of the denominator.
function H.add_marker(bar, beat, bpm, num, den, linear)
  act("add_tempo_marker", string.format("bar=%s beat=%s bpm=%s sig=%s/%s linear=%s", bar, beat, bpm, num, den, tostring(linear)))
  local ok = r.SetTempoTimeSigMarker(0, -1, -1, bar - 1, (beat or 1) - 1, bpm, num or 0, den or 0, linear and true or false)
  r.UpdateTimeline()
  if not ok then warn("add_tempo_marker_failed", "") end
  return ok
end

-- Checks that the project (created from the .rpp template) starts with the tempo/signature the model says.
function H.check_initial(e)
  local _, _, _, num, den, tempo = r.TimeMap_GetMeasureInfo(0, 0)
  row("check", "initial_tempo_map", string.format("project=%s %s/%s model=%s %s/%s", fnum(tempo, 4), tostring(num), tostring(den), tostring(e.bpm), tostring(e.num), tostring(e.den)))
  if math.abs(tempo - e.bpm) > 1e-6 or num ~= e.num or den ~= e.den then
    H.abort(string.format("project initial tempo/signature (%s %s/%s) differs from the scene model (%s %s/%s). Regenerate the .rpp with Make-SceneProjects.ps1 (the '--@project' header of the scene).",
      fnum(tempo, 4), tostring(num), tostring(den), tostring(e.bpm), tostring(e.num), tostring(e.den)))
  end
end

-- Applies one entry of model.tempo_changes (changes that are not tempo-map markers). Supported:
--   { name=, project_bpm=<bpm>, while_stopped=true }  sets the project tempo (SetCurrentBPM) while the transport is
--   stopped. The analyser applies the change to every later play of the scene.
function H.apply_tempo_change(ch)
  if ch.while_stopped and math.floor(r.GetPlayStateEx(0)) % 2 == 1 then
    H.abort("tempo change '" .. tostring(ch.name) .. "' must be applied while stopped, but the transport is playing")
  end
  if ch.project_bpm then
    row("note", "tempo_change", tostring(ch.name))
    H.set_project_tempo(ch.project_bpm)
  else
    H.abort("unsupported tempo change entry '" .. tostring(ch.name) .. "'")
  end
end

-- Applies model.tempo_map: entry 1 (bar 1 beat 1, from_project) is only checked, later entries become markers.
function H.apply_tempo_map(map)
  for i, e in ipairs(map) do
    if i == 1 and e.from_project then
      H.check_initial(e)
    else
      H.add_marker(e.bar, e.beat or 1, e.bpm, e.num, e.den, e.linear)
    end
  end
  H.dump_tempo_map()
end

function H.dump_tempo_map()
  if not csv then return end
  local n = r.CountTempoTimeSigMarkers(0)
  for i = 0, n - 1 do
    local ok, tpos, mpos, bpos, bpm, num, den, lin = r.GetTempoTimeSigMarker(0, i)
    if ok then
      row("tempomap", tostring(i), json_encode({ time = tpos, measure0 = mpos, beat = bpos, bpm = bpm, num = num, den = den, linear = lin }), true)
    end
  end
end

---------------------------------------------------------------------------------------------------------------
-- Tracks and FX
---------------------------------------------------------------------------------------------------------------
function H.get_track(i) return r.GetTrack(0, i - 1) end

function H.add_track(name)
  local idx = r.CountTracks(0)
  r.InsertTrackAtIndex(idx, true)
  local tr = r.GetTrack(0, idx)
  r.GetSetMediaTrackInfo_String(tr, "P_NAME", name or ("track" .. (idx + 1)), true)
  act("add_track", string.format("index=%d name=%s", idx + 1, tostring(name)))
  return tr, idx + 1
end

-- Inserts TSS (always a new instance) and shows its editor in a floating window so it keeps ticking and logs
-- "D" rows. Returns the FX index. Aborts when the plugin cannot be found.
function H.add_tss(track)
  local idx, used = -1, nil
  for _, name in ipairs(cfg.tss_names) do
    idx = r.TrackFX_AddByName(track, name, false, -1)
    if idx >= 0 then used = name break end
  end
  if idx < 0 then
    H.abort("TabScoreSync was not found by TrackFX_AddByName (tried: " .. table.concat(cfg.tss_names, " | ")
      .. "). Check vstpath64 / the plugin scan in the isolated copy (README: first run).")
  end
  act("add_tss", string.format("fx=%d name=%s", idx, used))
  r.TrackFX_Show(track, idx, 3) -- 3 = show floating window
  S.tss_instances = S.tss_instances + 1
  return idx
end

function H.show_tss(track, fx)
  act("show_tss", tostring(fx))
  r.TrackFX_Show(track, fx, 3)
end

-- Finds an existing TSS instance (after reopening a saved project). Counts it as an instance. Returns fx or -1.
function H.find_tss(track)
  local n = r.TrackFX_GetCount(track)
  for i = 0, n - 1 do
    local _, nm = r.TrackFX_GetFXName(track, i)
    if nm and nm:find("TabScoreSync", 1, true) then
      S.tss_instances = S.tss_instances + 1
      act("find_tss", string.format("fx=%d name=%s", i, nm))
      return i
    end
  end
  return -1
end

function H.set_bypass(track, fx, on)
  act("bypass", string.format("fx=%d on=%s", fx, tostring(on)))
  r.TrackFX_SetEnabled(track, fx, not on)
end

function H.delete_fx(track, fx)
  act("delete_fx", tostring(fx))
  local ok = r.TrackFX_Delete(track, fx)
  if not ok then warn("delete_fx_failed", tostring(fx)) end
end

function H.set_mute(track, on)
  act("mute", tostring(on))
  r.SetMediaTrackInfo_Value(track, "B_MUTE", on and 1 or 0)
end

---------------------------------------------------------------------------------------------------------------
-- Project, render
---------------------------------------------------------------------------------------------------------------
function H.save_project()
  act("save_project")
  if not save_own_project() then
    H.abort("save_project skipped: the current project is not " .. tostring(cfg.project_path) .. " (or saving is disabled)")
  end
end

-- Offline render of bars [start_bar, end_bar) to cfg.render_dir/<basename>.wav using custom time bounds (an empty
-- project has length 0, so "entire project" would render nothing). Uses the action "File: Render project, using
-- the most recent render settings, auto-close render dialog" (looked up by name; numeric fallback 42230 only if the
-- text matches; UNVERIFIED id). UNVERIFIED: that the action blocks the script until the render is done, that the speed comes from
-- the template's RENDER_1X (0 = full-speed offline is assumed; check TSS log flag 4096 = isNonRealtime), and the
-- RENDER_* keys below (documented in GetSetProjectInfo/_String).
function H.render_offline(start_bar, end_bar, basename)
  local s, e = H.bar_beat_to_time(start_bar, 1), H.bar_beat_to_time(end_bar, 1)
  r.GetSetProjectInfo(0, "RENDER_SETTINGS", 0, true)    -- master mix
  r.GetSetProjectInfo(0, "RENDER_BOUNDSFLAG", 0, true)  -- 0 = custom time bounds
  r.GetSetProjectInfo(0, "RENDER_STARTPOS", s, true)
  r.GetSetProjectInfo(0, "RENDER_ENDPOS", e, true)
  r.GetSetProjectInfo(0, "RENDER_TAILFLAG", 0, true)
  r.GetSetProjectInfo(0, "RENDER_SRATE", cfg.sample_rate or 0, true)
  r.GetSetProjectInfo(0, "RENDER_CHANNELS", 2, true)
  r.GetSetProjectInfo(0, "RENDER_ADDTOPROJ", 0, true)
  r.GetSetProjectInfo_String(0, "RENDER_FILE", cfg.render_dir, true)
  r.GetSetProjectInfo_String(0, "RENDER_PATTERN", basename, true)
  r.GetSetProjectInfo_String(0, "RENDER_FORMAT", "evaw", true) -- 4-byte string = default WAV settings
  os.remove(cfg.render_dir .. "/" .. basename .. ".wav")        -- avoid an overwrite prompt
  local id = action_id("render_auto_close", "using the most recent render settings, auto-close render dialog", 42230)
  if not id then H.abort("render action not found (File: Render project, using the most recent render settings, auto-close render dialog)") end
  local _, targets = r.GetSetProjectInfo_String(0, "RENDER_TARGETS", "", false)
  act("render_begin", string.format("bars %s..%s t=%s..%s targets=%s", start_bar, end_bar, fnum(s, 6), fnum(e, 6), tostring(targets)))
  r.Main_OnCommand(id, 0)
  act("render_end")
end

---------------------------------------------------------------------------------------------------------------
-- Scene entry
---------------------------------------------------------------------------------------------------------------
local function check_environment()
  -- Safety: the isolated copy must be the REAPER that is running.
  local ini = r.get_ini_file()
  row("info", "ini_file", tostring(ini))
  if cfg.ini_path and norm_path(ini) ~= norm_path(cfg.ini_path) then
    H.abort("running REAPER uses an unexpected reaper.ini: " .. tostring(ini) .. " (expected " .. tostring(cfg.ini_path) .. "); refusing to run.")
  end
  row("info", "reaper_version", tostring(r.GetAppVersion()) .. " " .. tostring(r.GetOS()))
  row("info", "scene", string.format("%s phase=%s unix=%s date=%s", tostring(cfg.scene), tostring(cfg.phase), tostring(os.time()), os.date("%Y-%m-%dT%H:%M:%S")))

  -- Project loaded? The command line passes the .rpp and the .lua; the order of execution is UNVERIFIED, so wait.
  local want = norm_path(cfg.project_path):match("([^/]+)$")
  local loaded = H.wait_until(function()
    local _, fn = r.EnumProjects(-1)
    return fn ~= nil and norm_path(fn):match("([^/]+)$") == want
  end, 30, "project_loaded")
  if not loaded then H.abort("project " .. tostring(cfg.project_path) .. " was not loaded within 30 s") end
  local _, fn = r.EnumProjects(-1)
  row("info", "project", tostring(fn))
  -- The wait above matched the file name only; the whole path must be the scene's project before anything is saved.
  if norm_path(fn) ~= norm_path(cfg.project_path) then
    S.no_save = true
    H.abort("the loaded project is " .. tostring(fn) .. ", not " .. tostring(cfg.project_path) .. "; refusing to run (nothing is saved).")
  end

  -- Audio device: never ASIO (the owner's interface). UNVERIFIED: what MODE returns for Dummy Audio / WASAPI.
  H.wait_until(function() local ok = r.GetAudioDeviceInfo("MODE") return ok end, 20, "audio_device_open")
  local _, mode = r.GetAudioDeviceInfo("MODE")
  local _, srate = r.GetAudioDeviceInfo("SRATE")
  local _, bsize = r.GetAudioDeviceInfo("BSIZE")
  row("info", "audio_device", string.format("mode=%s srate=%s bsize=%s", tostring(mode), tostring(srate), tostring(bsize)))
  if tostring(mode):lower():find("asio", 1, true) then
    S.no_save = true
    H.abort("audio device mode is ASIO (" .. tostring(mode) .. "); the harness must never use ASIO. Check [audioconfig] mode in the copy.")
  end
  -- Allow-list: the device MODE string must be exactly the one recorded for the verified mode (audio-modes.json,
  -- <AudioMode>_device_mode). Anything else (or no recorded string yet) aborts the scene without saving; REAPER is
  -- still quit because the environment (the copy's ini) was verified.
  local expected = cfg.expected_device_mode
  local function trim_lower(x) return (tostring(x):gsub("^%s+", ""):gsub("%s+$", ""):lower()) end
  if type(expected) ~= "string" or expected == "" then
    S.no_save = true
    H.abort("no expected audio device MODE string is recorded for '" .. tostring(cfg.audio_mode) .. "'; the device reports MODE='"
      .. tostring(mode) .. "'. If that is not ASIO, record it in audio-modes.json as " .. tostring(cfg.audio_mode) .. "_device_mode and rerun.")
  elseif trim_lower(mode) ~= trim_lower(expected) then
    S.no_save = true
    H.abort("audio device MODE='" .. tostring(mode) .. "' differs from the recorded '" .. expected .. "' (" .. tostring(cfg.audio_mode) .. "); refusing to run.")
  end
  if srate and tonumber(srate) and cfg.sample_rate and tonumber(srate) ~= cfg.sample_rate then
    warn("sample_rate_differs", string.format("device=%s requested=%s", tostring(srate), tostring(cfg.sample_rate)))
  end
  if bsize and tonumber(bsize) and cfg.block_size and tonumber(bsize) ~= cfg.block_size then
    warn("block_size_differs", string.format("device=%s requested=%s", tostring(bsize), tostring(cfg.block_size)))
  end
end

-- def = { name = "...", model = {...}, body = function() ... end }
function H.run_scene(def)
  local ok_cfg, cfg_or_err = pcall(function()
    local path = os.getenv("TSS_HARNESS_CONFIG")
    if not path or path == "" then error("environment variable TSS_HARNESS_CONFIG is not set") end
    local chunk, err = loadfile(path)
    if not chunk then error("cannot load config " .. path .. ": " .. tostring(err)) end
    return chunk()
  end)
  if not ok_cfg then fatal_before_init(cfg_or_err) return end
  if type(cfg_or_err) ~= "table" then fatal_before_init("config did not return a table") return end
  -- Verify BEFORE anything can save, stop or quit: the running REAPER must use the test copy's reaper.ini.
  local ini = r.get_ini_file()
  if not cfg_or_err.ini_path or norm_path(ini) ~= norm_path(cfg_or_err.ini_path) then
    fatal_before_init("running REAPER uses an unexpected reaper.ini: " .. tostring(ini) .. " (expected " ..
      tostring(cfg_or_err.ini_path) .. "); refusing to run (nothing was saved, stopped or quit).")
    return
  end
  S.verified = true
  cfg = cfg_or_err
  S.t0 = r.time_precise()
  S.last_flush = S.t0

  csv = io.open(cfg.csv_path, "wb")
  if not csv then fatal_before_init("cannot open CSV " .. tostring(cfg.csv_path)) return end
  csv:write(table.concat(COLS, ","), "\n")

  -- Logs that existed before REAPER started come from the runner. The fallback (listing now) is wrong whenever this
  -- scene's own log already exists, so it is only used when the runner did not pass the list.
  if type(cfg.logs_before) == "table" then
    S.logs_before = {}
    for _, name in ipairs(cfg.logs_before) do S.logs_before[name] = true end
  else
    S.logs_before = list_tss_logs()
  end

  S.model = def.model or {}
  S.model.tempo_changes = S.model.tempo_changes or {}
  S.model.scene = def.name
  S.model.phase = cfg.phase
  S.model.sample_rate = cfg.sample_rate
  S.model.block_size = cfg.block_size
  local mjson = json_encode(S.model)
  row("model", def.name, mjson, true)
  if cfg.model_path then write_file_atomic(cfg.model_path, mjson .. "\n") end

  r.atexit(function()
    if csv then pcall(function() csv:flush() csv:close() end) csv = nil end
  end)

  S.co = coroutine.create(function()
    check_environment()
    def.body(H)
  end)
  r.defer(tick)
end

return H
