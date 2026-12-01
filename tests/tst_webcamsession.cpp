#include "FakeAdbProgram.h"
#include "FakeAdbServer.h"
#include "FakeScrcpyProgram.h"
#include "FakeV4l2System.h"
#include "adb/AdbClient.h"
#include "adb/DeviceManager.h"
#include "scrcpy/CameraSession.h"
#include "scrcpy/ScrcpyEnvironment.h"
#include "scrcpy/WebcamPrerequisites.h"
#include "scrcpy/WebcamSession.h"
#include "v4l2/V4l2Monitor.h"

#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>
#include <memory>

using namespace scrism;

namespace {
const QString kPhone = "AAA\tdevice usb:1-2 product:panther model:Pixel_7 transport_id:1\n";
} // namespace

class TestWebcamSession : public QObject {
    Q_OBJECT
private:
    std::unique_ptr<QTemporaryDir> m_tmp;
    std::unique_ptr<FakeAdbServer> m_server;
    std::unique_ptr<AdbClient> m_client;
    std::unique_ptr<DeviceManager> m_devices;
    std::unique_ptr<ScrcpyEnvironment> m_env;
    std::unique_ptr<FakeV4l2System> m_sys;
    std::unique_ptr<V4l2Monitor> m_monitor;
    std::unique_ptr<WebcamSession> m_session;
    QString m_scrcpyLog;
    QString m_device; // the virtual camera, /dev/video10 of the fake system

    static QString readFile(const QString& path) {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
    }
    QString scrcpyCalls() const { return readFile(m_scrcpyLog); }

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

    void scan() {
        m_monitor->refresh();
        QTRY_VERIFY_WITH_TIMEOUT(m_monitor->probed() && !m_monitor->scanning(), 5000);
    }

    // The usual computer: module installed and loaded, a real webcam and one virtual camera.
    void readySystem() {
        m_sys->installModule();
        m_sys->loadModule();
        m_sys->addDevice(0, "Integrated Camera", "uvcvideo");
        m_sys->addDevice(10, "Scrism Camera", "v4l2 loopback");
        scan();
        QCOMPARE(m_monitor->snapshot().state, V4l2State::Ready);
    }

    WebcamOptions options() const {
        WebcamOptions o;
        o.videoDevice = m_device;
        return o;
    }

private slots:
    void initTestCase() {
        qRegisterMetaType<scrism::DeviceManager::Operation>();
        qRegisterMetaType<scrism::WebcamSession::Ended>();
        qRegisterMetaType<scrism::CameraSession::Ended>();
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
        m_sys = std::make_unique<FakeV4l2System>();
        m_monitor = std::make_unique<V4l2Monitor>(m_sys->paths(), m_sys->query());
        m_session = std::make_unique<WebcamSession>(*m_env, *m_devices, *m_monitor);
        m_device = m_sys->paths().devDir + "/video10";
    }

    void cleanup() {
        m_session.reset(); // stops scrcpy
        m_monitor.reset();
        m_sys.reset();
        m_env.reset();
        m_devices.reset();
        m_client.reset();
        m_server.reset();
        m_tmp.reset();
        qunsetenv("FAKE_SCRCPY_MODE");
    }

    // ---- what blocks a start ---------------------------------------------

    void withoutAPhoneTheStartIsRefusedWithAnExplanation() {
        readyScrcpy();
        readySystem();
        Guidance why;
        QVERIFY(!m_session->start(options(), &why));
        QVERIFY(!why.what.isEmpty());
        QVERIFY(!why.action.isEmpty());
        QCOMPARE(m_session->state(), WebcamSession::State::Idle);
        QVERIFY(m_session->blocker().has_value());
    }

    void beforeTheVideoDevicesAreScannedTheStartWaits() {
        connectPhone();
        readyScrcpy();
        QVERIFY(!m_monitor->probed());
        const auto blocker = m_session->blocker();
        QVERIFY(blocker.has_value());
        QVERIFY2(blocker->what.contains("still being checked"), qPrintable(blocker->what));
    }

    void aMissingModuleBlocksTheStartAndSaysHowToFixIt() {
        connectPhone();
        readyScrcpy();
        m_sys->installKernelWithoutModule();
        scan();
        const auto blocker = m_session->blocker();
        QVERIFY(blocker.has_value());
        QVERIFY2(blocker->what.contains("not installed"), qPrintable(blocker->what));
        Guidance why;
        QVERIFY(!m_session->start(options(), &why));
        QCOMPARE(why.what, blocker->what);
    }

    void anUnloadedModuleBlocksTheStart() {
        connectPhone();
        readyScrcpy();
        m_sys->installModule();
        scan();
        const auto blocker = m_session->blocker();
        QVERIFY(blocker.has_value());
        QVERIFY(blocker->what.contains("not loaded"));
    }

