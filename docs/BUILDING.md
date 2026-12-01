# Building Scrism

## Requirements

| Tool | Version |
| --- | --- |
| C++ compiler | GCC 12+ or Clang 15+ (C++20) |
| CMake | 3.22+ |
| Ninja | any recent |
| Qt | 6.4+ (Core, Gui, Widgets, Svg, Concurrent, Test) |

Debian 13 / Ubuntu 24.04:

```sh
sudo apt install build-essential cmake ninja-build qt6-base-dev qt6-svg-dev \
                 libgl-dev libxkbcommon-dev clang-format
```

The Qt SVG image plugin is needed at run time (`libqt6svg6`).

The virtual webcam code includes `<linux/videodev2.h>` (package `linux-libc-dev`, which
`build-essential` pulls in). It is compiled on Linux only. At run time the virtual webcam
needs the v4l2loopback kernel module and, to load it from the page, `pkexec` (polkit);
see [WEBCAM.md](WEBCAM.md). Neither is needed to build or to run the other pages.

## Configure, build, test

```sh
cmake --preset debug          # or: release, asan
cmake --build --preset debug
ctest --preset debug
```

Presets build into `build/<preset>/`. The executable is placed in
`build/<preset>/portable/bin/`, so a `data/` folder appears in
`build/<preset>/portable/` on first run, the same layout as the final package.

`asan` builds with AddressSanitizer and UBSan.

Tests run without a display (`QT_QPA_PLATFORM=offscreen` is set by CTest).
To save a screenshot of every page while developing:

```sh
SCRISM_GRAB_DIR=/tmp/shots QT_QPA_PLATFORM=offscreen \
    build/debug/tests/tst_mainwindow grabPages
```

## adb for running and testing

Scrism needs an `adb` program at run time (Debian/Kali: `sudo apt install adb`, or
unpack Google's platform-tools). The unit tests do not need a real adb: they use a
fake adb server and a fake adb script from `tests/`.

## Code layout

* `src/core/` has no widget code: paths, logger, settings, diagnostics.
* `src/adb/` has no widget code either: adb process runner, track-devices client,
  parsers, device state and the DeviceManager.
* `src/ui/` holds the main window, sidebar, theme and pages.
* `src/app/main.cpp` wires them together.
* `tests/` has Qt Test cases for core and a navigation test for the UI.

## Packaging tools

`packaging/bundle.sh` needs `patchelf` and `binutils` (`objdump`) besides the build; see
[PACKAGING.md](PACKAGING.md). `ctest` also runs `packaging`, a shell test that needs `gcc`,
`ldd` and `objdump` and is skipped without them.

## Release build and CI

`.github/workflows/ci.yml` runs the debug and asan presets on Debian 13 for every push and pull
request. The release package is built by `.github/workflows/release.yml`; the Debian packages it
installs are listed in `packaging/release/install-build-deps.sh`. See [RELEASE.md](RELEASE.md).
