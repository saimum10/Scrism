#pragma once

#include <QByteArray>
#include <QElapsedTimer>
#include <QMetaType>
#include <QObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>
#include <QTimer>

namespace scrism {

// Runs one external program (scrcpy) and follows its life:
//
//   Idle -> Starting -> Running -> Stopping -> Idle
//
// The program runs in its own process group, so that stopping it also ends its
// helper processes (adb). stop() asks politely with SIGTERM and kills the whole
// group after a timeout. Output is read line by line and written to the log.
//
// The helpers are ended even when the program ends first, for whatever reason: once it is
// gone, helpers that are still in its group get SIGTERM, and SIGKILL after
// helperStopTimeoutMs. The state stays Stopping until they are gone. Helpers that left the
// session on purpose (the adb server) are not touched.
//
// A running program is also entered in ChildRegistry, and the kernel is asked to end it
// when Scrism dies. That signal reaches the program only, not its helpers, so ChildRegistry
// ends them at the next start of Scrism (cleanupStale), and the crash and termination
// handlers end whole groups.
// Nothing here blocks the UI thread, except stopAndWait(), which is meant for
// shutdown.
class ProcessRunner : public QObject {
    Q_OBJECT
public:
    enum class State { Idle, Starting, Running, Stopping };
    enum class Outcome {
        ExitedNormally, // exit code 0 without a stop request (for example the user closed its window)
        StoppedByUser,  // ended after stop()
        Failed,         // exit code other than 0
        Crashed,        // killed by a signal without a stop request
        StartFailed,    // the program could not be started at all
    };

    struct Config {
        QString program;
        QStringList arguments;
        QProcessEnvironment environment;
        QString logCategory = QStringLiteral("scrcpy");
        // A line of output containing one of these means the program is up.
        QStringList readyMarkers;
        // Without a marker the program counts as running after this long.
        int readyFallbackMs = 10000;
        // stop(): SIGTERM first, SIGKILL for the whole process group after this long.
        int stopTimeoutMs = 3000;
        // After the program is gone: SIGKILL for helpers that did not follow SIGTERM after this long.
        int helperStopTimeoutMs = 1500;
    };

    struct Result {
        Outcome outcome = Outcome::Failed;
        int exitCode = -1;
        QString errorString; // for StartFailed and Crashed
        QStringList lastLines;
    };

    explicit ProcessRunner(QObject* parent = nullptr);
    ~ProcessRunner() override;

    // Returns false if a run is already in progress. Failures to start come as
    // finished(StartFailed), possibly before this call returns.
    bool start(const Config& config);
    // Asks the program to end. Does nothing when it is not running.
    void stop();
    // Like stop(), but waits (at most about msecs plus a short kill wait) until it
    // is gone. Blocks; only for shutdown.
    void stopAndWait(int msecs);

    State state() const { return m_state; }
    qint64 processId() const;
    // Most recent output lines, oldest first.
    QStringList lastLines(int count = 20) const;

signals:
    void stateChanged(scrism::ProcessRunner::State state);
    void line(const QString& text, bool isError);
    // Emitted once per run, when the program is gone. state() is Idle by then.
    void finished(const scrism::ProcessRunner::Result& result);

private:
    void setState(State state);
    void drain(bool isError);
    void consume(const QByteArray& data, bool isError);
    void flushPartial(bool isError);
    void handleLine(const QString& text, bool isError);
    void onFinished(int exitCode, QProcess::ExitStatus status);
    void onStartFailed();
    void complete(Result result);
    void forceKill();
    void killGroup();
    void beginSweep(Result result);
    void sweepTick();
    void endSweepBlocking();
    void finishSweep();

    Config m_config;
    State m_state = State::Idle;
    QProcess* m_process = nullptr;
    QTimer m_readyTimer;
    QTimer m_killTimer;
    QTimer m_sweepTimer;
    QByteArray m_outBuf;
    QByteArray m_errBuf;
    QStringList m_lines;
    bool m_userStop = false;
    qint64 m_registeredPid = 0; // entered in ChildRegistry while the program runs
    qint64 m_groupId = 0;       // process group of the program: its pid
    qint64 m_groupStartTicks = 0; // start time of the program; helpers are never older
    // The program is gone, its helpers are being ended; finished() waits for that.
    bool m_sweeping = false;
    bool m_sweepKillSent = false;
    QElapsedTimer m_sweepClock;
    Result m_pendingResult;
};

} // namespace scrism

Q_DECLARE_METATYPE(scrism::ProcessRunner::State)
Q_DECLARE_METATYPE(scrism::ProcessRunner::Result)
