#include "FakeScrcpyProgram.h"
#include "core/ProcFs.h"
#include "scrcpy/ProcessRunner.h"

#include <QElapsedTimer>
#include <QFile>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>
#include <csignal>
#include <memory>
#include <signal.h>

using namespace scrism;

class TestProcessRunner : public QObject {
    Q_OBJECT
private:
    std::unique_ptr<QTemporaryDir> m_tmp;
    QString m_log;
    QString m_helperFile;

    ProcessRunner::Config config(const QString& mode) const {
        ProcessRunner::Config c;
        c.program = m_tmp->path() + "/scrcpy";
        c.arguments = {"--serial=X"};
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert("FAKE_SCRCPY_MODE", mode);
        env.insert("FAKE_SCRCPY_LOG", m_log);
        env.insert("FAKE_SCRCPY_HELPER_PID", m_helperFile);
        c.environment = env;
        c.readyMarkers = {"INFO: Texture:"};
        return c;
    }

    // The pid the fake program wrote for its helper, 0 as long as there is none.
    qint64 helperPid() const {
        QFile file(m_helperFile);
        if (!file.open(QIODevice::ReadOnly)) {
            return 0;
        }
        return file.readAll().trimmed().toLongLong();
    }

    static bool isRunning(qint64 pid) {
        const ProcStat stat = readProcStat(pid);
        return stat.ok && !stat.isZombie();
    }

    static ProcessRunner::Result resultOf(const QSignalSpy& spy) {
        return spy.first().first().value<ProcessRunner::Result>();
    }

private slots:
    void initTestCase() {
        qRegisterMetaType<ProcessRunner::State>();
        qRegisterMetaType<ProcessRunner::Result>();
    }

    void init() {
        m_tmp = std::make_unique<QTemporaryDir>();
        QVERIFY(m_tmp->isValid());
        QVERIFY(writeFakeScrcpy(m_tmp->path() + "/scrcpy"));
        m_log = m_tmp->path() + "/calls.log";
        m_helperFile = m_tmp->path() + "/helper.pid";
    }

    void cleanup() { m_tmp.reset(); }

