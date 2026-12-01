# Scrism

Portable Android screen and camera mirroring for Linux. Scrism is a Qt 6 desktop
interface that drives the official [scrcpy](https://github.com/Genymobile/scrcpy)
engine; it does not reimplement or modify scrcpy.

**Status: Phase 10 of 10 (GitHub Actions and release).** The application window,
navigation, theme, logging and configuration work, Scrism finds Android devices
over USB and over Wi-Fi, and it can mirror and control the phone screen, mirror
the phone camera and use the phone camera as a webcam. On the Connection page pair a
phone with Wireless debugging (Android 11 or newer), connect by address, scan the
network for phones, or switch a USB phone to TCP/IP mode; see
[docs/WIFI.md](docs/WIFI.md). On the Screen page choose resolution, frame rate and
bitrate and press Start; on the Camera page choose the front or back camera (Android
12 or newer) and press Start camera. scrcpy opens the live picture in its own window.
On the Virtual Webcam page the phone camera is sent into a v4l2loopback device, so
video calls, OBS and browsers see it as a webcam; the page checks the v4l2loopback
module, shows the install command or loads the module for you, and lists only virtual
cameras as targets. See [docs/WEBCAM.md](docs/WEBCAM.md). Screen mirroring, camera
mirroring and the virtual webcam are separate sessions; without v4l2loopback the
first two work as before.

Phase 8 polished the interface and made Scrism cheaper and safer to run: a compact sidebar
and a one-column Dashboard in narrow windows, status dots for the phone and the three
sessions, a problem bar that stays until dismissed, a copyable diagnostic report, no redraw
work for pages that are not shown, and scrcpy that never outlives Scrism (even after a
crash or `kill`). See [docs/OPTIMIZATION.md](docs/OPTIMIZATION.md).

Phase 9 added the scripts that turn a build into the extract-and-run package: `packaging/bundle.sh`
(programs, libraries, Qt plugins, licenses, `tar.gz`), the `Scrism` launcher, `verify-bundle.sh` and
`scrism --check`. Phase 10 added the GitHub Actions workflows: CI on every push, and a release
workflow that builds scrcpy and adb from the pinned source, packages Scrism, checks the package in a
clean Debian 13 container and publishes it as a GitHub Release when a `vX.Y.Z` tag is pushed. The
workflows have not been run on GitHub yet. See [docs/PACKAGING.md](docs/PACKAGING.md) and
[docs/RELEASE.md](docs/RELEASE.md).

See [docs/ARCHITECTURE-phase1.txt](docs/ARCHITECTURE-phase1.txt) for the design
and the phase plan.

## Build

```sh
cmake --preset release
cmake --build --preset release
ctest --preset release
./build/release/portable/bin/scrism
```

Details and dependencies: [docs/BUILDING.md](docs/BUILDING.md).

## ADB

Scrism needs the `adb` program. It looks for it in this order: the path set under
Settings > ADB, `bin/adb`, `tools/adb` next to `bin/`, then `PATH`. By default it
runs its own adb server on port 5038 so it never fights with another adb on the
system; see [docs/ADB.md](docs/ADB.md).

## scrcpy

Scrism needs the `scrcpy` program. It looks for it in this order: the path set
under Settings > scrcpy, `bin/scrcpy`, `tools/scrcpy` next to `bin/`, then `PATH`
(Debian: `sudo apt install scrcpy`). The package puts its own scrcpy in `bin/`
(the release workflow builds it). Scrism asks scrcpy what it supports and only sends options it lists. See
[docs/SCREEN.md](docs/SCREEN.md), [docs/CAMERA.md](docs/CAMERA.md) and
[docs/WEBCAM.md](docs/WEBCAM.md).

## Portable package

```sh
packaging/bundle.sh --build-dir build/release --scrcpy-prefix <dir> --platform-tools <dir> \
    --scrcpy-src <dir> --strict-licenses
packaging/verify-bundle.sh dist/Scrism-<version>-linux-x86_64.tar.gz
tar -xzf Scrism-<version>-linux-x86_64.tar.gz && ./Scrism-<version>-linux-x86_64/Scrism
```

`./Scrism --check` prints what is present and what is missing without opening a window.
Releases are made by pushing a tag; see [docs/RELEASE.md](docs/RELEASE.md).

## Portable data

Scrism keeps its configuration, logs, crash reports and screenshots in a `data/` folder next to
the `bin/` folder, so the application can be moved or deleted as one folder.
If that folder is read-only it falls back to `~/.local/share/scrism` and says so
on the dashboard. `--data-dir <folder>` or the `SCRISM_DATA_DIR` environment
variable choose another location.

## License

The license of Scrism itself has not been chosen yet. Third-party components
(scrcpy: Apache-2.0, Qt 6: LGPLv3, and others) keep their own licenses.
