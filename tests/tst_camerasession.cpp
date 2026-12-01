#include "FakeAdbProgram.h"
#include "FakeAdbServer.h"
#include "FakeScrcpyProgram.h"
#include "adb/AdbClient.h"
#include "adb/DeviceManager.h"
#include "scrcpy/CameraLister.h"
#include "scrcpy/CameraSession.h"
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
const QString kOldPhone = "OLD\tdevice usb:1-3 product:beyond model:Galaxy_S10 transport_id:2\n";
} // namespace

class TestCameraSession : public QObject {
    Q_OBJECT
private:
    std::unique_ptr<QTemporaryDir> m_tmp;
    std::unique_ptr<FakeAdbServer> m_server;
    std::unique_ptr<AdbClient> m_client;
    std::unique_ptr<DeviceManager> m_devices;
    std::unique_ptr<ScrcpyEnvironment> m_env;
    std::unique_ptr<CameraSession> m_session;
    std::unique_ptr<CameraLister> m_lister;
    std::unique_ptr<ScreenSession> m_screen;
    QString m_scrcpyLog;
    QString m_listLog;

    static QString readFile(const QString& path) {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
    }
    QString scrcpyCalls() const { return readFile(m_scrcpyLog); }

    // Brings up the fake adb server and one selected online phone.
    void connectPhone(const QString& line = kPhone, const QString& serial = "AAA") {
        AdbConfig c;
        c.adbPath = m_tmp->path() + "/adb";
        c.source = AdbSource::Custom;
        c.serverPort = m_server->port();
        c.androidHome = m_tmp->path() + "/android";
        m_devices->setConfig(c);
        m_devices->start();
        QTRY_COMPARE_WITH_TIMEOUT(m_devices->serverState(), DeviceManager::ServerState::Running,
                                  8000);
        m_server->push(line);
        QTRY_COMPARE_WITH_TIMEOUT(m_devices->devices().size(), 1, 5000);
        QVERIFY(m_devices->select(serial));
        QTRY_VERIFY_WITH_TIMEOUT(m_devices->find(serial)->infoLoaded, 5000);
    }

    void readyScrcpy() {
        m_env->configure(m_tmp->path(), m_tmp->path() + "/scrcpy");
        QTRY_COMPARE_WITH_TIMEOUT(m_env->state(), ScrcpyEnvironment::State::Ready, 8000);
    }

private slots:
    void initTestCase() {
        qRegisterMetaType<scrism::DeviceManager::Operation>();
        qRegisterMetaType<scrism::CameraSession::Ended>();
        qRegisterMetaType<scrism::ScreenSession::Ended>();
    }

    void init() {
        m_tmp = std::make_unique<QTemporaryDir>();
        QVERIFY(m_tmp->isValid());
        QVERIFY(writeFakeAdb(m_tmp->path() + "/adb"));
        QVERIFY(writeFakeScrcpy(m_tmp->path() + "/scrcpy"));
        qputenv("FAKE_ADB_LOG", (m_tmp->path() + "/adb.log").toUtf8());
        m_scrcpyLog = m_tmp->path() + "/scrcpy.log";
        m_listLog = m_tmp->path() + "/list.log";
        qputenv("FAKE_SCRCPY_LOG", m_scrcpyLog.toUtf8());
        qputenv("FAKE_SCRCPY_LIST_LOG", m_listLog.toUtf8());
        qputenv("FAKE_SCRCPY_MODE", "run");

        m_server = std::make_unique<FakeAdbServer>();
        QVERIFY(m_server->listen());
        m_client = std::make_unique<AdbClient>();
        m_devices = std::make_unique<DeviceManager>(*m_client);
        m_env = std::make_unique<ScrcpyEnvironment>(*m_client);
        m_session = std::make_unique<CameraSession>(*m_env, *m_devices);
        m_lister = std::make_unique<CameraLister>(*m_env, *m_devices);
        m_screen = std::make_unique<ScreenSession>(*m_env, *m_devices);
    }