    void aScrcpyWithoutV4l2SupportBlocksTheStart() {
        // A scrcpy whose --help does not list --v4l2-sink.
        QVERIFY(writeScript(m_tmp->path() + "/scrcpy-novideo",
                            QByteArray(fakeScrcpyScript()).replace("--v4l2-sink", "--v4l2-gone")));
        connectPhone();
        m_env->configure(m_tmp->path(), m_tmp->path() + "/scrcpy-novideo");
        QTRY_COMPARE_WITH_TIMEOUT(m_env->state(), ScrcpyEnvironment::State::Ready, 8000);
        readySystem();
        const auto blocker = m_session->blocker();
        QVERIFY(blocker.has_value());
        QVERIFY2(blocker->what.contains("no virtual webcam"), qPrintable(blocker->what));
    }

    void aPhoneAndAModuleThatAreReadyLetTheStartThrough() {
        connectPhone();
        readyScrcpy();
        readySystem();
        QVERIFY(!m_session->blocker().has_value());
        QVERIFY(!webcamBlocker(*m_env, *m_devices, *m_monitor).has_value());
    }

    // ---- the device ------------------------------------------------------

    void aRealWebcamIsNeverWrittenTo() {
        connectPhone();
        readyScrcpy();
        readySystem();
        WebcamOptions o;
        o.videoDevice = m_sys->paths().devDir + "/video0"; // the integrated camera
        Guidance why;
        QVERIFY(!m_session->start(o, &why));
        QVERIFY2(why.what.contains("not a virtual camera"), qPrintable(why.what));
        QVERIFY(why.cause.contains("uvcvideo"));
        QVERIFY(scrcpyCalls().isEmpty()); // scrcpy was not even started
    }

    void aDeviceWhoseDriverIsUnknownCountsAsReal() {
        connectPhone();
        readyScrcpy();
        m_sys->installModule();
        m_sys->loadModule();
        m_sys->addDevice(10, "Scrism Camera", "v4l2 loopback");
        m_sys->addDevice(11, "Mystery", "v4l2 loopback");
        m_sys->makeUnaskable(11);
        // Rebuild the monitor: the query function was captured when it was made.
        m_session.reset();
        m_monitor = std::make_unique<V4l2Monitor>(m_sys->paths(), m_sys->query());
        m_session = std::make_unique<WebcamSession>(*m_env, *m_devices, *m_monitor);
        scan();
        WebcamOptions o;
        o.videoDevice = m_sys->paths().devDir + "/video11";
        Guidance why;
        QVERIFY(!m_session->start(o, &why));
        QVERIFY2(why.what.contains("not a virtual camera"), qPrintable(why.what));
        QVERIFY(why.cause.contains("could not be read"));
    }

    void aDeviceThatDoesNotExistIsRefused() {
        connectPhone();
        readyScrcpy();
        readySystem();
        WebcamOptions o;
        o.videoDevice = "/dev/video77";
        Guidance why;
        QVERIFY(!m_session->start(o, &why));
        QVERIFY(why.what.contains("does not exist"));
    }

    void noDeviceChosenIsRefused() {
        connectPhone();
        readyScrcpy();
        readySystem();
        Guidance why;
        QVERIFY(!m_session->start(WebcamOptions{}, &why));
        QVERIFY(why.what.contains("No virtual camera"));
    }

    void aNonsenseDevicePathNeverReachesScrcpy() {
        connectPhone();
        readyScrcpy();
        readySystem();
        WebcamOptions o;
        o.videoDevice = "/dev/video10 --evil";
        Guidance why;
        QVERIFY(!m_session->start(o, &why));
        QVERIFY(scrcpyCalls().isEmpty());
    }

    // ---- running ---------------------------------------------------------

