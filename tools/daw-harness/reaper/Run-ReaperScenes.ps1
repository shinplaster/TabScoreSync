# SPDX-License-Identifier: AGPL-3.0-or-later
# Copyright (C) 2026 Shin-plaster
# Unattended REAPER scene runner for TabScoreSync (see README.md in this folder).
#
# What it does (nothing is started in -DryRun mode, nothing is written either):
#   1. copies the portable REAPER install once into <TestRoot>\reaper (isolated; the owner's install is never touched)
#   2. points the copy's VST path at -Vst3Folder only, forces a plugin rescan, removes every ASIO key (and the
#      [asiochan] section) and the device mode from the copy's ini and writes the verified (never ASIO) mode number
#      (for WASAPI also an explicit, verified wasapi_mode)
#   3. creates the TSS diagnostic-log enable file (restored/deleted in a finally block)
#   4. per scene: writes a config, starts reaper.exe -nosplash -newinst <scene.rpp> <scene.lua>, waits for the done
#      marker written by the Lua scene (or the timeout), stops ONLY the process it started (by PID, not its process
#      tree), collects the new tss-*.log files and the harness CSV into -OutDir (existing tss-*.log files are copied
#      to <OutDir>\preexisting-logs first, because TSS prunes old logs)
#   5. prints a summary
#
# Owner approval is required before every real run (REAPER opens windows and uses the audio subsystem). Run it
# when the PC is not being used.
#Requires -Version 7.2
[CmdletBinding()]
param(
  [string]$ReaperSource = 'D:\REAPER',
  [string]$TestRoot = 'D:\TabScoreSync-reaper-test',
  [Parameter(Mandatory)][string]$Vst3Folder,          # folder that CONTAINS TabScoreSync.vst3
  [string[]]$Scenes = @('all'),                        # scene names (comma separated or list) or 'all'
  [string]$OutDir = '',                                # default D:\TabScoreSync-diag\reaper-auto\<timestamp>
  [int]$TimeoutSec = 180,                              # per phase
  [ValidateSet('Dummy', 'WASAPI')][string]$AudioMode = 'Dummy',   # never ASIO
  [int]$SampleRate = 48000,
  [int]$BlockSize = 256,
  [int]$AudioModeValue = -1,                           # [audioconfig] mode= value; default: audio-modes.json
  [int]$WasapiModeValue = -1,                          # [audioconfig] wasapi_mode= (shared mode) for -AudioMode WASAPI; default: audio-modes.json
  [int]$LogWaitSec = 15,                               # TSS log must appear this long after play starts
  [switch]$RefreshCopy,                                # redo the robocopy of the portable install
  [switch]$PrepareCopyOnly,                            # only create/configure the isolated copy, then exit (setup)
  [switch]$IHaveDisconnectedTheAudioInterface,         # required by -PrepareCopyOnly (the copy may default to ASIO)
  [switch]$LuaViaStartupScript,                        # fallback: run the scene from Scripts\__startup.lua
  [switch]$AutoClickNag,                               # try to click the evaluation nag (UI Automation; UNVERIFIED)
  [switch]$AllowOtherReaper,                           # do not abort when another reaper.exe is running
  [string[]]$ExtraReaperArgs = @(),
  [switch]$DryRun
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

# Resolve every path parameter once (relative paths are relative to the PowerShell location, not the process one).
$ReaperSource = $PSCmdlet.GetUnresolvedProviderPathFromPSPath($ReaperSource)
$TestRoot = $PSCmdlet.GetUnresolvedProviderPathFromPSPath($TestRoot)
$Vst3Folder = $PSCmdlet.GetUnresolvedProviderPathFromPSPath($Vst3Folder)
if (-not $OutDir) { $OutDir = Join-Path 'D:\TabScoreSync-diag\reaper-auto' (Get-Date -Format 'yyyyMMdd-HHmmss') }
$OutDir = $PSCmdlet.GetUnresolvedProviderPathFromPSPath($OutDir)

$script:Dry = [bool]$DryRun
$ScriptDir = $PSScriptRoot
$SceneDir = Join-Path $ScriptDir 'scenes'
$LibDir = Join-Path $ScriptDir 'lib'
$MakeScript = Join-Path $ScriptDir 'Make-SceneProjects.ps1'
$TssNames = @('VST3:TabScoreSync (Shin-plaster)', 'VST3:TabScoreSync')

# TSS diagnostic log locations (docs/design/diagnostic-log-plan.md 3.1 and 3.2). Only the existence of the enable
# file matters (its content is not read).
$TssAppData = Join-Path $env:LOCALAPPDATA 'TabScoreSync'
$EnableFile = Join-Path $TssAppData 'diagnostic-log.txt'
$DiagDir = Join-Path $TssAppData 'diag'
$EnableMarker = '# created by tools/daw-harness/reaper (REAPER test harness); safe to delete'

$CopyDir = Join-Path $TestRoot 'reaper'
$CopyExe = Join-Path $CopyDir 'reaper.exe'
$ProjDir = Join-Path $TestRoot 'scenes'

# ----------------------------------------------------------------------------------------------------------------
# Small helpers
# ----------------------------------------------------------------------------------------------------------------
function Write-Info([string]$Message) { Write-Host $Message }
function Write-Dry([string]$Message) { Write-Host "[DRY-RUN] $Message" -ForegroundColor Yellow }

# Runs a mutating step, or only prints it in -DryRun mode.
function Invoke-Mutation {
  param([string]$Description, [scriptblock]$Action)
  if ($script:Dry) { Write-Dry $Description; return }
  Write-Info "  > $Description"
  & $Action
}

# Full path without a trailing backslash, except on a drive root ('D:\'): 'D:' alone means "the current folder on D:".
function Get-FullPath([string]$Path) {
  $f = [System.IO.Path]::GetFullPath($Path)
  if ($f.Length -gt 3) { $f = $f.TrimEnd('\') }
  return $f
}

function Test-IsUnder([string]$Child, [string]$Parent) {
  $c = Get-FullPath $Child
  $p = Get-FullPath $Parent
  if (-not $c.EndsWith('\')) { $c += '\' }
  if (-not $p.EndsWith('\')) { $p += '\' }
  return $c.StartsWith($p, [System.StringComparison]::OrdinalIgnoreCase)
}

# --- run lock: only one harness run per user (held open exclusively for the whole run) ---------------------------
# The TSS enable file and the diag folder are shared by all runs, so the lock is per user, not per TestRoot.
# Released by the single try/finally around the run body (after REAPER is stopped and Restore-DiagLog has run).
$LockPath = Join-Path $TssAppData '.tss-harness.lock'
$script:RunLock = $null
$script:LockDirCreated = $false
function Open-RunLock {
  if (-not (Test-Path -LiteralPath $TssAppData)) {
    New-Item -ItemType Directory -Force -Path $TssAppData | Out-Null
    $script:LockDirCreated = $true
  }
  try {
    $script:RunLock = [System.IO.FileStream]::new($LockPath, [System.IO.FileMode]::OpenOrCreate,
      [System.IO.FileAccess]::ReadWrite, [System.IO.FileShare]::None, 16, [System.IO.FileOptions]::DeleteOnClose)
  } catch [System.IO.IOException] {
    throw "Another harness run holds the lock $LockPath (or it cannot be opened); refusing to run two at once. $($_.Exception.Message)"
  }
}
function Close-RunLock {
  if ($null -ne $script:RunLock) {
    try { $script:RunLock.Dispose() } catch { }
    $script:RunLock = $null
    # DeleteOnClose does not always remove the file; the lock is the open handle, so a leftover file is harmless, but tidy up.
    # (If another run has already opened it, the delete fails and is ignored.)
    Remove-Item -LiteralPath $LockPath -Force -ErrorAction SilentlyContinue
  }
  # Remove the app-data folder again only when this run created it and nothing else is in it.
  if ($script:LockDirCreated -and (Test-Path -LiteralPath $TssAppData) -and -not (Get-ChildItem -LiteralPath $TssAppData -Force -ErrorAction SilentlyContinue)) {
    Remove-Item -LiteralPath $TssAppData -Force -ErrorAction SilentlyContinue
  }
}

# --- the isolated copy must be a harness-made copy (never the owner's install) ----------------------------------
$OwnerReaper = 'D:\REAPER'          # the owner's portable install: never a valid copy directory
$CopyMarkerName = '.tss-harness-copy'
$script:MarkerPending = $false      # dry run only: the copy does not exist yet, so its marker cannot exist either

# Resolves junctions / symlinks in EVERY component of a path (not only the last one). Components that do not exist
# yet are appended as they are. Returns a full path without a trailing backslash (drive roots keep it: 'D:\').
function Get-RealPath([string]$Path, [int]$Depth = 0) {
  $full = Get-FullPath $Path
  if ($Depth -gt 16) { return $full }
  $root = [System.IO.Path]::GetPathRoot($full)
  if (-not $root) { return $full }
  $current = $root.TrimEnd('\')
  $rest = $full.Substring($root.Length)
  foreach ($part in ($rest -split '\\' | Where-Object { $_ })) {
    $next = "$current\$part"
    $resolved = $next
    try {
      $item = Get-Item -LiteralPath $next -Force -ErrorAction Stop
      if ($item.LinkType) {
        $t = $item.ResolveLinkTarget($true)
        if ($null -ne $t) { $resolved = Get-RealPath $t.FullName ($Depth + 1) }
      }
    } catch { }
    $current = $resolved
  }
  if ($current.EndsWith(':')) { $current += '\' }
  return (Get-FullPath $current)
}

# Containment test on the real (link-resolved) paths of both sides.
function Test-IsUnderReal([string]$Child, [string]$Parent) {
  return Test-IsUnder (Get-RealPath $Child) (Get-RealPath $Parent)
}

# Refuses (throws) unless $CopyDir is safe to write to / launch from. With -WillCreate the directory may be missing
# or empty (it is about to be created by this run), or already carry the marker (-RefreshCopy).
function Assert-HarnessCopy {
  param([string]$Action, [switch]$WillCreate, [switch]$SkipIniCheck, [switch]$RequireIni)
  $dir = Get-RealPath $CopyDir
  $why = $null
  foreach ($other in @($OwnerReaper, $ReaperSource)) {
    if ((Test-IsUnderReal $dir $other) -or (Test-IsUnderReal $other $dir)) { $why = "the copy directory '$dir' equals, contains or is inside '$other'" }
  }
  if (-not $why) {
    $ini = Join-Path $dir 'reaper.ini'
    foreach ($other in @($OwnerReaper, $ReaperSource)) {
      if ((Test-Path -LiteralPath $ini) -and ((Get-RealPath $ini) -ieq (Get-RealPath (Join-Path $other 'reaper.ini')))) { $why = "'$ini' is the reaper.ini of '$other'" }
    }
  }
  if (-not $why) {
    if (Test-Path -LiteralPath (Join-Path $ReaperSource $CopyMarkerName)) { $why = "ReaperSource '$ReaperSource' is itself a harness copy ($CopyMarkerName present)" }
  }
  if (-not $why) {
    $markerPath = Join-Path $dir $CopyMarkerName
    $hasMarker = Test-Path -LiteralPath $markerPath -PathType Leaf
    if ($hasMarker) {
      $mk = $null
      try { $mk = Get-Content -LiteralPath $markerPath -Raw | ConvertFrom-Json } catch { $mk = $null }
      $guidOk = $null -ne $mk -and $null -ne $mk.PSObject.Properties['guid'] -and ([string]$mk.guid) -match '^[0-9a-fA-F]{8}-([0-9a-fA-F]{4}-){3}[0-9a-fA-F]{12}$'
      $srcOk = $null -ne $mk -and $null -ne $mk.PSObject.Properties['source'] -and (([string]$mk.source) -ieq $ReaperSource)
      if (-not $guidOk) { $why = "the marker $markerPath is not valid (no GUID)" }
      elseif (-not $srcOk) { $why = "the marker $markerPath was made from another source ('$($mk.source)', not '$ReaperSource')" }
    } elseif ($WillCreate -or $script:MarkerPending) {
      if ((Test-Path -LiteralPath $dir) -and @(Get-ChildItem -LiteralPath $dir -Force -ErrorAction SilentlyContinue).Count -gt 0) {
        $why = "'$dir' exists, is not empty and has no $CopyMarkerName marker (not made by this harness); the harness never writes into it"
      }
    } else {
      $why = "'$dir' has no $CopyMarkerName marker (not a copy made by this harness; run once without the existing folder, or delete it yourself)"
    }
  }
  # The copy's reaper.ini must be the cleaned one (no ASIO, no recent list) before anything is launched from it.
  # Skipped by the steps that create or rewrite it, and in a dry run (nothing is launched).
  if (-not $why -and -not $SkipIniCheck -and -not $script:Dry) {
    $iniPath = Join-Path $dir 'reaper.ini'
    if (Test-Path -LiteralPath $iniPath) {
      $bad = Get-IniProblems (Read-IniLines $iniPath)
      if ($bad) { $why = "the copy's reaper.ini is not the cleaned one ($bad)" }
    } elseif ($RequireIni) {
      $why = "the copy has no reaper.ini yet (the cleaned ini was not written)"
    }
  }
  if ($why) { throw "Refusing to $Action`: $why." }
}

# Lua string literal for paths and plain text (paths use forward slashes, which Windows accepts).
function ConvertTo-LuaString([string]$Text) {
  $t = $Text.Replace('\', '/').Replace('"', '\"')
  return '"' + $t + '"'
}

# --- ini editing (reaper.ini is plain "key=value" under [sections]; Latin1 round-trips any byte) ---------------
function Read-IniLines([string]$Path) {
  $list = [System.Collections.Generic.List[string]]::new()
  foreach ($l in [System.IO.File]::ReadAllLines($Path, [System.Text.Encoding]::Latin1)) { $list.Add($l) }
  return , $list
}

function Write-IniLines([string]$Path, [System.Collections.Generic.List[string]]$Lines) {
  [System.IO.File]::WriteAllLines($Path, $Lines, [System.Text.Encoding]::Latin1)
}

function Set-IniValue {
  param([System.Collections.Generic.List[string]]$Lines, [string]$Section, [string]$Key, [string]$Value)
  $secIdx = -1
  for ($i = 0; $i -lt $Lines.Count; $i++) {
    if ($Lines[$i] -match '^\s*\[(.+?)\]\s*$' -and $Matches[1] -ieq $Section) { $secIdx = $i; break }
  }
  if ($secIdx -lt 0) { $Lines.Add("[$Section]"); $Lines.Add("$Key=$Value"); return }
  $end = $Lines.Count
  for ($i = $secIdx + 1; $i -lt $Lines.Count; $i++) {
    if ($Lines[$i] -match '^\s*\[.+\]\s*$') { $end = $i; break }
  }
  for ($i = $secIdx + 1; $i -lt $end; $i++) {
    if ($Lines[$i] -match '^\s*([^=;\[]+?)\s*=' -and $Matches[1] -ieq $Key) { $Lines[$i] = "$Key=$Value"; return }
  }
  $ins = $end
  while ($ins -gt $secIdx + 1 -and [string]::IsNullOrWhiteSpace($Lines[$ins - 1])) { $ins-- }
  $Lines.Insert($ins, "$Key=$Value")
}

# Removes every key of a section for which the predicate (param $key) is true. Returns the removed key names.
function Remove-IniKeys {
  param([System.Collections.Generic.List[string]]$Lines, [string]$Section, [scriptblock]$Match)
  $removed = [System.Collections.Generic.List[string]]::new()
  $drop = [System.Collections.Generic.List[int]]::new()
  $in = $false
  for ($i = 0; $i -lt $Lines.Count; $i++) {
    if ($Lines[$i] -match '^\s*\[(.+?)\]\s*$') { $in = ($Matches[1] -ieq $Section); continue }
    if ($in -and $Lines[$i] -match '^\s*([^=;\[]+?)\s*=') {
      $k = $Matches[1]
      if (& $Match $k) { $drop.Add($i); $removed.Add($k) }
    }
  }
  for ($j = $drop.Count - 1; $j -ge 0; $j--) { $Lines.RemoveAt($drop[$j]) }
  return , $removed
}

# Removes a whole section (header line and its keys). Returns the number of removed lines.
function Remove-IniSection {
  param([System.Collections.Generic.List[string]]$Lines, [string]$Section)
  $start = -1; $end = $Lines.Count
  for ($i = 0; $i -lt $Lines.Count; $i++) {
    if ($Lines[$i] -match '^\s*\[(.+?)\]\s*$') {
      if ($start -ge 0) { $end = $i; break }
      if ($Matches[1] -ieq $Section) { $start = $i }
    }
  }
  if ($start -lt 0) { return 0 }
  $n = $end - $start
  $Lines.RemoveRange($start, $n)
  return $n
}

function Get-IniValue {
  param([System.Collections.Generic.List[string]]$Lines, [string]$Section, [string]$Key)
  $in = $false
  foreach ($l in $Lines) {
    if ($l -match '^\s*\[(.+?)\]\s*$') { $in = ($Matches[1] -ieq $Section); continue }
    if ($in -and $l -match '^\s*([^=;\[]+?)\s*=(.*)$' -and $Matches[1] -ieq $Key) { return $Matches[2] }
  }
  return $null
}

# Returns a description of what makes an ini unsafe for the copy (ASIO selected / named, [asiochan], [Recent] keys), or
# '' when it is clean.
function Get-IniProblems([System.Collections.Generic.List[string]]$Lines) {
  $problems = [System.Collections.Generic.List[string]]::new()
  $modeNow = Get-IniValue $Lines 'audioconfig' 'mode'
  if ($null -ne $modeNow -and $modeNow.Trim() -eq '3') { $problems.Add('mode=3') }
  $asio = Remove-IniKeys ([System.Collections.Generic.List[string]]::new($Lines)) 'audioconfig' { param($k) ($k -like 'asio_*') -or ($k -like 'ks_*') }
  if ($asio.Count -gt 0) { $problems.Add('asio_*/ks_* keys') }
  foreach ($l in $Lines) { if ($l -match '^\s*\[asiochan\]\s*$') { $problems.Add('[asiochan]'); break } }
  $recent = Remove-IniKeys ([System.Collections.Generic.List[string]]::new($Lines)) 'Recent' { param($k) $true }
  if ($recent.Count -gt 0) { $problems.Add('[Recent] keys') }
  return ($problems -join ', ')
}

# Builds the configured reaper.ini text (list of lines) from a pristine ini. Pure function: used by the real run
# and by -DryRun (which prints the resulting key lines).
function Get-ConfiguredIni {
  param([string]$PristinePath, [string]$VstFolder, [string]$Mode, [int]$ModeValue, [int]$WasapiMode, [int]$Rate, [int]$Block, [switch]$Quiet)
  $lines = Read-IniLines $PristinePath

  # VST paths: REAPER 7 scans VST2 and VST3 from the same list (inferred from the owner's reaper.ini, whose
  # vstpath64 contains %COMMONPROGRAMFILES%\VST3). UNVERIFIED that no separate vst3 path key exists in 7.86.
  Set-IniValue $lines 'REAPER' 'vstpath64' $VstFolder

  # Audio. The owner's ini selects ASIO (mode=3, asio_driver=0, asio_driver_name=...). The copy must never be able
  # to reopen that driver, so EVERY asio_* key and the mode key are removed from the copy's [audioconfig]; the mode
  # is written back only when a verified number is known (audio-modes.json). Without it (setup run with
  # -PrepareCopyOnly) REAPER falls back to its own default device: UNVERIFIED which one, the owner must check
  # Preferences > Audio > Device as soon as the copy opens (see README).
  # UNVERIFIED keys: only the "mode" numbers are unknown; dummy_srate and dummy_blocksize exist in the owner's ini.
  # The WASAPI keys wasapi_srate / wasapi_bs are inferred from the same ini.
  # ks_* (kernel streaming) keys name a device as well and are removed too.
  $removed = Remove-IniKeys $lines 'audioconfig' { param($k) ($k -ieq 'mode') -or ($k -like 'asio_*') -or ($k -like 'ks_*') }
  if (-not $Quiet) { Write-Host ("  ini: removed {0} [audioconfig] key(s) (mode, asio_*, ks_*)" -f $removed.Count) }
  # The copy must not be able to reopen the owner's projects: no recent list, no last-project / project-tab keys.
  $recent = Remove-IniKeys $lines 'Recent' { param($k) $true }
  $tabs = Remove-IniKeys $lines 'REAPER' { param($k) ($k -like 'lastproj*') -or ($k -like 'projecttab*') }
  if (-not $Quiet) { Write-Host ("  ini: removed {0} [Recent] key(s) and {1} lastproj*/projecttab* key(s)" -f $recent.Count, $tabs.Count) }
  # The [asiochan] section (ASIO channel selection) is of no use in the copy and refers to the owner's interface.
  $asioLines = Remove-IniSection $lines 'asiochan'
  if (($asioLines -gt 0) -and -not $Quiet) { Write-Host ("  ini: removed the [asiochan] section ({0} line(s))" -f $asioLines) }
  Remove-IniKeys $lines 'audioconfig' { param($k) $k -ieq 'wasapi_mode' } | Out-Null
  if ($ModeValue -ge 0) {
    Set-IniValue $lines 'audioconfig' 'mode' "$ModeValue"
    switch ($Mode) {
      'Dummy' {
        Set-IniValue $lines 'audioconfig' 'dummy_srate' "$Rate"
        Set-IniValue $lines 'audioconfig' 'dummy_blocksize' "$Block"
      }
      'WASAPI' {
        Set-IniValue $lines 'audioconfig' 'wasapi_srate' "$Rate"
        Set-IniValue $lines 'audioconfig' 'wasapi_bs' "$Block"
        # Explicit shared-mode value (verified, from audio-modes.json); never left to REAPER's default (exclusive).
        if ($WasapiMode -ge 0) { Set-IniValue $lines 'audioconfig' 'wasapi_mode' "$WasapiMode" }
      }
    }
  }
  # Belt and braces: the result must contain no asio_* key and no mode=3.
  $modeNow = Get-IniValue $lines 'audioconfig' 'mode'
  if ($null -ne $modeNow -and $modeNow.Trim() -eq '3') { throw 'Refusing: the configured ini would select mode=3 (ASIO).' }
  $left = Remove-IniKeys ([System.Collections.Generic.List[string]]::new($lines)) 'audioconfig' { param($k) ($k -like 'asio_*') -or ($k -like 'ks_*') }
  if ($left.Count -gt 0) { throw "Refusing: asio_*/ks_* keys remain in the configured ini: $($left -join ', ')" }
  return , $lines
}

# --- TSS diagnostic log enable file ------------------------------------------------------------------------------
$script:EnableState = [pscustomobject]@{ Existed = $false; Created = $false; DirCreated = $false; Backup = '' }

function Enable-DiagLog {
  param([string]$BackupDir)
  $script:EnableState.Existed = Test-Path -LiteralPath $EnableFile
  if ($script:EnableState.Existed) {
    # A file whose whole content is this harness's own marker was left behind by an earlier (crashed / killed) run:
    # take it over, so that it is deleted in the finally block of this run.
    $content = $null
    try { $content = (Get-Content -LiteralPath $EnableFile -Raw -ErrorAction Stop) } catch { $content = $null }
    if ($null -ne $content -and $content.Trim() -ceq $EnableMarker) {
      Write-Warning "The TSS enable file $EnableFile contains the harness's own marker (left by an earlier run); treating it as created by this run and deleting it at the end."
      $script:EnableState.Existed = $false
      $script:EnableState.Created = $true
      return
    }
    # Already enabled by someone/something: leave it alone, keep a safety copy of its content.
    Invoke-Mutation "enable file already exists, keep it; copy to $BackupDir\diagnostic-log.txt.backup" {
      Copy-Item -LiteralPath $EnableFile -Destination (Join-Path $BackupDir 'diagnostic-log.txt.backup') -Force
      $script:EnableState.Backup = Join-Path $BackupDir 'diagnostic-log.txt.backup'
    }
    return
  }
  Invoke-Mutation "create TSS enable file $EnableFile" {
    if (-not (Test-Path -LiteralPath $TssAppData)) {
      New-Item -ItemType Directory -Force -Path $TssAppData | Out-Null
      $script:EnableState.DirCreated = $true
    }
    Set-Content -LiteralPath $EnableFile -Value $EnableMarker -Encoding utf8NoBOM
    $script:EnableState.Created = $true
  }
}

function Restore-DiagLog {
  if ($script:EnableState.Created) {
    Invoke-Mutation "delete enable file $EnableFile (created by this run)" {
      Remove-Item -LiteralPath $EnableFile -Force -ErrorAction SilentlyContinue
      if ($script:EnableState.DirCreated -and -not (Get-ChildItem -LiteralPath $TssAppData -Force -ErrorAction SilentlyContinue)) {
        Remove-Item -LiteralPath $TssAppData -Force -ErrorAction SilentlyContinue
      }
    }
  } elseif ($script:EnableState.Existed -and $script:EnableState.Backup -and (Test-Path -LiteralPath $script:EnableState.Backup)) {
    # Existing file: it was not modified; restore content only if it changed (defensive).
    $before = Get-Content -LiteralPath $script:EnableState.Backup -Raw
    $now = if (Test-Path -LiteralPath $EnableFile) { Get-Content -LiteralPath $EnableFile -Raw } else { $null }
    if ($before -ne $now) { Copy-Item -LiteralPath $script:EnableState.Backup -Destination $EnableFile -Force }
  }
}

function Get-DiagLogNames {
  if (Test-Path -LiteralPath $DiagDir) {
    return @(Get-ChildItem -LiteralPath $DiagDir -Filter 'tss-*.log' -File | ForEach-Object { $_.Name })
  }
  return @()
}

# --- evaluation nag --------------------------------------------------------------------------------------------
# UNVERIFIED and disabled unless -AutoClickNag. The REAPER evaluation licence shows a start-up dialog with a
# "Still evaluating" button. If it blocks scripts, this tries to press it with UI Automation (only windows of the
# given PID). If it does not work, the owner has to click it once per start. Do NOT use tricks to suppress the
# dialog (against the licence).
function Invoke-NagClick {
  param([int]$TargetPid, [string]$NamePattern = 'Still evaluating')
  try {
    Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes
    $root = [System.Windows.Automation.AutomationElement]::RootElement
    $byPid = [System.Windows.Automation.PropertyCondition]::new([System.Windows.Automation.AutomationElement]::ProcessIdProperty, $TargetPid)
    $isBtn = [System.Windows.Automation.PropertyCondition]::new([System.Windows.Automation.AutomationElement]::ControlTypeProperty, [System.Windows.Automation.ControlType]::Button)
    foreach ($w in $root.FindAll([System.Windows.Automation.TreeScope]::Children, $byPid)) {
      foreach ($b in $w.FindAll([System.Windows.Automation.TreeScope]::Descendants, $isBtn)) {
        if ($b.Current.Name -match $NamePattern -and $b.Current.IsEnabled) {
          $pattern = $b.GetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern)
          $pattern.Invoke()
          return $true
        }
      }
    }
  } catch { Write-Verbose "nag click failed: $($_.Exception.Message)" }
  return $false
}

# --- process handling (PID only; never by image name) ---------------------------------------------------------
function Stop-OwnProcess {
  param([System.Diagnostics.Process]$Proc, [string]$Why)
  if ($null -eq $Proc) { return $false }
  if ($Proc.HasExited) { return $false }
  Write-Warning "Stopping REAPER PID $($Proc.Id) ($Why)"
  $started = $null
  try { $started = $Proc.StartTime } catch { $started = $null }
  # Kill() without the tree argument: this PID only, never its process tree.
  try { $Proc.Kill() } catch { Write-Warning "Kill failed: $($_.Exception.Message)" }
  [void]$Proc.WaitForExit(15000)
  Report-ReaperHostChildren -ParentPid $Proc.Id -After $started
  return $true
}

# Reports (never stops) reaper_host* processes (REAPER's plugin bridge) whose parent PID was the REAPER we started
# and that are still running. A killed parent leaves its children behind; the owner decides what to do with them.
function Report-ReaperHostChildren {
  param([int]$ParentPid, $After)
  try {
    $kids = @(Get-CimInstance -ClassName Win32_Process -Filter "ParentProcessId=$ParentPid" -ErrorAction Stop |
        Where-Object { $_.Name -like 'reaper_host*' -and ($null -eq $After -or $_.CreationDate -ge $After) })
    foreach ($k in $kids) {
      if (Get-Process -Id $k.ProcessId -ErrorAction SilentlyContinue) {
        Write-Warning "$($k.Name) PID $($k.ProcessId) (child of the REAPER we started, PID $ParentPid) is still running. It was NOT stopped; close it yourself if it is not needed."
      }
    }
  } catch { Write-Warning "Could not look for reaper_host* children of PID ${ParentPid}: $($_.Exception.Message)" }
}

# ----------------------------------------------------------------------------------------------------------------
# Preflight
# ----------------------------------------------------------------------------------------------------------------
if ($script:Dry) { Write-Dry 'dry run: no file is written, no process is started' }

$Scenes = @($Scenes | ForEach-Object { $_ -split ',' } | ForEach-Object { $_.Trim() } | Where-Object { $_ })

# Safety: nothing the script writes (copy, scene projects, output) may be, or contain, the owner's install; the
# VST3 folder must not be the install either.
# Both -ReaperSource and the fixed owner install path ($OwnerReaper) count.
foreach ($pair in @(@('TestRoot', $TestRoot), @('OutDir', $OutDir), @('Vst3Folder', $Vst3Folder))) {
  foreach ($other in @($ReaperSource, $OwnerReaper) | Select-Object -Unique) {
    if ((Test-IsUnderReal $pair[1] $other) -or (Test-IsUnderReal $other $pair[1])) {
      throw "$($pair[0]) ($($pair[1])) and the REAPER install ($other) must not be equal or contain each other."
    }
  }
}
if (-not (Test-Path -LiteralPath (Join-Path $ReaperSource 'reaper.exe'))) { throw "reaper.exe not found in $ReaperSource" }
if (-not (Test-Path -LiteralPath (Join-Path $ReaperSource 'reaper.ini'))) { throw "reaper.ini not found next to reaper.exe in $ReaperSource (not a portable install?)" }

$vst3Bundle = Join-Path $Vst3Folder 'TabScoreSync.vst3'
if (-not (Test-Path -LiteralPath $vst3Bundle)) {
  $m = "TabScoreSync.vst3 not found in $Vst3Folder"
  if ($script:Dry) { Write-Warning $m } else { throw $m }
}

# Scenes
$allScenes = @(Get-ChildItem -LiteralPath $SceneDir -Filter '*.lua' -File |
  Where-Object { $_.Name -notlike '*.phase2.lua' } | ForEach-Object { $_.BaseName } | Sort-Object)
if ($Scenes -contains 'all') { $selected = @($allScenes | Where-Object { $_ -notlike '_*' }) }
else {
  foreach ($s in $Scenes) { if ($allScenes -notcontains $s) { throw "Unknown scene '$s'. Available: $($allScenes -join ', ')" } }
  $selected = @($Scenes)
}

# Audio mode number (never guessed: a wrong guess could select ASIO).
$modeValue = $AudioModeValue
$audioModesFile = Join-Path $ScriptDir 'audio-modes.json'
$recordedModeValue = -1
if (Test-Path -LiteralPath $audioModesFile) {
  $j = Get-Content -LiteralPath $audioModesFile -Raw | ConvertFrom-Json
  if ($null -ne $j.PSObject.Properties[$AudioMode] -and $null -ne $j.$AudioMode) { $recordedModeValue = [int]$j.$AudioMode }
}
# -AudioModeValue may not contradict the recorded (verified) value.
if ($recordedModeValue -ge 0 -and $AudioModeValue -ge 0 -and $AudioModeValue -ne $recordedModeValue) {
  throw "-AudioModeValue $AudioModeValue differs from the value recorded in audio-modes.json for '$AudioMode' ($recordedModeValue); refusing."
}
if ($modeValue -lt 0) { $modeValue = $recordedModeValue }
if ($modeValue -eq 3) { throw 'Audio mode value 3 is ASIO in the owner''s reaper.ini; refusing (the harness never uses ASIO).' }
if ($modeValue -lt 0 -and -not $PrepareCopyOnly) {
  $m = "Audio mode number for '$AudioMode' is unknown (TODO: capture it once from the UI, see audio-modes.json, or pass -AudioModeValue)."
  if ($script:Dry) { Write-Warning $m } else { throw $m }
}
# WASAPI additionally needs a verified shared-mode value (REAPER's default may be exclusive mode, which could grab
# the owner's interface). Never guessed: only from audio-modes.json (key WASAPI_wasapi_mode) or -WasapiModeValue.
$wasapiModeValue = $WasapiModeValue
if ($wasapiModeValue -lt 0 -and (Test-Path -LiteralPath $audioModesFile)) {
  $j = Get-Content -LiteralPath $audioModesFile -Raw | ConvertFrom-Json
  if ($null -ne $j.PSObject.Properties['WASAPI_wasapi_mode'] -and $null -ne $j.WASAPI_wasapi_mode) { $wasapiModeValue = [int]$j.WASAPI_wasapi_mode }
}
# The same refusal applies to -PrepareCopyOnly: the copy is never configured for WASAPI without a verified shared mode.
if ($AudioMode -eq 'WASAPI' -and $wasapiModeValue -lt 0) {
  $m = "Refusing -AudioMode WASAPI: no verified shared-mode value for wasapi_mode (record it in audio-modes.json as WASAPI_wasapi_mode, or pass -WasapiModeValue). Use -AudioMode Dummy meanwhile (also for -PrepareCopyOnly)."
  if ($script:Dry) { Write-Warning $m } else { throw $m }
}
# Device allow-list: the string GetAudioDeviceInfo("MODE") must return for the verified mode, recorded in
# audio-modes.json as <AudioMode>_device_mode. The Lua harness aborts the scene (no save, REAPER is quit) unless the
# running device reports exactly this string. Unknown until the first real run: that run aborts and reports the string.
$expectedDeviceMode = ''
if (Test-Path -LiteralPath $audioModesFile) {
  $j = Get-Content -LiteralPath $audioModesFile -Raw | ConvertFrom-Json
  $p = $j.PSObject.Properties["${AudioMode}_device_mode"]
  if ($null -ne $p -and $null -ne $p.Value) { $expectedDeviceMode = ([string]$p.Value).Trim() }
}
if (-not $expectedDeviceMode -and -not $PrepareCopyOnly) {
  if ($recordedModeValue -lt 0) {
    # A mode number given only on the command line (not recorded) is trusted only together with a recorded device string.
    $m = "-AudioModeValue $AudioModeValue is not recorded in audio-modes.json and there is no ${AudioMode}_device_mode string there either. Record the verified mode number and device string first; only -PrepareCopyOnly may run without them."
    if ($script:Dry) { Write-Warning $m } else { throw $m }
  } else {
    Write-Warning "No expected device MODE string for '$AudioMode' in audio-modes.json (${AudioMode}_device_mode): the first scene will abort and report the actual GetAudioDeviceInfo(MODE) string; record it there after checking it is not ASIO."
    # Without the string the scene cannot tell ASIO from the intended device, so only one (warm-up) scene may run.
    if ($selected.Count -gt 1) {
      $m = "More than one scene selected ($($selected -join ', ')) while ${AudioMode}_device_mode is not recorded in audio-modes.json. Run one scene first (e.g. -Scenes _warmup), record the reported string, then run the rest."
      if ($script:Dry) { Write-Warning $m } else { throw $m }
    }
  }
}
# Setup of the isolated copy: REAPER with no asio keys may still default to ASIO device 0 (the owner's interface),
# so the owner must have unplugged it (or disabled its driver) before ever starting the copy.
if ($PrepareCopyOnly -and -not $IHaveDisconnectedTheAudioInterface) {
  $m = '-PrepareCopyOnly requires -IHaveDisconnectedTheAudioInterface: unplug the audio interface (or disable its driver) first, because REAPER with no asio keys may still default to ASIO device 0. See README One-time setup.'
  if ($script:Dry) { Write-Warning $m } else { throw $m }
}

# Disk space: diag logs go to C: (guard from CLAUDE.md: stop below 3 GB), copies and output to D:
foreach ($d in @('C', (Split-Path -Qualifier $TestRoot).TrimEnd(':'), (Split-Path -Qualifier $OutDir).TrimEnd(':')) | Select-Object -Unique) {
  $drive = Get-PSDrive -Name $d -ErrorAction SilentlyContinue
  if ($drive -and $drive.Free -lt 3GB) { throw "Less than 3 GB free on $d`:" }
}

# Another REAPER running (the owner's)?
$others = @(Get-Process -Name reaper -ErrorAction SilentlyContinue | Where-Object {
    -not $_.HasExited -and ((-not $_.Path) -or ((Get-FullPath $_.Path) -ine (Get-FullPath $CopyExe)))
  })
if ($others.Count -gt 0) {
  $m = "Another reaper.exe is running (PIDs: $($others.Id -join ', ')). Close it first (this script never stops it) or pass -AllowOtherReaper."
  if ($AllowOtherReaper -or $script:Dry) { Write-Warning $m } else { throw $m }
}

# A reaper.exe already running from the copy's own path (e.g. an earlier run that was left open): refuse, never stop it.
$mine = @(Get-Process -Name reaper -ErrorAction SilentlyContinue | Where-Object {
    -not $_.HasExited -and $_.Path -and ((Get-FullPath $_.Path) -ieq (Get-FullPath $CopyExe))
  })
if ($mine.Count -gt 0) {
  $m = "A reaper.exe is already running from the isolated copy ($CopyExe; PIDs: $($mine.Id -join ', ')). Close it yourself first (this script never stops a process it did not start)."
  if ($script:Dry) { Write-Warning $m } else { throw $m }
}

Write-Info "ReaperSource : $ReaperSource"
Write-Info "Isolated copy: $CopyDir"
Write-Info "VST3 folder  : $Vst3Folder"
Write-Info "Scenes       : $($selected -join ', ')"
Write-Info "Output       : $OutDir"
Write-Info "Audio        : $AudioMode mode=$modeValue ${SampleRate} Hz block $BlockSize"
Write-Info "TSS enable   : $EnableFile  -> diag folder $DiagDir"
Write-Info "If this window is closed mid-run, delete the leftover enable file with:"
$enableFileQ = $EnableFile.Replace("'", "''")
$enableMarkerQ = $EnableMarker.Replace("'", "''")
Write-Info "  `$c = Get-Content -LiteralPath '$enableFileQ' -Raw -ErrorAction SilentlyContinue; if (`$c -and `$c.Trim() -ceq '$enableMarkerQ') { Remove-Item -LiteralPath '$enableFileQ' -Force }"

# ----------------------------------------------------------------------------------------------------------------
# Isolated copy and configuration
# ----------------------------------------------------------------------------------------------------------------
# One try/finally around the whole run body: the lock is released last, after REAPER is stopped (Invoke-ReaperPhase)
# and Restore-DiagLog has run.
$summary = [System.Collections.Generic.List[object]]::new()
$startupLua = Join-Path $CopyDir 'Scripts\__startup.lua'
$startupMarker = '-- generated by tools/daw-harness/reaper/Run-ReaperScenes.ps1'
$script:StartupWritten = $false   # true only after this run wrote $startupLua
try {
if ($script:Dry) {
  Write-Dry "take an exclusive per-user run lock on $LockPath (held for the whole run)"
  if (Test-Path -LiteralPath $LockPath) {
    try { $lk = [System.IO.File]::Open($LockPath, 'Open', 'Read', 'None'); $lk.Dispose() } catch { Write-Warning "run lock $LockPath is held by another process" }
  }
} else { Open-RunLock }
$needCopy = $RefreshCopy -or -not (Test-Path -LiteralPath $CopyExe)
# Every write into, and every launch from, the copy is preceded by Assert-HarnessCopy (marker + never the owner's
# install). It runs for a dry run too, so a dangerous TestRoot is refused there as well.
if ($needCopy) {
  Assert-HarnessCopy -Action 'create or refresh the isolated copy' -WillCreate
  $script:MarkerPending = $script:Dry -and -not (Test-Path -LiteralPath (Join-Path $CopyDir $CopyMarkerName))
  # Excluded: recorded media/backups, docs, render queue, caches, window positions and recent lists (not needed).
  # Kept on purpose: ColorThemes and Data (REAPER may need its default theme), reaper-reginfo2.ini; reaper.ini is
  # copied separately (below) as reaper.ini.pristine and written back cleaned. UNVERIFIED that nothing excluded is needed.
  $xd = @('REAPER Media', 'Docs', 'QueuedRenders', 'MetadataCaches', 'Backups')
  # reaper.ini is NOT copied by robocopy: the owner's raw ini (ASIO, recent list) must never exist in the copy.
  $xf = @('*.log', '*.rpp-bak', 'REAPER-wndpos.ini', 'reaper-recentfx.ini', 'reaper.ini', 'reaper.ini.pristine')
  $roboArgs = @($ReaperSource, $CopyDir, '/E', '/R:1', '/W:1', '/NFL', '/NDL', '/NP', '/NJH', '/NJS', '/XD') + $xd + @('/XF') + $xf
  Invoke-Mutation ("write marker $CopyDir\$CopyMarkerName, then robocopy " + ($roboArgs -join ' ')) {
    New-Item -ItemType Directory -Force -Path $TestRoot, $CopyDir | Out-Null
    # The marker goes in first (before any copied file), so an interrupted copy is still recognised as the harness's.
    $markerPath = Join-Path $CopyDir $CopyMarkerName
    if (-not (Test-Path -LiteralPath $markerPath)) {
      [pscustomobject]@{ guid = [guid]::NewGuid().ToString(); source = $ReaperSource; created = (Get-Date).ToString('s'); tool = 'tools/daw-harness/reaper' } |
        ConvertTo-Json | Set-Content -LiteralPath $markerPath -Encoding utf8NoBOM
    }
    Assert-HarnessCopy -Action 'copy the REAPER install' -SkipIniCheck
    # A refresh over a copy with an older (possibly raw) reaper.ini: remove it first (the marker was just verified).
    Remove-Item -LiteralPath (Join-Path $CopyDir 'reaper.ini') -Force -ErrorAction SilentlyContinue
    & robocopy @roboArgs | Out-Host
    if ($LASTEXITCODE -ge 8) { throw "robocopy failed with exit code $LASTEXITCODE" }
    $global:LASTEXITCODE = 0
    # The owner's ini goes straight to reaper.ini.pristine, and the cleaned reaper.ini is written in this same step,
    # so reaper.ini in the copy is never the raw one.
    Copy-Item -LiteralPath (Join-Path $ReaperSource 'reaper.ini') -Destination (Join-Path $CopyDir 'reaper.ini.pristine') -Force
    $vstIni = Join-Path $CopyDir 'reaper-vstplugins64.ini'
    if (Test-Path -LiteralPath $vstIni) { Copy-Item -LiteralPath $vstIni -Destination "$vstIni.pristine" -Force }
    $cleanIni = Get-ConfiguredIni -PristinePath (Join-Path $CopyDir 'reaper.ini.pristine') -VstFolder $Vst3Folder -Mode $AudioMode -ModeValue $modeValue -WasapiMode $wasapiModeValue -Rate $SampleRate -Block $BlockSize
    $tmpIni = Join-Path $CopyDir 'reaper.ini.tmp'
    Write-IniLines $tmpIni $cleanIni
    Move-Item -LiteralPath $tmpIni -Destination (Join-Path $CopyDir 'reaper.ini') -Force
  }
}

# reaper.ini edits always start from the pristine copy so the run is idempotent.
Assert-HarnessCopy -Action 'write the copy''s reaper.ini' -SkipIniCheck
$pristineIni = Join-Path $CopyDir 'reaper.ini.pristine'
$iniSource = if (Test-Path -LiteralPath $pristineIni) { $pristineIni } else { Join-Path $ReaperSource 'reaper.ini' }
$newIni = Get-ConfiguredIni -PristinePath $iniSource -VstFolder $Vst3Folder -Mode $AudioMode -ModeValue $modeValue -WasapiMode $wasapiModeValue -Rate $SampleRate -Block $BlockSize
Invoke-Mutation "write $CopyDir\reaper.ini (vstpath64 + [audioconfig])" {
  Write-IniLines (Join-Path $CopyDir 'reaper.ini') $newIni
}
if ($script:Dry) {
  Write-Dry 'resulting key lines of the configured reaper.ini:'
  Write-Dry ("  [REAPER] vstpath64=" + (Get-IniValue $newIni 'REAPER' 'vstpath64'))
  Write-Dry ("  [asiochan] section " + $(if ($newIni -match '^\s*\[asiochan\]') { 'PRESENT (unexpected)' } else { 'absent' }))
  foreach ($k in 'mode', 'dummy_srate', 'dummy_blocksize', 'wasapi_srate', 'wasapi_bs', 'wasapi_mode', 'asio_driver', 'asio_driver_name') {
    $v = Get-IniValue $newIni 'audioconfig' $k
    Write-Dry ("  [audioconfig] $k=" + $(if ($null -eq $v) { '(absent)' } else { $v }))
  }
}

# Force a plugin rescan: an empty cache. UNVERIFIED that REAPER 7.86 rescans the VST paths at start-up when the
# cache has no entries (otherwise run the _warmup scene, or press Re-scan once in the copy's preferences).
Assert-HarnessCopy -Action 'reset the copy''s plugin cache'
Invoke-Mutation "reset $CopyDir\reaper-vstplugins64.ini (empty plugin cache => rescan)" {
  [System.IO.File]::WriteAllLines((Join-Path $CopyDir 'reaper-vstplugins64.ini'), @('[vstcache]'), [System.Text.Encoding]::Latin1)
}

if ($PrepareCopyOnly) {
  Close-RunLock
  Write-Info ''
  Write-Info "Isolated copy is ready: $CopyExe"
  Write-Info 'The copy has NO audio mode, NO asio_* key and NO [asiochan] section (removed). Whether REAPER'
  Write-Info 'then defaults to a non-ASIO device is UNVERIFIED: check Options > Preferences > Audio > Device IMMEDIATELY when'
  Write-Info 'the copy opens. The audio interface must be unplugged (or its driver disabled) before you start the copy.'
  Write-Info 'Setup step (owner, once): start it, choose Dummy Audio (and WASAPI) in Options > Preferences > Audio > Device,'
  Write-Info "close REAPER, read '[audioconfig] mode=' from $CopyDir\reaper.ini and put the number into audio-modes.json."
  exit 0
}

# Never run a scene without a verified, non-ASIO mode number (a dry run only reports it).
if ($modeValue -lt 0 -and -not $script:Dry) {
  throw "Refusing to run scenes: no verified audio mode number for '$AudioMode' (audio-modes.json / -AudioModeValue)."
}

# Optional fallback: run the scene from Scripts\__startup.lua (only inside the copy).
Assert-HarnessCopy -Action 'touch the copy''s Scripts folder'
if ($LuaViaStartupScript) {
  Invoke-Mutation "write $startupLua (runs the scene named in TSS_HARNESS_SCENE_LUA)" {
    New-Item -ItemType Directory -Force -Path (Split-Path $startupLua) | Out-Null
    Set-Content -LiteralPath $startupLua -Encoding utf8NoBOM -Value @(
      $startupMarker,
      'local p = os.getenv("TSS_HARNESS_SCENE_LUA")',
      'if p and p ~= "" then dofile(p) end')
    $script:StartupWritten = $true   # set only after this run has written the file
  }
} elseif ((Test-Path -LiteralPath $startupLua) -and ((Get-Content -LiteralPath $startupLua -TotalCount 1) -eq $startupMarker)) {
  Invoke-Mutation "remove stale $startupLua (generated by an earlier run)" { Remove-Item -LiteralPath $startupLua -Force }
}

# Scene projects (.rpp) from the template
if ($script:Dry) {
  & $MakeScript -SceneDir $SceneDir -OutDir $ProjDir -Scenes $selected -SampleRate $SampleRate -DryRun | Out-Null
} else {
  New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
  & $MakeScript -SceneDir $SceneDir -OutDir $ProjDir -Scenes $selected -SampleRate $SampleRate | Out-Null
}

# ----------------------------------------------------------------------------------------------------------------
# Run
# ----------------------------------------------------------------------------------------------------------------
function Invoke-ReaperPhase {
  param([string]$Scene, [int]$Phase, [string]$ProjectPath, [string]$LuaPath)

  $sceneOut = Join-Path $OutDir $Scene
  $suffix = if ($Phase -eq 1) { '' } else { ".phase$Phase" }
  $paths = [ordered]@{
    csv    = Join-Path $sceneOut "$Scene$suffix.csv"
    model  = Join-Path $sceneOut "$Scene.model$suffix.json"
    marker = Join-Path $sceneOut "done.phase$Phase.json"
    config = Join-Path $sceneOut "config.phase$Phase.lua"
    render = Join-Path $sceneOut 'render'
    logs   = Join-Path $sceneOut 'tss-logs'
  }
  # Written by the Lua harness next to the config when it fails before it has a CSV (config/CSV cannot be opened).
  $paths.fatal = "$($paths.config).fatal.txt"

  $argv = @('-nosplash', '-newinst', $ProjectPath)
  if (-not $LuaViaStartupScript) { $argv += $LuaPath }
  $argv += $ExtraReaperArgs

  if ($script:Dry) {
    Write-Dry "scene '$Scene' phase ${Phase}: write $($paths.config), start: $CopyExe $($argv -join ' ')"
    Write-Dry "  env TSS_HARNESS_CONFIG=$($paths.config) TSS_HARNESS_LIB=$LibDir; wait for $($paths.marker) (timeout ${TimeoutSec}s)"
    Write-Dry "  then stop only that PID if still running; copy new $DiagDir\tss-*.log and the CSV to $sceneOut"
    return [pscustomobject]@{ Scene = $Scene; Phase = $Phase; Result = 'DRY-RUN'; Message = ''; Seconds = 0; CsvRows = 0; TssLogs = 0; LogKB = 0; Killed = $false }
  }

  # REAPER rewrites its whole config on quit (device keys such as ks_*/asio_*, [Recent], ...), so the ini written once
  # at the start of the run is no longer clean in the next phase. Regenerate it from the pristine copy before EVERY
  # launch (temp file in the copy folder, then move over reaper.ini), and only then run the launch check.
  Assert-HarnessCopy -Action 'rewrite the copy''s reaper.ini before a launch' -SkipIniCheck
  $phaseSource = if (Test-Path -LiteralPath $pristineIni) { $pristineIni } else { Join-Path $ReaperSource 'reaper.ini' }
  $phaseIni = Get-ConfiguredIni -PristinePath $phaseSource -VstFolder $Vst3Folder -Mode $AudioMode -ModeValue $modeValue -WasapiMode $wasapiModeValue -Rate $SampleRate -Block $BlockSize -Quiet
  $phaseTmp = Join-Path $CopyDir 'reaper.ini.tmp'
  Write-IniLines $phaseTmp $phaseIni
  Move-Item -LiteralPath $phaseTmp -Destination (Join-Path $CopyDir 'reaper.ini') -Force
  Assert-HarnessCopy -Action 'launch REAPER' -RequireIni
  New-Item -ItemType Directory -Force -Path $sceneOut, $paths.render, $paths.logs | Out-Null
  foreach ($p in @($paths.csv, $paths.marker, $paths.fatal)) { Remove-Item -LiteralPath $p -Force -ErrorAction SilentlyContinue }

  $maxRuntime = [Math]::Max(20, $TimeoutSec - 20)
  # Names of the tss-*.log files that exist BEFORE REAPER starts (the Lua side must not list them later: by then
  # the first log of this phase may already exist, e.g. in phase 2 of save_reopen).
  $before = @(Get-DiagLogNames)
  $beforeLua = ($before | ForEach-Object { ConvertTo-LuaString $_ }) -join ', '
  $cfg = @(
    'return {'
    "  scene = $(ConvertTo-LuaString $Scene),"
    "  phase = $Phase,"
    "  project_path = $(ConvertTo-LuaString $ProjectPath),"
    "  ini_path = $(ConvertTo-LuaString (Join-Path $CopyDir 'reaper.ini')),"
    "  csv_path = $(ConvertTo-LuaString $paths.csv),"
    "  model_path = $(ConvertTo-LuaString $paths.model),"
    "  marker_path = $(ConvertTo-LuaString $paths.marker),"
    "  render_dir = $(ConvertTo-LuaString $paths.render),"
    "  diag_dir = $(ConvertTo-LuaString $DiagDir),"
    "  sample_rate = $SampleRate,"
    "  block_size = $BlockSize,"
    "  audio_mode = $(ConvertTo-LuaString $AudioMode),"
    "  expected_device_mode = $(ConvertTo-LuaString $expectedDeviceMode),"
    "  log_wait_sec = $LogWaitSec,"
    "  logs_before = { $beforeLua },"
    "  max_runtime_s = $maxRuntime,"
    "  quit_on_finish = true,"
    "  tss_names = { $(($TssNames | ForEach-Object { ConvertTo-LuaString $_ }) -join ', ') },"
    '}'
  )
  Set-Content -LiteralPath $paths.config -Value $cfg -Encoding utf8NoBOM

  $psi = [System.Diagnostics.ProcessStartInfo]::new($CopyExe)
  $psi.UseShellExecute = $false
  $psi.WorkingDirectory = $CopyDir
  foreach ($a in $argv) { $psi.ArgumentList.Add($a) }
  $psi.Environment['TSS_HARNESS_CONFIG'] = $paths.config
  $psi.Environment['TSS_HARNESS_LIB'] = $LibDir
  $psi.Environment['TSS_HARNESS_SCENE_LUA'] = $LuaPath

  $sw = [System.Diagnostics.Stopwatch]::StartNew()
  $proc = [System.Diagnostics.Process]::Start($psi)
  Write-Info "  started REAPER PID $($proc.Id) for '$Scene' phase $Phase"
  $killed = $false
  $result = 'TIMEOUT'; $message = "no done marker within ${TimeoutSec}s"
  $lastNag = 0.0
  try {
    while ($true) {
      if (Test-Path -LiteralPath $paths.marker) { break }
      if (Test-Path -LiteralPath $paths.fatal) { break }
      if ($proc.HasExited) { break }
      if ($sw.Elapsed.TotalSeconds -ge $TimeoutSec) { break }
      if ($AutoClickNag -and $sw.Elapsed.TotalSeconds -lt 90 -and ($sw.Elapsed.TotalSeconds - $lastNag) -ge 2) {
        $lastNag = $sw.Elapsed.TotalSeconds
        if (Invoke-NagClick -TargetPid $proc.Id) { Write-Info '  clicked the evaluation dialog' }
      }
      Start-Sleep -Milliseconds 500
    }
    if (Test-Path -LiteralPath $paths.marker) {
      $m = Get-Content -LiteralPath $paths.marker -Raw | ConvertFrom-Json
      $result = switch ($m.status) { 'ok' { 'OK' } 'abort' { 'ABORT' } 'timeout' { 'TIMEOUT' } default { 'ERROR' } }
      $message = [string]$m.message
      # REAPER should quit on its own now; give it time, then stop only this PID.
      if (-not $proc.WaitForExit(20000)) { $killed = Stop-OwnProcess $proc 'did not exit after the done marker' }
    } elseif (Test-Path -LiteralPath $paths.fatal) {
      $result = 'FATAL'
      $message = ((Get-Content -LiteralPath $paths.fatal -Raw) -replace '\s+', ' ').Trim()
      if (-not $proc.WaitForExit(20000)) { $killed = Stop-OwnProcess $proc 'did not exit after the fatal marker' }
    } elseif ($proc.HasExited) {
      $result = 'FAIL'
      $message = "REAPER exited (code $($proc.ExitCode)) without a done marker (forwarded to another instance? script not run? crash?)"
    } else {
      $killed = Stop-OwnProcess $proc "timeout ${TimeoutSec}s"
    }
  } finally {
    # Always make sure our own process is gone, whatever happened above.
    if (-not $proc.HasExited) { $killed = (Stop-OwnProcess $proc 'cleanup') -or $killed }
  }
  $sw.Stop()
  Start-Sleep -Seconds 1   # let TSS flush and close its log file

  # Collect new TSS logs (names not present before the phase) and the render output.
  $newNames = @(Get-DiagLogNames | Where-Object { $before -notcontains $_ })
  $bytes = 0
  foreach ($n in $newNames) {
    $src = Join-Path $DiagDir $n
    Copy-Item -LiteralPath $src -Destination $paths.logs -Force
    $bytes += (Get-Item -LiteralPath $src).Length
  }
  $rows = 0
  if (Test-Path -LiteralPath $paths.csv) { $rows = @([System.IO.File]::ReadLines($paths.csv)).Count - 1 }

  [pscustomobject]@{
    Scene = $Scene; Phase = $Phase; Result = $result; Message = $message
    Seconds = [Math]::Round($sw.Elapsed.TotalSeconds, 1); CsvRows = $rows
    TssLogs = $newNames.Count; LogKB = [Math]::Round($bytes / 1KB); Killed = $killed
  }
}

  if (-not $script:Dry) { New-Item -ItemType Directory -Force -Path $OutDir | Out-Null }
  # TSS keeps only the newest 20 logs (plus files changed in the last 10 minutes) and a full run creates ~18, so the
  # owner's older logs could be pruned: copy (never move) every existing log before the first phase.
  $existingLogs = @(if (Test-Path -LiteralPath $DiagDir) { Get-ChildItem -LiteralPath $DiagDir -Filter 'tss-*.log' -File })
  if ($script:Dry) {
    Write-Dry "would copy $($existingLogs.Count) existing tss-*.log file(s) from $DiagDir to $OutDir\preexisting-logs"
  } else {
    $preDir = Join-Path $OutDir 'preexisting-logs'
    New-Item -ItemType Directory -Force -Path $preDir | Out-Null
    foreach ($f in $existingLogs) { Copy-Item -LiteralPath $f.FullName -Destination $preDir -Force }
    Write-Info "Copied $($existingLogs.Count) existing tss-*.log file(s) to $preDir (TSS prunes old logs)"
  }
  Enable-DiagLog -BackupDir $OutDir

  if (-not $script:Dry) {
    $tssBinary = Get-ChildItem -LiteralPath $vst3Bundle -Recurse -File -Filter '*.vst3' -ErrorAction SilentlyContinue | Select-Object -First 1
    if (-not $tssBinary -and (Test-Path -LiteralPath $vst3Bundle -PathType Leaf)) { $tssBinary = Get-Item -LiteralPath $vst3Bundle }
    $git = try { (& git -C $ScriptDir rev-parse --short HEAD 2>$null) } catch { '' }
    [pscustomobject]@{
      started = (Get-Date).ToString('s'); reaper_version = (Get-Item $CopyExe).VersionInfo.FileVersion
      vst3_folder = $Vst3Folder; vst3_sha256 = if ($tssBinary) { (Get-FileHash -LiteralPath $tssBinary.FullName -Algorithm SHA256).Hash } else { '' }
      harness_commit = "$git"; audio_mode = $AudioMode; audio_mode_value = $modeValue; expected_device_mode = $expectedDeviceMode; sample_rate = $SampleRate; block_size = $BlockSize
      scenes = $selected; timeout_sec = $TimeoutSec; lua_via_startup = [bool]$LuaViaStartupScript
    } | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $OutDir 'run-info.json') -Encoding utf8NoBOM
  }

  foreach ($scene in $selected) {
    Write-Info "== scene $scene"
    $rpp = Join-Path $ProjDir "$scene.rpp"
    $r1 = Invoke-ReaperPhase -Scene $scene -Phase 1 -ProjectPath $rpp -LuaPath (Join-Path $SceneDir "$scene.lua")
    $summary.Add($r1)
    $phase2 = Join-Path $SceneDir "$scene.phase2.lua"
    if ((Test-Path -LiteralPath $phase2) -and ($r1.Result -in @('OK', 'DRY-RUN'))) {
      # Second phase: relaunch the project the first phase saved.
      $summary.Add((Invoke-ReaperPhase -Scene $scene -Phase 2 -ProjectPath $rpp -LuaPath $phase2))
    }
  }
} finally {
  # Order matters: REAPER is already stopped (Invoke-ReaperPhase), then the enable file, then the lock.
  Restore-DiagLog
  # Delete the startup script only if THIS run wrote it and it still carries our marker on the first line.
  if ($script:StartupWritten -and -not $script:Dry -and (Test-Path -LiteralPath $startupLua)) {
    try {
      if ((Get-Content -LiteralPath $startupLua -TotalCount 1) -ceq $startupMarker) {
        Remove-Item -LiteralPath $startupLua -Force -ErrorAction SilentlyContinue
      }
    } catch { }
  }
  Close-RunLock
}

# ----------------------------------------------------------------------------------------------------------------
# Summary
# ----------------------------------------------------------------------------------------------------------------
Write-Info ''
Write-Info "Summary (output: $OutDir)"
$summary | Format-Table Scene, Phase, Result, Seconds, CsvRows, TssLogs, LogKB, Killed, Message -AutoSize -Wrap | Out-Host
$bad = @($summary | Where-Object { $_.Result -notin @('OK', 'DRY-RUN') })
if ($bad.Count -gt 0) { Write-Warning "$($bad.Count) phase(s) did not finish OK."; exit 1 }
exit 0
