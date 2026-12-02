# SPDX-License-Identifier: AGPL-3.0-or-later
# Copyright (C) 2026 Shin-plaster
# Writes one minimal REAPER project (.rpp) per scene from scenes/template.rpp. The initial tempo and time
# signature come from the scene's own header line, e.g.   --@project tempo=100 sig=3/4
# (single source of truth: the Lua scene verifies at runtime that the project matches its model).
# TSS is inserted by the Lua scene at runtime, so no plugin chunk is needed yet.
#
# Planned "chunk template" approach (NOT implemented): for scenes that need a score open in TSS, the owner saves a
# project during the rehearsal in which TSS has the score loaded; the <FXCHAIN ...> block of that track is cut out of
# the saved .rpp (it is plain text) and stored as scenes/chunks/<scene>.fxchain.txt. This script would then replace
# the {{TRACK_FXCHAIN}} placeholder (currently replaced by nothing) with that block, and the Lua scene would call
# H.find_tss() instead of H.add_tss(). If a plain-text chunk is not enough, the alternative is a small CLI that
# builds the TSS state bytes (core serializeState) and wraps them the way REAPER wraps VST3 chunks.
#
# Usage: pwsh Make-SceneProjects.ps1 -OutDir D:\TabScoreSync-reaper-test\scenes [-Scenes basic_play,loop_bars] [-DryRun]
#Requires -Version 7.0
[CmdletBinding()]
param(
  [string]$SceneDir = (Join-Path $PSScriptRoot 'scenes'),
  [Parameter(Mandatory)][string]$OutDir,
  [string[]]$Scenes = @('all'),
  [int]$SampleRate = 48000,
  [switch]$DryRun
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$template = Get-Content -LiteralPath (Join-Path $SceneDir 'template.rpp') -Raw
$Scenes = @($Scenes | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
$files = Get-ChildItem -LiteralPath $SceneDir -Filter '*.lua' -File |
  Where-Object { $_.Name -notlike '*.phase2.lua' }
if ($Scenes -notcontains 'all') {
  $files = $files | Where-Object { $Scenes -contains $_.BaseName }
} else {
  $files = $files | Where-Object { $_.BaseName -notlike '_*' }
}

if (-not $DryRun) { New-Item -ItemType Directory -Force -Path $OutDir | Out-Null }

foreach ($f in $files) {
  $tempo = 120; $num = 4; $den = 4
  foreach ($line in (Get-Content -LiteralPath $f.FullName -TotalCount 12)) {
    if ($line -match '^\s*--@project\s+(.*)$') {
      $h = $Matches[1]
      if ($h -match 'tempo=([0-9.]+)') { $tempo = [double]$Matches[1] }
      if ($h -match 'sig=(\d+)/(\d+)') { $num = [int]$Matches[1]; $den = [int]$Matches[2] }
      break
    }
  }
  $guid = [guid]::NewGuid().ToString('B').ToUpperInvariant()
  $text = $template.
    Replace('{{SAMPLERATE}}', "$SampleRate").
    Replace('{{TEMPO}}', $tempo.ToString([System.Globalization.CultureInfo]::InvariantCulture)).
    Replace('{{TS_NUM}}', "$num").
    Replace('{{TS_DEN}}', "$den").
    Replace('{{TRACK_NAME}}', 'tss1').
    Replace('{{TRACK_GUID}}', $guid).
    Replace('{{TRACK_FXCHAIN}}', '')
  $lines = $text -split "\r?\n" | Where-Object { $_.Trim() -ne '' }
  $out = Join-Path $OutDir ($f.BaseName + '.rpp')
  if ($DryRun) {
    Write-Host ("[DRY-RUN] write {0}  (tempo {1}, {2}/{3}, {4} Hz)" -f $out, $tempo, $num, $den, $SampleRate) -ForegroundColor Yellow
  } else {
    [System.IO.File]::WriteAllText($out, (($lines -join "`n") + "`n"), [System.Text.UTF8Encoding]::new($false))
  }
  [pscustomobject]@{ Scene = $f.BaseName; Path = $out; Tempo = $tempo; Num = $num; Den = $den }
}
