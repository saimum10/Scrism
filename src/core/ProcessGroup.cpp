#include "ProcessGroup.h"

#include "ProcFs.h"

#include <QDir>
#include <QElapsedTimer>
#include <QStringList>
#include <QThread>

#ifdef Q_OS_UNIX
#include <csignal>
#include <sys/types.h>
#include <unistd.h>
#endif

namespace scrism {
namespace ProcessGroup {

namespace {

struct Member {
    qint64 pid = 0;
    qint64 pgrp = 0;
};

QList<Member> scan(qint64 id, qint64 notBeforeTicks, const QString& procRoot) {
    QList<Member> found;
    if (id <= 1) {
        return found;
    }
    const QStringList entries = QDir(procRoot).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString& name : entries) {
        bool numeric = false;
        const qint64 pid = name.toLongLong(&numeric);
        if (!numeric || pid <= 0) {
            continue;
        }
        const ProcStat stat = readProcStat(pid, procRoot);
        if (!stat.ok || stat.isZombie()) {
            continue; // gone while we looked, or dead and waiting to be collected
        }
        if (stat.pgrp != id && stat.sid != id) {
            continue;
        }
        if (stat.startTicks < notBeforeTicks) {
            continue;
        }
        found.append({pid, stat.pgrp});
    }
    return found;
}

#ifdef Q_OS_UNIX
bool isOurOwn(qint64 id) {
    return id == static_cast<qint64>(::getpgrp()) || id == static_cast<qint64>(::getsid(0)) ||
           id == static_cast<qint64>(::getpid());
}
#endif

} // namespace

QList<qint64> members(qint64 id, qint64 notBeforeTicks, const QString& procRoot) {
    QList<qint64> pids;
    const QList<Member> found = scan(id, notBeforeTicks, procRoot);
    pids.reserve(found.size());
    for (const Member& member : found) {
        pids.append(member.pid);
    }
    return pids;
}

int signalMembers(qint64 id, int signal, qint64 notBeforeTicks) {
#ifdef Q_OS_UNIX
    if (id <= 1 || isOurOwn(id)) {
        return 0;
    }
    const QList<Member> found = scan(id, notBeforeTicks, QStringLiteral("/proc"));
    if (found.isEmpty()) {
        return 0; // nobody holds this id: it may belong to someone else by now
    }
    // The group first, so that a helper that is forked right now is caught too.
    ::kill(static_cast<pid_t>(-id), signal);
    // Members that moved to another group of the same session need their own signal.
    for (const Member& member : found) {
        if (member.pgrp != id) {
            ::kill(static_cast<pid_t>(member.pid), signal);
        }
    }
    return static_cast<int>(found.size());
#else
    Q_UNUSED(id);
    Q_UNUSED(signal);
    Q_UNUSED(notBeforeTicks);
    return 0;
#endif
}

bool endBlocking(qint64 id, int graceMs, qint64 notBeforeTicks) {
#ifdef Q_OS_UNIX
    if (signalMembers(id, SIGTERM, notBeforeTicks) == 0) {
        return true;
    }
    QElapsedTimer clock;
    clock.start();
    while (clock.elapsed() < graceMs) {
        if (members(id, notBeforeTicks).isEmpty()) {
            return true;
        }
        QThread::msleep(20);
    }
    signalMembers(id, SIGKILL, notBeforeTicks);
    clock.restart();
    while (clock.elapsed() < 1000) { // SIGKILL cannot be ignored; give the kernel a moment
        if (members(id, notBeforeTicks).isEmpty()) {
            return true;
        }
        QThread::msleep(20);
    }
    return members(id, notBeforeTicks).isEmpty();
#else
    Q_UNUSED(id);
    Q_UNUSED(graceMs);
    Q_UNUSED(notBeforeTicks);
    return true;
#endif
}

} // namespace ProcessGroup
} // namespace scrism
