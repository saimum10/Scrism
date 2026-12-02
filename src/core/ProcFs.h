#pragma once

#include <QByteArray>
#include <QString>

namespace scrism {

// What Scrism reads from /proc about one process. Only a few numbers are kept; nothing
// here starts a program or polls.
struct ProcStat {
    bool ok = false;
    QChar state;           // R, S, D, Z, ...
    qint64 pgrp = 0;       // process group
    qint64 sid = 0;        // session
    qint64 utimeTicks = 0; // user CPU time in clock ticks
    qint64 stimeTicks = 0; // system CPU time in clock ticks
    qint64 startTicks = 0; // start time in clock ticks since boot (identifies a process)

    bool isZombie() const { return state == QLatin1Char('Z') || state == QLatin1Char('X'); }
    qint64 cpuTicks() const { return utimeTicks + stimeTicks; }
};

// Parses the text of /proc/<pid>/stat. The process name (field 2) may contain spaces and
// brackets, so the fields are counted from the last ')'.
ProcStat parseProcStat(const QByteArray& text);

// Reads /proc/<pid>/stat. procRoot is "/proc" except in tests. ok is false when the
// process does not exist.
ProcStat readProcStat(qint64 pid, const QString& procRoot = QStringLiteral("/proc"));

// Resident memory of a process in bytes, or -1 if it cannot be read.
qint64 readResidentBytes(qint64 pid, const QString& procRoot = QStringLiteral("/proc"));

// Clock ticks per second (sysconf(_SC_CLK_TCK)), 100 when unknown.
long clockTicksPerSecond();

// "48 MB", "1.2 GB", "310 KB": for the dashboard.
QString formatBytes(qint64 bytes);

} // namespace scrism
