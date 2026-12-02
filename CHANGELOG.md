# Changelog

## Unreleased

* Portable package: the taskbar showed a generic icon. The window announced itself as
  `scrism`, but the menu entry written by `--create-shortcut` is `scrism-portable.desktop`, so
  Wayland shells and KDE/GNOME could not match the two. The launcher now sets
  `SCRISM_DESKTOP_ID=scrism-portable` and the application uses it as its desktop file name
  (installed packages keep `scrism`). Run `./Scrism --create-shortcut` once so the entry exists.
  The name is announced only when that `.desktop` file exists, so a portable folder started by
  double click (no menu entry) keeps the window's own icon instead of a generic one, and the
  application icon is built from loaded pixmaps so X11 always receives `_NET_WM_ICON`.
  GNOME takes the taskbar icon from the menu entry, so the launcher now writes
  `scrism-portable.desktop` itself on a normal start (and fixes it after the folder was
  moved). `./Scrism --remove-shortcut` or `SCRISM_NO_AUTO_SHORTCUT=1` turns that off.
* Process cleanup: helper processes (such as adb commands) that scrcpy leaves behind no longer
  outlive it. `PR_SET_PDEATHSIG` signals only scrcpy itself, and `stop()` signalled only scrcpy
  too, so a helper in scrcpy's process group could stay running after scrcpy ended on its own, after
  a normal stop, or after Scrism was killed.
  * `ProcessRunner`: when scrcpy is gone, helpers still in its group get `SIGTERM`, and `SIGKILL`
    after `helperStopTimeoutMs` (1.5 s). `finished()` waits for them (state `Stopping`); when there
    are none it comes at once, as before. The destructor and `stopAndWait()` do the same.
  * `ChildRegistry::cleanupStale()` now also ends the group of a recorded scrcpy whose leader is
    already gone (the usual state after a killed Scrism); before, such a group was skipped.
  * New `core/ProcessGroup`: finds the members of a group or session in `/proc`, only those that
    started no earlier than scrcpy, and only while the group id is still in use, so a reused pid is
    never signalled. A helper that started a session of its own on purpose (the adb server) is not
    touched. `ProcStat` has the session id now.
  * The child setup checks `getppid()` after `PR_SET_PDEATHSIG`: if Scrism died between `fork()` and
    that call, the kernel would never signal the child, so it exits instead.
* Connection > Wireless debugging: a QR code icon next to "1. Pair" opens a dialog with a QR
  code. On the phone, "Pair device with QR code" scans it; Scrism finds the pairing service the
  phone announces and runs `adb pair` by itself, so no IP address, port or code has to be typed.
  Every code is new (random name and password), valid for two minutes. The QR encoder is the
  MIT-licensed qrcodegen library by Project Nayuki (`src/third_party/qrcodegen`).

## 0.10.0 - Phase 10: GitHub Actions and release

Automated release (`.github/workflows/release.yml`)

* A tag `vX.Y.Z`, pushed or typed into "Run workflow", builds and checks
  `Scrism-X.Y.Z-linux-x86_64.tar.gz` and adds it to a draft GitHub Release; you press Publish. Jobs: version and
  changelog check, scrcpy-server, package (Debian 13 container), check in a clean
  `debian:trixie-slim` container, release notes, upload. Every action is pinned to a commit.
* scrcpy is built from the pinned official source (`third_party/versions.env`: tag and commit,
  the build stops if the tag was moved) with scrcpy's own recipe: SDL, dav1d, FFmpeg and libusb
  are downloaded as source with their SHA-256 and linked into `bin/scrcpy`; adb comes from the
  platform-tools zip, checked against its SHA-256. No change is made to scrcpy.
* scrcpy-server is built from the pinned source with Gradle, as scrcpy's own workflow does. The
  dispatch input `server_source=prebuilt` uses scrcpy's official release file instead
  (SHA-256 checked); `BUILD-INFO.txt` says which one was used.
* The build checks the result: scrcpy has no shared FFmpeg/SDL/libusb, reports the pinned
  version and has `--v4l2-sink`, `--video-source`, `--camera-facing`, `--list-cameras`.
