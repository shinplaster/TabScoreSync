# SPDX-License-Identifier: AGPL-3.0-or-later
# Copyright (C) 2026 Shin-plaster
#
# Checks the diagnostic logs (tss-*.log) that the plug-in wrote while pluginval ran with the enable file present.
#   - at least one log exists;
#   - per file: exactly one H row whose 3rd column is the format version 1, exactly one X row, at least one B or D row;
#   - no personal or machine-specific text in any file (case-sensitive): the user name, the computer name, the runner
#     temp folder, a Windows drive path, a UNC prefix, /Users/ and /home/. Each literal is searched as it is and in the
#     form the plug-in's text sanitizer would write it (see sanitizeText in DiagLogFormat.cpp). Literals shorter than
#     4 characters are not searched (a short user name would match ordinary text).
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

# -cmatch, not -Filter: a wildcard filter also matches the short (8.3) names of other files.
$files = @(Get-ChildItem -LiteralPath $LogDir -File | Where-Object { $_.Name -cmatch '^tss-.*\.log$' } | Sort-Object Name)
if ($files.Count -eq 0) {
    Write-Host "::error::no tss-*.log in $LogDir"
    exit 1
}

# The sanitized form of a text, as the plug-in writes it: ASCII letters, digits, space and . - _ ( ) + stay, every other
# character (a surrogate pair counts as one) becomes '?', and the result is cut at 64 characters.
function Get-SanitizedText([string] $value) {
    $builder = [System.Text.StringBuilder]::new()
    foreach ($ch in $value.ToCharArray()) {
        if ([char]::IsLowSurrogate($ch)) { continue }
        $code = [int]$ch
        $keep = ($code -ge 97 -and $code -le 122) -or ($code -ge 65 -and $code -le 90) -or ($code -ge 48 -and $code -le 57) -or
            $code -eq 32 -or $code -eq 46 -or $code -eq 45 -or $code -eq 95 -or $code -eq 40 -or $code -eq 41 -or $code -eq 43
        [void]$builder.Append($(if ($keep) { $ch } else { '?' }))
        if ($builder.Length -ge 64) { break }
    }
    return $builder.ToString()
}

# Literal strings that must not appear (compared ordinally, so case-sensitive). Empty values are skipped.
$literals = [System.Collections.Generic.List[object]]::new()
function Add-Literal([string] $label, [string] $value) {
    if ([string]::IsNullOrWhiteSpace($value)) { return }
    $trimmed = $value.TrimEnd('\', '/')
    if ($trimmed.Length -lt 4) { return } # too short to search for without false matches
    foreach ($existing in $literals) {
        if ($existing.Value -ceq $trimmed) { return }
    }
    $literals.Add([pscustomobject]@{ Label = $label; Value = $trimmed })
    # A path may also be written with the other separator.
    $swapped = if ($trimmed.Contains('\')) { $trimmed.Replace('\', '/') } else { $trimmed.Replace('/', '\') }
    if ($swapped -cne $trimmed) {
        $literals.Add([pscustomobject]@{ Label = "$label (other separator)"; Value = $swapped })
    }
    # What the plug-in's sanitizer would have made of it (':' and '\' become '?').
    foreach ($candidate in @($trimmed, $swapped)) {
        $sanitized = Get-SanitizedText $candidate
        if ($sanitized.Length -ge 4 -and $sanitized.Trim('?').Length -gt 0 -and $sanitized -cne $candidate) {
            $already = $false
            foreach ($existing in $literals) { if ($existing.Value -ceq $sanitized) { $already = $true } }
            if (-not $already) { $literals.Add([pscustomobject]@{ Label = "$label (sanitized)"; Value = $sanitized }) }
        }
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
    [pscustomobject]@{ Label = 'Windows drive path (forward slash)'; Regex = [regex]::new('[A-Za-z]:/', [System.Text.RegularExpressions.RegexOptions]::None) },
    [pscustomobject]@{ Label = 'Windows drive path (sanitized)'; Regex = [regex]::new('(?<![A-Za-z])[A-Za-z]\?\?', [System.Text.RegularExpressions.RegexOptions]::None) },
    [pscustomobject]@{ Label = 'UNC prefix'; Regex = [regex]::new('(^|[\t ])\\\\', [System.Text.RegularExpressions.RegexOptions]::Multiline) },
    [pscustomobject]@{ Label = '/Users/'; Regex = [regex]::new('/Users/', [System.Text.RegularExpressions.RegexOptions]::None) },
    [pscustomobject]@{ Label = '/home/'; Regex = [regex]::new('/home/', [System.Text.RegularExpressions.RegexOptions]::None) },
    [pscustomobject]@{ Label = '/Users/ (sanitized)'; Regex = [regex]::new('\?Users\?', [System.Text.RegularExpressions.RegexOptions]::None) },
    [pscustomobject]@{ Label = '/home/ (sanitized)'; Regex = [regex]::new('\?home\?', [System.Text.RegularExpressions.RegexOptions]::None) }
)

Write-Host "Checking $($files.Count) log file(s) in $LogDir"
Write-Host ("Forbidden literals: " + (($literals | ForEach-Object { $_.Label }) -join ', '))

foreach ($file in $files) {
    $name = $file.Name
    $text = [System.IO.File]::ReadAllText($file.FullName, [System.Text.Encoding]::UTF8)
    # An ordinal comparer: the default hashtable of PowerShell ignores case, but 'x' is not an X row.
    $counts = [hashtable]::new([System.StringComparer]::Ordinal)
    foreach ($key in 'H', 'B', 'X', 'E', 'D', 'Other') { $counts[$key] = 0 }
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
    # A file can be created by a display row (D) alone, when the plug-in window shows its first status before any audio
    # block arrives, so a B row is not required when a D row is there.
    if ($counts.B -lt 1 -and $counts.D -lt 1) { Add-Failure "$name has neither B rows nor D rows (expected at least 1 of either)" }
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