    void theWebcamStartsWithTheChosenSettingsAndStopsOnRequest() {
        connectPhone();
        readyScrcpy();
        readySystem();
        QSignalSpy ended(m_session.get(), &WebcamSession::ended);
        QSignalSpy changes(m_session.get(), &WebcamSession::stateChanged);

        WebcamOptions o = options();
        o.facing = "front";
        o.size = "1920x1080";
        o.fps = 30;
        o.bitrateMbps = 16;
        o.orientation = "flip0";
        QVERIFY(m_session->start(o));
        QCOMPARE(m_session->state(), WebcamSession::State::Starting);
        QTRY_COMPARE_WITH_TIMEOUT(m_session->state(), WebcamSession::State::Running, 5000);
        QCOMPARE(m_session->serial(), QString("AAA"));
        QCOMPARE(m_session->videoDevice(), m_device);
        QVERIFY(m_session->active());

        const QString calls = scrcpyCalls();
        QVERIFY2(calls.contains("--serial=AAA"), qPrintable(calls));
        QVERIFY(calls.contains("--video-source=camera"));
        QVERIFY(calls.contains("--camera-facing=front"));
        QVERIFY(calls.contains("--camera-size=1920x1080"));
        QVERIFY(calls.contains("--camera-fps=30"));
        QVERIFY(calls.contains("--video-bit-rate=16M"));
        QVERIFY(calls.contains("--no-audio"));
        QVERIFY(calls.contains("--capture-orientation=flip0"));
        QVERIFY(calls.contains("--v4l2-sink=" + m_device));
        QVERIFY(calls.contains("--no-playback"));
        QVERIFY(!calls.contains("--window-title")); // no preview, no window

        m_session->stop();
        QTRY_COMPARE_WITH_TIMEOUT(m_session->state(), WebcamSession::State::Idle, 5000);
        QCOMPARE(ended.count(), 1);
        QCOMPARE(m_session->lastEnd().kind, WebcamSession::End::Stopped);
        QVERIFY(!m_session->lastEnd().isProblem());
        QVERIFY(changes.count() >= 3);
        QVERIFY(!m_session->active());
    }

    void aPreviewAddsTheWindowTitleAndKeepsTheWindow() {
        connectPhone();
        readyScrcpy();
        readySystem();
        WebcamOptions o = options();
        o.preview = true;
        QVERIFY(m_session->start(o));
        QTRY_COMPARE_WITH_TIMEOUT(m_session->state(), WebcamSession::State::Running, 5000);
        const QString calls = scrcpyCalls();
        QVERIFY(calls.contains("--window-title=Scrism Webcam - "));
        QVERIFY(!calls.contains("--no-playback"));
        QVERIFY(calls.contains("--v4l2-sink=" + m_device));
    }

    void theSelectedPhoneIsUsedUnlessOneIsGiven() {
        connectPhone();
        readyScrcpy();
        readySystem();
        QVERIFY(m_session->start(options()));
        QTRY_COMPARE_WITH_TIMEOUT(m_session->state(), WebcamSession::State::Running, 5000);
        QVERIFY(scrcpyCalls().contains("--serial=AAA"));
    }

    void aSecondStartWhileRunningIsRefused() {
        connectPhone();
        readyScrcpy();
        readySystem();
        QVERIFY(m_session->start(options()));
        QTRY_COMPARE_WITH_TIMEOUT(m_session->state(), WebcamSession::State::Running, 5000);
        Guidance why;
        QVERIFY(!m_session->start(options(), &why));
        QVERIFY(why.what.contains("already running"));
    }

    void restartStartsAgainWithTheNewOptions() {
        connectPhone();
        readyScrcpy();
        readySystem();
        QVERIFY(m_session->start(options()));
        QTRY_COMPARE_WITH_TIMEOUT(m_session->state(), WebcamSession::State::Running, 5000);

        WebcamOptions again = options();
        again.facing = "front";
        m_session->restart(again);
        QTRY_VERIFY_WITH_TIMEOUT(scrcpyCalls().count("--v4l2-sink=") == 2, 8000);
        QTRY_COMPARE_WITH_TIMEOUT(m_session->state(), WebcamSession::State::Running, 5000);
        const QStringList lines = scrcpyCalls().trimmed().split('\n');
        QCOMPARE(lines.size(), 2);
        QVERIFY(lines.at(0).contains("--camera-facing=back"));
        QVERIFY(lines.at(1).contains("--camera-facing=front"));
    }

    void restartWhileStoppedJustStarts() {
        connectPhone();
        readyScrcpy();
        readySystem();
        m_session->restart(options());
        QTRY_COMPARE_WITH_TIMEOUT(m_session->state(), WebcamSession::State::Running, 5000);
    }

    // ---- ending ----------------------------------------------------------

    void aBusyVideoDeviceIsExplainedWithTheLastOutput() {
        qputenv("FAKE_SCRCPY_MODE", "v4lbusy");
        connectPhone();
        readyScrcpy();
        readySystem();
        QSignalSpy ended(m_session.get(), &WebcamSession::ended);
        QVERIFY(m_session->start(options()));
        QTRY_COMPARE_WITH_TIMEOUT(ended.count(), 1, 5000);
        const WebcamSession::Ended e = m_session->lastEnd();
        QCOMPARE(e.kind, WebcamSession::End::Failed);
        QVERIFY(e.isProblem());
        QVERIFY2(e.guidance.what.contains("already in use"), qPrintable(e.guidance.what));
        QVERIFY(!e.lastLines.isEmpty());
        QCOMPARE(m_session->state(), WebcamSession::State::Idle);
    }

