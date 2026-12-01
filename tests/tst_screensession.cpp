#include "FakeAdbProgram.h"
#include "FakeAdbServer.h"
#include "FakeScrcpyProgram.h"
#include "adb/AdbClient.h"
#include "adb/DeviceManager.h"
#include "scrcpy/ScreenSession.h"
#include "scrcpy/ScrcpyEnvironment.h"

#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>
#include <memory>

using namespace scrism;

namespace {
const QString kPhone = "AAA\tdevice usb:1-2 product:panther model:Pixel_7 transport_id:1\n";
} // namespace

class TestScreenSession : public QObject {
    Q_OBJECT
private:
    std::unique_ptr<QTemporaryDir> m_tmp;
    std::unique_ptr<FakeAdbServer> m_server;
    std::unique_ptr<AdbClient> m_client;
    std::unique_ptr<DeviceManager> m_devices;
    std::unique_ptr<ScrcpyEnvironment> m_env;
    std::unique_ptr<ScreenSession> m_session;
    QString m_scrcpyLog;

    QString scrcpyCalls() const {
        QFile f(m_scrcpyLog);
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
    }

    // Brings up the fake adb server, a selected online phone and a ready scrcpy.
    void connectPhone() {
        AdbConfig c;
        c.adbPath = m_tmp->path() + "/adb";
        c.source = AdbSource::Custom;
        c.serverPort = m_server->port();
        c.androidHome = m_tmp->path() + "/android";
        m_devices->setConfig(c);
        m_devices->start();
        QTRY_COMPARE_WITH_TIMEOUT(m_devices->serverState(), DeviceManager::ServerState::Running,
                                  8000);
        m_server->push(kPhone);
        QTRY_COMPARE_WITH_TIMEOUT(m_devices->devices().size(), 1, 5000);
        QVERIFY(m_devices->select("AAA"));
        QTRY_VERIFY_WITH_TIMEOUT(m_devices->find("AAA")->infoLoaded, 5000);
    }

    void readyScrcpy() {
        m_env->configure(m_tmp->path(), m_tmp->path() + "/scrcpy");
        QTRY_COMPARE_WITH_TIMEOUT(m_env->state(), ScrcpyEnvironment::State::Ready, 8000);
    }

private slots:
    void initTestCase() {
        qRegisterMetaType<scrism::DeviceManager::Operation>();
        qRegisterMetaType<scrism::ScreenSession::Ended>();
    }

    void init() {
        m_tmp = std::make_unique<QTemporaryDir>();
        QVERIFY(m_tmp->isValid());
        QVERIFY(writeFakeAdb(m_tmp->path() + "/adb"));
        QVERIFY(writeFakeScrcpy(m_tmp->path() + "/scrcpy"));
        qputenv("FAKE_ADB_LOG", (m_tmp->path() + "/adb.log").toUtf8());
        m_scrcpyLog = m_tmp->path() + "/scrcpy.log";
        qputenv("FAKE_SCRCPY_LOG", m_scrcpyLog.toUtf8());
        qputenv("FAKE_SCRCPY_MODE", "run");

        m_server = std::make_unique<FakeAdbServer>();
        QVERIFY(m_server->listen());
        m_client = std::make_unique<AdbClient>();
        m_devices = std::make_unique<DeviceManager>(*m_client);
        m_env = std::make_unique<ScrcpyEnvironment>(*m_client);
        m_session = std::make_unique<ScreenSession>(*m_env, *m_devices);
    }

    void cleanup() {
        m_session.reset(); // stops scrcpy
        m_env.reset();
        m_devices.reset();
        m_client.reset();
        m_server.reset();
        m_tmp.reset();
        qunsetenv("FAKE_SCRCPY_MODE");
    }

    void startsWithoutADeviceAreRefusedWithAnExplanation() {
        readyScrcpy();
        Guidance why;
        QVERIFY(!m_session->start(ScreenOptions{}, &why));
        QVERIFY(!why.what.isEmpty());
        QVERIFY(!why.action.isEmpty());
        QCOMPARE(m_session->state(), ScreenSession::State::Idle);
        QVERIFY(m_session->blocker().has_value());
    }

    void startsWithoutScrcpyAreRefusedWithAnExplanation() {
        connectPhone();
        // scrcpy was never configured.
        Guidance why;
        QVERIFY(!m_session->start(ScreenOptions{}, &why));
        QVERIFY(!why.what.isEmpty());
    }

