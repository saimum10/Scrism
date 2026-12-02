<#
.SYNOPSIS
    Makes the portable Windows package (Scrism-<version>-windows-x86_64.zip) from a finished build.

.EXAMPLE
    pwsh windows/packaging/package.ps1 -BuildDir build/windows -ScrcpyDir work/win/scrcpy `
        -Version 0.10.0 -OutDir dist -QtDir C:/Qt/6.8.3/mingw_64 `
        -MingwBin C:/Qt/Tools/mingw1310_64/bin -ScrcpySrc work/scrcpy-src

    -BuildDir   the CMake build folder of windows/ (contains portable/Scrism.exe)
    -ScrcpyDir  the unpacked official scrcpy-win64 folder (scrcpy.exe, adb.exe, scrcpy-server, DLLs)
    -QtDir      the Qt 6 kit the program was built with (bin/windeployqt.exe)
    -MingwBin   folder with libstdc++-6.dll, libgcc_s_seh-1.dll, libwinpthread-1.dll (MinGW builds)
    -ScrcpySrc  scrcpy source folder, for its LICENSE and NOTICE (optional)
    -BuildInfo  lines for BUILD-INFO.txt, "key: value" (optional, repeatable)

The package is one folder: Scrism.exe, the Qt DLLs and plugins, scrcpy.exe, adb.exe and their
DLLs. data/ (settings, logs, screenshots) appears next to Scrism.exe on the first start.
#>
param(
    [Parameter(Mandatory)][string]$BuildDir,
    [Parameter(Mandatory)][string]$ScrcpyDir,
    [Parameter(Mandatory)][string]$Version,
    [Parameter(Mandatory)][string]$OutDir,
    [Parameter(Mandatory)][string]$QtDir,
    [string]$MingwBin = '',
    [string]$ScrcpySrc = '',
    [string[]]$BuildInfo = @()
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

function Fail([string]$message) {
    Write-Error "package.ps1: $message"
    exit 1
}

$repo = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$exe = Join-Path $BuildDir 'portable/Scrism.exe'
if (-not (Test-Path -LiteralPath $exe)) { Fail "$exe does not exist: build the program first" }
if (-not (Test-Path -LiteralPath (Join-Path $ScrcpyDir 'scrcpy.exe'))) { Fail "no scrcpy.exe in $ScrcpyDir" }

New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$OutDir = (Resolve-Path $OutDir).Path
$name = "Scrism-$Version-windows-x86_64"
$root = Join-Path $OutDir $name
if (Test-Path -LiteralPath $root) { Remove-Item -Recurse -Force -LiteralPath $root }
New-Item -ItemType Directory -Force -Path $root | Out-Null

# --- Scrism and Qt -------------------------------------------------------------------------------
Copy-Item -LiteralPath $exe -Destination $root
$deploy = Join-Path $QtDir 'bin/windeployqt.exe'
if (-not (Test-Path -LiteralPath $deploy)) { $deploy = Join-Path $QtDir 'bin/windeployqt6.exe' }
if (-not (Test-Path -LiteralPath $deploy)) { Fail "windeployqt not found in $QtDir/bin" }
& $deploy --release --no-translations (Join-Path $root 'Scrism.exe')
if ($LASTEXITCODE -ne 0) { Fail "windeployqt failed (exit code $LASTEXITCODE)" }

# The C++ runtime of the compiler the Qt kit was built with (MinGW). windeployqt does not always
# copy it; the program and the Qt DLLs need it next to them.
foreach ($dll in 'libstdc++-6.dll', 'libgcc_s_seh-1.dll', 'libwinpthread-1.dll') {
    if (Test-Path -LiteralPath (Join-Path $root $dll)) { continue }
    $found = $null
    foreach ($dir in @($MingwBin, (Join-Path $QtDir 'bin')) | Where-Object { $_ }) {
        $candidate = Join-Path $dir $dll
        if (Test-Path -LiteralPath $candidate) { $found = $candidate; break }
    }
    if ($found) {
        Copy-Item -LiteralPath $found -Destination $root
    } elseif ($MingwBin) {
        Fail "$dll not found in $MingwBin or $QtDir/bin"
    }
}

# --- scrcpy and adb (official Windows build) -------------------------------------------------------
Get-ChildItem -LiteralPath $ScrcpyDir -Force | Where-Object {
    $_.PSIsContainer -or ($_.Extension -notin '.bat', '.vbs')
} | ForEach-Object {
    Copy-Item -LiteralPath $_.FullName -Destination $root -Recurse -Force
}

# --- licenses and notes ----------------------------------------------------------------------------
$lic = Join-Path $root 'licenses'
New-Item -ItemType Directory -Force -Path (Join-Path $lic 'scrcpy') | Out-Null
if (Test-Path -LiteralPath (Join-Path $repo 'LICENSE')) {
    Copy-Item -LiteralPath (Join-Path $repo 'LICENSE') -Destination (Join-Path $lic 'SCRISM-LICENSE.txt')
}
if ($ScrcpySrc) {
    foreach ($f in 'LICENSE', 'NOTICE') {
        $p = Join-Path $ScrcpySrc $f
        if (Test-Path -LiteralPath $p) { Copy-Item -LiteralPath $p -Destination (Join-Path $lic "scrcpy/$f") }
    }
}

@"
Third-party software in this package
====================================

Scrism itself: see SCRISM-LICENSE.txt.

scrcpy (Apache-2.0)            scrcpy.exe, scrcpy-server and the DLLs that come with them
    https://github.com/Genymobile/scrcpy      licenses/scrcpy/LICENSE, NOTICE
    This is scrcpy's own official Windows release, unchanged. Its libraries (SDL, FFmpeg,
    libusb, ...) are described in the license files of that release.

