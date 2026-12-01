# Phase 9: Portable packaging

This page says what the portable package contains, how it is built and checked, and what
has and has not been proven so far.

## Package layout

```
Scrism-<version>-linux-x86_64/
  Scrism                 launcher (shell script): double click or run in a terminal
  bin/scrism             the window
  bin/scrcpy  bin/adb    the programs Scrism drives
  bin/qt.conf            tells Qt where plugins/ is, relative to bin/
  lib/                   shared libraries (Qt 6, FFmpeg, SDL, libusb, ICU, X11/xcb, ...)
  plugins/               Qt plugins: platforms, imageformats, iconengines, ...
  share/scrcpy/scrcpy-server     pushed to the phone by scrcpy
  share/scrism/          min-glibc, BUILD-INFO.txt, MANIFEST.sha256, icon
  licenses/              THIRD-PARTY-NOTICES.txt, scrcpy/, adb/, third-party/, texts/
  data/                  created on the first run: config.ini, logs/, screenshots/, android/
```

Nothing in the program or in the scripts contains an absolute path. Scrism finds `bin/adb`,
`bin/scrcpy` and `share/scrcpy/scrcpy-server` from the folder of its own executable, the
launcher finds everything from its own location, and `data/` is next to `bin/`. The folder can
be moved or renamed, also to a name with spaces.

## Build a package

After `cmake --build --preset release`:

```sh
packaging/bundle.sh --build-dir build/release \
    --scrcpy-prefix /path/to/scrcpy-install \     # bin/scrcpy and share/scrcpy/scrcpy-server
    --platform-tools /path/to/platform-tools \    # adb and NOTICE.txt
    --scrcpy-src /path/to/scrcpy-source \         # LICENSE and NOTICE
    --strict-licenses
```

The archive and its `.sha256` file are written to `dist/`. To try the packaging on your own
Debian machine before the release build exists, `--use-system-tools` takes scrcpy and adb from
`PATH` (`sudo apt install scrcpy adb patchelf`).

What `bundle.sh` does, in order:

1. Copies `bin/scrism`, scrcpy, adb, the scrcpy-server file, the launcher, `qt.conf`, the icon.
2. Copies the Qt plugins a desktop needs (xcb and Wayland platforms, image formats, icon engine,
   input contexts). `--qt-plugins` overrides the folder found through `qmake6`.
3. Runs `ldd` on every program and plugin and copies each library that is not in
   `packaging/excludelist.txt` into `lib/`. A library that cannot be found stops the build.
4. Sets RPATH with `patchelf` (`$ORIGIN/../lib` for the programs, `$ORIGIN/../../lib` for the
   plugins), so the programs find `lib/` even without the launcher. `--no-rpath` skips this
   and leaves `lib/` to the launcher's `LD_LIBRARY_PATH`.
5. Reads the oldest glibc the files need (`objdump -T`) into `share/scrism/min-glibc`.
6. Builds the license bundle (below), `BUILD-INFO.txt` and `MANIFEST.sha256`.
7. Writes a `tar.gz` with sorted names, owner root and a fixed time (`SOURCE_DATE_EPOCH`), so the
   same inputs give the same archive.

`--static-licenses <dir>` (from `third_party/build-scrcpy.sh`) adds the license files and the source
list of what is linked into `bin/scrcpy`; `--build-info "text"` adds a line to `BUILD-INFO.txt`.

### What is not bundled, and why

`packaging/excludelist.txt`: the C library and loader, `libstdc++`/`libgcc_s` (the package is
built on Debian 13; the rule is "that system or newer"), the graphics stack (libGL, EGL, Mesa,
drm, VA-API, Vulkan: must match the driver), fontconfig, libudev/libsystemd. The v4l2loopback
kernel module is not shipped either; the Virtual Webcam page checks for it and shows how to
install it.

## Launcher

```
./Scrism                     start
./Scrism --check [--quiet]   check what Scrism needs, print it, exit (no window)
./Scrism --create-shortcut   write ~/.local/share/applications/scrism-portable.desktop
./Scrism --remove-shortcut
./Scrism --help-launcher
```

Before the window opens the launcher:

* checks the processor (x86_64) and that `bin/scrism` is executable (it repairs a lost execute
  bit; extracting with a zip tool or some file managers drops it, `tar -xzf` keeps it);
