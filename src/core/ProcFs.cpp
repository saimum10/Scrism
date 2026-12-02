#include "ProcFs.h"

#include <QFile>
#include <QList>

#ifdef Q_OS_UNIX
#include <unistd.h>
#endif

namespace scrism {

ProcStat parseProcStat(const QByteArray& text) {
    ProcStat stat;
    const qsizetype close = text.lastIndexOf(')');
    if (close < 0) {
        return stat;
    }
    // After ") " come the fields from number 3 (state) on.
    const QList<QByteArray> fields = text.mid(close + 1).trimmed().split(' ');
    constexpr int kState = 0;       // field 3
    constexpr int kPgrp = 2;        // field 5
    constexpr int kSession = 3;     // field 6
    constexpr int kUtime = 11;      // field 14
    constexpr int kStime = 12;      // field 15
    constexpr int kStartTime = 19;  // field 22
    if (fields.size() <= kStartTime || fields[kState].isEmpty()) {
        return stat;
    }
    bool okPgrp = false;
    bool okSession = false;
    bool okUtime = false;
    bool okStime = false;
    bool okStart = false;
    stat.pgrp = fields[kPgrp].toLongLong(&okPgrp);
    stat.sid = fields[kSession].toLongLong(&okSession);
    stat.utimeTicks = fields[kUtime].toLongLong(&okUtime);
    stat.stimeTicks = fields[kStime].toLongLong(&okStime);
    stat.startTicks = fields[kStartTime].toLongLong(&okStart);
    stat.state = QChar::fromLatin1(fields[kState].at(0));
    stat.ok = okPgrp && okSession && okUtime && okStime && okStart;
    return stat;
}

ProcStat readProcStat(qint64 pid, const QString& procRoot) {
    if (pid <= 0) {
        return {};
    }
    QFile file(QStringLiteral("%1/%2/stat").arg(procRoot).arg(pid));
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return parseProcStat(file.read(4096));
}

qint64 readResidentBytes(qint64 pid, const QString& procRoot) {
    if (pid <= 0) {
        return -1;
    }
    QFile file(QStringLiteral("%1/%2/statm").arg(procRoot).arg(pid));
    if (!file.open(QIODevice::ReadOnly)) {
        return -1;
    }
    // size resident shared text lib data dt, all in pages
    const QList<QByteArray> fields = file.read(256).trimmed().split(' ');
    if (fields.size() < 2) {
        return -1;
    }
    bool ok = false;
    const qint64 pages = fields[1].toLongLong(&ok);
    if (!ok || pages < 0) {
        return -1;
    }
    long pageSize = 4096;
#ifdef Q_OS_UNIX
    const long reported = ::sysconf(_SC_PAGESIZE);
    if (reported > 0) {
        pageSize = reported;
    }
#endif
    return pages * pageSize;
}

long clockTicksPerSecond() {
#ifdef Q_OS_UNIX
    const long ticks = ::sysconf(_SC_CLK_TCK);
    if (ticks > 0) {
        return ticks;
    }
#endif
    return 100;
}

QString formatBytes(qint64 bytes) {
    if (bytes < 0) {
        return QStringLiteral("\u2014");
    }
    constexpr double kKb = 1024.0;
    if (bytes < 1024 * 1024) {
        return QObject::tr("%1 KB").arg(qRound64(bytes / kKb));
    }
    if (bytes < 1024LL * 1024 * 1024) {
        return QObject::tr("%1 MB").arg(qRound64(bytes / (kKb * kKb)));
    }
    return QObject::tr("%1 GB").arg(bytes / (kKb * kKb * kKb), 0, 'f', 1);
}

} // namespace scrism
