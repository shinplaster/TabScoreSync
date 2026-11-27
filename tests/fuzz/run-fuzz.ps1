# SPDX-License-Identifier: AGPL-3.0-or-later
# Copyright (C) 2026 Shin-plaster

<#
.SYNOPSIS
    Builds and runs the libFuzzer targets of tests/fuzz (PowerShell 7, Windows, MSVC + AddressSanitizer).

.DESCRIPTION
    Everything this script writes (build tree, seeds, corpus, artifacts, logs) goes below -WorkDir, which has no default
    and must not be on the system drive (the drive that is nearly full): pass a folder on a big drive, such as
    D:\TabScoreSync-fuzz\local. Free space on the system drive and on the WorkDir drive is checked before every target and
    every 60 seconds while it runs; below -MinFreeGB the fuzzers are killed and the script exits with 3.

    Exit codes: 0 = no finding; 1 = at least one crash / timeout / oom artifact; 2 = bad arguments or a build failure;
    3 = the free-space guard fired.

.EXAMPLE
    pwsh tests/fuzz/run-fuzz.ps1 -WorkDir D:\TabScoreSync-fuzz\local -SecondsPerTarget 3600 -Jobs 4
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$WorkDir,
    [ValidateSet('fuzz_gp_archive', 'fuzz_gpif_xml', 'fuzz_plugin_state', 'fuzz_audio_decode')]
    [string[]]$Targets = @('fuzz_gp_archive', 'fuzz_gpif_xml', 'fuzz_plugin_state', 'fuzz_audio_decode'),
    [ValidateRange(1, 21600)][int]$SecondsPerTarget = 600,
    [ValidateRange(1, 16)][int]$Jobs = 4,
    [double]$MinFreeGB = 3,
    [switch]$SkipBuild,
    [switch]$AllowSystemDrive,
    # Stop one target (and mark the run as failed) when it has produced more artifacts than this.
    [ValidateRange(1, 100000)][int]$MaxArtifacts = 50
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$repo = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$WorkDir = [IO.Path]::GetFullPath($WorkDir)
$systemDrive = [IO.Path]::GetPathRoot($env:SystemRoot)
$workDrive = [IO.Path]::GetPathRoot($WorkDir)

function Get-FreeGB([string]$root) {
    return ([IO.DriveInfo]::new($root)).AvailableFreeSpace / 1GB
}

# With $ErrorActionPreference = 'Stop', Write-Error would throw before the exit code is set: print and exit instead.
function Fail([int]$code, [string]$message) {
    [Console]::Error.WriteLine($message)
    exit $code
}

if ($workDrive -ieq $systemDrive -and -not $AllowSystemDrive) {
    Fail 2 "WorkDir $WorkDir is on the system drive $systemDrive. Use a folder on another drive (or pass -AllowSystemDrive)."
}

# Everything the tools write to the temp folder goes below WorkDir: libFuzzer's -fork mode keeps the corpus, logs and merge
# files of its jobs there, and cl / link write their temporary files there. This is done before the VS developer shell is
# entered (which would copy the old values), and the folder is emptied of libFuzzerTemp.* at the start and at the end.
$tmpDir = Join-Path $WorkDir 'tmp'

# One run per WorkDir: a second run would delete the libFuzzerTemp.* of the first and share its corpus and artifacts. The
# lock file stays open (not shared) until this process ends, so a crashed run never leaves a stale lock behind.
New-Item -ItemType Directory -Force $WorkDir | Out-Null
try {
    $script:workDirLock = [IO.File]::Open((Join-Path $WorkDir 'run.lock'), 'OpenOrCreate', 'ReadWrite', 'None')
}
catch {
    Fail 2 "Another run is using $WorkDir (run.lock is held). Wait for it to end or use another -WorkDir."
}
New-Item -ItemType Directory -Force $tmpDir | Out-Null
$env:TMP = $tmpDir
$env:TEMP = $tmpDir
function Remove-FuzzerTemp {
    Get-ChildItem -LiteralPath $tmpDir -Filter 'libFuzzerTemp.*' -Force -ErrorAction SilentlyContinue |
        Remove-Item -Recurse -Force -ErrorAction SilentlyContinue
}
Remove-FuzzerTemp