    void mirroringStartsWithTheChosenSettingsAndStopsOnRequest() {
        connectPhone();
        readyScrcpy();
        QVERIFY(!m_session->blocker().has_value());

        QSignalSpy ended(m_session.get(), &ScreenSession::ended);
        ScreenOptions o;
        o.maxSize = 1280;
        o.fps = 30;
        o.bitrateMbps = 16;
        o.control = false;
        QVERIFY(m_session->start(o));
        QTRY_COMPARE_WITH_TIMEOUT(m_session->state(), ScreenSession::State::Running, 5000);
        QCOMPARE(m_session->serial(), QString("AAA"));

        const QString calls = scrcpyCalls();
        QVERIFY2(calls.contains("--serial=AAA"), qPrintable(calls));
        QVERIFY(calls.contains("--max-size=1280"));
        QVERIFY(calls.contains("--max-fps=30"));
        QVERIFY(calls.contains("--video-bit-rate=16M"));
        QVERIFY(calls.contains("--no-control"));
        QVERIFY(calls.contains("--window-title=Scrism - Pixel 7"));

        m_session->stop();
        QTRY_COMPARE_WITH_TIMEOUT(m_session->state(), ScreenSession::State::Idle, 5000);
        QCOMPARE(ended.count(), 1);
        QCOMPARE(m_session->lastEnd().kind, ScreenSession::End::Stopped);
    }

    void aFailingScrcpyIsExplainedWithItsLastOutput() {
        qputenv("FAKE_SCRCPY_MODE", "fail");
        connectPhone();
        readyScrcpy();
        QSignalSpy ended(m_session.get(), &ScreenSession::ended);
        QVERIFY(m_session->start(ScreenOptions{}));
        QTRY_COMPARE_WITH_TIMEOUT(ended.count(), 1, 5000);
        const ScreenSession::Ended e = m_session->lastEnd();
        QCOMPARE(e.kind, ScreenSession::End::Failed);
        QVERIFY(e.isProblem());
        QVERIFY(e.guidance.what.contains("connect"));
        QVERIFY(e.lastLines.contains("ERROR: Server connection failed"));
        QCOMPARE(m_session->state(), ScreenSession::State::Idle);
    }

    void exitCodeTwoMeansTheDeviceWasLost() {
        qputenv("FAKE_SCRCPY_MODE", "disconnect");
        connectPhone();
        readyScrcpy();
        QVERIFY(m_session->start(ScreenOptions{}));
        QTRY_COMPARE_WITH_TIMEOUT(m_session->state(), ScreenSession::State::Idle, 5000);
        QCOMPARE(m_session->lastEnd().kind, ScreenSession::End::DeviceLost);
    }

    void unpluggingThePhoneStopsMirroring() {
        connectPhone();
        readyScrcpy();
        QSignalSpy ended(m_session.get(), &ScreenSession::ended);
        QVERIFY(m_session->start(ScreenOptions{}));
        QTRY_COMPARE_WITH_TIMEOUT(m_session->state(), ScreenSession::State::Running, 5000);

        m_server->push(QString()); // the phone is unplugged
        QTRY_COMPARE_WITH_TIMEOUT(ended.count(), 1, 8000);
        QCOMPARE(m_session->lastEnd().kind, ScreenSession::End::DeviceLost);
        QVERIFY(!m_session->lastEnd().guidance.action.isEmpty());
        QCOMPARE(m_session->state(), ScreenSession::State::Idle);
    }

    void closingTheScrcpyWindowIsNotAnError() {
        qputenv("FAKE_SCRCPY_MODE", "quit");
        connectPhone();
        readyScrcpy();
        QVERIFY(m_session->start(ScreenOptions{}));
        QTRY_COMPARE_WITH_TIMEOUT(m_session->state(), ScreenSession::State::Idle, 5000);
        QCOMPARE(m_session->lastEnd().kind, ScreenSession::End::Closed);
        QVERIFY(!m_session->lastEnd().isProblem());
    }

    void restartStartsAgainWithTheNewOptions() {
        connectPhone();
        readyScrcpy();
        QVERIFY(m_session->start(ScreenOptions{}));
        QTRY_COMPARE_WITH_TIMEOUT(m_session->state(), ScreenSession::State::Running, 5000);

        ScreenOptions again;
        again.fps = 24;
        m_session->restart(again);
        QTRY_VERIFY_WITH_TIMEOUT(scrcpyCalls().contains("--max-fps=24"), 8000);
        QTRY_COMPARE_WITH_TIMEOUT(m_session->state(), ScreenSession::State::Running, 5000);
        QVERIFY(scrcpyCalls().contains("--max-fps=60")); // the first run
    }

    void shutdownEndsScrcpyBeforeItReturns() {
        connectPhone();
        readyScrcpy();
        QVERIFY(m_session->start(ScreenOptions{}));
        QTRY_COMPARE_WITH_TIMEOUT(m_session->state(), ScreenSession::State::Running, 5000);
        m_session->shutdown();
        QCOMPARE(m_session->state(), ScreenSession::State::Idle);
    }
};

QTEST_MAIN(TestScreenSession)
#include "tst_screensession.moc"
