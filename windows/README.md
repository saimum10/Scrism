# Scrism for Windows

A separate build of Scrism for Windows. This folder is self-contained: the Linux program in the
main folder (`src/`, `CMakeLists.txt`, `packaging/`, ...) is not changed by it and does not use
anything from here. Only `.github/workflows/release.yml` knows about both.

## What is the same, what is different

| | Linux | Windows |
|---|---|---|
| Screen mirroring, screenshots | yes | yes (same code) |
| Camera mirroring | yes | yes (same code) |
| USB and Wi-Fi connection, QR pairing | yes | yes (same code) |
| Dashboard, Settings, Logs | yes | yes (memory and CPU come from the Windows API, not `/proc`) |
| **Virtual Webcam** | yes (v4l2loopback) | **no**: it needs a Linux driver, so the page and its code are left out |
| Ending scrcpy with Scrism | process groups, `PR_SET_PDEATHSIG` | one **Job Object** per scrcpy; Windows ends everything in it when Scrism ends, also after a crash |
| Start-up check | `Scrism.sh` runs `--check` | `Scrism.exe` does the check itself and shows a message box |
| Crash report | signal handlers | unhandled-exception filter, same `crash-*.txt` files |
| Package | `Scrism-<v>-linux-x86_64.tar.gz` | `Scrism-<v>-windows-x86_64.zip` |

Where the code is the same, `windows/src` is a copy of `src` (adb, scrcpy, most of core and ui).
Windows-only changes are marked with `Q_OS_WIN` or sit in files that only exist here
(`core/ProcessGroup.*`, `core/RuntimeCheck.*`, `core/Diagnostics.*`, `app/main.cpp`).

## Package layout

```
Scrism-<version>-windows-x86_64/
  Scrism.exe              the program
  Qt6*.dll, platforms/, imageformats/, iconengines/, styles/, ...   Qt 6 (windeployqt)
  libstdc++-6.dll, libgcc_s_seh-1.dll, libwinpthread-1.dll         compiler runtime
  scrcpy.exe, scrcpy-server, adb.exe, AdbWinApi.dll, ...           scrcpy's official Windows release
  licenses/, README-WINDOWS.txt, BUILD-INFO.txt
  data/                   created on the first start: settings, logs, screenshots
```

scrcpy and adb are not built here: they are taken, unchanged, from scrcpy's official
`scrcpy-win64-<tag>.zip` of the tag in `../third_party/versions.env` (the same scrcpy version as
the Linux package). The workflow checks that the `scrcpy-server` file in it is the pinned one and
that `scrcpy.exe` reports the pinned version. To also pin the zip itself, put its SHA-256 into
`versions.env` (`SCRCPY_WIN64_SHA256`); the workflow prints the value.

## Release build

`.github/workflows/release.yml` has a `windows` job next to the Linux one. It installs Qt 6.8.3
(MinGW 13.1) with `aqtinstall`, builds `windows/`, runs `packaging/package.ps1`, tests the result
with `packaging/smoke-test.ps1` and uploads the zip. The draft release is made only when the Linux
and the Windows package both succeeded.

## Build by hand

Needs Qt 6.4 or newer (MinGW or MSVC kit), CMake 3.22 and Ninja.

```
cmake -S windows -B build/windows -G Ninja -DCMAKE_BUILD_TYPE=Release ^
      -DCMAKE_PREFIX_PATH=C:/Qt/6.8.3/mingw_64 -DSCRISM_VERSION=0.10.0
cmake --build build/windows
```

The program is `build/windows/portable/Scrism.exe`. To run it from there, put `scrcpy.exe`,
`adb.exe` and the scrcpy DLLs next to it (or on `PATH`) and run `windeployqt Scrism.exe`.
`package.ps1` does all of that for the zip file.

## Known limits

- No unit tests are built for Windows yet (the Linux tests use fake Linux programs and `/proc`).
  The package is checked by `smoke-test.ps1` instead.
- The program is not code-signed: Windows SmartScreen asks once.
- If scrcpy has to start the adb server itself, the server is inside scrcpy's job and ends with
  that scrcpy. Scrism starts the adb server before any scrcpy session, so normally this does not
  happen.
- `TerminationSignals` (Ctrl+C, SIGHUP) has no Windows counterpart; closing the window stops scrcpy.