    void runsUntilItIsStopped() {
        ProcessRunner runner;
        QSignalSpy finished(&runner, &ProcessRunner::finished);
        QVERIFY(runner.start(config("run")));
        QCOMPARE(runner.state(), ProcessRunner::State::Starting);
        QTRY_COMPARE_WITH_TIMEOUT(runner.state(), ProcessRunner::State::Running, 5000);

        QFile log(m_log);
        QVERIFY(log.open(QIODevice::ReadOnly));
        QVERIFY(QString::fromUtf8(log.readAll()).contains("--serial=X"));

        runner.stop();
        QCOMPARE(runner.state(), ProcessRunner::State::Stopping);
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 5000);
        const ProcessRunner::Result r = resultOf(finished);
        QCOMPARE(r.outcome, ProcessRunner::Outcome::StoppedByUser);
        QCOMPARE(runner.state(), ProcessRunner::State::Idle);
    }

    void aSecondStartIsRefusedWhileRunning() {
        ProcessRunner runner;
        QVERIFY(runner.start(config("run")));
        QTRY_COMPARE_WITH_TIMEOUT(runner.state(), ProcessRunner::State::Running, 5000);
        QVERIFY(!runner.start(config("run")));
        runner.stopAndWait(3000);
    }

    void outputIsKeptAndPassedOn() {
        ProcessRunner runner;
        QSignalSpy lines(&runner, &ProcessRunner::line);
        QSignalSpy finished(&runner, &ProcessRunner::finished);
        QVERIFY(runner.start(config("fail")));
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 5000);
        const ProcessRunner::Result r = resultOf(finished);
        QCOMPARE(r.outcome, ProcessRunner::Outcome::Failed);
        QCOMPARE(r.exitCode, 1);
        QVERIFY(r.lastLines.contains("INFO: Texture: 1080x2400"));
        QVERIFY(r.lastLines.contains("ERROR: Server connection failed"));
        QVERIFY(lines.count() >= 5);
    }

    void exitCodeTwoIsPassedOn() {
        ProcessRunner runner;
        QSignalSpy finished(&runner, &ProcessRunner::finished);
        QVERIFY(runner.start(config("disconnect")));
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 5000);
        const ProcessRunner::Result r = resultOf(finished);
        QCOMPARE(r.outcome, ProcessRunner::Outcome::Failed);
        QCOMPARE(r.exitCode, 2);
    }

    void aCrashIsReported() {
        ProcessRunner runner;
        QSignalSpy finished(&runner, &ProcessRunner::finished);
        QVERIFY(runner.start(config("crash")));
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 5000);
        QCOMPARE(resultOf(finished).outcome, ProcessRunner::Outcome::Crashed);
        QCOMPARE(runner.state(), ProcessRunner::State::Idle);
    }

    void endingOnItsOwnIsNotAnError() {
        ProcessRunner runner;
        QSignalSpy finished(&runner, &ProcessRunner::finished);
        QVERIFY(runner.start(config("quit")));
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 5000);
        const ProcessRunner::Result r = resultOf(finished);
        QCOMPARE(r.outcome, ProcessRunner::Outcome::ExitedNormally);
        QCOMPARE(r.exitCode, 0);
    }

    void aProgramThatCannotBeStartedIsReported() {
        ProcessRunner runner;
        QSignalSpy finished(&runner, &ProcessRunner::finished);
        ProcessRunner::Config c = config("run");
        c.program = m_tmp->path() + "/does-not-exist";
        QVERIFY(runner.start(c));
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 5000);
        const ProcessRunner::Result r = resultOf(finished);
        QCOMPARE(r.outcome, ProcessRunner::Outcome::StartFailed);
        QVERIFY(!r.errorString.isEmpty());
        QCOMPARE(runner.state(), ProcessRunner::State::Idle);
        // A new run is possible afterwards.
        c.program = m_tmp->path() + "/scrcpy";
        QVERIFY(runner.start(c));
        runner.stopAndWait(3000);
    }

    void aProgramThatIgnoresTheStopRequestIsKilled() {
        ProcessRunner runner;
        QSignalSpy finished(&runner, &ProcessRunner::finished);
        ProcessRunner::Config c = config("ignoreterm");
        c.stopTimeoutMs = 300;
        QVERIFY(runner.start(c));
        QTRY_COMPARE_WITH_TIMEOUT(runner.state(), ProcessRunner::State::Running, 5000);
        QElapsedTimer clock;
        clock.start();
        runner.stop();
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 5000);
        QCOMPARE(resultOf(finished).outcome, ProcessRunner::Outcome::StoppedByUser);
        QVERIFY(clock.elapsed() >= 250); // it did get the chance to end by itself first
    }

    void withoutAMarkerTheProgramCountsAsRunningAfterAWhile() {
        ProcessRunner runner;
        ProcessRunner::Config c = config("run");
        c.readyMarkers.clear();
        c.readyFallbackMs = 300;
        QVERIFY(runner.start(c));
        QCOMPARE(runner.state(), ProcessRunner::State::Starting);
        QTRY_COMPARE_WITH_TIMEOUT(runner.state(), ProcessRunner::State::Running, 3000);
        runner.stopAndWait(3000);
    }

    void linesAreSplitAtCrLfAndAtTheEnd() {
        ProcessRunner runner;
        QSignalSpy finished(&runner, &ProcessRunner::finished);
        QVERIFY(runner.start(config("partial")));
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 5000);
        const QStringList lines = resultOf(finished).lastLines;
        QVERIFY(lines.size() >= 3);
        QCOMPARE(lines.mid(lines.size() - 3), QStringList({"one", "two", "three"}));
    }

    void stopAndWaitReturnsAfterTheProgramIsGone() {
        ProcessRunner runner;
        QSignalSpy finished(&runner, &ProcessRunner::finished);
        QVERIFY(runner.start(config("run")));
        QTRY_COMPARE_WITH_TIMEOUT(runner.state(), ProcessRunner::State::Running, 5000);
        runner.stopAndWait(3000);
        QCOMPARE(finished.count(), 1);
        QCOMPARE(runner.state(), ProcessRunner::State::Idle);
    }

    void helpersLeftBehindAreEndedWhenTheProgramIsStopped() {
        ProcessRunner runner;
        QSignalSpy finished(&runner, &ProcessRunner::finished);
        QVERIFY(runner.start(config("helper")));
        QTRY_COMPARE_WITH_TIMEOUT(runner.state(), ProcessRunner::State::Running, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(helperPid() > 0, 3000);
        const qint64 helper = helperPid();
        QVERIFY(isRunning(helper));

        // The program ends on SIGTERM and does not wait for its helper.
        runner.stop();
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 5000);
        QCOMPARE(resultOf(finished).outcome, ProcessRunner::Outcome::StoppedByUser);
        QVERIFY2(!isRunning(helper), "the helper outlived the program");
        QCOMPARE(runner.state(), ProcessRunner::State::Idle);
    }

    void aHelperThatIgnoresTheStopRequestIsKilled() {
        ProcessRunner runner;
        QSignalSpy finished(&runner, &ProcessRunner::finished);
        ProcessRunner::Config c = config("stubbornhelper");
        c.helperStopTimeoutMs = 300;
        QVERIFY(runner.start(c));
        QTRY_COMPARE_WITH_TIMEOUT(runner.state(), ProcessRunner::State::Running, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(helperPid() > 0, 3000);
        const qint64 helper = helperPid();
        QTRY_VERIFY_WITH_TIMEOUT(isRunning(helper), 3000);

        QElapsedTimer clock;
        clock.start();
        runner.stop();
        // The program is gone quickly, but finished() waits for the helper.
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 5000);
        QVERIFY2(!isRunning(helper), "the helper outlived the program");
        QVERIFY(clock.elapsed() >= 250); // it did get the chance to end by itself first
    }

    void helpersAreEndedWhenTheProgramEndsOnItsOwn() {
        ProcessRunner runner;
        QSignalSpy finished(&runner, &ProcessRunner::finished);
        QVERIFY(runner.start(config("helperquit")));
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 5000);
        const ProcessRunner::Result r = resultOf(finished);
        QCOMPARE(r.outcome, ProcessRunner::Outcome::ExitedNormally);
        const qint64 helper = helperPid();
        QVERIFY(helper > 0);
        QVERIFY2(!isRunning(helper), "the helper outlived the program");
    }

    void aHelperThatLeftTheSessionIsLeftAlone() {
        // Like the adb server: it starts a session of its own on purpose and is shared with
        // other programs, so ending Scrism's scrcpy must not end it.
        if (QStandardPaths::findExecutable("setsid").isEmpty()) {
            QSKIP("setsid is not installed");
        }
        ProcessRunner runner;
        QSignalSpy finished(&runner, &ProcessRunner::finished);
        QVERIFY(runner.start(config("daemonhelper")));
        QTRY_COMPARE_WITH_TIMEOUT(runner.state(), ProcessRunner::State::Running, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(helperPid() > 0, 3000);
        const qint64 helper = helperPid();
        QTRY_VERIFY_WITH_TIMEOUT(readProcStat(helper).sid == helper, 3000);

        runner.stop();
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 5000);
        const bool survived = isRunning(helper);
        ::kill(static_cast<pid_t>(helper), SIGKILL); // the test cleans up after itself
        QVERIFY2(survived, "a helper with a session of its own was ended");
    }

    void destroyingTheRunnerEndsTheHelpersToo() {
        qint64 helper = 0;
        {
            ProcessRunner runner;
            QVERIFY(runner.start(config("helper")));
            QTRY_COMPARE_WITH_TIMEOUT(runner.state(), ProcessRunner::State::Running, 5000);
            QTRY_VERIFY_WITH_TIMEOUT(helperPid() > 0, 3000);
            helper = helperPid();
            QVERIFY(isRunning(helper));
        }
        QVERIFY2(!isRunning(helper), "the helper outlived the runner");
    }

    void stopAndWaitEndsTheHelpersToo() {
        ProcessRunner runner;
        QSignalSpy finished(&runner, &ProcessRunner::finished);
        QVERIFY(runner.start(config("helper")));
        QTRY_COMPARE_WITH_TIMEOUT(runner.state(), ProcessRunner::State::Running, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(helperPid() > 0, 3000);
        const qint64 helper = helperPid();
        runner.stopAndWait(3000);
        QCOMPARE(finished.count(), 1);
        QCOMPARE(runner.state(), ProcessRunner::State::Idle);
        QVERIFY2(!isRunning(helper), "the helper outlived the program");
    }

    void destroyingTheRunnerEndsTheProgram() {
        qint64 pid = 0;
        {
            ProcessRunner runner;
            QVERIFY(runner.start(config("run")));
            QTRY_COMPARE_WITH_TIMEOUT(runner.state(), ProcessRunner::State::Running, 5000);
            pid = runner.processId();
            QVERIFY(pid > 0);
        }
        // The process is gone (or at most a zombie that is about to be collected).
        QTest::qWait(200);
        QProcess probe;
        probe.start("sh", {"-c", QString("ps -o stat= -p %1").arg(pid)});
        QVERIFY(probe.waitForFinished(3000));
        const QString stat = QString::fromUtf8(probe.readAllStandardOutput()).trimmed();
        QVERIFY2(stat.isEmpty() || stat.startsWith('Z'), qPrintable(stat));
    }
};

QTEST_MAIN(TestProcessRunner)
#include "tst_processrunner.moc"
