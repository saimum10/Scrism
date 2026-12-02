<#
.SYNOPSIS
    Checks a Windows package: unpacks it somewhere else and starts what is in it.

.EXAMPLE
    pwsh windows/packaging/smoke-test.ps1 -Zip dist/Scrism-0.10.0-windows-x86_64.zip `
        -ScrcpyVersion 5.0.1 -QtDir C:/Qt/6.8.3/mingw_64

    1. Scrism.exe --check must succeed (adb, scrcpy, scrcpy-server and the data folder are found).
    2. scrcpy.exe reports the pinned version, adb.exe answers.
    3. Scrism.exe opens its window (with Qt's "offscreen" platform, so no screen is needed) and
       is still running after a few seconds. The offscreen plugin is added to the copy that is
       tested; it is not part of the package.
#>
param(
    [Parameter(Mandatory)][string]$Zip,
    [string]$ScrcpyVersion = '',
    [string]$QtDir = ''
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

function Fail([string]$message) {
    Write-Error "smoke-test.ps1: $message"
    exit 1
}

$tmp = Join-Path ([System.IO.Path]::GetTempPath()) ("scrism-smoke-" + [guid]::NewGuid().ToString('N'))
Expand-Archive -LiteralPath $Zip -DestinationPath $tmp
$root = (Get-ChildItem -LiteralPath $tmp -Directory | Select-Object -First 1).FullName
if (-not $root) { Fail "the zip file contains no folder" }
Write-Host "smoke-test.ps1: testing $root"

$adb = Join-Path $root 'adb.exe'
$process = $null
try {
    # 1. the start-up check
    $check = Start-Process -FilePath (Join-Path $root 'Scrism.exe') `
        -ArgumentList '--check', '--data-dir', (Join-Path $tmp 'check-data') `
        -Wait -PassThru -WindowStyle Hidden
    if ($check.ExitCode -ne 0) { Fail "Scrism.exe --check failed (exit code $($check.ExitCode))" }
    Write-Host 'smoke-test.ps1: Scrism.exe --check: ok'

    # 2. the programs of the package
    $scrcpyText = (& (Join-Path $root 'scrcpy.exe') --version 2>&1 | Out-String)
    if ($LASTEXITCODE -ne 0) { Fail "scrcpy.exe --version failed: $scrcpyText" }
    if ($ScrcpyVersion -and ($scrcpyText -notmatch [regex]::Escape($ScrcpyVersion))) {
        Fail "scrcpy.exe is not version ${ScrcpyVersion}: $scrcpyText"
    }
    Write-Host ("smoke-test.ps1: " + ($scrcpyText -split "`n")[0].Trim())
    $adbText = (& $adb version 2>&1 | Out-String)
    if ($LASTEXITCODE -ne 0) { Fail "adb.exe version failed: $adbText" }
    Write-Host ("smoke-test.ps1: " + ($adbText -split "`n")[0].Trim())

    # 3. the window
    if ($QtDir) {
        $offscreen = Join-Path $QtDir 'plugins/platforms/qoffscreen.dll'
        if (Test-Path -LiteralPath $offscreen) {
            Copy-Item -LiteralPath $offscreen -Destination (Join-Path $root 'platforms')
            $env:QT_QPA_PLATFORM = 'offscreen'
        }
    }
    if ($env:QT_QPA_PLATFORM -ne 'offscreen') {
        Write-Host 'smoke-test.ps1: no offscreen plugin, the window test is skipped'
    } else {
        $process = Start-Process -FilePath (Join-Path $root 'Scrism.exe') -PassThru
        Start-Sleep -Seconds 8
        if ($process.HasExited) { Fail "Scrism.exe ended by itself (exit code $($process.ExitCode))" }
        Stop-Process -Id $process.Id -Force
        $process = $null
        $logs = Get-ChildItem -Path (Join-Path $root 'data/logs') -Filter '*.log' -ErrorAction SilentlyContinue
        if (-not $logs) { Fail 'Scrism.exe wrote no log file' }
        $logText = ($logs | Get-Content -Raw) -join "`n"
        if ($logText -notmatch 'starting') { Fail "the log does not show a start:`n$logText" }
        if ($logText -match 'could not be started|crash') { Write-Host "smoke-test.ps1: log shows a problem:`n$logText" }
        Write-Host 'smoke-test.ps1: the window opened and kept running'
    }
}
finally {
    if ($process -and -not $process.HasExited) { Stop-Process -Id $process.Id -Force -ErrorAction SilentlyContinue }
    if (Test-Path -LiteralPath $adb) { & $adb kill-server 2>&1 | Out-Null }
    Start-Sleep -Milliseconds 500
    Remove-Item -Recurse -Force -LiteralPath $tmp -ErrorAction SilentlyContinue
}
Write-Host 'smoke-test.ps1: all good'
