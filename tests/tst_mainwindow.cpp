#include "FakeAdbProgram.h"
#include "FakeAdbServer.h"
#include "adb/AdbClient.h"
#include "adb/ConnectionService.h"
#include "adb/DeviceManager.h"
#include "core/AppPaths.h"
#include "core/Logger.h"
#include "core/SettingsStore.h"
#include "ui/Icons.h"
#include "ui/MainWindow.h"
#include "ui/Sidebar.h"
#include "scrcpy/CameraLister.h"
#include "scrcpy/CameraSession.h"
#include "scrcpy/ScreenSession.h"
#include "scrcpy/WebcamSession.h"
#include "ui/pages/WebcamPage.h"
#include "v4l2/V4l2Monitor.h"
#include "ui/Theme.h"
#include "ui/pages/ConnectionPage.h"
#include "ui/pages/SectionPage.h"
#include "ui/widgets/NoticeBox.h"
#include "ui/widgets/DeviceList.h"

#include <QApplication>
#include <QComboBox>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QSpinBox>
#include <QCheckBox>
#include <QStatusBar>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QListWidget>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QtTest>

using namespace scrism;

class TestMainWindow : public QObject {
    Q_OBJECT
private slots:
    void navigationReachesEveryPage() {
        QTemporaryDir tmp;
        const AppPaths paths = AppPaths::resolve(tmp.path() + "/bin");
        Logger logger;
        SettingsStore store(paths.configFile);
        store.load();
        Theme theme(*qApp);
        theme.setMode(ThemeMode::Light);
        AdbClient adb;
        DeviceManager devices(adb);
        MainWindow w(paths, store, logger, theme, devices);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));

        QCOMPARE(w.pages()->count(), int(MainWindow::PageCount));
        QCOMPARE(w.sidebar()->count(), int(MainWindow::PageCount));

        const auto buttons = w.sidebar()->findChildren<QPushButton*>("NavButton");
        QCOMPARE(buttons.size(), int(MainWindow::PageCount));
        for (int i = 0; i < buttons.size(); ++i) {
            QTest::mouseClick(buttons[i], Qt::LeftButton);
            QCOMPARE(w.pages()->currentIndex(), i);
            QCOMPARE(w.sidebar()->currentIndex(), i);
            QVERIFY(w.pages()->currentWidget()->isVisible());
        }

        // Keyboard shortcuts go through the same path.
        w.showPage(MainWindow::PageDashboard);
        QTest::keyClick(&w, Qt::Key_3, Qt::ControlModifier);
        QCOMPARE(w.currentPage(), int(MainWindow::PageCamera));
    }

    void settingsPageSavesToConfigFile() {
        QTemporaryDir tmp;
        const AppPaths paths = AppPaths::resolve(tmp.path() + "/bin");
        Logger logger;
        SettingsStore store(paths.configFile);
        store.load();
        Theme theme(*qApp);
        theme.setMode(store.settings().theme);
        AdbClient adb;
        DeviceManager devices(adb);
        MainWindow w(paths, store, logger, theme, devices);
        w.show();
        w.showPage(MainWindow::PageSettings);

        QWidget* page = w.pages()->widget(MainWindow::PageSettings);
        QPushButton* save = nullptr;
        for (auto* b : page->findChildren<QPushButton*>()) {
            if (b->text() == "Save") {
                save = b;
            }
        }
        QVERIFY(save);
        QVERIFY(!save->isEnabled()); // nothing changed yet

        auto combos = page->findChildren<QComboBox*>();
        QVERIFY(!combos.isEmpty());
        QComboBox* themeBox = combos.first();
        QCOMPARE(themeBox->currentText(), QStringLiteral("Dark")); // dark is the default
        themeBox->setCurrentIndex(themeBox->findText("Light"));
        QVERIFY(save->isEnabled());

        QTest::mouseClick(save, Qt::LeftButton);
        QVERIFY(!save->isEnabled());
        QCOMPARE(store.settings().theme, ThemeMode::Light);
        QVERIFY(!theme.isDark());

        QFile f(paths.configFile);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QVERIFY(f.readAll().contains("theme=light"));
    }


    void settingsPageSavesAdbOptions() {
        QTemporaryDir tmp;
        const AppPaths paths = AppPaths::resolve(tmp.path() + "/bin");
        Logger logger;
        SettingsStore store(paths.configFile);
        store.load();
        Theme theme(*qApp);
        AdbClient adb;
        DeviceManager devices(adb);
        MainWindow w(paths, store, logger, theme, devices);
        w.show();
        QWidget* page = w.pages()->widget(MainWindow::PageSettings);

        QCheckBox* system = nullptr;
        for (auto* c : page->findChildren<QCheckBox*>()) {
            if (c->text() == "Use the system ADB server") {
                system = c;
            }
        }
        QVERIFY(system);
        auto* port = page->findChild<QSpinBox*>();
        QVERIFY(port);
        QVERIFY(port->isEnabled());
        auto* path = page->findChild<QLineEdit*>();
        QVERIFY(path);

        port->setValue(5100);
        path->setText("  /opt/adb  ");
        system->setChecked(true);
        QVERIFY(!port->isEnabled()); // the port only matters for Scrism's own server

        QPushButton* save = nullptr;
        for (auto* b : page->findChildren<QPushButton*>()) {
            if (b->text() == "Save") {
                save = b;
            }
        }
        QVERIFY(save && save->isEnabled());
        QTest::mouseClick(save, Qt::LeftButton);
        QVERIFY(!save->isEnabled()); // trimmed value equals the stored one: not dirty
        QCOMPARE(store.settings().adbServerPort, 5100);
        QCOMPARE(store.settings().adbPath, QString("/opt/adb"));
        QVERIFY(store.settings().adbUseSystemServer);
        QFile f(paths.configFile);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray text = f.readAll();
        QVERIFY(text.contains("server_port=5100"));
        QVERIFY(text.contains("use_system_server=true"));
    }

    void devicesShowUpOnDashboardAndConnectionPage() {
        QTemporaryDir tmp;
        QVERIFY(writeFakeAdb(tmp.path() + "/adb"));
        qputenv("FAKE_ADB_LOG", (tmp.path() + "/calls.log").toUtf8());
        FakeAdbServer server;
        QVERIFY(server.listen());

        const AppPaths paths = AppPaths::resolve(tmp.path() + "/bin");
        Logger logger;
        SettingsStore store(paths.configFile);
        store.load();
        Theme theme(*qApp);
        AdbClient adb;
        DeviceManager devices(adb);
        AdbConfig cfg;
        cfg.adbPath = tmp.path() + "/adb";
        cfg.source = AdbSource::Custom;
        cfg.serverPort = server.port();
        cfg.androidHome = tmp.path() + "/android";
        devices.setConfig(cfg);
        MainWindow w(paths, store, logger, theme, devices);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QVERIFY(w.statusBar()->findChild<QLabel*>());

        devices.start();
        QTRY_COMPARE_WITH_TIMEOUT(devices.serverState(), DeviceManager::ServerState::Running,
                                  8000);
        server.push("AAA\tdevice usb:1-2 product:p model:Pixel_7 transport_id:1\n"
                    "BBB\tunauthorized usb:1-3 transport_id:2\n");

        auto* dashboardList =
            w.pages()->widget(MainWindow::PageDashboard)->findChild<DeviceList*>();
        auto* connectionList =
            w.pages()->widget(MainWindow::PageConnection)->findChild<DeviceList*>();
        QVERIFY(dashboardList && connectionList);
        QTRY_COMPARE(dashboardList->count(), 2);
        QCOMPARE(connectionList->count(), 2);
        QVERIFY(dashboardList->item(1)->text().contains("Not authorized"));
        QVERIFY(dashboardList->item(0)->text().contains("USB"));
        QVERIFY(!dashboardList->item(1)->toolTip().isEmpty()); // guidance for the problem

        // Choosing a device in one list selects it in the other and in the status bar.
        w.showPage(MainWindow::PageConnection);
        connectionList->setCurrentRow(0);
        QCOMPARE(devices.selectedSerial(), QString("AAA"));
        QCOMPARE(dashboardList->currentSerial(), QString("AAA"));
        QTRY_VERIFY(w.statusBar()->findChildren<QLabel*>().last()->text().contains("Ready"));

        // A USB device cannot be disconnected from here; reconnect works.
        QPushButton* disconnectButton = nullptr;
        QPushButton* reconnectButton = nullptr;
        auto* usbTab = w.pages()->widget(MainWindow::PageConnection);
        for (auto* b : usbTab->findChildren<QPushButton*>()) {
            if (b->text() == "Disconnect" && b->isEnabled() == false && !disconnectButton &&
                b->isVisibleTo(usbTab)) {
                disconnectButton = b;
            }
            if (b->text() == "Reconnect" && b->isEnabled()) {
                reconnectButton = b;
            }
        }
        QVERIFY(disconnectButton);
        QVERIFY(reconnectButton);
        QTest::mouseClick(reconnectButton, Qt::LeftButton);
        QTRY_VERIFY(w.statusBar()->currentMessage().contains("Reconnect requested"));

        // Selecting the unauthorized device shows its three-line guidance.
        connectionList->setCurrentRow(1);
        QCOMPARE(devices.selectedSerial(), QString("BBB"));
        bool guidanceShown = false;
        for (auto* l : usbTab->findChildren<QLabel*>()) {
            if (l->isVisibleTo(usbTab) && l->text().contains("Allow USB debugging")) {
                guidanceShown = true;
            }
        }
        QVERIFY(guidanceShown);

        // Unplugging shows up in the list at once.
        server.push("BBB\tunauthorized usb:1-3 transport_id:2\n");
        QTRY_COMPARE(dashboardList->count(), 1);
        devices.stop();
    }

    void missingAdbShowsABannerAndAnEmptyListText() {
        QTemporaryDir tmp;
        const AppPaths paths = AppPaths::resolve(tmp.path() + "/bin");
        Logger logger;
        SettingsStore store(paths.configFile);
        store.load();
        Theme theme(*qApp);
        AdbClient adb;
        DeviceManager devices(adb);
        devices.setConfig(AdbConfig{});
        MainWindow w(paths, store, logger, theme, devices);
        w.show();
        devices.start();

        auto* dashboard =
            qobject_cast<SectionPage*>(w.pages()->widget(MainWindow::PageDashboard));
        auto* connection =
            qobject_cast<SectionPage*>(w.pages()->widget(MainWindow::PageConnection));
        QVERIFY(dashboard->noticeText().contains("adb was not found"));
        QVERIFY(connection->noticeText().contains("adb was not found"));
        auto* list = dashboard->findChild<DeviceList*>();
        QCOMPARE(list->count(), 0);
        QCOMPARE(list->emptyText(), QString("ADB is not available."));
    }


    void applicationIconHasEverySizeAndIsUsed() {
        const QIcon icon = icons::appIcon();
        QVERIFY(!icon.isNull());
        const QList<QSize> sizes = icon.availableSizes();
        for (int s : {16, 22, 24, 32, 48, 64, 96, 128, 192, 256, 512}) {
            QVERIFY2(sizes.contains(QSize(s, s)), qPrintable(QString::number(s)));
        }
        // The icon has a transparent corner (rounded tile) and an opaque middle.
        const QImage big = icon.pixmap(QSize(256, 256)).toImage();
        QCOMPARE(big.size(), QSize(256, 256));
        QCOMPARE(qAlpha(big.pixel(0, 0)), 0);
        QCOMPARE(qAlpha(big.pixel(128, 128)), 255);

        QTemporaryDir tmp;
        const AppPaths paths = AppPaths::resolve(tmp.path() + "/bin");
        Logger logger;
        SettingsStore store(paths.configFile);
        store.load();
        Theme theme(*qApp);
        AdbClient adb;
        DeviceManager devices(adb);
        MainWindow w(paths, store, logger, theme, devices);
        QVERIFY(!w.windowIcon().isNull());
        auto* logo = w.sidebar()->findChild<QLabel*>("AppLogo");
        QVERIFY(logo);
        QVERIFY(!logo->pixmap().isNull());
    }

    void logPageShowsNewEntries() {
        QTemporaryDir tmp;
        const AppPaths paths = AppPaths::resolve(tmp.path() + "/bin");
        Logger logger;
        SettingsStore store(paths.configFile);
        store.load();
        Theme theme(*qApp);
        theme.setMode(ThemeMode::Dark);
        AdbClient adb;
        DeviceManager devices(adb);
        MainWindow w(paths, store, logger, theme, devices);
        w.show();
        w.showPage(MainWindow::PageLogs);

        logInfo("test", "hello from the test");
        auto* view = w.pages()->widget(MainWindow::PageLogs)->findChild<QPlainTextEdit*>("LogView");
        QVERIFY(view);
        QVERIFY(view->toPlainText().contains("hello from the test"));
    }

    void windowStateIsRestored() {
        QTemporaryDir tmp;
        const AppPaths paths = AppPaths::resolve(tmp.path() + "/bin");
        {
            Logger logger;
            SettingsStore store(paths.configFile);
            store.load();
            Theme theme(*qApp);
            AdbClient adb;
        DeviceManager devices(adb);
        MainWindow w(paths, store, logger, theme, devices);
            w.show();
            w.showPage(MainWindow::PageLogs);
            w.close();
        }
        Logger logger;
        SettingsStore store(paths.configFile);
        store.load();
        Theme theme(*qApp);
        AdbClient adb;
        DeviceManager devices(adb);
        MainWindow w(paths, store, logger, theme, devices);
        QCOMPARE(w.currentPage(), int(MainWindow::PageLogs));
    }

    // Development aid: SCRISM_GRAB_DIR=/some/dir saves a PNG of every page, with a few
    // sample devices supplied by a fake adb server.
    void screenPageNeedsADeviceBeforeItStarts() {
        QTemporaryDir tmp;
        const AppPaths paths = AppPaths::resolve(tmp.path() + "/bin");
        Logger logger;
        SettingsStore store(paths.configFile);
        store.load();
        Theme theme(*qApp);
        theme.setMode(ThemeMode::Light);
        AdbClient adb;
        DeviceManager devices(adb);
        MainWindow w(paths, store, logger, theme, devices);
        w.show();
        w.showPage(MainWindow::PageScreen);

        QWidget* page = w.pages()->widget(MainWindow::PageScreen);
        auto* start = page->findChild<QPushButton*>("ScreenStart");
        auto* stop = page->findChild<QPushButton*>("ScreenStop");
        auto* restart = page->findChild<QPushButton*>("ScreenRestart");
        auto* shot = page->findChild<QPushButton*>("ScreenShot");
        QVERIFY(start && stop && restart && shot);
        // No phone is connected: nothing can be started, stopped or captured.
        QVERIFY(!start->isEnabled());
        QVERIFY(!stop->isEnabled());
        QVERIFY(!restart->isEnabled());
        QVERIFY(!shot->isEnabled());
        QCOMPARE(w.screenSession()->state(), ScreenSession::State::Idle);
    }

    void cameraPageNeedsADeviceBeforeItStarts() {
        QTemporaryDir tmp;
        const AppPaths paths = AppPaths::resolve(tmp.path() + "/bin");
        Logger logger;
        SettingsStore store(paths.configFile);
        store.load();
        Theme theme(*qApp);
        theme.setMode(ThemeMode::Light);
        AdbClient adb;
        DeviceManager devices(adb);
        MainWindow w(paths, store, logger, theme, devices);
        w.show();
        w.showPage(MainWindow::PageCamera);

        QWidget* page = w.pages()->widget(MainWindow::PageCamera);
        auto* start = page->findChild<QPushButton*>("CameraStart");
        auto* stop = page->findChild<QPushButton*>("CameraStop");
        auto* restart = page->findChild<QPushButton*>("CameraRestart");
        auto* detect = page->findChild<QPushButton*>("CameraDetect");
        QVERIFY(start && stop && restart && detect);
        // No phone is connected: nothing can be started, stopped or detected.
        QVERIFY(!start->isEnabled());
        QVERIFY(!stop->isEnabled());
        QVERIFY(!restart->isEnabled());
        QVERIFY(!detect->isEnabled());
        QCOMPARE(w.cameraSession()->state(), CameraSession::State::Idle);
        QCOMPARE(w.cameraLister()->state(), CameraLister::State::Idle);
        // The camera page is a working page now, not a greyed-out placeholder.
        QVERIFY(page->findChild<QComboBox*>() != nullptr);
        QVERIFY(page->isEnabled());
    }

    void cameraPageOffersBothDirectionsAndTheSettingsDefault() {
        QTemporaryDir tmp;
        const AppPaths paths = AppPaths::resolve(tmp.path() + "/bin");
        Logger logger;
        SettingsStore store(paths.configFile);
        store.load();
        AppSettings s = store.settings();
        s.camera = CameraFacing::Front;
        store.save(s);
        Theme theme(*qApp);
        AdbClient adb;
        DeviceManager devices(adb);
        MainWindow w(paths, store, logger, theme, devices);

        QWidget* page = w.pages()->widget(MainWindow::PageCamera);
        QComboBox* direction = nullptr;
        for (auto* box : page->findChildren<QComboBox*>()) {
            if (box->findText("Front camera") >= 0 && box->findText("Back camera") >= 0) {
                direction = box;
            }
        }
        QVERIFY(direction);
        QCOMPARE(direction->currentData().toString(), QString("front"));
    }

    // ---- Virtual webcam (Phase 7)

    void virtualWebcamPageIsActiveAndNothingStartsWithoutAPhone() {
        QTemporaryDir tmp;
        const AppPaths paths = AppPaths::resolve(tmp.path() + "/bin");
        Logger logger;
        SettingsStore store(paths.configFile);
        store.load();
        Theme theme(*qApp);
        AdbClient adb;
        DeviceManager devices(adb);
        MainWindow w(paths, store, logger, theme, devices);
        w.show();
        w.showPage(MainWindow::PageWebcam);

        QVERIFY(w.webcamSession());
        QVERIFY(w.v4l2Monitor());
        QVERIFY(w.v4l2Loader());
        QCOMPARE(w.webcamSession()->state(), WebcamSession::State::Idle);

        auto* page = qobject_cast<WebcamPage*>(w.pages()->widget(MainWindow::PageWebcam));
        QVERIFY(page);
        QVERIFY(page->isEnabled());
        for (auto* l : page->findChildren<QLabel*>()) {
            QVERIFY2(!l->text().contains("not active in this build"), qPrintable(l->text()));
        }
        // The page reads the video devices when it is shown, in the background.
        QTRY_VERIFY_WITH_TIMEOUT(w.v4l2Monitor()->probed(), 5000);
        for (const char* name : {"WebcamStart", "WebcamStop", "WebcamRestart"}) {
            auto* b = page->findChild<QPushButton*>(name);
            QVERIFY2(b, name);
            QVERIFY2(!b->isEnabled(), name);
        }
        // Whatever this computer has, the module box says something.
        auto* box = page->findChild<NoticeBox*>("WebcamModuleBox");
        QVERIFY(box);
        QVERIFY(!box->text().isEmpty());
    }

    void withoutTheWebcamModuleTheOtherPagesStillWork() {
        // The virtual webcam being unavailable must not take anything else with it.
        QTemporaryDir tmp;
        const AppPaths paths = AppPaths::resolve(tmp.path() + "/bin");
        Logger logger;
        SettingsStore store(paths.configFile);
        store.load();
        Theme theme(*qApp);
        AdbClient adb;
        DeviceManager devices(adb);
        MainWindow w(paths, store, logger, theme, devices);
        w.show();
        for (int page : {int(MainWindow::PageDashboard), int(MainWindow::PageScreen),
                         int(MainWindow::PageCamera), int(MainWindow::PageWebcam),
                         int(MainWindow::PageConnection), int(MainWindow::PageSettings),
                         int(MainWindow::PageLogs)}) {
            w.showPage(page);
            QCOMPARE(w.currentPage(), page);
            QVERIFY(w.pages()->currentWidget()->isEnabled());
        }
        QCOMPARE(w.screenSession()->state(), ScreenSession::State::Idle);
        QCOMPARE(w.cameraSession()->state(), CameraSession::State::Idle);
    }

    // ---- Wi-Fi connection (Phase 6)

    void connectionPageHasThreeWorkingTabs() {
        QTemporaryDir tmp;
        const AppPaths paths = AppPaths::resolve(tmp.path() + "/bin");
        Logger logger;
        SettingsStore store(paths.configFile);
        store.load();
        Theme theme(*qApp);
        AdbClient adb;
        DeviceManager devices(adb);
        MainWindow w(paths, store, logger, theme, devices);
        w.show();
        w.showPage(MainWindow::PageConnection);

        auto* page = qobject_cast<ConnectionPage*>(w.pages()->widget(MainWindow::PageConnection));
        QVERIFY(page);
        QCOMPARE(page->tabs()->count(), 3);
        QCOMPARE(page->tabs()->tabText(ConnectionPage::TabUsb), QString("USB"));
        QCOMPARE(page->tabs()->tabText(ConnectionPage::TabWireless), QString("Wireless debugging"));
        QCOMPARE(page->tabs()->tabText(ConnectionPage::TabTcpip), QString("TCP/IP"));
        // They are no longer greyed-out placeholders, and the old note is gone.
        for (int i = 0; i < page->tabs()->count(); ++i) {
            QVERIFY(page->tabs()->widget(i)->isEnabled());
            for (auto* l : page->tabs()->widget(i)->findChildren<QLabel*>()) {
                QVERIFY(!l->text().contains("not active in this build"));
            }
        }
        // USB is the first tab unless Settings ask for Wi-Fi.
        QCOMPARE(page->tabs()->currentIndex(), int(ConnectionPage::TabUsb));
        // No adb: nothing can be started.
        for (const char* name : {"PairButton", "ConnectButton", "ScanButton", "WifiReconnectButton",
                                 "WifiDisconnectButton", "TcpipSwitchButton", "TcpipDetectButton"}) {
            auto* b = page->findChild<QPushButton*>(name);
            QVERIFY2(b, name);
            QVERIFY2(!b->isEnabled(), name);
        }
    }

    void defaultConnectionModeWifiOpensTheWirelessTab() {
        QTemporaryDir tmp;
        const AppPaths paths = AppPaths::resolve(tmp.path() + "/bin");
        Logger logger;
        SettingsStore store(paths.configFile);
        store.load();
        AppSettings s = store.settings();
        s.connection = ConnectionMode::Wifi;
        store.save(s);
        Theme theme(*qApp);
        AdbClient adb;
        DeviceManager devices(adb);
        MainWindow w(paths, store, logger, theme, devices);
        auto* page = qobject_cast<ConnectionPage*>(w.pages()->widget(MainWindow::PageConnection));
        QVERIFY(page);
        QCOMPARE(page->tabs()->currentIndex(), int(ConnectionPage::TabWireless));
    }

    void wirelessTabGuidesPairingAndConnecting() {
        QTemporaryDir tmp;
        QVERIFY(writeFakeAdb(tmp.path() + "/adb"));
        qputenv("FAKE_ADB_LOG", (tmp.path() + "/calls.log").toUtf8());
        qunsetenv("FAKE_ADB_MDNS");
        FakeAdbServer server;
        QVERIFY(server.listen());

        const AppPaths paths = AppPaths::resolve(tmp.path() + "/bin");
        Logger logger;
        SettingsStore store(paths.configFile);
        store.load();
        Theme theme(*qApp);
        AdbClient adb;
        DeviceManager devices(adb);
        AdbConfig cfg;
        cfg.adbPath = tmp.path() + "/adb";
        cfg.source = AdbSource::Custom;
        cfg.serverPort = server.port();
        cfg.androidHome = tmp.path() + "/android";
        devices.setConfig(cfg);
        MainWindow w(paths, store, logger, theme, devices);
        w.show();
        w.showPage(MainWindow::PageConnection);
        auto* page = qobject_cast<ConnectionPage*>(w.pages()->widget(MainWindow::PageConnection));
        page->tabs()->setCurrentIndex(ConnectionPage::TabWireless);
        devices.start();
        QTRY_COMPARE_WITH_TIMEOUT(devices.serverState(), DeviceManager::ServerState::Running, 8000);

        auto* pairHost = page->findChild<QLineEdit*>("PairHost");
        auto* pairPort = page->findChild<QLineEdit*>("PairPort");
        auto* pairCode = page->findChild<QLineEdit*>("PairCode");
        auto* connectHost = page->findChild<QLineEdit*>("ConnectHost");
        auto* connectPort = page->findChild<QLineEdit*>("ConnectPort");
        auto* pair = page->findChild<QPushButton*>("PairButton");
        auto* connectButton = page->findChild<QPushButton*>("ConnectButton");
        auto* scan = page->findChild<QPushButton*>("ScanButton");
        auto* found = page->findChild<QListWidget*>("FoundList");
        QVERIFY(pairHost && pairPort && pairCode && connectHost && connectPort && pair &&
                connectButton && scan && found);

        // The buttons wait for complete input: a full address, a port, six digits.
        QVERIFY(scan->isEnabled());
        QVERIFY(!pair->isEnabled());
        QVERIFY(!connectButton->isEnabled());
        pairHost->setText("192.168.0.5");
        pairPort->setText("37000");
        pairCode->setText("12345");
        QVERIFY(!pair->isEnabled());
        pairCode->setText("123456");
        QVERIFY(pair->isEnabled());

        // Pairing works and leads on to the connection fields.
        QTest::mouseClick(pair, Qt::LeftButton);
        QTRY_VERIFY_WITH_TIMEOUT(connectHost->text() == "192.168.0.5", 10000);
        QVERIFY(pairCode->text().isEmpty()); // the code is used up
        QVERIFY(w.statusBar()->currentMessage().contains("Paired"));

        // Scanning fills the list; choosing a service fills the matching fields.
        QTest::mouseClick(scan, Qt::LeftButton);
        QTRY_COMPARE_WITH_TIMEOUT(found->count(), 2, 10000);
        found->setCurrentRow(0); // the connection service
        QCOMPARE(connectPort->text(), QString("41123"));
        found->setCurrentRow(1); // the pairing service
        QCOMPARE(pairPort->text(), QString("37000"));

        // Connecting, with the phone showing up as a Wi-Fi device.
        connectHost->setText("192.168.0.23");
        connectPort->setText("5555");
        QVERIFY(connectButton->isEnabled());
        QTest::mouseClick(connectButton, Qt::LeftButton);
        server.push("192.168.0.23:5555\tdevice product:x model:Galaxy_S23 transport_id:3\n");
        QTRY_VERIFY_WITH_TIMEOUT(devices.selectedSerial() == "192.168.0.23:5555", 10000);
        QTRY_VERIFY_WITH_TIMEOUT(w.statusBar()->currentMessage().contains("Connected to"), 5000);
        QCOMPARE(store.lastWifiEndpoint(), QString("192.168.0.23:5555"));
        // A phone is connected over Wi-Fi: the status says so and Disconnect is possible.
        bool badgeSaysConnected = false;
        for (auto* l : page->findChildren<QLabel*>("Badge")) {
            badgeSaysConnected = badgeSaysConnected || l->text() == "Connected";
        }
        QVERIFY(badgeSaysConnected);
        QVERIFY(page->findChild<QPushButton*>("WifiDisconnectButton")->isEnabled());
        devices.stop();
    }

    void aWrongCodeShowsThreeLinesOfHelp() {
        QTemporaryDir tmp;
        QVERIFY(writeFakeAdb(tmp.path() + "/adb"));
        qputenv("FAKE_ADB_LOG", (tmp.path() + "/calls.log").toUtf8());
        FakeAdbServer server;
        QVERIFY(server.listen());

        const AppPaths paths = AppPaths::resolve(tmp.path() + "/bin");
        Logger logger;
        SettingsStore store(paths.configFile);
        store.load();
        Theme theme(*qApp);
        AdbClient adb;
        DeviceManager devices(adb);
        AdbConfig cfg;
        cfg.adbPath = tmp.path() + "/adb";
        cfg.source = AdbSource::Custom;
        cfg.serverPort = server.port();
        cfg.androidHome = tmp.path() + "/android";
        devices.setConfig(cfg);
        MainWindow w(paths, store, logger, theme, devices);
        w.show();
        w.showPage(MainWindow::PageConnection);
        auto* page = qobject_cast<ConnectionPage*>(w.pages()->widget(MainWindow::PageConnection));
        page->tabs()->setCurrentIndex(ConnectionPage::TabWireless);
        devices.start();
        QTRY_COMPARE_WITH_TIMEOUT(devices.serverState(), DeviceManager::ServerState::Running, 8000);

        page->findChild<QLineEdit*>("PairHost")->setText("192.168.0.5");
        page->findChild<QLineEdit*>("PairPort")->setText("37000");
        page->findChild<QLineEdit*>("PairCode")->setText("000000"); // the fake rejects this one
        QTest::mouseClick(page->findChild<QPushButton*>("PairButton"), Qt::LeftButton);

        auto findBox = [page]() -> NoticeBox* {
            for (auto* n : page->findChildren<NoticeBox*>()) {
                if (n->text().contains("did not accept the pairing code")) {
                    return n;
                }
            }
            return nullptr;
        };
        QTRY_VERIFY_WITH_TIMEOUT(findBox() != nullptr, 10000);
        NoticeBox* box = findBox();
        QVERIFY(box);
        QCOMPARE(box->text().count(QLatin1Char('\n')), 2); // what happened, the likely cause, what to do
        devices.stop();
    }

    void tcpipTabNeedsAUsbPhone() {
        QTemporaryDir tmp;
        QVERIFY(writeFakeAdb(tmp.path() + "/adb"));
        qputenv("FAKE_ADB_LOG", (tmp.path() + "/calls.log").toUtf8());
        FakeAdbServer server;
        QVERIFY(server.listen());

        const AppPaths paths = AppPaths::resolve(tmp.path() + "/bin");
        Logger logger;
        SettingsStore store(paths.configFile);
        store.load();
        Theme theme(*qApp);
        AdbClient adb;
        DeviceManager devices(adb);
        AdbConfig cfg;
        cfg.adbPath = tmp.path() + "/adb";
        cfg.source = AdbSource::Custom;
        cfg.serverPort = server.port();
        cfg.androidHome = tmp.path() + "/android";
        devices.setConfig(cfg);
        MainWindow w(paths, store, logger, theme, devices);
        w.show();
        auto* page = qobject_cast<ConnectionPage*>(w.pages()->widget(MainWindow::PageConnection));
        devices.start();
        QTRY_COMPARE_WITH_TIMEOUT(devices.serverState(), DeviceManager::ServerState::Running, 8000);

        auto* sw = page->findChild<QPushButton*>("TcpipSwitchButton");
        auto* detect = page->findChild<QPushButton*>("TcpipDetectButton");
        QVERIFY(sw && detect);
        QVERIFY(!sw->isEnabled()); // no phone yet
        QVERIFY(!detect->isEnabled());

        server.push("AAA\tdevice usb:1-2 product:p model:Pixel_7 transport_id:1\n");
        QTRY_VERIFY_WITH_TIMEOUT(sw->isEnabled() && detect->isEnabled(), 5000);
        QCOMPARE(page->findChild<QLineEdit*>("TcpipPort")->text(), QString("5555"));

        // A Wi-Fi phone is not a phone for the USB switch.
        server.push("192.168.0.23:5555\tdevice product:x model:Galaxy_S23 transport_id:3\n");
        QTRY_VERIFY_WITH_TIMEOUT(devices.find("192.168.0.23:5555") != nullptr, 5000);
        QVERIFY(devices.select("192.168.0.23:5555"));
        QTRY_VERIFY_WITH_TIMEOUT(!sw->isEnabled(), 5000);
        devices.stop();
    }

    void grabPages() {
        const QString dir = qEnvironmentVariable("SCRISM_GRAB_DIR");
        if (dir.isEmpty()) {
            QSKIP("SCRISM_GRAB_DIR not set");
        }
        QTemporaryDir tmp;
        QVERIFY(writeFakeAdb(tmp.path() + "/adb"));
        qputenv("FAKE_ADB_LOG", (tmp.path() + "/calls.log").toUtf8());
        FakeAdbServer server;
        QVERIFY(server.listen());

        const AppPaths paths = AppPaths::resolve(tmp.path() + "/bin");
        Logger logger;
        SettingsStore store(paths.configFile);
        store.load();
        Theme theme(*qApp);
        AdbClient adb;
        DeviceManager devices(adb);
        AdbConfig cfg;
        cfg.adbPath = tmp.path() + "/adb";
        cfg.source = AdbSource::Custom;
        cfg.serverPort = server.port();
        cfg.androidHome = tmp.path() + "/android";
        devices.setConfig(cfg);
        MainWindow w(paths, store, logger, theme, devices);
        w.resize(1100, 720);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        devices.start();
        QTRY_COMPARE_WITH_TIMEOUT(devices.serverState(), DeviceManager::ServerState::Running,
                                  8000);
        server.push("R58M123ABC\tdevice usb:1-4 product:panther model:Pixel_7 transport_id:1\n"
                    "ZY22XYZ\tunauthorized usb:1-5 transport_id:2\n"
                    "192.168.0.23:5555\tdevice product:x model:Galaxy_S23 transport_id:3\n");
        QTRY_COMPARE(devices.devices().size(), 3);
        QTRY_VERIFY(devices.find("R58M123ABC")->infoLoaded);
        devices.select("R58M123ABC");
        logInfo("demo", "Sample information line");
        logWarn("demo", "Sample warning line");
        logError("demo", "Sample error line");
        for (ThemeMode mode : {ThemeMode::Light, ThemeMode::Dark}) {
            theme.setMode(mode);
            for (int i = 0; i < MainWindow::PageCount; ++i) {
                w.showPage(i);
                QTest::qWait(30);
                w.grab().save(QString("%1/%2-%3.png").arg(dir, toKey(mode)).arg(i));
            }
        }
        devices.stop();
    }
};

QTEST_MAIN(TestMainWindow)
#include "tst_mainwindow.moc"
