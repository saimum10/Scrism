#include "FakeAdbProgram.h"
#include "FakeAdbServer.h"
#include "FakeScrcpyProgram.h"
#include "FakeV4l2System.h"
#include "adb/AdbClient.h"
#include "adb/DeviceManager.h"
#include "core/SettingsStore.h"
#include "scrcpy/CameraLister.h"
#include "scrcpy/CameraSession.h"
#include "scrcpy/ScrcpyEnvironment.h"
#include "scrcpy/WebcamSession.h"
#include "ui/pages/WebcamPage.h"
#include "ui/widgets/NoticeBox.h"
#include "ui/widgets/StatusBadge.h"
#include "v4l2/V4l2ModuleLoader.h"
#include "v4l2/V4l2Monitor.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalSpy>
#include <QStandardItemModel>
#include <QTemporaryDir>
#include <QtTest>
#include <memory>

using namespace scrism;

namespace {
const QString kPhone = "AAA\tdevice usb:1-2 product:panther model:Pixel_7 transport_id:1\n";
} // namespace

class TestWebcamPage : public QObject {
    Q_OBJECT
private:
    std::unique_ptr<QTemporaryDir> m_tmp;
    std::unique_ptr<FakeAdbServer> m_server;
    std::unique_ptr<AdbClient> m_client;
    std::unique_ptr<DeviceManager> m_devices;
    std::unique_ptr<ScrcpyEnvironment> m_env;
    std::unique_ptr<SettingsStore> m_store;
    std::unique_ptr<FakeV4l2System> m_sys;
    std::unique_ptr<V4l2Monitor> m_monitor;
    std::unique_ptr<V4l2ModuleLoader> m_loader;
    std::unique_ptr<WebcamSession> m_session;
    std::unique_ptr<CameraSession> m_camera;
    std::unique_ptr<CameraLister> m_lister;
    std::unique_ptr<WebcamPage> m_page;
    QString m_scrcpyLog;

    static QString readFile(const QString& path) {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
    }

    template <class T>
    T* child(const char* name) const {
        T* w = m_page->findChild<T*>(name);
        if (!w) {
            qWarning("missing widget %s", name);
        }
        return w;
    }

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

    void readySystem() {
        m_sys->installModule();
        m_sys->loadModule();
        m_sys->addDevice(0, "Integrated Camera", "uvcvideo");
        m_sys->addDevice(10, "Scrism Camera", "v4l2 loopback");
        scan();
    }

private slots:
    void initTestCase() {
        qRegisterMetaType<scrism::DeviceManager::Operation>();
        qRegisterMetaType<scrism::WebcamSession::Ended>();
        qRegisterMetaType<scrism::CameraSession::Ended>();
        qRegisterMetaType<scrism::AppSettings>();
    }

    void init() {
        m_tmp = std::make_unique<QTemporaryDir>();
        QVERIFY(m_tmp->isValid());
        QVERIFY(writeFakeAdb(m_tmp->path() + "/adb"));
        QVERIFY(writeFakeScrcpy(m_tmp->path() + "/scrcpy"));
        qputenv("FAKE_ADB_LOG", (m_tmp->path() + "/adb.log").toUtf8());
        m_scrcpyLog = m_tmp->path() + "/scrcpy.log";
        qputenv("FAKE_SCRCPY_LOG", m_scrcpyLog.toUtf8());
        qputenv("FAKE_SCRCPY_LIST_LOG", (m_tmp->path() + "/list.log").toUtf8());
        qputenv("FAKE_SCRCPY_MODE", "run");

        m_server = std::make_unique<FakeAdbServer>();
        QVERIFY(m_server->listen());
        m_client = std::make_unique<AdbClient>();
        m_devices = std::make_unique<DeviceManager>(*m_client);
        m_env = std::make_unique<ScrcpyEnvironment>(*m_client);
        m_store = std::make_unique<SettingsStore>(m_tmp->path() + "/config.ini");
        m_store->load();
        m_sys = std::make_unique<FakeV4l2System>();
        m_monitor = std::make_unique<V4l2Monitor>(m_sys->paths(), m_sys->query());
        m_loader = std::make_unique<V4l2ModuleLoader>();
        m_loader->setProgram(m_tmp->path() + "/pkexec");
        m_session = std::make_unique<WebcamSession>(*m_env, *m_devices, *m_monitor);
        m_camera = std::make_unique<CameraSession>(*m_env, *m_devices);
        m_lister = std::make_unique<CameraLister>(*m_env, *m_devices);
        m_page = std::make_unique<WebcamPage>(*m_session, *m_camera, *m_lister, *m_monitor,
                                              *m_loader, *m_env, *m_devices, *m_store);
    }