* Clean-container check: `verify-bundle.sh` and the new `smoke-test.sh` (starts the packaged
  Scrism offscreen, checks it stays up, logs, and ends cleanly on SIGTERM) run on a system that
  has only the graphics stack and fontconfig.

CI (`.github/workflows/ci.yml`)

* Push and pull request: build and `ctest` on Debian 13 for the `debug` and `asan` presets, and
  ShellCheck on all scripts.

Version management and release notes (`packaging/release/`)

* `version.sh`: the release workflow takes the version from the tag you give (`parse-tag`) and
  sets it in the build (`set`); a suffix (`-rc1`) makes a pre-release. `check-tag` compares a
  tag with `CMakeLists.txt` for those who want that.
* `release-notes.sh`: notes from the `CHANGELOG.md` section (without one, with
  `--allow-missing`, the notes say so), plus checksum, run commands, requirements and components read from the package.
* `install-build-deps.sh`: the Debian 13 packages for the build.

License bundle

* `bundle.sh --static-licenses` adds the license files and a source list (addresses, SHA-256) for
  what is linked into `bin/scrcpy`, and the notice file now says so (it had described all LGPL
  parts as shared libraries). `--build-info` adds lines to `BUILD-INFO.txt`.

Tests

* New `release` test (`tests/packaging/test_release.sh`: versions, notes, the pin check on a
  local repository, the prebuilt-server checksum). `packaging` covers the new bundle options.
* The Phase 9 package was built for the first time with real Qt (Ubuntu 24.04, system scrcpy and
  adb) and passed `verify-bundle.sh` and `smoke-test.sh`.

Not run yet: the workflows themselves (no GitHub here), the scrcpy source build, the Gradle build
of the server.

## 0.9.0 - Phase 9: Portable packaging

Package scripts (`packaging/`)

* `bundle.sh` builds `Scrism-<version>-linux-x86_64.tar.gz` from a finished build, the scrcpy
  install, the platform-tools folder and the Qt plugins: copies the programs and plugins,
  collects every needed shared library with `ldd` (minus `excludelist.txt`: C library,
  libstdc++, graphics stack, fontconfig, udev), sets RPATH with `patchelf`, records the oldest
  glibc, writes `MANIFEST.sha256`, and creates a reproducible archive with a `.sha256` file.
  A library that cannot be found stops the build.
* `Scrism.sh` is the launcher (`Scrism` in the package root). Everything is found relative to
  its own location (symlinks and folders with spaces work). It checks the processor and glibc,
  repairs a lost execute bit, sets `LD_LIBRARY_PATH` and `QT_PLUGIN_PATH`, runs the start-up
  check and shows a failure as a dialog when there is no terminal. `--create-shortcut` and
  `--remove-shortcut` manage a menu entry.
* `verify-bundle.sh` checks a package: layout, checksums, libraries, licenses, the bundled
  programs, and `--check` after a move to a folder with a space.
* `qt.conf` points Qt at `plugins/` relative to `bin/`.

License bundle

* scrcpy `LICENSE` and `NOTICE`, platform-tools `NOTICE.txt` and the Apache-2.0 / LGPL / GPL texts
  are copied unchanged. The `copyright` file of every Debian package a bundled library came
  from is added, with versions, to `THIRD-PARTY-NOTICES.txt`. `--strict-licenses` fails on gaps.

Runtime dependency check

* New `scrism --check [--quiet] [--data-dir <folder>]`: no window, no display needed. Reports Qt
  plugins, adb, scrcpy, scrcpy-server, graphical session, data folder, glibc, v4l2loopback and
  pkexec as ok / warning / missing; exit code 1 when something required is missing. The rules
  are in `core/RuntimeCheck` (plain C++ on plain facts) and are unit tested.

Tests

* `tst_runtimecheck` (11 cases) and `packaging` (`tests/packaging/test_bundle.sh`, about 30 checks
  on a fake tree). A regression test covers a relative `--lib-path`, which once produced a
  package without libraries and without an error.

Not done in this phase: building the real scrcpy and dependencies, GitHub Actions, a "create
shortcut" button and an About page.

## 0.8.0 - Phase 8: Complete GUI and optimization

Process cleanup and crash handling