adb (Android SDK Platform-Tools; Apache-2.0 and other licenses)    adb.exe, AdbWinApi.dll, AdbWinUsbApi.dll
    https://developer.android.com/tools/releases/platform-tools
    Taken unchanged from the scrcpy Windows release.

Qt 6 (LGPL-3.0)                Qt6*.dll, platforms/, imageformats/, iconengines/, styles/, ...
    https://www.qt.io/    Source code and license texts: https://download.qt.io/
    Scrism uses Qt as separate DLLs. You may replace them with another build of the same Qt
    version, as the LGPL requires.

MinGW-w64 runtime (GCC runtime library exception)    libstdc++-6.dll, libgcc_s_seh-1.dll, libwinpthread-1.dll

Nayuki QR Code generator (MIT)   built into Scrism.exe
    https://www.nayuki.io/page/qr-code-generator-library
"@ | Set-Content -LiteralPath (Join-Path $lic 'THIRD-PARTY-NOTICES.txt') -Encoding utf8

@"
Scrism $Version for Windows (portable)
=======================================

Start:      double-click Scrism.exe. There is nothing to install.
Phone:      turn on Developer options > USB debugging, connect the cable, tap "Allow" on the phone.
            No cable? Use the Connection page (Wireless debugging, Android 11 or newer).
Settings:   everything Scrism saves (settings, logs, screenshots) is in the "data" folder next to
            Scrism.exe. Delete the folder to start from scratch.
Move/remove: the whole folder can be moved anywhere or deleted; Scrism writes nothing else.
            Keep all files together: Scrism.exe needs the DLLs and scrcpy.exe/adb.exe beside it.

Not in the Windows version: the Virtual Webcam page (it needs v4l2loopback, a Linux driver).
Screen mirroring, camera mirroring, screenshots and Wi-Fi connection work as on Linux.

"Windows protected your PC" (SmartScreen): the program is not code-signed. Choose "More info" and
"Run anyway" once, or right-click the zip file > Properties > Unblock before extracting.

USB driver: Windows 10 and 11 normally find one by themselves. If the phone does not show up, install
the driver of the phone maker (Google USB driver for Pixel phones).

Licenses: licenses\THIRD-PARTY-NOTICES.txt
"@ | Set-Content -LiteralPath (Join-Path $root 'README-WINDOWS.txt') -Encoding utf8

$qtName = Split-Path -Leaf (Split-Path -Parent $QtDir)
@(
    "scrism: $Version",
    "qt: $qtName",
    "built: $((Get-Date).ToUniversalTime().ToString('yyyy-MM-dd HH:mm')) UTC"
) + $BuildInfo | Set-Content -LiteralPath (Join-Path $root 'BUILD-INFO.txt') -Encoding utf8

# --- is everything there? --------------------------------------------------------------------------
$required = @(
    'Scrism.exe', 'scrcpy.exe', 'adb.exe', 'scrcpy-server',
    'Qt6Core.dll', 'Qt6Gui.dll', 'Qt6Widgets.dll', 'Qt6Network.dll', 'Qt6Svg.dll',
    'platforms/qwindows.dll', 'imageformats/qsvg.dll', 'iconengines/qsvgicon.dll',
    'README-WINDOWS.txt', 'licenses/THIRD-PARTY-NOTICES.txt'
)
$missing = $required | Where-Object { -not (Test-Path -LiteralPath (Join-Path $root $_)) }
if ($missing) { Fail ("the package is incomplete, missing: " + ($missing -join ', ')) }

# --- zip and checksum ------------------------------------------------------------------------------
$zip = Join-Path $OutDir "$name.zip"
if (Test-Path -LiteralPath $zip) { Remove-Item -Force -LiteralPath $zip }
Add-Type -AssemblyName System.IO.Compression.FileSystem
[System.IO.Compression.ZipFile]::CreateFromDirectory($root, $zip, [System.IO.Compression.CompressionLevel]::Optimal, $true)
$hash = (Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash.ToLowerInvariant()
[System.IO.File]::WriteAllText("$zip.sha256", "$hash  $name.zip`n")

$size = [math]::Round((Get-Item -LiteralPath $zip).Length / 1MB, 1)
Write-Host "package.ps1: $zip ($size MB)"
Write-Host "package.ps1: sha256 $hash"
