#pragma once

#include <QObject>
#include <QString>

namespace scrism {

// Crash handling.
//
// install() makes a fatal signal (SIGSEGV, SIGABRT, SIGBUS, SIGFPE, SIGILL) write a short
// report into the report folder, end every scrcpy that Scrism started and then let the
// system finish the process as usual (so core dumps and exit codes are unchanged). An
// exception that nobody catches goes the same way: its text is put into the report.
//
// The next start asks pendingReport() and tells the user.
class CrashGuard {
public:
    // reportDir is created if needed. Calling it again replaces the earlier settings.
    static void install(const QString& reportDir, const QString& version);
    // Puts the earlier handlers back (for tests).
    static void uninstall();

    // Newest crash report that has not been acknowledged yet, or an empty string.
    static QString pendingReport(const QString& reportDir);
    // Marks a report as seen (it is renamed, not deleted) and removes old reports.
    static bool acknowledge(const QString& reportPath, int keep = 5);

    // Text for a signal number, e.g. "SIGSEGV (segmentation fault)".
    static QString signalName(int signal);
};

// Turns SIGINT, SIGTERM and SIGHUP into a Qt signal, so the application can close its
// window (which stops scrcpy) instead of dying in the middle of something. A second signal
// while the first is still being handled ends the process at once, after killing scrcpy.
class TerminationSignals : public QObject {
    Q_OBJECT
public:
    explicit TerminationSignals(QObject* parent = nullptr);
    ~TerminationSignals() override;

signals:
    void requested(int signal);

private:
    void onActivated();

    struct Impl;
    Impl* m_impl;
};

} // namespace scrism