# Returns a message when a drive is below the limit, else $null.
function Test-DiskGuard {
    foreach ($root in @($systemDrive, $workDrive) | Select-Object -Unique) {
        $free = Get-FreeGB $root
        if ($free -lt $MinFreeGB) {
            return ('Free space on {0} is {1:N2} GB, below the limit of {2} GB' -f $root, $free, $MinFreeGB)
        }
    }
    return $null
}

# The fuzzer that this script started (null when none runs). Only its process tree is ever killed, so that a CI run and a
# local campaign on the same machine never touch each other.
$script:fuzzer = $null
function Stop-Fuzzers {
    if ($null -ne $script:fuzzer -and -not $script:fuzzer.HasExited) {
        & taskkill.exe /PID $script:fuzzer.Id /T /F *> $null
        $script:fuzzer.WaitForExit(10000) | Out-Null
    }
}

# Quotes one argument for Start-Process (which joins the list with spaces): a value with spaces is put in quotes, and a
# trailing backslash is doubled so that it does not escape the closing quote.
function ConvertTo-QuotedArg([string]$value) {
    if ($value -notmatch '[\s"]') { return $value }
    $bs = [string][char]92
    $escaped = $value.Replace('"', $bs + '"')
    if ($escaped.EndsWith($bs)) { $escaped += $bs }
    return '"' + $escaped + '"'
}

