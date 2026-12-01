# Wi-Fi connection (Phase 6)

Scrism connects a phone to adb over Wi-Fi so that screen and camera mirroring work
without a cable. Everything is done with adb commands; scrcpy is not involved and
needs nothing new: once the phone is in the device list under its `ip:port` serial,
scrcpy mirrors it like any USB phone.

There are two different workflows. They are separate tabs on the Connection page
because they have different requirements.

## 1. Wireless debugging (Android 11 or newer, no cable)

Phone: Developer options > Wireless debugging.

| Step | Where on the phone | Scrism | adb command |
| --- | --- | --- | --- |
| Pair, once per computer | "Pair device with pairing code": IP address, **pairing port**, six digit code | Pairing IP address, Pairing port, Pairing code, **Pair** | `adb pair <ip>:<pairing port> <code>` |
| Connect | main Wireless debugging screen: IP address and **connection port** | IP address, Connection port, **Connect** | `adb connect <ip>:<connection port>` |

The pairing port and the connection port are different, and the connection port
changes every time Wireless debugging is switched off and on. The pairing code and
pairing port exist only while the pairing dialog is open and change every time it is
opened. A phone that was paired once does not need pairing again.

After a successful pairing the connection fields are filled with the pairing
address (the phone keeps its address), and with the connection port as well if a
scan has seen it.

### Scan network

`Scan network` runs `adb mdns services` and lists what the phones announce:
`_adb-tls-pairing._tcp` (only while the pairing dialog is open), `_adb-tls-connect._tcp`
(Wireless debugging is on) and the old `_adb._tcp`. Choosing an entry fills the
pairing fields or the connection fields. If nothing is found the scan is repeated
once after 1.5 seconds (adb's mDNS backend needs a moment after the server started)
before it reports "No phone was found". If this adb has no mDNS support the page says
so and asks for the address to be typed.

Only IPv4 entries are shown.

### Android older than 11

When the selected phone is known to run Android 10 or older, a note on the tab says
that pairing needs Android 11 and points to the TCP/IP tab. It is a note and not a
block, because the phone being paired is often not the selected one.

## 2. Classic TCP/IP (any Android, USB cable once)

1. Select the phone on the USB tab (it must be ready).
2. TCP/IP tab: the address is read from the phone with
   `adb -s <usb serial> shell ip -f inet addr show` (**Detect address**), or typed.
3. **Switch to TCP/IP and connect** runs `adb -s <usb serial> tcpip <port>` (default
   5555), waits 1.5 seconds for the phone's adb daemon to restart, then runs
   `adb connect <ip>:<port>`. The first connects can be refused while the daemon is
   still coming back, so connect is tried up to 6 times, one second apart.

The mode is lost when the phone restarts. On the first connection the phone asks to
allow the computer; until it is allowed the device is "unauthorized" and Scrism says so.

Phone address choice: Wi-Fi interfaces (`wlan*`, `wlp*`) first, then a hotspot
(`swlan*`, `softap*`, `ap*`), then Ethernet. Mobile data, USB tethering (`rndis*`),
VPN and loopback addresses are ignored.

## Connected means ready

adb prints "connected to ..." as soon as the TCP connection stands. Scrism then
waits (at most 6 seconds) for the phone to appear in the device list as ready:

* ready: selected as the current device, the address is remembered;
* unauthorized: reported with what to do (tap Allow), the address is remembered, and
  the phone connects by itself once allowed;
* offline or never listed: reported with a cause and an action.

If adb answered "already connected" but the phone is listed only under its mDNS name
(`adb-...._adb-tls-connect._tcp`) instead of `ip:port`, a ready Wi-Fi device is
accepted as that phone (and selected only when there is exactly one).

## Reconnect and disconnect

* **Reconnect last** connects to the selected Wi-Fi device, otherwise to the last
  `ip:port` that worked. That address is stored in `data/config.ini`
  (`connection/last_wifi_endpoint`) and is shown as "Last connection" while nothing is
  connected. If the port changed the failure says so and suggests Scan network.
  There is no automatic reconnect loop: nothing runs in the background (design rule).
* **Disconnect Wi-Fi** runs `adb disconnect <serial>` for the selected Wi-Fi device
  (the same as Disconnect on the USB tab).
* The USB tab still shows every device adb knows, USB and Wi-Fi alike, and its
  Reconnect runs `adb reconnect`.

Settings > Connection (default mode "Wi-Fi") opens the Connection page on the
Wireless debugging tab.

## Checks before adb is started

Address and port are validated first, and the pairing code must be six digits. Only
dotted IPv4 addresses are accepted: no leading zeros (`inet_aton` reads them as
octal), no `0.0.0.0`, nothing that begins with `-` (adb could read it as an option).
An unusable input is reported without running adb. Every task also checks that adb
exists and that its server is running, and pairing checks that adb is from
platform-tools 30 or newer (an unknown version is not blocked).

## Errors

Each one is three lines: what happened, the likely cause, what to do.

| adb says (text, not exit code) | Scrism says |
| --- | --- |
| `Failed: Wrong password ...` | pairing code not accepted (wrong, expired, or connection dropped) |
| `Failed: Unable to start pairing client.`, refused, timed out | pairing service cannot be reached (wrong pairing port, dialog closed, other network) |
| `failed to authenticate to ...` | the phone does not know this computer: pair first |
| connection refused | phone refused: Wireless debugging off or port changed |
| timed out, no route, unreachable | phone cannot be reached: wrong IP, asleep, other network, guest Wi-Fi |
| anything else | adb's own first line is quoted as the cause |

`adb pair` and (in older versions) `adb connect` exit with 0 even when they failed,
so only the text of the answer decides.

The pairing code is passed to adb as an argument, which is how `adb pair` takes it.
Scrism never writes it to its log: the debug line shows `pair <ip>:<port> ******`.

## Design notes

* `adb/WifiParser`: pure functions (validation, parsers, explanations), no widgets
  and no processes.
* `adb/ConnectionService`: one task at a time (pair, connect, scan, detect address,
  TCP/IP). Asynchronous like everything else; the UI thread never waits. A late reply
  of an earlier task is ignored (token), and nothing is polled.
* `ui/pages/ConnectionPage`: collects input and shows results; buttons are enabled
  only when the input is complete and nothing else is running.
* The last endpoint lives in `SettingsStore` next to the window state and not in
  `AppSettings`: the Settings page builds `AppSettings` from its own widgets and
  would drop it.

## Things that need a real phone to confirm

Written from adb's behaviour as documented and remembered, not tested against a phone
(this build environment had neither a phone nor Qt):

* The exact wording of `adb pair`, `adb connect` and `adb mdns services` output on the
  adb you bundle. The parsers look for "Successfully paired", "connected to" /
  "already connected to", and lines `<name> <type> <ip:port>`. If a version words them
  differently, Scrism reports the failure with adb's own text instead of guessing.
* `adb mdns services` needs a working mDNS backend in adb. Without one Scan network
  reports it and the address is typed by hand.
* `adb disconnect` with an mDNS-style serial (`adb-...._adb-tls-connect._tcp`): if adb
  refuses it, the error is shown.
* `ip -f inet addr show` on the phone (iproute2, present on current Android).
* A phone listed twice (as `ip:port` and under its mDNS name) after pairing.

Test plan: pair with a wrong code (3-line message), pair correctly, connect with a
wrong port (refused text), connect, mirror the screen over Wi-Fi, switch Wireless
debugging off and on (new port: Reconnect fails and suggests a scan, Scan fills the
new port), then the TCP/IP tab with a USB cable and an Android 10 phone.