    void cleanup() {
        m_screen.reset(); // stops scrcpy
        m_session.reset();
        m_lister.reset();
        m_env.reset();
        m_devices.reset();
        m_client.reset();
        m_server.reset();
        m_tmp.reset();
        qunsetenv("FAKE_SCRCPY_MODE");
        qunsetenv("FAKE_SCRCPY_LIST_LOG");
    }

    // ---- CameraSession -------------------------------------------------

    void startsWithoutADeviceAreRefusedWithAnExplanation() {
        readyScrcpy();
        Guidance why;
        QVERIFY(!m_session->start(CameraOptions{}, &why));
        QVERIFY(!why.what.isEmpty());
        QVERIFY(!why.action.isEmpty());
        QCOMPARE(m_session->state(), CameraSession::State::Idle);
        QVERIFY(m_session->blocker().has_value());
    }

    void startsWithoutScrcpyAreRefusedWithAnExplanation() {
        connectPhone();
        Guidance why; // scrcpy was never configured
        QVERIFY(!m_session->start(CameraOptions{}, &why));
        QVERIFY(!why.what.isEmpty());
    }

    void cameraMirroringStartsWithTheChosenSettingsAndStopsOnRequest() {
        connectPhone();
        readyScrcpy();
        QVERIFY(!m_session->blocker().has_value());

        QSignalSpy ended(m_session.get(), &CameraSession::ended);
        CameraOptions o;
        o.facing = "front";
        o.size = "1920x1080";
        o.fps = 30;
        o.bitrateMbps = 16;
        QVERIFY(m_session->start(o));
        QTRY_COMPARE_WITH_TIMEOUT(m_session->state(), CameraSession::State::Running, 5000);
        QCOMPARE(m_session->serial(), QString("AAA"));

        const QString calls = scrcpyCalls();
        QVERIFY2(calls.contains("--serial=AAA"), qPrintable(calls));
        QVERIFY(calls.contains("--video-source=camera"));
        QVERIFY(calls.contains("--camera-facing=front"));
        QVERIFY(calls.contains("--camera-size=1920x1080"));
        QVERIFY(calls.contains("--camera-fps=30"));
        QVERIFY(calls.contains("--video-bit-rate=16M"));
        QVERIFY(calls.contains("--no-audio"));
        QVERIFY(calls.contains("--window-title=Scrism Camera - Pixel 7"));

        m_session->stop();
        QTRY_COMPARE_WITH_TIMEOUT(m_session->state(), CameraSession::State::Idle, 5000);
        QCOMPARE(ended.count(), 1);
        QCOMPARE(m_session->lastEnd().kind, CameraSession::End::Stopped);
    }

    void aBusyCameraIsExplainedWithTheLastOutput() {
        qputenv("FAKE_SCRCPY_MODE", "camerabusy");
        connectPhone();
        readyScrcpy();
        QSignalSpy ended(m_session.get(), &CameraSession::ended);
        QVERIFY(m_session->start(CameraOptions{}));
        QTRY_COMPARE_WITH_TIMEOUT(ended.count(), 1, 5000);
        const CameraSession::Ended e = m_session->lastEnd();
        QCOMPARE(e.kind, CameraSession::End::Failed);
        QVERIFY(e.isProblem());
        QVERIFY2(e.guidance.what.contains("in use"), qPrintable(e.guidance.what));
        QVERIFY(!e.lastLines.isEmpty());
        QCOMPARE(m_session->state(), CameraSession::State::Idle);
    }

    void aFailingScrcpyIsExplained() {
        qputenv("FAKE_SCRCPY_MODE", "fail");
        connectPhone();
        readyScrcpy();
        QSignalSpy ended(m_session.get(), &CameraSession::ended);
        QVERIFY(m_session->start(CameraOptions{}));
        QTRY_COMPARE_WITH_TIMEOUT(ended.count(), 1, 5000);
        QCOMPARE(m_session->lastEnd().kind, CameraSession::End::Failed);
        QVERIFY(m_session->lastEnd().guidance.what.contains("connect"));
    }