    void cleanup() {
        m_page.reset();
        m_lister.reset();
        m_camera.reset();
        m_session.reset();
        m_loader.reset();
        m_monitor.reset();
        m_sys.reset();
        m_store.reset();
        m_env.reset();
        m_devices.reset();
        m_client.reset();
        m_server.reset();
        m_tmp.reset();
        qunsetenv("FAKE_SCRCPY_MODE");
        qunsetenv("FAKE_SCRCPY_LIST_LOG");
    }

    // ---- the page --------------------------------------------------------

    void thePageIsActiveNotAGreyedOutPlaceholder() {
        QVERIFY(m_page->isEnabled());
        for (auto* l : m_page->findChildren<QLabel*>()) {
            QVERIFY2(!l->text().contains("not active in this build"), qPrintable(l->text()));
        }
        for (const char* name : {"WebcamStart", "WebcamStop", "WebcamRestart", "WebcamRefresh",
                                 "WebcamDetect", "WebcamLoad", "WebcamCopy"}) {
            QVERIFY2(child<QPushButton>(name), name);
        }
        QVERIFY(child<QComboBox>("WebcamDevice"));
        QVERIFY(child<NoticeBox>("WebcamModuleBox"));
    }

    void nothingCanStartWithoutAPhoneAndTheButtonsSayWhy() {
        readyScrcpy();
        readySystem();
        QVERIFY(!child<QPushButton>("WebcamStart")->isEnabled());
        QVERIFY(!child<QPushButton>("WebcamStop")->isEnabled());
        QVERIFY(!child<QPushButton>("WebcamRestart")->isEnabled());
    }

    // ---- the module ------------------------------------------------------

    void whileTheDevicesAreBeingReadTheBoxSaysSo() {
        QVERIFY(!child<NoticeBox>("WebcamModuleBox")->isHidden());
        QVERIFY(child<NoticeBox>("WebcamModuleBox")->text().contains("Looking"));
        QVERIFY(child<QPushButton>("WebcamLoad")->isHidden());
    }

    void aMissingModuleShowsHowToInstallIt() {
        m_sys->installKernelWithoutModule();
        scan();
        const QString text = child<NoticeBox>("WebcamModuleBox")->text();
        QVERIFY2(text.contains("not installed"), qPrintable(text));
        QVERIFY(child<QPushButton>("WebcamLoad")->isHidden());
        // A command to copy, when this distribution is known; always a note otherwise.
        const bool haveCommand = !child<QLineEdit>("WebcamCommand")->isHidden();
        QCOMPARE(!child<QPushButton>("WebcamCopy")->isHidden(), haveCommand);
        if (haveCommand) {
            QVERIFY(!child<QLineEdit>("WebcamCommand")->text().isEmpty());
        }
        QVERIFY(!child<QPushButton>("WebcamStart")->isEnabled());
    }

    void anUnloadedModuleOffersLoadingItWithTheCommandToCopy() {
        m_sys->installModule();
        scan();
        QVERIFY(!child<QPushButton>("WebcamLoad")->isHidden());
        QVERIFY(child<QPushButton>("WebcamLoad")->isEnabled() == m_loader->available());
        QVERIFY(!child<QLineEdit>("WebcamCommand")->isHidden());
        QVERIFY(child<QLineEdit>("WebcamCommand")->text().startsWith("pkexec modprobe v4l2loopback"));
        QVERIFY(child<QLineEdit>("WebcamCommand")->text().contains("video_nr=10"));
    }

    void loadingAsksFirstAndNothingRunsWhenTheAnswerIsNo() {
        QVERIFY(writeScript(m_tmp->path() + "/pkexec",
                            "#!/bin/sh\necho \"$@\" >> \"" + m_tmp->path().toUtf8() + "/pkexec.log\"\nexit 0\n"));
        m_sys->installModule();
        scan();
        QStringList asked;
        m_page->setConfirmHandler([&asked](const QString& command) {
            asked << command;
            return false;
        });
        child<QPushButton>("WebcamLoad")->click();
        QCOMPARE(asked.size(), 1);
        QVERIFY(asked.first().contains("modprobe"));
        QVERIFY(asked.first().contains("exclusive_caps=1"));
        QVERIFY(!m_loader->busy());
        QVERIFY(!QFile::exists(m_tmp->path() + "/pkexec.log"));
    }

