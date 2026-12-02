#pragma once

#include <QList>
#include <QString>

namespace scrism {

// The programs (scrcpy) that Scrism has started and that must never outlive it.
//
// Every running child is entered here by ProcessRunner. That gives three safety nets:
//   * signalAll() ends every child's process group. It is async-signal-safe, so the crash
//     handler can use it.
//   * With a state file, the list is mirrored on disk, so the next start can end children
//     that a crashed or killed Scrism left behind (cleanupStale()).
//   * ProcessRunner also asks the kernel to end a child when Scrism dies (PDEATHSIG). That
//     signal reaches the child only, not the helpers it started, so cleanupStale() also ends
//     a group whose leader is already gone (see ProcessGroup).
class ChildRegistry {
public:
    static constexpr int kMaxChildren = 16;

    struct Stale {
        qint64 pid = 0;
        QString program;
        bool ended = false; // false: it was already gone or is not ours any more
    };

    // Mirrors the running children in this file (one line per child). An empty path keeps
    // the list in memory only, which is also the default.
    static void setStateFile(const QString& path);

    static bool add(qint64 pid, const QString& program);
    static void remove(qint64 pid);
    static QList<qint64> pids();
    static int count();

    // Sends the signal to the process group of every registered child.
    // Async-signal-safe.
    static void signalAll(int signal) noexcept;

    // Ends the children listed in a state file that an earlier run left behind and deletes
    // the file. A listed process is only touched when its pid, its start time and its
    // process group still match what was recorded, so a reused pid is never hit. When the
    // program itself is gone but helpers of its group are still running, those are ended.
    // Waits at most graceMs for a program to follow SIGTERM before it uses SIGKILL.
    static QList<Stale> cleanupStale(const QString& stateFile, int graceMs = 1500);
};

} // namespace scrism
