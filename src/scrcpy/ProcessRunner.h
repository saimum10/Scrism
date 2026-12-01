#pragma once

#include <QByteArray>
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
// A running program is also entered in ChildRegistry, and the kernel is asked to end it
// when Scrism dies, so scrcpy never outlives Scrism, whatever happens to Scrism.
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

    Config m_config;
    State m_state = State::Idle;
    QProcess* m_process = nullptr;
    QTimer m_readyTimer;
    QTimer m_killTimer;
    QByteArray m_outBuf;
    QByteArray m_errBuf;
    QStringList m_lines;
    bool m_userStop = false;
    qint64 m_registeredPid = 0; // entered in ChildRegistry while the program runs
};

} // namespace scrism

Q_DECLARE_METATYPE(scrism::ProcessRunner::State)
Q_DECLARE_METATYPE(scrism::ProcessRunner::Result)