    void unpluggingThePhoneStopsTheCamera() {
        connectPhone();
        readyScrcpy();
        QSignalSpy ended(m_session.get(), &CameraSession::ended);
        QVERIFY(m_session->start(CameraOptions{}));
        QTRY_COMPARE_WITH_TIMEOUT(m_session->state(), CameraSession::State::Running, 5000);

        m_server->push(QString()); // the phone is unplugged
        QTRY_COMPARE_WITH_TIMEOUT(ended.count(), 1, 8000);
        QCOMPARE(m_session->lastEnd().kind, CameraSession::End::DeviceLost);
        QVERIFY(!m_session->lastEnd().guidance.action.isEmpty());
        QCOMPARE(m_session->state(), CameraSession::State::Idle);
    }

    void closingTheScrcpyWindowIsNotAnError() {
        qputenv("FAKE_SCRCPY_MODE", "quit");
        connectPhone();
        readyScrcpy();
        QVERIFY(m_session->start(CameraOptions{}));
        QTRY_COMPARE_WITH_TIMEOUT(m_session->state(), CameraSession::State::Idle, 5000);
        QCOMPARE(m_session->lastEnd().kind, CameraSession::End::Closed);
        QVERIFY(!m_session->lastEnd().isProblem());
    }

    void restartStartsAgainWithTheNewOptions() {
        connectPhone();
        readyScrcpy();
        QVERIFY(m_session->start(CameraOptions{}));
        QTRY_COMPARE_WITH_TIMEOUT(m_session->state(), CameraSession::State::Running, 5000);

        CameraOptions again;
        again.facing = "front";
        m_session->restart(again);
        QTRY_VERIFY_WITH_TIMEOUT(scrcpyCalls().contains("--camera-facing=front"), 8000);
        QTRY_COMPARE_WITH_TIMEOUT(m_session->state(), CameraSession::State::Running, 5000);
        QVERIFY(scrcpyCalls().contains("--camera-facing=back")); // the first run
    }

    void aPhoneBeforeAndroid12IsRefusedWithAnExplanation() {
        connectPhone(kOldPhone, "OLD");
        readyScrcpy();
        const std::optional<Guidance> blocker = m_session->blocker();
        QVERIFY(blocker.has_value());
        QVERIFY2(blocker->what.contains("Android 12"), qPrintable(blocker->what));

        Guidance why;
        QVERIFY(!m_session->start(CameraOptions{}, &why));
        QVERIFY(why.what.contains("Android 12"));
        QVERIFY(scrcpyCalls().isEmpty()); // scrcpy was never started
        QCOMPARE(m_session->state(), CameraSession::State::Idle);
    }

    void cameraAndScreenRunAndStopIndependently() {
        connectPhone();
        readyScrcpy();
        QVERIFY(m_screen->start(ScreenOptions{}));
        QVERIFY(m_session->start(CameraOptions{}));
        QTRY_COMPARE_WITH_TIMEOUT(m_screen->state(), ScreenSession::State::Running, 5000);
        QTRY_COMPARE_WITH_TIMEOUT(m_session->state(), CameraSession::State::Running, 5000);

        m_session->stop();
        QTRY_COMPARE_WITH_TIMEOUT(m_session->state(), CameraSession::State::Idle, 5000);
        QCOMPARE(m_screen->state(), ScreenSession::State::Running); // not affected

        QVERIFY(m_session->start(CameraOptions{}));
        QTRY_COMPARE_WITH_TIMEOUT(m_session->state(), CameraSession::State::Running, 5000);
        m_screen->stop();
        QTRY_COMPARE_WITH_TIMEOUT(m_screen->state(), ScreenSession::State::Idle, 5000);
        QCOMPARE(m_session->state(), CameraSession::State::Running); // not affected
    }

    void shutdownEndsScrcpyBeforeItReturns() {
        connectPhone();
        readyScrcpy();
        QVERIFY(m_session->start(CameraOptions{}));
        QTRY_COMPARE_WITH_TIMEOUT(m_session->state(), CameraSession::State::Running, 5000);
        m_session->shutdown();
        QCOMPARE(m_session->state(), CameraSession::State::Idle);
    }

    // ---- CameraLister --------------------------------------------------