try {
    $guard = Test-DiskGuard
    if ($guard) { Fail 3 "$guard. Not starting." }

    $buildDir = Join-Path $WorkDir 'build'
    $seedDir = Join-Path $WorkDir 'seeds'
    $logDir = Join-Path $WorkDir 'logs'
    New-Item -ItemType Directory -Force $WorkDir, $logDir | Out-Null

    # ---------------------------------------------------------------------------------------------------------------------
    # Visual Studio developer environment (the same way as ci.yml)
    # ---------------------------------------------------------------------------------------------------------------------
    $vs = $null
    if (-not (Get-Command cl -ErrorAction SilentlyContinue)) {
        $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
        $vs = & $vswhere -latest -products * -version '[17.0,18.0)' `
            -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
        if (-not $vs) { Fail 2 'Visual Studio 2022 with the C++ toolset was not found' }
        Import-Module (Join-Path $vs 'Common7\Tools\Microsoft.VisualStudio.DevShell.dll')
        Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64' | Out-Null
        if (-not (Get-Command ninja -ErrorAction SilentlyContinue)) {
            $env:PATH = (Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja') + ';' + $env:PATH
        }
    }

    # cmake is not on PATH on a machine with only the Build Tools: use the one that ships with them.
    $cmake = (Get-Command cmake -ErrorAction SilentlyContinue)?.Source
    if (-not $cmake) {
        $cmake = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
    }

    # ---------------------------------------------------------------------------------------------------------------------
    # Build
    # ---------------------------------------------------------------------------------------------------------------------
    if (-not $SkipBuild) {
        Write-Host "== Configure and build in $buildDir"
        # -B is always passed: the preset's own folder is on the system drive.
        & $cmake -S $repo -B $buildDir --preset windows-fuzz 2>&1 | Tee-Object (Join-Path $logDir 'configure.log') | Select-Object -Last 3
        if ($LASTEXITCODE -ne 0) { Fail 2 'configure failed (see logs\configure.log)' }
        & $cmake --build $buildDir --target ($Targets + 'fuzz_seedgen') 2>&1 | Tee-Object (Join-Path $logDir 'build.log') | Select-Object -Last 3
        if ($LASTEXITCODE -ne 0) { Fail 2 'build failed (see logs\build.log)' }
    }

    foreach ($t in $Targets + 'fuzz_seedgen') {
        if (-not (Test-Path (Join-Path $buildDir "tests\fuzz\$t.exe"))) { Fail 2 "Missing $t.exe in $buildDir (run without -SkipBuild)" }
    }

    # ---------------------------------------------------------------------------------------------------------------------
    # Seeds (regenerated every run; never committed)
    # ---------------------------------------------------------------------------------------------------------------------
    Write-Host '== Seeds'
    $fixtures = Join-Path $repo 'tests\fixtures'
    $gpSeeds = Join-Path $seedDir 'gp'
    $gpifSeeds = Join-Path $seedDir 'gpif'
    $stateSeeds = Join-Path $seedDir 'state'
    $audioSeeds = Join-Path $seedDir 'audio'
    New-Item -ItemType Directory -Force $gpSeeds, $gpifSeeds, $stateSeeds, $audioSeeds | Out-Null
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    foreach ($gp in Get-ChildItem $fixtures -Filter *.gp) {
        Copy-Item $gp.FullName $gpSeeds -Force
        try {
            $zip = [IO.Compression.ZipFile]::OpenRead($gp.FullName)
            try {
                $entry = $zip.GetEntry('Content/score.gpif')
                if ($entry) {
                    [IO.Compression.ZipFileExtensions]::ExtractToFile($entry, (Join-Path $gpifSeeds ($gp.BaseName + '.gpif')), $true)
                }
                # The embedded audio of the fixtures that have an audio track (libFuzzer cuts them to -max_len).
                # The fixture itself too: fuzz_audio_decode reads a .gp (PK...) through readEntry.
                $assets = @($zip.Entries | Where-Object { $_.FullName -like 'Content/Assets/?*' })
                foreach ($asset in $assets) {
                    [IO.Compression.ZipFileExtensions]::ExtractToFile($asset, (Join-Path $audioSeeds ($gp.BaseName + '-' + $asset.Name)), $true)
                }
                if ($assets.Count -gt 0) { Copy-Item $gp.FullName $audioSeeds -Force }
            }
            finally { $zip.Dispose() }
        }
        catch { Write-Warning "Could not extract the score from $($gp.Name): $_" }
    }
    & (Join-Path $buildDir 'tests\fuzz\fuzz_seedgen.exe') $stateSeeds $fixtures $audioSeeds
    if ($LASTEXITCODE -ne 0) { Fail 2 'fuzz_seedgen failed' }

    $seedsOf = @{
        fuzz_gp_archive   = $gpSeeds
        fuzz_gpif_xml     = $gpifSeeds
        fuzz_plugin_state = $stateSeeds
        fuzz_audio_decode = $audioSeeds
    }
    $dict = Join-Path $PSScriptRoot 'gpif.dict'

    # ---------------------------------------------------------------------------------------------------------------------
    # Run
    # ---------------------------------------------------------------------------------------------------------------------
    $summary = @()
    $findings = 0
    $guardMessage = $null

    foreach ($target in $Targets) {
        $guard = Test-DiskGuard
        if ($guard) { $guardMessage = $guard; break }

        $corpus = Join-Path $WorkDir "corpus\$target"
        $artifacts = Join-Path $WorkDir "artifacts\$target"
        New-Item -ItemType Directory -Force $corpus, $artifacts | Out-Null
        $log = Join-Path $logDir "$target.log"
        $errLog = Join-Path $logDir "$target.stderr.log"
        $exe = Join-Path $buildDir "tests\fuzz\$target.exe"

        # The seeds go in as a second corpus folder: libFuzzer reads both and writes new inputs to the FIRST one only,
        # so the persistent corpus grows and the seeds are never copied into it.
        $fuzzerArgs = @(
            $corpus, $seedsOf[$target],
            # The audio target works on small files (big ones are covered by unit tests): smaller inputs, more runs.
            $(if ($target -eq 'fuzz_audio_decode') { '-max_len=65536' } else { '-max_len=262144' }),
            '-rss_limit_mb=2048', '-timeout=10',
            "-max_total_time=$SecondsPerTarget",
            "-artifact_prefix=$artifacts\",
            '-print_final_stats=1'
        )
        if ($target -in 'fuzz_gp_archive', 'fuzz_gpif_xml') { $fuzzerArgs += "-dict=$dict" }
        if ($target -eq 'fuzz_audio_decode') { $fuzzerArgs += "-dict=$(Join-Path $PSScriptRoot 'audio.dict')" }
        if ($Jobs -gt 1) { $fuzzerArgs += "-fork=$Jobs"; $fuzzerArgs += '-ignore_crashes=1'; $fuzzerArgs += '-ignore_timeouts=1'; $fuzzerArgs += '-ignore_ooms=1' }

        Write-Host ("== {0}: {1} s, {2} job(s), corpus {3}" -f $target, $SecondsPerTarget, $Jobs, $corpus)
        $proc = Start-Process -FilePath $exe -ArgumentList @($fuzzerArgs | ForEach-Object { ConvertTo-QuotedArg $_ }) -WorkingDirectory $WorkDir -NoNewWindow -PassThru `
            -RedirectStandardOutput $log -RedirectStandardError $errLog

        $script:fuzzer = $proc
        $nextCheck = [DateTime]::UtcNow.AddSeconds(60)
        $stopReason = $null
        while (-not $proc.HasExited) {
            Start-Sleep -Seconds 2
            if ([DateTime]::UtcNow -lt $nextCheck) { continue }
            $nextCheck = [DateTime]::UtcNow.AddSeconds(60)
            $guard = Test-DiskGuard
            if ($guard) { $guardMessage = $guard; $stopReason = 'disk'; break }
            $count = @(Get-ChildItem $artifacts -File -ErrorAction SilentlyContinue).Count
            if ($count -gt $MaxArtifacts) { $stopReason = "more than $MaxArtifacts artifacts"; break }
            # A wedged fuzzer (it should stop at max_total_time) is killed after a generous grace period.
            if (([DateTime]::UtcNow - $proc.StartTime.ToUniversalTime()).TotalSeconds -gt ($SecondsPerTarget + 300)) {
                $stopReason = 'overran its time'; break
            }
        }
        if ($stopReason) {
            Write-Warning "Stopping $target ($stopReason)"
            Stop-Fuzzers
            $proc.WaitForExit(10000) | Out-Null
        }
        if ($guardMessage) { break }

        $arts = @(Get-ChildItem $artifacts -File -ErrorAction SilentlyContinue |
            Where-Object { $_.Name -match '^(crash|timeout|oom|leak|slow-unit)-' })
        $findings += $arts.Count
        if ($stopReason -and $stopReason -ne 'disk') { $findings += 1 }
        $stats = @{ execs = ''; cov = ''; ft = ''; rate = '' }
        $text = ''
        foreach ($f in @($log, $errLog)) { if (Test-Path $f) { $text += (Get-Content $f -Raw -ErrorAction SilentlyContinue) + "`n" } }
        # Progress lines look like "#523 NEW ft: 43795 corp: 82/1142Kb ... exec/s: 20 ..." (and carry "cov: N" when libFuzzer has
        # a PC table, which the MSVC build does not provide: the features "ft:" are the coverage measure here).
        $covLines = [regex]::Matches($text, '#(\d+):?\s+(?:[A-Za-z]+\s+)?(?:cov: (\d+) )?ft: (\d+)(?:.*?exec/s: (\d+))?')
        if ($covLines.Count -gt 0) {
            $last = $covLines[$covLines.Count - 1]
            $stats = @{ execs = $last.Groups[1].Value; cov = $last.Groups[2].Value; ft = $last.Groups[3].Value; rate = $last.Groups[4].Value }
        }
        $total = [regex]::Match($text, 'stat::number_of_executed_units:\s*(\d+)')
        if ($total.Success) { $stats.execs = $total.Groups[1].Value }
        if ($stats.cov -eq '0') { $stats.cov = '' }   # fork mode prints a meaningless "cov: 0"
        $summary += [pscustomobject]@{
            Target = $target; Execs = $stats.execs; Cov = $stats.cov; Features = $stats.ft; ExecPerSec = $stats.rate
            Artifacts = $arts.Count; Paths = (($arts | ForEach-Object FullName) -join '; ')
        }
    }

    # ---------------------------------------------------------------------------------------------------------------------
    # Summary
    # ---------------------------------------------------------------------------------------------------------------------
    if ($guardMessage) {
        Stop-Fuzzers
        Write-Host ''
        Write-Host "FREE-SPACE GUARD: $guardMessage. The fuzzers were stopped." -ForegroundColor Red
    }
    Write-Host ''
    Write-Host '== Summary'
    $summary | Format-Table Target, Execs, Cov, Features, ExecPerSec, Artifacts -AutoSize | Out-String | Write-Host
    foreach ($s in $summary) { if ($s.Artifacts -gt 0) { Write-Host "  $($s.Target): $($s.Paths)" -ForegroundColor Red } }
    Write-Host ('Logs: {0}   Corpus: {1}' -f $logDir, (Join-Path $WorkDir 'corpus'))
    Write-Host ('Free: {0} {1:N1} GB, {2} {3:N1} GB' -f $systemDrive, (Get-FreeGB $systemDrive), $workDrive, (Get-FreeGB $workDrive))

    if ($guardMessage) { exit 3 }
    if ($findings -gt 0) { Write-Host "FINDINGS: $findings" -ForegroundColor Red; exit 1 }
    exit 0
}
finally {
    # Ctrl+C, an error or a normal end: no fuzzer of ours is left running and no libFuzzerTemp.* is left behind.
    Stop-Fuzzers
    Remove-FuzzerTemp
    $script:workDirLock.Dispose()
}
