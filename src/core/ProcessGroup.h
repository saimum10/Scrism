#pragma once

#include <QList>
#include <QString>
#include <QtGlobal>

namespace scrism {

// What is left of a child's process group once the child itself is gone.
//
// ProcessRunner starts every program with setsid(), so the program leads a new session and a
// new process group whose id is its pid. Helpers it starts (adb, ...) stay in that group, and
// the group can be ended as a whole. But the kernel only ever signals the program itself when
// Scrism dies (PR_SET_PDEATHSIG), and the program may end before its helpers do. These
// functions find and end the helpers that remain.
//
// A helper counts as ours when it is in the group (or, for one that moved to another group
// with setpgid(), in the session) and started no earlier than the program did. A helper that
// started a session of its own with setsid() is left alone on purpose: that is how adb starts
// its server, which is shared with other programs and must keep running.
//
// Pid reuse: the kernel does not hand out a number that is still in use as a group or session
// id. So while members are found, the id still means the group that was started, and a
// signal sent to it can not hit an unrelated program.
namespace ProcessGroup {

// Live (not zombie) processes of the group or session `id` that started no earlier than
// `notBeforeTicks` (clock ticks since boot, as in ProcStat::startTicks).
QList<qint64> members(qint64 id, qint64 notBeforeTicks = 0, const QString& procRoot = QStringLiteral("/proc"));

// Sends `signal` to every member. Does nothing, and returns 0, when there is no member, when
// id is not a valid group id, or when it is the group or session of Scrism itself.
// Returns the number of members found.
int signalMembers(qint64 id, int signal, qint64 notBeforeTicks = 0);

// Blocks: SIGTERM, waits up to graceMs for the members to go, then SIGKILL and waits a
// little more. Returns true when no member is left. For shutdown and start-up, not for the
// UI thread during normal work.
bool endBlocking(qint64 id, int graceMs, qint64 notBeforeTicks = 0);

} // namespace ProcessGroup

} // namespace scrism