    void aDeviceWithoutPermissionAtStartIsExplained() {
        qputenv("FAKE_SCRCPY_MODE", "v4ldenied");
        connectPhone();
        readyScrcpy();
        readySystem();
        QSignalSpy ended(m_session.get(), &WebcamSession::ended);
        QVERIFY(m_session->start(options()));
        QTRY_COMPARE_WITH_TIMEOUT(ended.count(), 1, 5000);
        QVERIFY(m_session->lastEnd().guidance.what.contains("may not write"));
        QVERIFY(m_session->lastEnd().guidance.action.contains("usermod"));
    }

    void aFailingScrcpyIsExplained() {
        qputenv("FAKE_SCRCPY_MODE", "fail");
        connectPhone();
        readyScrcpy();
        readySystem();
        QSignalSpy ended(m_session.get(), &WebcamSession::ended);
        QVERIFY(m_session->start(options()));
        QTRY_COMPARE_WITH_TIMEOUT(ended.count(), 1, 5000);
        QCOMPARE(m_session->lastEnd().kind, WebcamSession::End::Failed);
        QVERIFY(m_session->lastEnd().guidance.what.contains("connect"));
    }

    void aCrashIsExplained() {
        qputenv("FAKE_SCRCPY_MODE", "crash");
        connectPhone();
        readyScrcpy();
        readySystem();
        QSignalSpy ended(m_session.get(), &WebcamSession::ended);
        QVERIFY(m_session->start(options()));
        QTRY_COMPARE_WITH_TIMEOUT(ended.count(), 1, 5000);
        QCOMPARE(m_session->lastEnd().kind, WebcamSession::End::Failed);
        QVERIFY(m_session->lastEnd().guidance.what.contains("crashed"));
    }

    void unpluggingThePhoneStopsTheWebcam() {
        connectPhone();
        readyScrcpy();
        readySystem();
        QSignalSpy ended(m_session.get(), &WebcamSession::ended);
        QVERIFY(m_session->start(options()));
        QTRY_COMPARE_WITH_TIMEOUT(m_session->state(), WebcamSession::State::Running, 5000);
        m_server->push(QString()); // the phone is unplugged
        QTRY_COMPARE_WITH_TIMEOUT(ended.count(), 1, 8000);
        QCOMPARE(m_session->lastEnd().kind, WebcamSession::End::DeviceLost);
        QVERIFY(!m_session->lastEnd().guidance.action.isEmpty());
        QCOMPARE(m_session->state(), WebcamSession::State::Idle);
    }

    void scrcpyEndingByItselfIsNotAnError() {
        qputenv("FAKE_SCRCPY_MODE", "quit");
        connectPhone();
        readyScrcpy();
        readySystem();
        QVERIFY(m_session->start(options()));
        QTRY_COMPARE_WITH_TIMEOUT(m_session->state(), WebcamSession::State::Idle, 5000);
        QCOMPARE(m_session->lastEnd().kind, WebcamSession::End::Closed);
        QVERIFY(!m_session->lastEnd().isProblem());
    }

    void shutdownLeavesNoProcessBehind() {
        qputenv("FAKE_SCRCPY_MODE", "ignoreterm");
        connectPhone();
        readyScrcpy();
        readySystem();
        QVERIFY(m_session->start(options()));
        QTRY_COMPARE_WITH_TIMEOUT(m_session->state(), WebcamSession::State::Running, 8000);
        m_session->shutdown();
        QCOMPARE(m_session->state(), WebcamSession::State::Idle);
    }

    // ---- independence ----------------------------------------------------

    void theWebcamAndCameraMirroringAreSeparateSessions() {
        // They are separate processes with separate state; the page keeps them from
        // asking the phone camera for the same picture, the sessions do not interfere.
        connectPhone();
        readyScrcpy();
        readySystem();
        CameraSession camera(*m_env, *m_devices);
        QVERIFY(m_session->start(options()));
        QTRY_COMPARE_WITH_TIMEOUT(m_session->state(), WebcamSession::State::Running, 5000);
        QCOMPARE(camera.state(), CameraSession::State::Idle);
        m_session->stop();
        QTRY_COMPARE_WITH_TIMEOUT(m_session->state(), WebcamSession::State::Idle, 5000);
        QVERIFY(camera.start(CameraOptions{}));
        QTRY_COMPARE_WITH_TIMEOUT(camera.state(), CameraSession::State::Running, 5000);
        QCOMPARE(m_session->state(), WebcamSession::State::Idle);
        camera.stop();
        QTRY_COMPARE_WITH_TIMEOUT(camera.state(), CameraSession::State::Idle, 5000);
    }
};

QTEST_MAIN(TestWebcamSession)
#include "tst_webcamsession.moc"
