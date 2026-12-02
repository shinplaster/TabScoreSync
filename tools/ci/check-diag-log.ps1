# SPDX-License-Identifier: AGPL-3.0-or-later
# Copyright (C) 2026 Shin-plaster
#
# Checks the diagnostic logs (tss-*.log) that the plug-in wrote while pluginval ran with the enable file present.
#   - at least one log exists;
#   - per file: exactly one H row whose 3rd column is the format version 1, exactly one X row, at least one B row;
#   - no personal or machine-specific text in any file (case-sensitive): the user name, the computer name, the runner
#     temp folder, a Windows drive path, a UNC prefix, /Users/ and /home/.
# Runs on Windows PowerShell 7 and on macOS / Linux pwsh. Exits non-zero when a check fails.

[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [string] $LogDir
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$failures = [System.Collections.Generic.List[string]]::new()
function Add-Failure([string] $message) {
    $failures.Add($message)
    Write-Host "::error::$message"
}

if (-not (Test-Path -LiteralPath $LogDir -PathType Container)) {
    Write-Host "::error::log folder does not exist: $LogDir"
    exit 1
}

$files = @(Get-ChildItem -LiteralPath $LogDir -Filter 'tss-*.log' -File | Sort-Object Name)
if ($files.Count -eq 0) {
    Write-Host "::error::no tss-*.log in $LogDir"
    exit 1
}

# Literal strings that must not appear (compared ordinally, so case-sensitive). Empty values are skipped.
$literals = [System.Collections.Generic.List[object]]::new()
function Add-Literal([string] $label, [string] $value) {
    if ([string]::IsNullOrWhiteSpace($value)) { return }
    $trimmed = $value.TrimEnd('\', '/')
    if ($trimmed.Length -eq 0) { return }
    foreach ($existing in $literals) {
        if ($existing.Value -ceq $trimmed) { return }
    }
    $literals.Add([pscustomobject]@{ Label = $label; Value = $trimmed })
    # A path may also be written with the other separator.
    $swapped = if ($trimmed.Contains('\')) { $trimmed.Replace('\', '/') } else { $trimmed.Replace('/', '\') }
    if ($swapped -cne $trimmed) {
        $literals.Add([pscustomobject]@{ Label = "$label (other separator)"; Value = $swapped })
    }
}
Add-Literal 'user name (USERNAME)' $env:USERNAME
Add-Literal 'user name (USER)' $env:USER
Add-Literal 'user name (environment)' ([System.Environment]::UserName)
Add-Literal 'computer name (COMPUTERNAME)' $env:COMPUTERNAME
Add-Literal 'computer name (machine)' ([System.Environment]::MachineName)
Add-Literal 'host name (hostname)' ([System.Net.Dns]::GetHostName())
Add-Literal 'runner temp folder (RUNNER_TEMP)' $env:RUNNER_TEMP
Add-Literal 'temp folder' ([System.IO.Path]::GetTempPath())

# Patterns. No IgnoreCase: the matching is case-sensitive on purpose.
$patterns = @(
    [pscustomobject]@{ Label = 'Windows drive path'; Regex = [regex]::new('[A-Za-z]:\\', [System.Text.RegularExpressions.RegexOptions]::None) },
    [pscustomobject]@{ Label = 'UNC prefix'; Regex = [regex]::new('(^|[\t ])\\\\', [System.Text.RegularExpressions.RegexOptions]::Multiline) },
    [pscustomobject]@{ Label = '/Users/'; Regex = [regex]::new('/Users/', [System.Text.RegularExpressions.RegexOptions]::None) },
    [pscustomobject]@{ Label = '/home/'; Regex = [regex]::new('/home/', [System.Text.RegularExpressions.RegexOptions]::None) }
)

Write-Host "Checking $($files.Count) log file(s) in $LogDir"
Write-Host ("Forbidden literals: " + (($literals | ForEach-Object { $_.Label }) -join ', '))

foreach ($file in $files) {
    $name = $file.Name
    $text = [System.IO.File]::ReadAllText($file.FullName, [System.Text.Encoding]::UTF8)
    $counts = @{ H = 0; B = 0; X = 0; E = 0; D = 0; Other = 0 }
    $headerFormat = $null
    $total = 0

    foreach ($line in ($text -split "`n")) {
        if ($line.Length -eq 0) { continue }
        $total++
        $columns = $line.TrimEnd("`r") -split "`t"
        $kind = $columns[0]
        if ($counts.ContainsKey($kind)) { $counts[$kind]++ } else { $counts['Other']++ }
        if ($kind -ceq 'H') {
            $headerFormat = if ($columns.Count -gt 2) { $columns[2] } else { '' }
        }
    }

    Write-Host ("{0}: {1} bytes, {2} rows (H={3} B={4} E={5} D={6} X={7} other={8})" -f
        $name, $file.Length, $total, $counts.H, $counts.B, $counts.E, $counts.D, $counts.X, $counts.Other)

    if ($counts.H -ne 1) { Add-Failure "$name has $($counts.H) H rows (expected exactly 1)" }
    elseif ($headerFormat -cne '1') { Add-Failure "${name}: the H row's format column is '$headerFormat' (expected 1)" }
    if ($counts.X -ne 1) { Add-Failure "$name has $($counts.X) X rows (expected exactly 1)" }
    if ($counts.B -lt 1) { Add-Failure "$name has no B rows (expected at least 1)" }
    if ($counts.Other -gt 0) { Add-Failure "$name has $($counts.Other) rows of an unknown kind" }

    foreach ($literal in $literals) {
        if ($text.Contains($literal.Value, [System.StringComparison]::Ordinal)) {
            # Never print the matched value: it is the personal text this check protects.
            Add-Failure "$name contains the $($literal.Label)"
        }
    }
    foreach ($pattern in $patterns) {
        if ($pattern.Regex.IsMatch($text)) {
            Add-Failure "$name matches the pattern for: $($pattern.Label)"
        }
    }
}

if ($failures.Count -gt 0) {
    Write-Host "Diagnostic log check FAILED ($($failures.Count) problem(s))"
    exit 1
}
Write-Host 'Diagnostic log check passed'
exit 0