* New `ChildRegistry`: every scrcpy that `ProcessRunner` starts is entered in a small
  lock-free table (and mirrored in `data/run/children.txt`). `signalAll()` ends all their
  process groups and is async-signal-safe. At start-up `cleanupStale()` ends scrcpy
  programs that a crashed or killed Scrism left behind, but only when pid, start time and
  process group all still match what was recorded, so a reused pid is never touched.
* `ProcessRunner` also asks the kernel to end its program when Scrism dies
  (`PR_SET_PDEATHSIG`), so scrcpy goes away even when Scrism gets `SIGKILL`.
* New `CrashGuard`: SIGSEGV, SIGABRT, SIGBUS, SIGFPE and SIGILL write `crash-<time>.txt`
  (version, signal, backtrace; an uncaught exception adds its text) next to the log, end
  every scrcpy and then let the system finish the process as before. The next start shows
  a banner with the report location, and the report is renamed to `.seen` (the last five
  are kept).
* New `TerminationSignals`: SIGINT, SIGTERM and SIGHUP close the window (which stops
  scrcpy) instead of killing Scrism in the middle of something; a second signal ends it at
  once after killing scrcpy.

Better error messages

* The scrcpy crash explanation names the signal (signal 9: probably out of memory; 11, 6,
  7, 4, 8: fault in scrcpy or a graphics driver). New failure `MissingLibrary` names the
  shared library that scrcpy cannot load.
* New problem bar above the pages: a failed or disconnected screen, camera or webcam
  session, and an adb server that cannot start, stay visible on every page until
  dismissed (what happened, likely cause, what to do), with "Show details" (goes to the
  page), "Copy report" and a close button. Starting the same session again clears it.
* "Copy report" (problem bar and Logs page): version, system, state of the sessions, phone,
  adb and scrcpy and the latest 150 log lines. Phone serial numbers are shortened and the
  home folder is written as `~`.

Device status indicators

* New `StatusDot` (grey / green / amber / red, no animation, colors from the theme).
  Status bar: Screen, Camera and Webcam dots and a dot for the selected phone (long names
  are cut with `...`, full text in the tooltip). Sidebar: a dot on Screen, Camera and
  Webcam while they run or after they failed, and on Connection when the phone needs
  attention.

UI polish, navigation, responsive layout

* Style sheet: consistent buttons (the main action of a page is a filled button), inputs,
  tabs, slim scroll bars, focus ring on the current navigation item.
* Sidebar: icons only when the window is narrower than 980 px (names in tooltips); Up,
  Down, Home and End move through the items. Ctrl+Tab / Ctrl+PageDown and Ctrl+Shift+Tab /
  Ctrl+PageUp go to the next or previous page, F5 refreshes the device list.
* Dashboard: two columns of cards from 760 px, one column below; form rows wrap in narrow
  windows. Minimum window size is 720 x 520 (was 900 x 600).
* Dashboard shows the memory use of Scrism and of the scrcpy programs, and the CPU use
  since the last check. They are read when the page is shown or refreshed, never by a
  timer.

Resource use

* Pages that are not shown do no work: the Dashboard and the Logs page note what changed
  and catch up when they are shown.
* A status badge, notice or banner whose state did not change is not restyled; the theme
  is not re-applied when light/dark did not change and its template is read once.
* No animation and no timer was added; nothing polls.

Tests: `tst_childregistry`, `tst_crashguard` (real fork and signals), `tst_resources`
(/proc parsing, report, redaction), `tst_polish` (widgets, compact sidebar, problem bar,
reflow, hidden pages, shortcuts, theme), additions to `tst_scrcpyerrors`.

## 0.7.0 - Phase 7: Virtual webcam

* New `V4l2Probe` (no widget code, nothing is written): reads `/sys/class/video4linux`,
  asks every device with `VIDIOC_QUERYCAP` (driver `v4l2 loopback` marks a virtual
  camera), checks the module (`/sys/module/v4l2loopback`, `modules.dep` of the running
  kernel) and Secure Boot, and names the state: module missing, module not loaded, no
  free device, no permission, ready (or unsupported). Every problem has a three-line
  explanation. Real webcams are listed but marked "not a virtual camera" and are never
  written to. `V4l2Monitor` keeps the latest answer; scanning runs in a worker thread
  and happens when the page is shown, on Refresh and after loading the module, never
  by polling.
