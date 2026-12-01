#include "AdbParser.h"

#include <QRegularExpression>
#include <QStringList>

namespace scrism::adbparse {

namespace {

bool isKnownKey(const QString& key) {
    return key == QLatin1String("usb") || key == QLatin1String("product") ||
           key == QLatin1String("model") || key == QLatin1String("device") ||
           key == QLatin1String("transport_id");
}

} // namespace

QList<AdbDevice> parseDeviceList(const QString& text) {
    QList<AdbDevice> devices;
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (const QString& rawLine : lines) {
        const QString line = rawLine.trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('*')) ||
            line.startsWith(QLatin1String("List of devices"))) {
            continue;
        }
        // The serial ends at the first blank (a tab for adb, spaces for some wrappers).
        const qsizetype split = line.indexOf(QRegularExpression(QStringLiteral(R"([ \t])")));
        if (split <= 0) {
            continue;
        }
        AdbDevice d;
        d.serial = line.left(split);
        QString rest = line.mid(split).trimmed();

        // Trailing key:value fields. Walk the tokens from the right so that a state
        // text with blanks ("no permissions (user in plugdev group; ...)") stays whole.
        QStringList tokens = rest.split(QRegularExpression(QStringLiteral(R"(\s+)")),
                                        Qt::SkipEmptyParts);
        while (!tokens.isEmpty()) {
            const QString& last = tokens.last();
            const qsizetype colon = last.indexOf(QLatin1Char(':'));
            if (colon <= 0 || !isKnownKey(last.left(colon))) {
                break;
            }
            const QString key = last.left(colon);
            const QString value = last.mid(colon + 1);
            if (key == QLatin1String("usb")) {
                d.usbPath = value;
            } else if (key == QLatin1String("product")) {
                d.product = value;
            } else if (key == QLatin1String("model")) {
                d.model = QString(value).replace(QLatin1Char('_'), QLatin1Char(' '));
            } else if (key == QLatin1String("device")) {
                d.device = value;
            } else if (key == QLatin1String("transport_id")) {
                d.transportId = value;
            }
            tokens.removeLast();
        }
        d.rawState = tokens.join(QLatin1Char(' '));
        d.state = stateFromAdb(d.rawState);
        if (d.rawState.isEmpty()) {
            continue; // a serial without a state is not a device line
        }
        devices.append(d);
    }
    return devices;
}

QHash<QString, QString> parseGetprop(const QString& text) {
    static const QRegularExpression line(QStringLiteral(R"(^\[([^\]]+)\]: \[(.*)\]\s*$)"));
    QHash<QString, QString> props;
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (const QString& l : lines) {
        const QRegularExpressionMatch m = line.match(l.trimmed());
        if (m.hasMatch()) {
            props.insert(m.captured(1), m.captured(2));
        }
    }
    return props;
}

void applyProps(AdbDevice& device, const QHash<QString, QString>& props) {
    device.manufacturer = props.value(QStringLiteral("ro.product.manufacturer")).trimmed();
    device.androidRelease = props.value(QStringLiteral("ro.build.version.release")).trimmed();
    bool ok = false;
    const int sdk = props.value(QStringLiteral("ro.build.version.sdk")).trimmed().toInt(&ok);
    device.sdk = ok ? sdk : 0;
    const QString model = props.value(QStringLiteral("ro.product.model")).trimmed();
    if (!model.isEmpty()) {
        device.model = model;
    }
    device.infoLoaded = true;
}

QString parseVersion(const QString& text) {
    static const QRegularExpression protocol(QStringLiteral(R"(version\s+([0-9][0-9\.]*))"));
    static const QRegularExpression build(QStringLiteral(R"(^Version\s+(\S+))"),
                                          QRegularExpression::MultilineOption);
    const QString p = protocol.match(text).captured(1);
    const QString b = build.match(text).captured(1);
    if (!p.isEmpty() && !b.isEmpty()) {
        return QStringLiteral("%1 (%2)").arg(p, b);
    }
    if (!b.isEmpty()) {
        return b;
    }
    if (!p.isEmpty()) {
        return p;
    }
    return text.section(QLatin1Char('\n'), 0, 0).trimmed();
}

FrameDecoder::Result FrameDecoder::next(QByteArray* payload) {
    if (m_buffer.size() < 4) {
        return Result::NeedMore;
    }
    bool ok = false;
    const int length = m_buffer.left(4).toInt(&ok, 16);
    if (!ok || length < 0) {
        return Result::Corrupt;
    }
    if (m_buffer.size() < 4 + length) {
        return Result::NeedMore;
    }
    *payload = m_buffer.mid(4, length);
    m_buffer.remove(0, 4 + length);
    return Result::Frame;
}

QByteArray encodeRequest(const QByteArray& service) {
    return QByteArray::number(service.size(), 16).rightJustified(4, '0') + service;
}

} // namespace scrism::adbparse
