#include "ChildRegistry.h"

#include "Logger.h"
#include "ProcFs.h"
#include "ProcessGroup.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QMutexLocker>
#include <QSaveFile>
#include <QThread>
#include <atomic>

#ifdef Q_OS_UNIX
#include <csignal>
#include <sys/types.h>
#endif

namespace scrism {

namespace {

std::atomic<qint64> g_pids[ChildRegistry::kMaxChildren]; // 0 = free slot

QMutex g_mutex; // guards g_programs and g_stateFile; never taken by signal handlers
QString g_stateFile;
QString g_programs[ChildRegistry::kMaxChildren];

void writeState() {
    // g_mutex is held by the caller.
    if (g_stateFile.isEmpty()) {
        return;
    }
    QByteArray text;
    for (int i = 0; i < ChildRegistry::kMaxChildren; ++i) {
        const qint64 pid = g_pids[i].load();
        if (pid <= 0) {
            continue;
        }
        const ProcStat stat = readProcStat(pid);
        if (!stat.ok) {
            continue;
        }
        text += QByteArray::number(pid) + '\t' + QByteArray::number(stat.startTicks) + '\t' +
                g_programs[i].toUtf8() + '\n';
    }
    if (text.isEmpty()) {
        QFile::remove(g_stateFile);
        return;
    }
    QSaveFile file(g_stateFile);
    if (!file.open(QIODevice::WriteOnly)) {
        return; // the safety net is optional; the in-memory list still works
    }
    file.write(text);
    file.commit();
}

bool signalGroup(qint64 pid, int signal) {
#ifdef Q_OS_UNIX
    return pid > 1 && ::kill(static_cast<pid_t>(-pid), signal) == 0;
#else
    Q_UNUSED(pid);
    Q_UNUSED(signal);
    return false;
#endif
}

} // namespace

void ChildRegistry::setStateFile(const QString& path) {
    QMutexLocker lock(&g_mutex);
    g_stateFile = path;
    if (!path.isEmpty()) {
        QDir().mkpath(QFileInfo(path).absolutePath());
    }
    writeState();
}

bool ChildRegistry::add(qint64 pid, const QString& program) {
    if (pid <= 1) {
        return false;
    }
    QMutexLocker lock(&g_mutex);
    for (int i = 0; i < kMaxChildren; ++i) {
        qint64 expected = 0;
        if (g_pids[i].compare_exchange_strong(expected, pid)) {
            g_programs[i] = program;
            writeState();
            return true;
        }
    }
    return false;
}

void ChildRegistry::remove(qint64 pid) {
    if (pid <= 1) {
        return;
    }
    QMutexLocker lock(&g_mutex);
    bool changed = false;
    for (int i = 0; i < kMaxChildren; ++i) {
        qint64 expected = pid;
        if (g_pids[i].compare_exchange_strong(expected, 0)) {
            g_programs[i].clear();
            changed = true;
        }
    }
    if (changed) {
        writeState();
    }
}

QList<qint64> ChildRegistry::pids() {
    QList<qint64> list;
    for (int i = 0; i < kMaxChildren; ++i) {
        const qint64 pid = g_pids[i].load();
        if (pid > 0) {
            list.append(pid);
        }
    }
    return list;
}

int ChildRegistry::count() {
    return static_cast<int>(pids().size());
}

void ChildRegistry::signalAll(int signal) noexcept {
    for (int i = 0; i < kMaxChildren; ++i) {
        const qint64 pid = g_pids[i].load();
        if (pid > 1) {
#ifdef Q_OS_UNIX
            ::kill(static_cast<pid_t>(-pid), signal);
#else
            Q_UNUSED(signal);
#endif
        }
    }
}

QList<ChildRegistry::Stale> ChildRegistry::cleanupStale(const QString& stateFile, int graceMs) {
    QList<Stale> result;
#ifdef Q_OS_WIN
    // Every program runs in a Job Object that ends it when Scrism ends, however that happens,
    // so nothing is left over from an earlier run. The old list is only removed.
    Q_UNUSED(graceMs);
    QFile::remove(stateFile);
    return result;
#endif
    QFile file(stateFile);
    if (!file.exists()) {
        return result;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        return result;
    }
    const QList<QByteArray> lines = file.readAll().split('\n');
    file.close();

    struct Candidate {
        qint64 pid;
        qint64 startTicks;
        QString program;
        int resultIndex;
    };
    QList<Candidate> toEnd;
    for (const QByteArray& raw : lines) {
        const QList<QByteArray> parts = raw.split('\t');
        if (parts.size() < 3) {
            continue;
        }
        bool okPid = false;
        bool okStart = false;
        const qint64 pid = parts[0].toLongLong(&okPid);
        const qint64 start = parts[1].toLongLong(&okStart);
        if (!okPid || !okStart || pid <= 1) {
            continue;
        }
        Stale entry;
        entry.pid = pid;
        entry.program = QString::fromUtf8(parts.mid(2).join('\t'));

        const ProcStat stat = readProcStat(pid);
        // The program itself is still there and still the one we recorded.
        const bool leaderStillThere = stat.ok && !stat.isZombie() && stat.startTicks == start &&
                                      stat.pgrp == pid; // Scrism starts every child as a group leader
        // The program is gone, but helpers it started may live on in its group. PDEATHSIG only
        // ever reached the program itself, so this is the usual state after a killed Scrism. While
        // such a helper exists the kernel does not give the number to another process, so a
        // group that is found under this id is the one we started.
        const bool leaderGone = !stat.ok || stat.isZombie();
        const bool helpersLeft =
            leaderGone && !ProcessGroup::members(pid, start).isEmpty();
        if (leaderStillThere || helpersLeft) {
            toEnd.append({pid, start, entry.program, static_cast<int>(result.size())});
            entry.ended = true; // set to false below if it survives
        }
        result.append(entry);
    }

    for (const Candidate& c : std::as_const(toEnd)) {
        logWarn(QStringLiteral("app"),
                QObject::tr("Ending %1 (process %2), left over from an earlier run")
                    .arg(c.program)
                    .arg(c.pid));
        signalGroup(c.pid, ProcessGroup::kTerm);
    }
    // Give them a moment to follow SIGTERM, then use SIGKILL.
    for (int waited = 0; waited < graceMs; waited += 50) {
        bool anyAlive = false;
        for (const Candidate& c : std::as_const(toEnd)) {
            anyAlive = anyAlive || !ProcessGroup::members(c.pid, c.startTicks).isEmpty();
        }
        if (!anyAlive) {
            break;
        }
        QThread::msleep(50);
    }
    for (const Candidate& c : std::as_const(toEnd)) {
        if (!ProcessGroup::members(c.pid, c.startTicks).isEmpty()) {
            ProcessGroup::signalMembers(c.pid, ProcessGroup::kKill, c.startTicks);
        }
    }
    // SIGKILL needs a moment to take effect; zombies count as gone (the parent of an orphan is
    // init, which collects them).
    for (int waited = 0; waited < 500; waited += 20) {
        bool anyAlive = false;
        for (const Candidate& c : std::as_const(toEnd)) {
            anyAlive = anyAlive || !ProcessGroup::members(c.pid, c.startTicks).isEmpty();
        }
        if (!anyAlive) {
            break;
        }
        QThread::msleep(20);
    }
    for (const Candidate& c : std::as_const(toEnd)) {
        result[c.resultIndex].ended = ProcessGroup::members(c.pid, c.startTicks).isEmpty();
    }

    QFile::remove(stateFile);
    return result;
}

} // namespace scrism