* New `V4l2ModuleLoader`: loads the module with `pkexec modprobe v4l2loopback devices=1
  video_nr=<free number from 10> exclusive_caps=1 card_label="Scrism Camera"` after the
  page asked for confirmation. The password is asked by the system's own dialog; the
  command is a list of arguments, never a shell string. A dismissed dialog (pkexec exit
  126 or 127), Secure Boot refusals, a missing module and "already loaded" are explained.
  `installAdvice()` gives the install command for Debian/Ubuntu (and derivatives),
  Fedora and Arch, and a note for other distributions.
* New `buildWebcamArgs()` (on top of `buildCameraArgs()`): camera, size, frame rate and
  bit rate as for the camera, `--no-audio`, `--capture-orientation` (the stream is
  rotated, not only a window), optional `--v4l2-buffer`, `--v4l2-sink=/dev/videoN`, and
  `--no-playback` unless the preview window is wanted. A scrcpy that does not list
  `--v4l2-sink` is reported as an error; other unknown options are skipped and listed.
  Only `/dev/videoN` paths are accepted (also the `/dev` of another root, no spaces,
  newlines or `..`).
* New `WebcamSession`: its own scrcpy process, like the screen and camera sessions. It
  starts only into a device the probe found to be a writable v4l2loopback device,
  follows the phone in the device list, and ends as Stopped, Closed, Failed or Phone
  disconnected. `webcamBlocker()` gives the one reason a start is not possible now.
* New `diagnoseWebcamFailure()`: video device busy, no permission, gone, or refusing the
  format; everything else is explained as a camera failure, as before.
* Virtual Webcam page: the greyed-out placeholder is replaced by status, a virtual
  camera list (real cameras shown but disabled), the module box with Install command
  and Copy or Load module and Refresh, phone camera (direction, camera device, Detect
  cameras), resolution, frame rate, bitrate, orientation, an optional preview window,
  Start / Stop / Restart and the last scrcpy output after a failure. Starting is held
  back while camera mirroring uses the phone camera. The last device used is remembered
  (`webcam/last_device`, outside `AppSettings`).
* Dashboard: the Virtual webcam session badge and the v4l2loopback row are live.
* Fix: `tst_scrcpyenvironment` asserted that the fake scrcpy does not list
  `--camera-facing`, which has been false since Phase 5.
* Tests: `tst_v4l2probe` (probe on a fake system in a folder, monitor, loader with a
  stand-in `pkexec`), `tst_webcamargs`, `tst_webcamerrors`, `tst_webcamsession`,
  `tst_webcampage`, additions to `tst_mainwindow` and `tst_settings`. Screen mirroring,
  camera mirroring and every other page are covered by their existing tests and work
  without v4l2loopback.

## 0.6.0 - Phase 6: Wi-Fi connection

* New `ConnectionService` (no widget code): Wireless debugging (`adb pair`, `adb connect`),
  network scan (`adb mdns services`) and the classic TCP/IP workflow (`adb tcpip`, then
  `adb connect`). One task at a time, asynchronous, nothing polled. See docs/WIFI.md.
* New `WifiParser`: strict IPv4 / port / six-digit code validation, parsers for the
  answers of `adb pair`, `adb connect`, `adb mdns services` and `ip addr`, and
  three-line explanations (what, likely cause, what to do) for a wrong code, a pairing
  service that cannot be reached, a phone that does not know the computer, a refused
  connection, an unreachable phone and TCP/IP failures. adb's exit code is not trusted:
  `adb pair` and older `adb connect` exit with 0 on failure.
* "Connected" is checked: after adb says connected, the phone must show up as ready in
  the device list. Unauthorized, offline and never-listed phones are reported
  separately; a ready phone is selected and its `ip:port` is remembered.
