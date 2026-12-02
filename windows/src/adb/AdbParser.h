#pragma once

#include "DeviceInfo.h"

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QString>

namespace scrism::adbparse {

// Parses the text of "adb devices -l" or one "host:track-devices-l" frame:
//   <serial> <state> [usb:<path>] [product:..] [model:..] [device:..] [transport_id:..]
// Header lines ("List of devices attached") and daemon messages ("* daemon
// started ...") are skipped.
QList<AdbDevice> parseDeviceList(const QString& text);

// Parses the output of "adb shell getprop": lines like "[ro.product.model]: [Pixel 7]".
QHash<QString, QString> parseGetprop(const QString& text);

// Copies manufacturer, Android release and SDK level from a getprop result and
// marks the device as having its info loaded.
void applyProps(AdbDevice& device, const QHash<QString, QString>& props);

// First line of "adb version" plus the build version, for display.
QString parseVersion(const QString& text);

// Decodes the stream that follows the OKAY of a host: service: every message
// is four hexadecimal digits of length followed by that many bytes.
class FrameDecoder {
public:
    enum class Result { Frame, NeedMore, Corrupt };

    void append(const QByteArray& bytes) { m_buffer.append(bytes); }
    Result next(QByteArray* payload);
    void clear() { m_buffer.clear(); }

private:
    QByteArray m_buffer;
};

// Encodes a host service request: four hex digits of length, then the text.
QByteArray encodeRequest(const QByteArray& service);

} // namespace scrism::adbparse
