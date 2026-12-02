# Wi-Fi connection

Scrism can connect the phone without a cable. Once the phone is in the device list, screen, camera and
webcam work as with USB. There are two ways, on separate tabs of the Connection page.

## 1. Wireless debugging (Android 11 or newer, no cable)

On the phone: Settings > Developer options > Wireless debugging (turn it on). The phone and the
computer must be on the same Wi-Fi.

### Step 1: pair (once for each computer)

**With a QR code** (no typing):

1. Press the QR icon next to "1. Pair".
2. On the phone tap **Pair device with QR code** and scan the code shown by Scrism.
3. Scrism finds the phone and pairs by itself; the window closes when it is done.

Every code is new and valid for two minutes. If it runs out, press **New QR code**.

**With the pairing code:**

1. On the phone tap **Pair device with pairing code**. It shows an IP address, a pairing port and a
   six-digit code.
2. Type them into Pairing IP address, Pairing port and Pairing code, then press **Pair**.

The pairing port and code exist only while the phone's pairing dialog is open.

### Step 2: connect

Type the IP address and the **connection port** from the main Wireless debugging screen (a different
port from the pairing port, and it changes whenever Wireless debugging is switched off and on) and press
**Connect**. After pairing, the IP address (and the port if it was seen) is filled in for you.

### Scan network

**Scan network** lists the phones that announce Wireless debugging. Choosing one fills in its address
and port. The pairing entry appears only while the phone's pairing dialog is open. If your adb cannot
search the network, type the address by hand.

## 2. TCP/IP (any Android, USB cable once)

1. Plug the phone in and select it on the USB tab.
2. On the TCP/IP tab press **Detect address** (or type the phone's Wi-Fi address).
3. Press **Switch to TCP/IP and connect**. You can then unplug the cable.

The mode is lost when the phone restarts. On the first connection the phone asks to allow the
computer: tap Allow.

## Reconnect and disconnect

* **Reconnect last** connects to the selected Wi-Fi phone, or to the last address that worked. If the
  port changed, use Scan network.
* **Disconnect Wi-Fi** disconnects the selected Wi-Fi phone.
* Settings > Connection set to "Wi-Fi" opens the Wireless debugging tab at start.

## If something fails

Every message has three lines: what happened, the likely cause, what to do.

| Problem | Usual cause |
| --- | --- |
| Pairing code not accepted | Wrong or expired code; reopen the pairing dialog. |
| Cannot reach the pairing service | Wrong pairing port, dialog closed, or another network. |
| Phone has not allowed this computer | Pair first, or tap Allow on the phone. |
| Connection refused | Wireless debugging is off, or the port changed. |
| Cannot be reached | Wrong IP, phone asleep, another network, or guest Wi-Fi. |
| QR code not scanned in time | Press New QR code and scan again. |

The pairing code is never written to the log.
