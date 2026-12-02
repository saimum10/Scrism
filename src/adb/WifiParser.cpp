#include "WifiParser.h"

#include <QObject>
#include <QRegularExpression>
#include <QStringList>
#include <initializer_list>

namespace scrism::wifi {

namespace {

constexpr int kIgnoredInterface = 99;

bool isAsciiDigits(const QString& text) {
    if (text.isEmpty()) {
        return false;
    }
    for (qsizetype i = 0; i < text.size(); ++i) {
        const char16_t c = text.at(i).unicode();
        if (c < u'0' || c > u'9') {
            return false;
        }
    }
    return true;
}

bool containsAny(const QString& lower, std::initializer_list<const char*> needles) {
    for (const char* needle : needles) {
        if (lower.contains(QLatin1String(needle))) {
            return true;
        }
    }
    return false;
}

// First line with text, for messages that quote adb.
QString firstLine(const QString& text) {
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (const QString& raw : lines) {
        const QString line = raw.trimmed();
        if (!line.isEmpty() && !line.startsWith(QLatin1Char('*'))) {
            return line;
        }
    }
    return QString();
}

Problem problem(Failure kind, const QString& what, const QString& cause, const QString& action) {
    Problem p;
    p.kind = kind;
    p.guidance = Guidance{what, cause, action};
    return p;
}

int interfaceRank(const QString& name) {
    const QString n = name.toLower();
    if (n.startsWith(QLatin1String("wlan")) || n.startsWith(QLatin1String("wlp"))) {
        return 0; // the Wi-Fi the computer is most likely on as well
    }
    if (n.startsWith(QLatin1String("swlan")) || n.startsWith(QLatin1String("softap")) ||
        n.startsWith(QLatin1String("ap"))) {
        return 1; // the phone is the hotspot
    }
    if (n.startsWith(QLatin1String("eth")) || n.startsWith(QLatin1String("en"))) {
        return 2;
    }
    return kIgnoredInterface; // lo, rmnet*, ccmni*, rndis*, tun*, dummy*, ...
}

} // namespace

bool Endpoint::isValid() const {
    return isValidIpv4(host) && isValidPort(port);
}

QString Endpoint::toString() const {
    if (!isValid()) {
        return QString();
    }
    return QStringLiteral("%1:%2").arg(host).arg(port);
}

bool isValidIpv4(const QString& host) {
    const QStringList parts = host.split(QLatin1Char('.'));
    if (parts.size() != 4) {
        return false;
    }
    int zeros = 0;
    for (const QString& part : parts) {
        if (part.size() > 3 || !isAsciiDigits(part)) {
            return false;
        }
        if (part.size() > 1 && part.startsWith(QLatin1Char('0'))) {
            return false; // leading zeros may be read as octal
        }
        const int value = part.toInt();
        if (value > 255) {
            return false;
        }
        if (value == 0) {
            ++zeros;
        }
    }
    return zeros != 4; // 0.0.0.0 is not a phone
}

bool isValidPort(int port) {
    return port >= 1 && port <= 65535;
}

bool isValidPairingCode(const QString& code) {
    return code.size() == 6 && isAsciiDigits(code);
}

Endpoint parseEndpoint(const QString& text) {
    const QString t = text.trimmed();
    const qsizetype colon = t.lastIndexOf(QLatin1Char(':'));
    if (colon <= 0) {
        return {};
    }
    const QString portText = t.mid(colon + 1);
    if (!isAsciiDigits(portText) || portText.size() > 5) {
        return {};
    }
    Endpoint e;
    e.host = t.left(colon);
    e.port = portText.toInt();
    return e.isValid() ? e : Endpoint{};
}

PairReply parsePairReply(const QString& text) {
    static const QRegularExpression success(
        QStringLiteral(R"(successfully paired to\s+(\S+)(?:\s+\[guid=([^\]]*)\])?)"),
        QRegularExpression::CaseInsensitiveOption);
    PairReply reply;
    const QRegularExpressionMatch m = success.match(text);
    if (m.hasMatch()) {
        reply.ok = true;
        reply.guid = m.captured(2);
    }
    return reply;
}

ConnectReply parseConnectReply(const QString& text) {
    static const QRegularExpression success(QStringLiteral(R"(^(already )?connected to \S+$)"),
                                            QRegularExpression::CaseInsensitiveOption);
    ConnectReply reply;
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (const QString& raw : lines) {
        const QRegularExpressionMatch m = success.match(raw.trimmed());
        if (m.hasMatch()) {
            reply.ok = true;
            reply.already = !m.captured(1).isEmpty();
            return reply;
        }
    }
    return reply;
}

Problem explainPairFailure(const QString& text, bool timedOut) {
    const QString lower = text.toLower();
    const QString detail = firstLine(text);

    if (timedOut ||
        containsAny(lower, {"unable to start pairing client", "connection refused", "timed out",
                            "timeout", "no route to host", "network is unreachable",
                            "host is down", "failed to connect"})) {
        return problem(
            Failure::PairUnreachable,
            QObject::tr("The pairing service of the phone cannot be reached."),
            QObject::tr("The pairing port is wrong, the pairing dialog on the phone was closed, "
                        "or the computer and the phone are not on the same Wi-Fi network."),
            QObject::tr("On the phone open Developer options > Wireless debugging > Pair device "
                        "with pairing code. Use the IP address and port shown in that dialog, "
                        "not the ones on the main screen."));
    }
    if (containsAny(lower, {"wrong password", "invalid pairing", "incorrect password"})) {
        return problem(
            Failure::PairWrongCode,
            QObject::tr("The phone did not accept the pairing code."),
            QObject::tr("The code is wrong or has expired, or the connection was dropped. The "
                        "phone makes a new code every time the pairing dialog opens."),
            QObject::tr("Read the six digits in the pairing dialog of the phone again and keep "
                        "that dialog open while you press Pair."));
    }
    return problem(
        Failure::PairFailed,
        QObject::tr("Pairing did not work."),
        detail.isEmpty() ? QObject::tr("adb gave no reason.")
                         : QObject::tr("adb said: %1").arg(detail),
        QObject::tr("Open the pairing dialog on the phone again (Developer options > Wireless "
                    "debugging > Pair device with pairing code) and check the address, port and "
                    "code."));
}

Problem explainConnectFailure(const QString& text, bool timedOut, const Endpoint& endpoint) {
    const QString lower = text.toLower();
    const QString detail = firstLine(text);
    const QString target = endpoint.isValid() ? endpoint.toString() : QObject::tr("the phone");

    if (lower.contains(QLatin1String("failed to authenticate"))) {
        return problem(
            Failure::NotPaired,
            QObject::tr("The phone does not know this computer yet."),
            QObject::tr("Wireless debugging only accepts computers that were paired with a "
                        "pairing code first."),
            QObject::tr("Pair with the pairing code first, then connect with the IP address and "
                        "port from the main Wireless debugging screen."));
    }
    if (lower.contains(QLatin1String("refused"))) {
        return problem(
            Failure::Refused,
            QObject::tr("The phone refused the connection to %1.").arg(target),
            QObject::tr("Wireless debugging is switched off, or the port is wrong. The "
                        "connection port changes every time Wireless debugging is switched off "
                        "and on."),
            QObject::tr("Check the IP address and port on the main Wireless debugging screen of "
                        "the phone, or press Scan network to find the current port."));
    }
    if (timedOut || containsAny(lower, {"timed out", "timeout", "no route to host",
                                        "network is unreachable", "host is down"})) {
        return problem(
            Failure::Unreachable,
            QObject::tr("The phone at %1 cannot be reached.").arg(target),
            QObject::tr("The IP address is wrong, the phone is asleep or on another network, or "
                        "the router keeps Wi-Fi devices apart (guest network)."),
            QObject::tr("Put the computer and the phone on the same network, wake the phone and "
                        "check its IP address."));
    }
    return problem(
        Failure::ConnectFailed,
        QObject::tr("The connection to %1 did not work.").arg(target),
        detail.isEmpty() ? QObject::tr("adb gave no reason.")
                         : QObject::tr("adb said: %1").arg(detail),
        QObject::tr("Check the IP address and port, then try again. Press Scan network if the "
                    "port may have changed."));
}

Problem explainTcpipFailure(const QString& text, bool timedOut) {
    const QString detail = firstLine(text);
    return problem(
        Failure::TcpipFailed,
        QObject::tr("The phone did not switch to TCP/IP mode."),
        timedOut ? QObject::tr("The phone did not answer in time.")
                 : (detail.isEmpty() ? QObject::tr("adb gave no reason.")
                                     : QObject::tr("adb said: %1").arg(detail)),
        QObject::tr("Unlock the phone, accept the USB debugging prompt if it shows one, and try "
                    "again."));
}

bool tcpipSucceeded(const QString& text) {
    return text.toLower().contains(QLatin1String("restarting in tcp mode"));
}

QString qrPairingPayload(const QString& name, const QString& password) {
    return QStringLiteral("WIFI:T:ADB;S:%1;P:%2;;").arg(name, password);
}

QList<Service> parseMdnsServices(const QString& text) {
    static const QRegularExpression line(
        QStringLiteral(R"(^(.*?)\s+(_adb[A-Za-z0-9\-]*\._tcp)\.?\s+(\S+)$)"));
    QList<Service> services;
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (const QString& raw : lines) {
        const QRegularExpressionMatch m = line.match(raw.trimmed());
        if (!m.hasMatch()) {
            continue;
        }
        Service s;
        s.name = m.captured(1).trimmed();
        const QString type = m.captured(2).toLower();
        if (type.contains(QLatin1String("pairing"))) {
            s.kind = Service::Kind::Pairing;
        } else if (type.contains(QLatin1String("connect"))) {
            s.kind = Service::Kind::Connect;
        } else {
            s.kind = Service::Kind::Legacy;
        }
        s.endpoint = parseEndpoint(m.captured(3));
        if (!s.endpoint.isValid()) {
            continue; // IPv6 and unresolved entries
        }
        bool repeated = false;
        for (const Service& known : services) {
            if (known.kind == s.kind && known.endpoint == s.endpoint) {
                repeated = true;
                break;
            }
        }
        if (!repeated) {
            services.append(s);
        }
    }
    return services;
}

bool mdnsUnavailable(const QString& text) {
    return containsAny(text.toLower(), {"unavailable", "not supported", "no mdns", "unknown command"});
}

QString parsePhoneAddress(const QString& ipOutput) {
    static const QRegularExpression header(QStringLiteral(R"(^\s*\d+:\s+([^\s:@]+))"));
    static const QRegularExpression inet(
        QStringLiteral(R"(\binet\s+(\d{1,3}\.\d{1,3}\.\d{1,3}\.\d{1,3}))"));

    QString current;
    QString best;
    int bestRank = kIgnoredInterface;
    const QStringList lines = ipOutput.split(QLatin1Char('\n'));
    for (const QString& line : lines) {
        const QRegularExpressionMatch h = header.match(line);
        if (h.hasMatch()) {
            current = h.captured(1);
        }
        const QRegularExpressionMatch i = inet.match(line);
        if (!i.hasMatch()) {
            continue;
        }
        const QString address = i.captured(1);
        const int rank = interfaceRank(current);
        if (rank < bestRank && isValidIpv4(address) && !address.startsWith(QLatin1String("127."))) {
            bestRank = rank;
            best = address;
        }
    }
    return best;
}

int adbBuildMajor(const QString& versionText) {
    static const QRegularExpression inParentheses(QStringLiteral(R"(\((\d+)\.\d+)"));
    static const QRegularExpression bare(QStringLiteral(R"(^\s*(\d+)\.\d+\.\d+-)"));
    QRegularExpressionMatch m = inParentheses.match(versionText);
    if (!m.hasMatch()) {
        m = bare.match(versionText);
    }
    if (!m.hasMatch()) {
        return -1;
    }
    bool ok = false;
    const int major = m.captured(1).toInt(&ok);
    return ok ? major : -1;
}

bool adbSupportsPairing(const QString& versionText) {
    const int major = adbBuildMajor(versionText);
    return major < 0 || major >= 30;
}

Guidance wirelessNeedsAndroid11(int sdk, const QString& release) {
    const QString version = !release.isEmpty() ? release : QObject::tr("(API %1)").arg(sdk);
    return Guidance{
        QObject::tr("The selected phone runs Android %1.").arg(version),
        QObject::tr("Pairing with a code (Wireless debugging) needs Android 11 or newer."),
        QObject::tr("Use the TCP/IP tab for this phone; it needs a USB cable once. To pair a "
                    "different phone, ignore this note.")};
}

Guidance adbTooOldForPairing(const QString& versionText) {
    return Guidance{
        QObject::tr("This adb cannot pair devices."),
        QObject::tr("Pairing needs adb from platform-tools 30 or newer; this is version %1.")
            .arg(versionText),
        QObject::tr("Use a newer adb (Settings > ADB), or connect with the TCP/IP tab over a USB "
                    "cable.")};
}

} // namespace scrism::wifi
