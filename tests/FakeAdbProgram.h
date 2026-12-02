#pragma once

// A stand-in for the adb program for tests: a shell script that answers the
// commands Scrism uses and records every call in $FAKE_ADB_LOG.

#include <QFile>
#include <QString>

inline const char* fakeAdbScript() {
    return R"FAKE(#!/bin/sh
echo "$@" >> "$FAKE_ADB_LOG"
if [ "$1" = "-s" ]; then
  serial="$2"; shift 2
  case "$1" in
    shell)
      if [ "$2" = "ip" ]; then
        case "$serial" in
          BROKEN) echo "error: closed" >&2; exit 1 ;;
          NOWIFI)
            printf '1: lo: <LOOPBACK,UP,LOWER_UP> mtu 65536\n    inet 127.0.0.1/8 scope host lo\n'
            exit 0 ;;
        esac
        printf '1: lo: <LOOPBACK,UP,LOWER_UP> mtu 65536\n    inet 127.0.0.1/8 scope host lo\n'
        printf '22: wlan0: <BROADCAST,MULTICAST,UP,LOWER_UP> mtu 1500\n'
        printf '    inet 192.168.0.23/24 brd 192.168.0.255 scope global wlan0\n'
        exit 0
      fi
      case "$serial" in
        BROKEN) echo "error: closed" >&2; exit 1 ;;
        ANCIENT)
          echo "[ro.product.manufacturer]: [Nokia]"
          echo "[ro.product.model]: [Nokia 6]"
          echo "[ro.build.version.release]: [9]"
          echo "[ro.build.version.sdk]: [28]"
          exit 0 ;;
        OLD)
          echo "[ro.product.manufacturer]: [Samsung]"
          echo "[ro.product.model]: [Galaxy S10]"
          echo "[ro.build.version.release]: [11]"
          echo "[ro.build.version.sdk]: [30]"
          exit 0 ;;
      esac
      echo "[ro.product.manufacturer]: [Google]"
      echo "[ro.product.model]: [Pixel 7]"
      echo "[ro.build.version.release]: [14]"
      echo "[ro.build.version.sdk]: [34]"
      exit 0 ;;
    reconnect) exit 0 ;;
    tcpip)
      case "$serial" in
        BROKEN) echo "error: device offline" >&2; exit 1 ;;
      esac
      echo "restarting in TCP mode port: $2"
      exit 0 ;;
  esac
  exit 0
fi
case "$1" in
  version)
    echo "Android Debug Bridge version 1.0.41"
    echo "Version 34.0.5-fake"
    ;;
  start-server)
    echo "port=$ANDROID_ADB_SERVER_PORT home=$ANDROID_USER_HOME" >> "$FAKE_ADB_LOG"
    mkdir -p "$ANDROID_USER_HOME"
    : > "$ANDROID_USER_HOME/adbkey"
    ;;
  kill-server) ;;
  devices)
    echo "List of devices attached"
    printf 'C123\tdevice usb:1-9 product:fake model:Fake_Phone device:fake transport_id:9\n'
    ;;
  disconnect) ;;
  pair)
    # Like the real adb, every answer has exit code 0; only the text differs.
    case "$3" in
      123456) echo "Successfully paired to $2 [guid=adb-FAKE-abcdef]" ;;
      ????????????) echo "Successfully paired to $2 [guid=adb-FAKE-qrqrqr]" ;; # a QR password
      000000) echo "Failed: Wrong password or connection was dropped." ;;
      *) echo "Failed: Unable to start pairing client." ;;
    esac ;;
  connect)
    case "${2##*:}" in
      40000) echo "failed to connect to '$2': Connection refused" ;;
      40001) echo "failed to authenticate to $2" ;;
      40002) echo "already connected to $2" ;;
      40003) echo "failed to connect to '$2': Connection timed out" ;;
      40010)
        # refuses twice, then answers (the phone's adb daemon restarting)
        n=$(cat "$FAKE_ADB_LOG.count" 2>/dev/null || echo 0)
        n=$((n + 1))
        echo "$n" > "$FAKE_ADB_LOG.count"
        if [ "$n" -ge 3 ]; then echo "connected to $2"; else echo "failed to connect to '$2': Connection refused"; fi ;;
      *) echo "connected to $2" ;;
    esac ;;
  mdns)
    case "$FAKE_ADB_MDNS" in
      unavailable) echo "ERROR: mdns discovery unavailable" >&2; exit 1 ;;
      empty) echo "List of discovered mdns services" ;;
      qr:*)
        # a phone that scanned the QR code: its pairing service is named like the code
        echo "List of discovered mdns services"
        printf '%s\t_adb-tls-pairing._tcp\t192.168.0.7:38000\n' "${FAKE_ADB_MDNS#qr:}"
        printf 'adb-QRPHONE-xyz\t_adb-tls-connect._tcp\t192.168.0.7:42000\n' ;;
      *)
        echo "List of discovered mdns services"
        printf 'adb-R58M123ABC-AbCdEf\t_adb-tls-connect._tcp\t192.168.0.5:41123\n'
        printf 'adb-R58M123ABC-AbCdEf\t_adb-tls-pairing._tcp\t192.168.0.5:37000\n' ;;
    esac ;;
esac
exit 0
)FAKE";
}

inline bool writeFakeAdb(const QString& path) {
    QFile script(path);
    if (!script.open(QIODevice::WriteOnly)) {
        return false;
    }
    script.write(fakeAdbScript());
    script.close();
    return script.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                                 QFileDevice::ExeOwner);
}
