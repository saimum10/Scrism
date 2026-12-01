#pragma once

#include <QList>
#include <QMetaType>
#include <QString>

namespace scrism {

// State of a device as reported by adb, plus Disconnected, which adb never
// reports: it marks the selected device after it vanished from the list.
enum class DeviceState {
    Online,
    Offline,
    Unauthorized,
    Connecting,
    NoPermissions,
    Recovery,
    Sideload,
    Bootloader,
    Unknown,
    Disconnected
};

enum class TransportType { Usb, Network, Emulator, Unknown };

// Every user-facing problem is explained in three lines: what happened, the
// likely cause, and what to do.
struct Guidance {
    QString what;
    QString cause;
    QString action;

    bool isEmpty() const { return what.isEmpty(); }
    QString text() const;
};

struct AdbDevice {
    QString serial;
    DeviceState state = DeviceState::Unknown;
    QString rawState; // exactly what adb printed, for the log
    QString usbPath;  // "usb:" field, e.g. 1-4
    QString product;
    QString model; // underscores already replaced by spaces
    QString device;
    QString transportId;

    // Read once with "shell getprop" while the device is online.
    QString manufacturer;
    QString androidRelease;
    int sdk = 0;
    bool infoLoaded = false;

    bool isOnline() const { return state == DeviceState::Online; }
    TransportType transport() const;
    // Model if known, otherwise the serial.
    QString displayName() const;
    // Manufacturer and model ("Google Pixel 7") once the info is loaded.
    QString fullName() const;

    bool operator==(const AdbDevice&) const = default;
};

DeviceState stateFromAdb(const QString& raw);
TransportType detectTransport(const QString& serial, const QString& usbPath);

QString stateText(DeviceState state);
QString transportText(TransportType type);
Guidance guidanceFor(DeviceState state, const QString& rawState = {});

} // namespace scrism

Q_DECLARE_METATYPE(scrism::AdbDevice)
Q_DECLARE_METATYPE(QList<scrism::AdbDevice>)
