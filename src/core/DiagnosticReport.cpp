#include "DiagnosticReport.h"

#include <QRegularExpression>
#include <algorithm>

namespace scrism {

QString maskSerial(const QString& serial) {
    // A Wi-Fi phone is listed by its local address; that is useful in a report and is no
    // secret. Short ids are kept too.
    static const QRegularExpression endpoint(QStringLiteral(R"(^\d{1,3}(\.\d{1,3}){3}:\d+$)"));
    if (serial.size() <= 8 || endpoint.match(serial).hasMatch()) {
        return serial;
    }
    return QStringLiteral("%1...%2").arg(serial.left(4), serial.right(4));
}

QString redactText(QString text, const QStringList& serials, const QString& homeDir) {
    // Longest first, so a serial that contains another one is replaced whole.
    QStringList ordered = serials;
    std::sort(ordered.begin(), ordered.end(),
              [](const QString& a, const QString& b) { return a.size() > b.size(); });
    for (const QString& serial : std::as_const(ordered)) {
        const QString masked = maskSerial(serial);
        if (masked != serial) {
            text.replace(serial, masked);
        }
    }
    if (homeDir.size() > 1) {
        text.replace(homeDir, QStringLiteral("~"));
    }
    return text;
}

QString buildDiagnosticReport(const ReportInput& input) {
    QStringList out;
    const QDateTime when = input.generated.isValid() ? input.generated : QDateTime::currentDateTime();
    out << QStringLiteral("Scrism diagnostic report")
        << QStringLiteral("Generated: %1").arg(when.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")))
        << QString();

    out << QStringLiteral("[System]");
    out << QStringLiteral("Scrism: %1").arg(input.system.appVersion);
    out << QStringLiteral("Qt: %1").arg(input.system.qtVersion);
    out << QStringLiteral("Kernel: %1").arg(input.system.kernel);
    out << QStringLiteral("glibc: %1")
               .arg(input.system.glibc.isEmpty() ? QStringLiteral("n/a") : input.system.glibc);
    out << QStringLiteral("v4l2loopback loaded: %1")
               .arg(input.system.v4l2loopbackLoaded ? QStringLiteral("yes") : QStringLiteral("no"));
    out << QString();

    if (!input.status.isEmpty()) {
        out << QStringLiteral("[Status]");
        for (const auto& [label, value] : input.status) {
            out << QStringLiteral("%1: %2").arg(label, value);
        }
        out << QString();
    }

    out << QStringLiteral("[Recent log]");
    const qsizetype first = qMax<qsizetype>(0, input.log.size() - qMax(0, input.maxLogLines));
    if (input.log.isEmpty()) {
        out << QStringLiteral("(empty)");
    }
    for (qsizetype i = first; i < input.log.size(); ++i) {
        out << input.log[i].formatted();
    }
    out << QString();

    return redactText(out.join(QLatin1Char('\n')), input.serials, input.homeDir);
}

} // namespace scrism
