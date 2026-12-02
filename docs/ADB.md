# ADB and devices

Scrism talks to the phone through `adb`.

## Which adb is used

In this order: the path under Settings > ADB, `adb` next to the program, `tools/adb` (the portable
package keeps its adb here), then `PATH`. The Dashboard shows which adb is used and its version.

## Own adb server

By default Scrism runs its own adb server on port 5038, so it never fights with another adb on the
system (two adb versions would otherwise kill each other's server). Under Settings > ADB you can change the
port, or tick "Use the system ADB server" to use the normal one (port 5037). Scrism stops only the
server it started.

## Device list

Phones appear and disappear by themselves; there is nothing to refresh. The Refresh button restarts
adb if it stopped.

| Shown | Meaning |
| --- | --- |
| Ready | Usable. |
| Not authorized | Unlock the phone and tap Allow on the "Allow USB debugging" prompt. |
| Offline | Connected but not answering: replug the cable or press Reconnect. |
| Connecting | Still starting up. |
| No permission | Linux does not allow access to the phone (udev rule, `plugdev` group). |

When several phones are connected, choose one on the Dashboard or the Connection page. Reconnect
restarts the connection to the selected phone. Disconnect is for Wi-Fi phones; a USB phone is
disconnected by unplugging the cable.

## Wi-Fi

Pairing, connecting and scanning are described in [WIFI.md](WIFI.md).

## adb key

Scrism keeps the adb key (the "allow this computer" key) in its data folder, in `android/`. The
Dashboard shows where it really is.
