#pragma once

#include "Diagnostics.h"
#include "Logger.h"

#include <QDateTime>
#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>

namespace scrism {

// Everything a bug report needs, as plain text the user can copy. Built from plain values,
// so it can be tested without a running application.
struct ReportInput {
    SystemInfo system;
    // Label and value, in the order they are printed ("Screen mirroring", "Running").
    QList<QPair<QString, QString>> status;
    // Phone serial numbers that appear in the text; they are shortened in the report.
    QStringList serials;
    // The user's home folder is written as "~".
    QString homeDir;
    QList<LogEntry> log;
    int maxLogLines = 150;
    QDateTime generated;
};

QString buildDiagnosticReport(const ReportInput& input);

// "R58M1234567" -> "R58M...4567". Short serials are returned as they are.
QString maskSerial(const QString& serial);

// Replaces the phone serials and the home folder in a text.
QString redactText(QString text, const QStringList& serials, const QString& homeDir);

} // namespace scrism