* compares the system's glibc with `share/scrism/min-glibc` and names both versions if the
  system is too old;
* puts `lib/` first in `LD_LIBRARY_PATH` and sets `QT_PLUGIN_PATH`;
* runs `bin/scrism --check --quiet` and, when it fails, shows the report and does not open the
  window. Started from a terminal the text goes to stderr. Started by double click it is shown
  with `zenity`, `kdialog`, `xmessage` or `notify-send`, whichever exists.

`SCRISM_SKIP_CHECK=1` starts without the check.

The menu entry cannot be relative (the Desktop Entry format has no relative paths), so
`--create-shortcut` writes the folder the launcher is in at that moment. Run it again after
moving the folder. A folder name with a quote, backtick, `$` or backslash is refused.

## Runtime dependency check

`bin/scrism --check` needs no display and no phone. Exit code 0 means Scrism can start
(warnings are allowed), 1 means something it needs is missing.

| Item | Missing means |
| --- | --- |
| Qt plugins (package only) | no platform plugin in `plugins/platforms`: stop |
| adb, scrcpy | not found: stop. In a package, a program that is not the bundled one is a warning |
| scrcpy-server | bundled scrcpy without `share/scrcpy/scrcpy-server`: stop |
| Graphical session | neither `DISPLAY` nor `WAYLAND_DISPLAY`: stop |
| Data folder | no writable folder: stop. Read-only `data/` (fallback in use): warning |
| C library | not glibc: warning |
| v4l2loopback, pkexec | not present: warning (virtual webcam only) |

The check does not test OpenGL. Scrism's own window does not need it; if scrcpy cannot open its
video window, the Screen/Camera pages already explain the failure (Phase 8 error messages).
Library problems inside scrcpy show there as "MissingLibrary", naming the library.

## Portable configuration

Unchanged since Phase 2 and now part of the package contract: configuration, logs, crash
reports, screenshots and the adb key (`data/android/`) live in `data/` next to `bin/`.
`--data-dir <folder>` or `SCRISM_DATA_DIR` choose another place; a read-only `data/` falls back
to `~/.local/share/scrism` and the Dashboard says so. The package never ships a `data/` folder.

## Licenses

`licenses/` holds, unchanged: scrcpy's `LICENSE` and `NOTICE` (from `--scrcpy-src`), the
platform-tools `NOTICE.txt`, the Apache-2.0, LGPL-3, LGPL-2.1 and GPL-3 texts, and, for every
bundled library built from a Debian package, that package's `copyright` file with its version in
`THIRD-PARTY-NOTICES.txt`. `--strict-licenses` fails the build when something is missing.
Scrism's own license has not been chosen; the notice file says so until a `LICENSE` file exists in
the repository (it is then copied in). This is not legal advice; read the notices before you
publish a release.

## Verify a package

```sh
packaging/verify-bundle.sh dist/Scrism-<version>-linux-x86_64.tar.gz
```

Checks the archive checksum, layout, licenses, `MANIFEST.sha256`, that every library is in the
package or a known system library, that `bin/scrcpy --version` and `bin/adb version` run, and that
`Scrism --check` still passes after the folder is copied to a path with a space. Run it in a
clean `debian:trixie-slim` container to prove the package needs nothing else. `--no-run` skips
starting programs.

## Tests

`ctest` runs `tst_runtimecheck` (the rules of the check) and `packaging`
(`tests/packaging/test_bundle.sh`): a fake tree with its own shared library, three small programs
and two plugins goes through `bundle.sh`, `verify-bundle.sh` and the launcher, including a
folder with a space, a symlink, a failing check, an old glibc, a lost execute bit and the menu
entry.

## What has been proven

The Phase 9 scripts have since run on a real build (Qt 6, system scrcpy and adb on Ubuntu 24.04,
RPATH step included): `verify-bundle.sh` and `smoke-test.sh` pass. The release build of scrcpy,
adb and the clean-container check are Phase 10: see [RELEASE.md](RELEASE.md), which also lists
what has not been run yet.

`packaging/smoke-test.sh <package>` starts the packaged Scrism with Qt's offscreen platform, checks
that it stays up, writes its log and ends cleanly on SIGTERM.

Open: the Settings page has no "create shortcut" button (use `./Scrism --create-shortcut`) and
the GUI has no About page with the license list (it is in `licenses/`).
