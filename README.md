<p align="center">
  <img src="resources/desktop/icons/hicolor/512x512/apps/scrism.png" alt="Scrism logo" width="128" height="128">
</p>

<h1 align="center">Scrism</h1>

Portable Android screen and camera mirroring for Linux & Windows.

Scrism is a desktop app (Qt 6) with a simple interface on top of the official
[scrcpy](https://github.com/Genymobile/scrcpy). You can see and control your phone screen on the
computer, show the phone camera, or use the phone camera as a webcam in video calls, OBS and the
browser. Nothing has to be installed on the phone.

## What is inside

| Page | What it does |
| --- | --- |
| Dashboard | Connected phones, the state of screen, camera and webcam sessions, and system checks (adb, scrcpy, v4l2loopback, memory use). |
| Screen | Mirror and control the phone screen. Choose resolution, frame rate and bitrate; take a screenshot. See [docs/SCREEN.md](docs/SCREEN.md). |
| Camera | Show the front or back camera of the phone in a window (Android 12 or newer). See [docs/CAMERA.md](docs/CAMERA.md). |
| Virtual Webcam | Send the phone camera into a virtual camera that other programs can use. See [docs/WEBCAM.md](docs/WEBCAM.md). |
| Connection | Connect the phone by USB cable, Wireless debugging (with pairing code or QR code) or TCP/IP. See [docs/WIFI.md](docs/WIFI.md). |
| Settings | Theme, default video values, adb and scrcpy paths, preview window options, logging. See [docs/ADB.md](docs/ADB.md). |
| Logs | Everything Scrism did, with filters, a copyable bug report and a button to open the log folder. |

## How to use

1. Extract the package and start `Scrism` (or `bin/scrism`). `./Scrism --check` prints what is
   present and what is missing without opening a window.
2. Turn on Developer options and USB debugging on the phone and plug it in. The phone appears on
   the Dashboard. When the phone asks to allow this computer, tap Allow.
   Without a cable: Connection > Wireless debugging (see below).
3. Pick a page and press Start:
   * **Screen**: set resolution, frame rate and bitrate, then Start mirroring. scrcpy opens the live
     picture in its own window; mouse and keyboard work in it.
   * **Camera**: choose front or back camera, then Start camera.
   * **Virtual Webcam**: the page checks the v4l2loopback module, shows the install command or loads
     the module for you, then Start virtual webcam. Choose "Scrism Camera" in the other program.
4. Stop ends a session. Closing Scrism ends all of them.

### Connect over Wi-Fi

On the phone: Settings > Developer options > Wireless debugging. In Scrism open Connection >
Wireless debugging.

* **QR code (easiest)**: press the QR icon next to "1. Pair", then on the phone choose
  "Pair device with QR code" and scan the code. Scrism pairs by itself.
* **Pairing code**: on the phone choose "Pair device with pairing code", type the IP address, pairing
  port and six-digit code into Scrism and press Pair.
* Then press Connect with the IP address and connection port from the main Wireless debugging screen.
  "Scan network" finds phones and fills the fields for you.
* Pairing is needed once per computer. Android 10 or older: use the TCP/IP tab (needs a USB cable once).

## Requirements

* Linux (64-bit), a desktop session.
* An Android phone with USB debugging on. Screen mirroring: Android 5 or newer. Camera and virtual
  webcam: Android 12 or newer. Wireless debugging: Android 11 or newer.
* Virtual webcam only: the `v4l2loopback` kernel module (Scrism shows how to install it).

The package contains its own scrcpy and adb. If you use your own, set them under Settings, or put
`adb` and `scrcpy` in `PATH`.

## Your data

Scrism keeps its settings, logs, crash reports and screenshots in a `data/` folder next to the `bin/`
folder, so the whole app can be moved or deleted as one folder. If that folder is read-only it uses
`~/.local/share/scrism` instead. `--data-dir <folder>` or the `SCRISM_DATA_DIR` environment variable
choose another place.

Scrism runs its own adb server (port 5038 by default), so it does not disturb another adb on the
system. scrcpy never keeps running after Scrism closes, even after a crash.

## Author

Saimum

## License

Scrism is free software, released under the **GNU General Public License v3.0** (GPL-3.0). You may
use, study, change and share it; if you share a changed version, it must stay under the same
license and its source must be available. The full text is in [LICENSE](LICENSE).

Copyright (C) 2026 Saimum

Third-party programs keep their own licenses: scrcpy (Apache-2.0), Qt 6 (LGPLv3), qrcodegen by
Project Nayuki (MIT) and the others listed in the `licenses/` folder of the package.
