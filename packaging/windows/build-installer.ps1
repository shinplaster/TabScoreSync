# SPDX-License-Identifier: AGPL-3.0-or-later
# Copyright (C) 2026 Shin-plaster

<#
.SYNOPSIS
    Builds the unsigned Windows installer of TabScoreSync with Inno Setup 6.

.DESCRIPTION
    Takes the already built VST3 bundle and Standalone app, stages the documents and compiles
    TabScoreSync.iss. Output: <OutputDir>\TabScoreSync-<version>-Windows-x64-Setup.exe

    The version is read from project(TabScoreSync VERSION x.y.z) in the top-level CMakeLists.txt.

.PARAMETER BuildDir
    CMake binary directory (default: build/windows). Relative paths are relative to the repository
    root. CI uses build/windows-ci. Both the Visual Studio and the Ninja layout have the artefacts in
    <BuildDir>/src/plugin/TabScoreSync_artefacts/<Config>/.

.PARAMETER Config
    Build configuration of the artefacts (default: Release).

.PARAMETER OutputDir
    Where the installer is written (default: build/installer).

.PARAMETER Build
    Build the project first (cmake --build <BuildDir> --config <Config>). Without it the artefacts
    must already exist.

.PARAMETER Iscc
    Path of ISCC.exe. Otherwise the ISCC environment variable, PATH and the usual Inno Setup 6
    install locations are searched.

.PARAMETER IsccArgs
    Extra arguments for ISCC, for example /Ssigntool="..." once code signing exists (Phase 5c).

.EXAMPLE
    ./packaging/windows/build-installer.ps1 -Build