    void theCamerasOfTheSelectedPhoneAreListed() {
        connectPhone();
        readyScrcpy();
        QVERIFY(!m_lister->blocker().has_value());
        QCOMPARE(m_lister->state(), CameraLister::State::Idle);

        QSignalSpy changed(m_lister.get(), &CameraLister::changed);
        QVERIFY(m_lister->refresh());
        QCOMPARE(m_lister->state(), CameraLister::State::Listing);
        QVERIFY(m_lister->busy());
        QVERIFY(!m_lister->refresh()); // one query at a time
        QTRY_COMPARE_WITH_TIMEOUT(m_lister->state(), CameraLister::State::Done, 8000);
        QVERIFY(changed.count() >= 2);

        QCOMPARE(m_lister->serial(), QString("AAA"));
        QCOMPARE(m_lister->cameras().size(), 2);
        const CameraInfo* back = m_lister->firstFacing("back");
        const CameraInfo* front = m_lister->firstFacing("front");
        QVERIFY(back && front);
        QCOMPARE(back->id, QString("0"));
        QCOMPARE(front->id, QString("1"));
        QCOMPARE(m_lister->find("0")->sizes.size(), 3);
        QCOMPARE(m_lister->find("1")->fps, (QList<int>{15, 30}));
        QVERIFY(m_lister->find("7") == nullptr);
        QVERIFY(m_lister->firstFacing("external") == nullptr);

        const QString calls = readFile(m_listLog);
        QVERIFY2(calls.contains("--serial=AAA"), qPrintable(calls));
        QVERIFY(calls.contains("--list-camera-sizes"));
        // Listing is not a mirroring start.
        QVERIFY(scrcpyCalls().isEmpty());
    }

    void aFailedListingIsExplained() {
        qputenv("FAKE_SCRCPY_MODE", "fail");
        connectPhone();
        readyScrcpy();
        QVERIFY(m_lister->refresh());
        QTRY_COMPARE_WITH_TIMEOUT(m_lister->state(), CameraLister::State::Failed, 8000);
        QVERIFY(m_lister->problem().what.contains("connect"));
        QVERIFY(m_lister->cameras().isEmpty());
    }

    void aPhoneWithoutCamerasIsReported() {
        qputenv("FAKE_SCRCPY_MODE", "nocameras");
        connectPhone();
        readyScrcpy();
        QVERIFY(m_lister->refresh());
        QTRY_COMPARE_WITH_TIMEOUT(m_lister->state(), CameraLister::State::Failed, 8000);
        QVERIFY2(m_lister->problem().what.contains("no cameras"),
                 qPrintable(m_lister->problem().what));
    }

    void listingWithoutADeviceExplainsWhy() {
        readyScrcpy();
        QVERIFY(m_lister->blocker().has_value());
        QVERIFY(!m_lister->refresh());
        QCOMPARE(m_lister->state(), CameraLister::State::Failed);
        QVERIFY(!m_lister->problem().action.isEmpty());
    }

    void listingForAPhoneBeforeAndroid12IsRefused() {
        connectPhone(kOldPhone, "OLD");
        readyScrcpy();
        QVERIFY(!m_lister->refresh());
        QVERIFY(m_lister->problem().what.contains("Android 12"));
        QVERIFY(readFile(m_listLog).isEmpty());
    }

    void clearForgetsTheListAndIgnoresAnAnswerOnItsWay() {
        connectPhone();
        readyScrcpy();
        QVERIFY(m_lister->refresh());
        m_lister->clear();
        QCOMPARE(m_lister->state(), CameraLister::State::Idle);
        QTest::qWait(500); // the answer of the stopped query must not appear
        QCOMPARE(m_lister->state(), CameraLister::State::Idle);
        QVERIFY(m_lister->cameras().isEmpty());

        QVERIFY(m_lister->refresh());
        QTRY_COMPARE_WITH_TIMEOUT(m_lister->state(), CameraLister::State::Done, 8000);
        m_lister->clear();
        QCOMPARE(m_lister->state(), CameraLister::State::Idle);
        QVERIFY(m_lister->cameras().isEmpty());
        QVERIFY(m_lister->serial().isEmpty());
    }
};

QTEST_MAIN(TestCameraSession)
#include "tst_camerasession.moc"
