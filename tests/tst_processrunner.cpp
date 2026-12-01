#include "FakeScrcpyProgram.h"
#include "scrcpy/ProcessRunner.h"

#include <QElapsedTimer>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>
#include <memory>

using namespace scrism;

class TestProcessRunner : public QObject {
    Q_OBJECT
private:
    std::unique_ptr<QTemporaryDir> m_tmp;
    QString m_log;

    ProcessRunner::Config config(const QString& mode) const {
        ProcessRunner::Config c;
        c.program = m_tmp->path() + "/scrcpy";
        c.arguments = {"--serial=X"};
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert("FAKE_SCRCPY_MODE", mode);
        env.insert("FAKE_SCRCPY_LOG", m_log);
        c.environment = env;
        c.readyMarkers = {"INFO: Texture:"};
        return c;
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