    void loadingWithAYesRunsPkexecAndTheDevicesAreReadAgain() {
        QVERIFY(writeScript(m_tmp->path() + "/pkexec",
                            "#!/bin/sh\necho \"$@\" >> \"" + m_tmp->path().toUtf8() + "/pkexec.log\"\nexit 0\n"));
        m_sys->installModule();
        scan();
        QSignalSpy finished(m_loader.get(), &V4l2ModuleLoader::finished);
        QSignalSpy changed(m_monitor.get(), &V4l2Monitor::changed);
        m_page->setConfirmHandler([](const QString&) { return true; });
        child<QPushButton>("WebcamLoad")->click();
        QVERIFY(m_loader->busy());
        QVERIFY(child<NoticeBox>("WebcamModuleBox")->text().contains("password"));
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(changed.count() >= 1, 5000); // looked again afterwards
        const QString log = readFile(m_tmp->path() + "/pkexec.log");
        QVERIFY2(log.contains("modprobe v4l2loopback"), qPrintable(log));
        QVERIFY(log.contains("video_nr=10"));
    }

    void aRefusedLoadIsExplainedOnThePage() {
        QVERIFY(writeScript(m_tmp->path() + "/pkexec",
                            "#!/bin/sh\necho \"modprobe: ERROR: could not insert 'v4l2loopback': "
                            "Key was rejected by service\"\nexit 1\n"));
        m_sys->installModule();
        m_sys->setSecureBoot(true);
        scan();
        QSignalSpy finished(m_loader.get(), &V4l2ModuleLoader::finished);
        m_page->setConfirmHandler([](const QString&) { return true; });
        child<QPushButton>("WebcamLoad")->click();
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 5000);
        const QString text = child<NoticeBox>("WebcamModuleBox")->text();
        QVERIFY2(text.contains("Secure Boot"), qPrintable(text));
    }

    void aDismissedPasswordDialogIsOnlyAWarning() {
        QVERIFY(writeScript(m_tmp->path() + "/pkexec", "#!/bin/sh\nexit 126\n"));
        m_sys->installModule();
        scan();
        QSignalSpy finished(m_loader.get(), &V4l2ModuleLoader::finished);
        m_page->setConfirmHandler([](const QString&) { return true; });
        child<QPushButton>("WebcamLoad")->click();
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 5000);
        QVERIFY(child<NoticeBox>("WebcamModuleBox")->text().contains("permission"));
        QVERIFY(!child<QPushButton>("WebcamLoad")->isHidden()); // can try again
    }

    // ---- the virtual camera list ------------------------------------------

    void onlyVirtualCamerasCanBeChosen() {
        readySystem();
        auto* box = child<QComboBox>("WebcamDevice");
        QCOMPARE(box->count(), 2);
        auto* model = qobject_cast<QStandardItemModel*>(box->model());
        QVERIFY(model);
        QVERIFY(!model->item(0)->isEnabled()); // the integrated camera
        QVERIFY(box->itemText(0).contains("not a virtual camera"));
        QVERIFY(model->item(1)->isEnabled());
        QCOMPARE(box->currentData().toString(), m_sys->paths().devDir + "/video10");
        QVERIFY(child<NoticeBox>("WebcamModuleBox")->text().contains("1 virtual camera"));
    }

    void withoutVideoDevicesTheListSaysSo() {
        scan(); // nothing installed at all
        auto* box = child<QComboBox>("WebcamDevice");
        QCOMPARE(box->count(), 1);
        QVERIFY(box->currentData().toString().isEmpty());
    }

    void theDeviceUsedLastTimeIsChosenAgain() {
        m_sys->installModule();
        m_sys->loadModule();
        m_sys->addDevice(10, "Scrism Camera", "v4l2 loopback");
        m_sys->addDevice(11, "Other", "v4l2 loopback");
        m_store->saveLastWebcamDevice(m_sys->paths().devDir + "/video11");
        scan();
        QCOMPARE(child<QComboBox>("WebcamDevice")->currentData().toString(),
                 m_sys->paths().devDir + "/video11");
    }

    void aRememberedDeviceThatIsGoneFallsBackToTheFirstUsableOne() {
        m_sys->installModule();
        m_sys->loadModule();
        m_sys->addDevice(10, "Scrism Camera", "v4l2 loopback");
        m_store->saveLastWebcamDevice(m_sys->paths().devDir + "/video11"); // not there
        scan();
        QCOMPARE(child<QComboBox>("WebcamDevice")->currentData().toString(),
                 m_sys->paths().devDir + "/video10");
    }

    // ---- starting ---------------------------------------------------------

    void startingStreamsToTheChosenCameraAndStopEndsIt() {
        connectPhone();
        readyScrcpy();
        readySystem();
        auto* start = child<QPushButton>("WebcamStart");
        QTRY_VERIFY_WITH_TIMEOUT(start->isEnabled(), 5000);

        start->click();
        QTRY_COMPARE_WITH_TIMEOUT(m_session->state(), WebcamSession::State::Running, 5000);
        const QString calls = readFile(m_scrcpyLog);
        QVERIFY2(calls.contains("--v4l2-sink=" + m_sys->paths().devDir + "/video10"),
                 qPrintable(calls));
        QVERIFY(calls.contains("--no-playback")); // preview is off by default
        QVERIFY(!start->isEnabled());
        QVERIFY(child<QPushButton>("WebcamStop")->isEnabled());
        QVERIFY(child<QPushButton>("WebcamRestart")->isEnabled());

        child<QPushButton>("WebcamStop")->click();
        QTRY_COMPARE_WITH_TIMEOUT(m_session->state(), WebcamSession::State::Idle, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(start->isEnabled(), 5000);
    }

    void thePreviewCheckboxKeepsTheWindow() {
        connectPhone();
        readyScrcpy();
        readySystem();
        QTRY_VERIFY_WITH_TIMEOUT(child<QPushButton>("WebcamStart")->isEnabled(), 5000);
        child<QCheckBox>("WebcamPreview")->setChecked(true);
        QVERIFY(m_page->currentOptions().preview);
        child<QPushButton>("WebcamStart")->click();
        QTRY_COMPARE_WITH_TIMEOUT(m_session->state(), WebcamSession::State::Running, 5000);
        QVERIFY(!readFile(m_scrcpyLog).contains("--no-playback"));
    }

    void theOptionsFollowThePage() {
        readySystem();
        const WebcamOptions o = m_page->currentOptions();
        QCOMPARE(o.videoDevice, m_sys->paths().devDir + "/video10");
        QCOMPARE(o.facing, QString("back")); // the default of the settings
        QVERIFY(o.size.isEmpty());
        QCOMPARE(o.maxSize, 0);
        QCOMPARE(o.fps, 0);
        QCOMPARE(o.bitrateMbps, m_store->settings().bitrateMbps);
        QVERIFY(o.orientation.isEmpty());
        QVERIFY(!o.preview);
    }

    void cameraMirroringInUseKeepsTheWebcamFromStarting() {
        connectPhone();
        readyScrcpy();
        readySystem();
        QTRY_VERIFY_WITH_TIMEOUT(child<QPushButton>("WebcamStart")->isEnabled(), 5000);
        QVERIFY(m_camera->start(CameraOptions{}));
        QTRY_COMPARE_WITH_TIMEOUT(m_camera->state(), CameraSession::State::Running, 5000);
        QVERIFY(!child<QPushButton>("WebcamStart")->isEnabled());
        bool explained = false;
        for (auto* l : m_page->findChildren<QLabel*>()) {
            explained = explained || l->text().contains("Camera mirroring is using the phone camera");
        }
        QVERIFY(explained);
        m_camera->stop();
        QTRY_COMPARE_WITH_TIMEOUT(m_camera->state(), CameraSession::State::Idle, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(child<QPushButton>("WebcamStart")->isEnabled(), 5000);
    }

    void aFailedStartIsExplainedInTheBannerWithTheLastOutput() {
        qputenv("FAKE_SCRCPY_MODE", "v4lbusy");
        connectPhone();
        readyScrcpy();
        readySystem();
        QTRY_VERIFY_WITH_TIMEOUT(child<QPushButton>("WebcamStart")->isEnabled(), 5000);
        child<QPushButton>("WebcamStart")->click();
        QTRY_COMPARE_WITH_TIMEOUT(m_session->lastEnd().kind, WebcamSession::End::Failed, 5000);
        QVERIFY2(m_page->noticeText().contains("already in use"), qPrintable(m_page->noticeText()));
        QVERIFY(!m_page->findChild<QPlainTextEdit*>("LogView")->isHidden() ||
                !m_page->findChild<QPlainTextEdit*>("LogView")->toPlainText().isEmpty());
    }

    void showingThePageScansTheVideoDevices() {
        QVERIFY(!m_monitor->probed());
        m_page->show();
        QTRY_VERIFY_WITH_TIMEOUT(m_monitor->probed(), 5000);
    }

    void refreshReadsTheDevicesAgain() {
        scan();
        QCOMPARE(child<QComboBox>("WebcamDevice")->count(), 1);
        m_sys->installModule();
        m_sys->loadModule();
        m_sys->addDevice(10, "Scrism Camera", "v4l2 loopback");
        child<QPushButton>("WebcamRefresh")->click();
        QTRY_COMPARE_WITH_TIMEOUT(child<QComboBox>("WebcamDevice")->count(), 1, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(child<QComboBox>("WebcamDevice")->currentData().toString().endsWith("/video10"), 5000);
    }
};

QTEST_MAIN(TestWebcamPage)
#include "tst_webcampage.moc"
