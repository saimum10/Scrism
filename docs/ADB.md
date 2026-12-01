# ADB integration

## Which adb is used

In this order: the path under Settings > ADB, `<app folder>/adb`,
`<app folder>/../tools/adb` (the portable layout, where the final package puts the
bundled adb), then `PATH`. The Dashboard shows the adb in use and its version.

## Server isolation

By default Scrism sets `ANDROID_ADB_SERVER_PORT` (default 5038) for every adb it
starts, so its server is separate from a system server on 5037. Two adb servers of
different versions would otherwise kill each other ("server version mismatch").
Under Settings > ADB, "Use the system ADB server" makes Scrism use the normal
server instead (port 5037 or `ANDROID_ADB_SERVER_PORT` from the environment).
Scrism stops only the server it started itself, when it exits.

## Device detection

`DeviceTracker` connects to the server and sends `host:track-devices-l` over the
adb smart-socket protocol (each message is four hex digits of length followed by
the text). The server then sends the full device list whenever it changes, so
there is no timer and no polling. The tracker is used instead of parsing the
output of the `adb track-devices` command because that output is not a stable
format.

If the server stops, DeviceManager restarts it and tracks again after 1, 2, 4, 8
and 8 seconds, then shows an error with the likely cause and what to do. The
Refresh button tries again.

## Device states

| adb says | Scrism shows | Meaning |
| --- | --- | --- |
| `device` | Ready | usable |
| `unauthorized` | Not authorized | the phone has not accepted this computer |
| `offline` | Offline | connected but not answering |
| `authorizing`, `connecting` | Connecting | still negotiating |
| `no permissions ...` | No permission | Linux denies access (udev rule, plugdev group) |
| `recovery`, `sideload`, `bootloader` | the mode | the phone is not fully started |
| (not in the list) | Disconnected | only for the selected device, after it vanished |

## Device info

Once per device, while it is ready: `adb -s <serial> shell getprop`, from which
manufacturer, model, Android release and API level are read. Devices that are not
ready are not queried.

## Wi-Fi devices

Pairing, connecting, scanning for phones and the TCP/IP workflow are described in
[WIFI.md](WIFI.md). A phone connected over Wi-Fi is an ordinary entry of the device list
(serial `ip:port`, shown as "Wi-Fi").

## Disconnect and reconnect

Reconnect runs `adb -s <serial> reconnect`. Disconnect runs `adb disconnect
<serial>` and is available for Wi-Fi devices only; a USB device is disconnected by
unplugging the cable.

## Where the adb key lives

Scrism starts adb with `ANDROID_USER_HOME=<data>/android`. After the server has
started, the key (`adbkey`) is looked for in `<data>/android` and
`<data>/android/.android`. If it is not there but in `~/.android`, this adb ignores
the variable; Scrism logs a warning and the Dashboard shows the real location.
This could not be checked against a real adb in the build environment (see the
test plan below), so it is detected at run time instead of assumed.

## Test plan with a real phone

1. Plug in a phone with USB debugging on: it appears within about a second.
2. Unplug it: the list and the status bar change within a second.
3. Revoke USB debugging authorizations on the phone, replug: "Not authorized" with
   the "Allow USB debugging" instruction.
4. Plug in two phones: both are listed and none is selected until you choose one.
5. Check the Dashboard "ADB key" row after the first connection.