#>
[CmdletBinding()]
param(
    [string]$BuildDir = 'build/windows',
    [string]$Config = 'Release',
    [string]$OutputDir = 'build/installer',
    [switch]$Build,
    [string]$Iscc,
    [string[]]$IsccArgs = @()
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
function Resolve-RepoPath([string]$path) {
    if ([System.IO.Path]::IsPathRooted($path)) { $full = [System.IO.Path]::GetFullPath($path) }
    else { $full = [System.IO.Path]::GetFullPath((Join-Path $repoRoot $path)) }
    # No trailing separator: a path that ends in a backslash breaks the quoting of the /D defines (and of
    # any argument with a space) that are passed to ISCC. A drive root keeps its separator.
    if ($full.Length -gt 3) { $full = $full.TrimEnd([char]92, [char]47) }
    return $full
}
$buildDirFull = Resolve-RepoPath $BuildDir
$outputDirFull = Resolve-RepoPath $OutputDir

# --- Version (single source of truth: project() in the top-level CMakeLists.txt) ---------------
$cmakeText = Get-Content -LiteralPath (Join-Path $repoRoot 'CMakeLists.txt') -Raw
if ($cmakeText -notmatch '(?m)^\s*project\(\s*TabScoreSync\s+VERSION\s+(\d+(?:\.\d+){1,3})\b') {
    throw 'Could not read the version from project(TabScoreSync VERSION ...) in CMakeLists.txt'
}
$parts = @($Matches[1].Split('.'))
while ($parts.Count -lt 3) { $parts += '0' }
if ($parts.Count -gt 3) { throw "Version $($Matches[1]) has more than 3 components; the installer expects x.y.z" }
$version = $parts -join '.'
Write-Host "Version: $version"

# --- Locate ISCC --------------------------------------------------------------------------------
function Find-Iscc {
    if ($Iscc) {
        if (Test-Path -LiteralPath $Iscc -PathType Leaf) { return (Resolve-Path -LiteralPath $Iscc).Path }
        throw "ISCC not found at the path given with -Iscc: $Iscc"
    }
    if ($env:ISCC) {
        if (Test-Path -LiteralPath $env:ISCC -PathType Leaf) { return (Resolve-Path -LiteralPath $env:ISCC).Path }
        throw "ISCC not found at the path in the ISCC environment variable: $env:ISCC"
    }
    $cmd = Get-Command ISCC.exe -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    $candidates = @()
    if ($env:LOCALAPPDATA) { $candidates += Join-Path $env:LOCALAPPDATA 'Programs\Inno Setup 6\ISCC.exe' }
    if (${env:ProgramFiles(x86)}) { $candidates += Join-Path ${env:ProgramFiles(x86)} 'Inno Setup 6\ISCC.exe' }
    if ($env:ProgramFiles) { $candidates += Join-Path $env:ProgramFiles 'Inno Setup 6\ISCC.exe' }
    foreach ($c in $candidates) { if (Test-Path -LiteralPath $c -PathType Leaf) { return $c } }
    throw ("Inno Setup 6 (ISCC.exe) was not found. Install it (winget install JRSoftware.InnoSetup), " +
        "or pass -Iscc <path>, or set the ISCC environment variable. Searched: PATH, " + ($candidates -join ', '))
}
$isccPath = Find-Iscc
Write-Host "ISCC: $isccPath"

# --- Build (optional) ---------------------------------------------------------------------------
if ($Build) {
    $cmakeCmd = Get-Command cmake.exe -ErrorAction SilentlyContinue
    $cmake = $null
    if ($cmakeCmd) { $cmake = $cmakeCmd.Source }
    if (-not $cmake) {
        $vsCmake = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\2022\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
        if (Test-Path -LiteralPath $vsCmake) { $cmake = $vsCmake } else { throw 'cmake.exe not found (not on PATH)' }
    }
    if (-not (Test-Path -LiteralPath (Join-Path $buildDirFull 'CMakeCache.txt'))) {
        throw "$buildDirFull is not configured. Run cmake --preset windows first."
    }
    & $cmake --build $buildDirFull --config $Config
    if ($LASTEXITCODE -ne 0) { throw "cmake --build failed (exit code $LASTEXITCODE)" }
}

# --- Artefacts ----------------------------------------------------------------------------------
$artefacts = Join-Path $buildDirFull "src\plugin\TabScoreSync_artefacts\$Config"
$vst3Dir = Join-Path $artefacts 'VST3\TabScoreSync.vst3'
$vst3Binary = Join-Path $vst3Dir 'Contents\x86_64-win\TabScoreSync.vst3'
$standaloneExe = Join-Path $artefacts 'Standalone\TabScoreSync.exe'
foreach ($p in @($vst3Binary, $standaloneExe)) {
    if (-not (Test-Path -LiteralPath $p -PathType Leaf)) {
        throw "Missing build artefact: $p`nBuild the $Config configuration first (or pass -Build, -BuildDir, -Config)."
    }
}

# --- Stage the documents (CRLF, so that the Inno text pages and Notepad show them correctly) ------
function ConvertTo-Crlf([string]$text) { return ($text -replace "`r`n", "`n") -replace "`n", "`r`n" }
function Read-Text([string]$path) { return [System.IO.File]::ReadAllText($path, [System.Text.Encoding]::UTF8) }
function Write-Text([string]$path, [string]$text) {
    # UTF-8 with BOM: Inno Setup and Notepad both detect it (the fonts' notices contain a copyright sign).
    [System.IO.File]::WriteAllText($path, (ConvertTo-Crlf $text), (New-Object System.Text.UTF8Encoding($true)))
}

$stageDir = Join-Path $outputDirFull '_staging\windows'
if (Test-Path -LiteralPath $stageDir) { Remove-Item -LiteralPath $stageDir -Recurse -Force }
New-Item -ItemType Directory -Force -Path $stageDir | Out-Null

# The licence texts of the libraries that JUCE bundles are committed (copied from the JUCE source tree),
# so they must match the JUCE version that is built.
$juceTag = $null
if ($cmakeText -match '(?m)^\s*set\(\s*TSS_JUCE_VERSION\s+(\d+(?:\.\d+){1,3})\s*\)') { $juceTag = $Matches[1] }
$juceLicenses = Read-Text (Join-Path $repoRoot 'packaging\THIRD_PARTY_JUCE_LICENSES.txt')
if (-not $juceTag -or $juceLicenses -notmatch "(?m)JUCE_VERSION=$([regex]::Escape($juceTag))\b") {
    throw "packaging/THIRD_PARTY_JUCE_LICENSES.txt is not for JUCE '$juceTag' (TSS_JUCE_VERSION in CMakeLists.txt). Update it from the JUCE source tree."
}

$licenseText = Read-Text (Join-Path $repoRoot 'LICENSE')
Write-Text (Join-Path $stageDir 'LICENSE.txt') $licenseText
# The information page that the installer shows before installing: a note to close the DAW, then the licence.
$infoHeader = @"
TabScoreSync $version

Before you install or update: close your DAW (and any other program that has TabScoreSync loaded).
A running DAW keeps the plug-in file locked. The installer does not close programs for you.

TabScoreSync is free software under the GNU Affero General Public License, version 3 or later. The
licence follows for your information; you do not need to accept it to install.

$('-' * 78)

"@
Write-Text (Join-Path $stageDir 'INFO_BEFORE.txt') ($infoHeader + $licenseText)
Write-Text (Join-Path $stageDir 'README.txt') ((Read-Text (Join-Path $PSScriptRoot 'INSTALLED_README.txt')).Replace('@VERSION@', $version))
$notices = Read-Text (Join-Path $repoRoot 'packaging\THIRD_PARTY_NOTICES.txt')
$sep = '=' * 78
$notices += "`n`n$sep`nAppendix A: Bravura font licence (SIL Open Font License 1.1)`n$sep`n`n"
$notices += Read-Text (Join-Path $repoRoot 'resources\fonts\Bravura-OFL.txt')
$notices += "`n`n$sep`nAppendix B: Noto Sans and Noto Serif font licence (SIL Open Font License 1.1)`n$sep`n`n"
$notices += Read-Text (Join-Path $repoRoot 'resources\fonts\NotoSans-OFL.txt')
$notices += "`n`n$sep`nAppendix C: Licences of the libraries bundled in JUCE`n$sep`n`n"
$notices += $juceLicenses
# The ASIO SDK (Windows Standalone app, item 7 of the notices) is used under the GPLv3, whose text must come with it.
$notices += "`n`n$sep`nAppendix D: GNU General Public License, version 3 (the licence of the ASIO SDK)`n$sep`n`n"
$notices += Read-Text (Join-Path $repoRoot 'packaging\GPL-3.0.txt')
Write-Text (Join-Path $stageDir 'THIRD_PARTY_NOTICES.txt') $notices

# --- Compile ------------------------------------------------------------------------------------
New-Item -ItemType Directory -Force -Path $outputDirFull | Out-Null
$installer = Join-Path $outputDirFull "TabScoreSync-$version-Windows-x64-Setup.exe"
if (Test-Path -LiteralPath $installer) { Remove-Item -LiteralPath $installer -Force }

$isccCall = @(
    "/DAppVersion=$version",
    "/DVst3Dir=$vst3Dir",
    "/DStandaloneExe=$standaloneExe",
    "/DDocsDir=$stageDir",
    "/DOutputDir=$outputDirFull"
) + $IsccArgs + @((Join-Path $PSScriptRoot 'TabScoreSync.iss'))
& $isccPath @isccCall
if ($LASTEXITCODE -ne 0) { throw "ISCC failed (exit code $LASTEXITCODE)" }
if (-not (Test-Path -LiteralPath $installer -PathType Leaf)) { throw "ISCC reported success but $installer does not exist" }

$hash = (Get-FileHash -Algorithm SHA256 -LiteralPath $installer).Hash.ToLowerInvariant()
$size = (Get-Item -LiteralPath $installer).Length
Write-Host ''
Write-Host "Installer: $installer"
Write-Host "Size:      $size bytes"
Write-Host "SHA-256:   $hash"