* TCP/IP mode retries the connect (the phone's adb daemon restarts), reads the phone's
  Wi-Fi address through the cable and ignores mobile data, USB tethering and VPN
  addresses.
* Reconnect connects to the selected Wi-Fi device or to the last address that worked
  (`connection/last_wifi_endpoint` in `data/config.ini`, kept outside `AppSettings`).
* Connection page: the two greyed-out Wi-Fi tabs are replaced by working ones. Wireless
  debugging: Wi-Fi status, pairing fields, connection fields, Connect, Disconnect Wi-Fi,
  Reconnect last, Scan network with a list that fills the matching fields, and a result
  box. TCP/IP: USB phone, address (Detect address), port, Switch to TCP/IP and connect.
  A note appears when the selected phone runs Android 10 or older. Settings > Connection
  "Wi-Fi" opens the Wireless debugging tab. New `NoticeBox` widget (also with an "ok"
  style).
* The pairing code is never written to the log (`AdbClient::run` takes an optional log
  text). `DeviceManager::client()` also has a non-const overload.
* Tests: parser (validation, every reply and failure text, mDNS, phone address,
  adb version), the service against the fake adb (every workflow, refusal, retry,
  busy, reconnect, scan without results or without mDNS), the settings value, and the
  Connection page (tabs, enabled buttons, pairing and connecting end to end, error
  box, TCP/IP tab). The fake adb knows `pair`, `connect`, `mdns`, `tcpip`, `ip` and an
  Android 9 phone.
* Not compiled with Qt in the build environment of this phase (see docs/WIFI.md,
  "Things that need a real phone to confirm"). `WifiParser` and `ConnectionService`
  were compiled with a small Qt stand-in, and the parser was run against sample adb
  output; the widgets and the Qt tests were checked by reading only.

## 0.5.0 - Phase 5: Camera mirroring

* scrcpy runs with `--video-source=camera`. New `CameraSession` (own scrcpy
  process, same Starting/Running/Stopping/Idle states as the screen session), so
  camera and screen mirroring start, stop and fail independently.
* `buildCameraArgs` in the argument builder: `--camera-facing` or `--camera-id`
  (never both), `--camera-size` or `--max-size` (never both, reported as an
  error), `--camera-fps`, bitrate, orientation, window options, and `--no-audio`
  unless the microphone is asked for. Unsupported options are left out and named.
* `CameraLister` and `parseCameraList`: "Detect cameras" runs
  `scrcpy --list-camera-sizes` in the background and fills the camera, resolution
  and frame rate lists with what the phone offers. Optional; mirroring works
  without it.
* `cameraBlocker`: scrcpy 2.2 or newer, phone online, Android 12 or newer. An older
  Android gets a clear message before scrcpy is started. `ScrcpyCapabilities`
  gains `supportsCamera()`.
* `diagnoseCameraFailure`: camera in use, camera disabled or blocked, no such
  camera, size not offered, Android too old, and an encoder failure explained for
  the camera. Everything else keeps the Phase 4 explanations.
* Camera page (it was a greyed-out placeholder): direction, camera device,
  resolution, frame rate, bitrate, orientation (with mirrored values), microphone,
  window options, Start camera, Stop, Restart, Detect cameras, status badges, last
  output of scrcpy on failure.
* Dashboard: the camera mirroring badge shows the real state. Status bar reports
  how a camera session ended. Closing Scrism stops the camera scrcpy too.
* New application icon: the updated Scrism "S" logo on the same light rounded tile,
  in all 11 launcher sizes (16 to 512 px), the 1024 px master and the transparent
  logo. File names and resource paths are unchanged, so no code changed for it.
* Fixed: `MainWindow` passed `m_scrcpy` and `m_screen` (pointers) to
  `DashboardPage`, whose constructor takes references; they are dereferenced now.
* Tests: argument builder, list parser, failure diagnosis, camera session and
  lister against the fake scrcpy (a new `OLD` phone with Android 11 in the fake
  adb), screen and camera running independently, camera page buttons.

## 0.4.0 - Phase 4: Screen mirroring

* New `src/scrcpy/` module (no widget code). scrcpy runs as a separate program;
  Scrism never links or modifies it.
* ScrcpyEnvironment finds scrcpy (Settings path, next to the executable,
  `../tools/`, then PATH), runs `--version` and `--help` once in the background
  and learns which options this scrcpy has. The adb program and adb server port
  of Scrism are passed on (`ADB`, `ANDROID_ADB_SERVER_PORT`), and
  `SCRCPY_SERVER_PATH` when a `scrcpy-server` file sits next to scrcpy.
* ScrcpyArgsBuilder turns the page settings into `--name=value` arguments:
  `--serial`, `--max-size`, `--max-fps`, `--video-bit-rate`, `--no-control`,
  `--fullscreen`, `--always-on-top`, `--window-borderless`,
  `--display-orientation`, `--window-title`. An option that this scrcpy does not
  list in its help is not sent; the page names it instead (Rule 9).
* ProcessRunner: Idle, Starting, Running, Stopping. scrcpy runs in its own process
  group; Stop sends SIGTERM and kills the whole group after 3 seconds. stdout and
  stderr are read line by line into the log (ERROR/WARN/INFO prefixes become log
  levels). Everything is event driven; nothing waits, except on application exit.
* ScreenSession: start, stop, restart, and a check against the device list. If the
  phone disappears while mirroring, the session is stopped and reported as
  "Phone disconnected". Exit code 2 and the text "disconnected" are the second
  witness.
* Errors in three lines (what, likely cause, what to do) for: phone not found, not
  authorized, offline, connection failed, control blocked by the phone, encoder
  failed, no display, missing scrcpy-server, adb problems, crash, anything else
  (with the exit code). The last 20 output lines are shown with the error.
* Screenshot: `adb exec-out screencap -p`, saved byte for byte as
  `data/screenshots/scrism-YYYYMMDD-HHMMSS.png`. scrcpy has no screenshot function.
* Screen page: resolution, frame rate, bitrate, rotation, fullscreen, on top,
  borderless, control, Start, Stop, Restart, Screenshot, status badges. The live
  picture is scrcpy's own window (design decision D1).
* Dashboard: screen mirroring status badge and a scrcpy row. Status bar reports
  how a session ended. Closing Scrism stops scrcpy.
* Settings: scrcpy program path.
* Tests: argument builder, option and version parsing, error diagnosis, process
  runner and session against a fake scrcpy script, screenshot against a fake adb.

## 0.3.0 - Phase 3: ADB and device detection

* AdbClient runs adb asynchronously with timeouts; the UI never waits for adb.
* Devices are followed with `host:track-devices-l` over the adb socket. Nothing
  is polled: a plugged or unplugged device shows up as soon as adb reports it.
* DeviceManager keeps the device list, reads model, manufacturer and Android
  version once per device (`getprop`), and remembers the selected device. A
  selected device that vanishes stays selected with the state Disconnected and
  returns automatically when it reappears.
* Device states ready, not authorized, offline, connecting, no permission and
  recovery/bootloader each get their own three-line explanation (what happened,
  likely cause, what to do).
* Reconnect (`adb reconnect`) and, for Wi-Fi devices, Disconnect (`adb disconnect`).
* Own adb server on its own port by default; "Use the system ADB server" option.
  The adb key is kept in `data/android/` when this adb honours `ANDROID_USER_HOME`,
  otherwise in `~/.android`, and the Dashboard says which one is in use.
* Automatic recovery with back-off when the adb server stops; the server started
  by Scrism is stopped when Scrism exits. A system server is never stopped.
* Dashboard: live device list, USB and Wi-Fi status, current device, ADB version,
  server state and key location. Connection page: live USB tab. Status bar shows
  the selected device and its state.
* Settings: ADB card (system server, port, adb program).
* Application icon: the Scrism "S" logo as a launcher icon in 11 sizes (16 to 512
  pixels, freedesktop hicolor layout) plus a 1024 pixel master and a transparent
  logo. Used for the window, the taskbar and the sidebar header; `scrism.desktop`
  and install rules for the icons are included.
* Tests: parsers, tracker against a fake adb server, device manager against a fake
  adb program, UI behaviour. All tests also pass under ASan and UBSan.

## 0.2.0 - Phase 2: project foundation

* CMake project (C++20, Qt 6) with debug, release and sanitizer presets.
* Main window with sidebar navigation and seven pages: Dashboard, Screen,
  Camera, Virtual Webcam, Connection, Settings, Logs.
* Light and dark theme with a single accent color; follows the system by default.
* Logger: file log with rotation written on its own thread, live Logs page.
* Settings stored in `data/config.ini`; window size and last page are remembered.
* Portable data folder with read-only fallback.
* Unit tests for paths, settings and logger; navigation test for the window.
