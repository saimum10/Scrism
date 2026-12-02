#pragma once

#include <QList>
#include <QString>
#include <QtGlobal>

#include <csignal>

namespace scrism {

// What belongs to one started program (scrcpy) and what is left of it once the program itself
// is gone. Windows version: every program is put into a Job Object of its own.
//
// A job holds the program and every helper it starts (adb, ...). Two things follow from that:
//   * When the job is closed, Windows ends everything in it (JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE).
//     That also happens when Scrism itself is killed or crashes, so nothing is left behind and
//     no list of old processes has to be kept for the next start.
//   * ProcessRunner can ask which helpers are still running after the program ended, and end
//     them (sweep).
//
// The "id" of a group is the process id of the program, as on Linux.
//
// A helper that is started with the job's help includes adb's server when scrcpy has to start it
// itself. Scrism starts the adb server before any scrcpy session (DeviceManager), so in normal
// use the server is not part of a job and keeps running.
namespace ProcessGroup {

// "Signals" have no meaning on Windows. These two values only tell signalMembers() what is asked:
// kTerm = "please end" (nothing is done, the members get time to end themselves), kKill = "end
// now" (the whole job is terminated).
#ifdef Q_OS_WIN
inline constexpr int kTerm = 15;
inline constexpr int kKill = 9;
#else
inline constexpr int kTerm = SIGTERM;
inline constexpr int kKill = SIGKILL;
#endif

// Puts the running program `pid` into a new job and remembers it under id = pid. Returns
// false when that is not possible (the program is then not tracked, which only costs the
// cleanup of its helpers).
bool attach(qint64 pid);

// Closes the job of `id`. Whatever is still running in it is ended. Does nothing for an
// unknown id.
void release(qint64 id);

// Process ids that are running in the job of `id`. notBeforeTicks and procRoot are kept for
// the shape of the Linux function and are not used.
QList<qint64> members(qint64 id, qint64 notBeforeTicks = 0,
                      const QString& procRoot = QStringLiteral("/proc"));

// kKill terminates the whole job; kTerm only counts. Returns the number of members found
// (0 for an unknown id).
int signalMembers(qint64 id, int signal, qint64 notBeforeTicks = 0);

// Blocks: waits up to graceMs for the members to go, then terminates the job and waits a
// little more. Returns true when no member is left.
bool endBlocking(qint64 id, int graceMs, qint64 notBeforeTicks = 0);

} // namespace ProcessGroup

} // namespace scrism
