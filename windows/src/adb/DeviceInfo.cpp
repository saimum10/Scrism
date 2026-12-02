#include "DeviceInfo.h"

#include <QObject>
#include <QRegularExpression>

namespace scrism {

QString Guidance::text() const {
    QStringList lines;
    for (const QString& line : {what, cause, action}) {
        if (!line.isEmpty()) {
            lines << line;
        }
    }
    return lines.join(QLatin1Char('\n'));
}

DeviceState stateFromAdb(const QString& raw) {
    const QString s = raw.trimmed().toLower();
    if (s == "device") {
        return DeviceState::Online;
    }
    if (s == "offline") {
        return DeviceState::Offline;
    }
    if (s == "unauthorized") {
        return DeviceState::Unauthorized;
    }
    if (s == "authorizing" || s == "connecting") {
        return DeviceState::Connecting;
    }
    if (s.startsWith(QLatin1String("no permissions"))) {
        return DeviceState::NoPermissions;
    }
    if (s == "recovery") {
        return DeviceState::Recovery;
    }
    if (s == "sideload" || s == "rescue") {
        return DeviceState::Sideload;
    }
    if (s == "bootloader") {
        return DeviceState::Bootloader;
    }
    return DeviceState::Unknown;
}

TransportType detectTransport(const QString& serial, const QString& usbPath) {
    if (serial.startsWith(QLatin1String("emulator-"))) {
        return TransportType::Emulator;
    }
    // Wireless debugging found through mDNS: adb-<serial>-<suffix>._adb-tls-connect._tcp
    if (serial.contains(QLatin1String("._adb-tls-connect._tcp"))) {
        return TransportType::Network;
    }
    // host:port, for example 192.168.0.10:5555
    static const QRegularExpression hostPort(QStringLiteral(R"(^[A-Za-z0-9\.\-\[\]:]+:\d{1,5}$)"));
    if (serial.contains(QLatin1Char('.')) && hostPort.match(serial).hasMatch()) {
        return TransportType::Network;
    }
    if (!usbPath.isEmpty()) {
        return TransportType::Usb;
    }
    return TransportType::Unknown;
}

TransportType AdbDevice::transport() const {
    return detectTransport(serial, usbPath);
}

QString AdbDevice::displayName() const {
    if (!model.isEmpty()) {
        return model;
    }
    if (!device.isEmpty()) {
        return device;
    }
    return serial;
}

QString AdbDevice::fullName() const {
    if (!manufacturer.isEmpty() && !model.isEmpty() &&
        !model.startsWith(manufacturer, Qt::CaseInsensitive)) {
        return manufacturer + QLatin1Char(' ') + model;
    }
    return displayName();
}

QString stateText(DeviceState state) {
    switch (state) {
        case DeviceState::Online:
            return QObject::tr("Ready");
        case DeviceState::Offline:
            return QObject::tr("Offline");
        case DeviceState::Unauthorized:
            return QObject::tr("Not authorized");
        case DeviceState::Connecting:
            return QObject::tr("Connecting");
        case DeviceState::NoPermissions:
            return QObject::tr("No permission");
        case DeviceState::Recovery:
            return QObject::tr("Recovery mode");
        case DeviceState::Sideload:
            return QObject::tr("Sideload mode");
        case DeviceState::Bootloader:
            return QObject::tr("Bootloader");
        case DeviceState::Disconnected:
            return QObject::tr("Disconnected");
        case DeviceState::Unknown:
            break;
    }
    return QObject::tr("Unknown");
}

QString transportText(TransportType type) {
    switch (type) {
        case TransportType::Usb:
            return QObject::tr("USB");
        case TransportType::Network:
            return QObject::tr("Wi-Fi");
        case TransportType::Emulator:
            return QObject::tr("Emulator");
        case TransportType::Unknown:
            break;
    }
    return QObject::tr("Unknown");
}

Guidance guidanceFor(DeviceState state, const QString& rawState) {
    switch (state) {
        case DeviceState::Unauthorized:
            return {QObject::tr("The phone has not allowed this computer."),
                    QObject::tr("The USB debugging prompt is waiting for an answer or was denied."),
                    QObject::tr("Unlock the phone and tap \"Allow USB debugging\" (tick \"Always "
                                "allow\"). If no prompt appears, unplug and reconnect the cable.")};
        case DeviceState::Offline:
            return {QObject::tr("The device is connected but does not answer."),
                    QObject::tr("A loose cable, a sleeping phone or a stale ADB connection."),
                    QObject::tr("Reconnect the cable and unlock the phone, then press "
                                "Reconnect.")};
        case DeviceState::NoPermissions:
            return {QObject::tr("Windows does not allow adb to use the USB device."),
                    QObject::tr("The USB driver for the phone is missing or not the right one."),
                    QObject::tr("Install the USB driver of the phone maker (Google USB driver "
                                "for Pixel phones), then unplug and reconnect the cable. "
                                "Wireless debugging needs no driver.")};
        case DeviceState::Connecting:
            return {QObject::tr("The phone is still connecting."),
                    QObject::tr("ADB is waiting for the phone to answer the authorization "
                                "request."),
                    QObject::tr("Wait a few seconds and look at the phone screen.")};
        case DeviceState::Recovery:
        case DeviceState::Sideload:
        case DeviceState::Bootloader:
            return {QObject::tr("The device is in %1.").arg(stateText(state).toLower()),
                    QObject::tr("Mirroring needs the phone to be fully started."),
                    QObject::tr("Restart the phone normally.")};
        case DeviceState::Disconnected:
            return {QObject::tr("The device was disconnected."),
                    QObject::tr("The cable was unplugged, or the phone was switched off or left "
                                "the network."),
                    QObject::tr("Connect it again. Scrism picks it up automatically.")};
        case DeviceState::Unknown:
            return {QObject::tr("ADB reports an unknown device state%1.")
                        .arg(rawState.isEmpty() ? QString()
                                                : QStringLiteral(" (\"%1\")").arg(rawState)),
                    QObject::tr("The phone may be in a special mode."),
                    QObject::tr("Unplug and reconnect it, or restart the phone.")};
        case DeviceState::Online:
            break;
    }
    return {};
}

} // namespace scrism
