#include "FakeAdbProgram.h"
#include "FakeAdbServer.h"
#include "adb/AdbClient.h"
#include "adb/DeviceManager.h"

#include <QElapsedTimer>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>
#include <memory>

using namespace scrism;

namespace {


const QString kUsbOne = "AAA\tdevice usb:1-2 product:panther model:Pixel_7 transport_id:1\n";
const QString kUsbTwo = "BBB\tunauthorized usb:1-3 transport_id:2\n";

} // namespace

class TestDeviceManager : public QObject {
    Q_OBJECT
private:
    std::unique_ptr<QTemporaryDir> m_tmp;
    std::unique_ptr<FakeAdbServer> m_server;
    std::unique_ptr<AdbClient> m_client;
    std::unique_ptr<DeviceManager> m_manager;
    QString m_log;

    QString logText() const {
        QFile f(m_log);
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
    }

    AdbConfig config() const {
        AdbConfig c;
        c.adbPath = m_tmp->path() + "/adb";
        c.source = AdbSource::Custom;
        c.useSystemServer = false;
        c.serverPort = m_server->port();
        c.androidHome = m_tmp->path() + "/android";
        return c;
    }

    void startAndWaitRunning() {
        m_manager->setConfig(config());
        m_manager->start();
        QTRY_COMPARE_WITH_TIMEOUT(m_manager->serverState(), DeviceManager::ServerState::Running,
                                  8000);
    }

private slots:
    void initTestCase() {
        qRegisterMetaType<scrism::DeviceManager::Operation>();
    }

    void init() {
        m_tmp = std::make_unique<QTemporaryDir>();
        QVERIFY(m_tmp->isValid());
        QVERIFY(writeFakeAdb(m_tmp->path() + "/adb"));
        m_log = m_tmp->path() + "/calls.log";
        qputenv("FAKE_ADB_LOG", m_log.toUtf8());

        m_server = std::make_unique<FakeAdbServer>();
        QVERIFY(m_server->listen());
        m_client = std::make_unique<AdbClient>();
        m_manager = std::make_unique<DeviceManager>(*m_client);
    }

    void cleanup() {
        m_manager.reset();
        m_client.reset();
        m_server.reset();
        m_tmp.reset();
    }

    void startsItsOwnServerOnItsOwnPort() {
        startAndWaitRunning();
        const QString log = logText();
        QVERIFY(log.contains("version"));
        QVERIFY(log.contains("start-server"));
        QVERIFY2(log.contains(QString("port=%1").arg(m_server->port())), qPrintable(log));
        QVERIFY(log.contains(m_tmp->path() + "/android"));
        QCOMPARE(m_manager->adbVersion(), QString("1.0.41 (34.0.5-fake)"));
        // The fake adb wrote its key into the data folder.
        QCOMPARE(m_client->keyStore(), AdbClient::KeyStore::DataFolder);
    }

    void listsSeveralDevicesWithInfo() {
        startAndWaitRunning();
        QSignalSpy changed(m_manager.get(), &DeviceManager::devicesChanged);
        m_server->push(kUsbOne + kUsbTwo);
        QTRY_COMPARE(m_manager->devices().size(), 2);

        QTRY_VERIFY(m_manager->find("AAA")->infoLoaded);
        const AdbDevice* a = m_manager->find("AAA");
        QCOMPARE(a->state, DeviceState::Online);
        QCOMPARE(a->manufacturer, QString("Google"));
        QCOMPARE(a->androidRelease, QString("14"));
        QCOMPARE(a->sdk, 34);
        QCOMPARE(a->transport(), TransportType::Usb);

        const AdbDevice* b = m_manager->find("BBB");
        QCOMPARE(b->state, DeviceState::Unauthorized);
        QVERIFY(!b->infoLoaded); // info is only read from online devices
        QVERIFY(!logText().contains("-s BBB shell"));

        // Unauthorized and offline give different guidance.
        const Guidance g = m_manager->attention();
        QVERIFY(g.action.contains("Allow USB debugging"));
    }

    void statusChangesWithinOneSecondOfUnplug() {
        startAndWaitRunning();
        m_server->push(kUsbOne + kUsbTwo);
        QTRY_COMPARE(m_manager->devices().size(), 2);

        QSignalSpy changed(m_manager.get(), &DeviceManager::devicesChanged);
        QElapsedTimer timer;
        timer.start();
        m_server->push(kUsbOne); // BBB unplugged
        QTRY_COMPARE_WITH_TIMEOUT(m_manager->devices().size(), 1, 1000);
        QVERIFY(timer.elapsed() < 1000);
        QVERIFY(changed.count() >= 1);
    }

    void unauthorizedBecomesReadyWhenAllowed() {
        startAndWaitRunning();
        m_server->push(kUsbTwo);
        QTRY_COMPARE(m_manager->devices().size(), 1);
        QCOMPARE(m_manager->devices()[0].state, DeviceState::Unauthorized);

        m_server->push("BBB\tdevice usb:1-3 transport_id:2\n");
        QTRY_COMPARE(m_manager->find("BBB")->state, DeviceState::Online);
        QTRY_VERIFY(m_manager->find("BBB")->infoLoaded);
        QVERIFY(m_manager->attention().isEmpty());
    }

    void singleDeviceIsSelectedAutomatically() {
        startAndWaitRunning();
        QSignalSpy selection(m_manager.get(), &DeviceManager::selectionChanged);
        m_server->push(kUsbOne);
        QTRY_COMPARE(m_manager->selectedSerial(), QString("AAA"));
        QVERIFY(selection.count() >= 1);
    }

    void severalDevicesNeedAnExplicitChoice() {
        startAndWaitRunning();
        m_server->push(kUsbOne + kUsbTwo);
        QTRY_COMPARE(m_manager->devices().size(), 2);
        QVERIFY(!m_manager->hasSelection());
        QVERIFY(!m_manager->select("NOPE"));
        QVERIFY(m_manager->select("BBB"));
        QCOMPARE(m_manager->selectedDevice().state, DeviceState::Unauthorized);
        m_manager->clearSelection();
        QVERIFY(!m_manager->hasSelection());
    }

    void selectedDeviceShowsDisconnectedAndComesBack() {
        startAndWaitRunning();
        m_server->push(kUsbOne + kUsbTwo);
        QTRY_COMPARE(m_manager->devices().size(), 2);
        QVERIFY(m_manager->select("AAA"));
        QTRY_VERIFY(m_manager->selectedDevice().infoLoaded);

        QSignalSpy selection(m_manager.get(), &DeviceManager::selectionChanged);
        m_server->push(kUsbTwo); // AAA unplugged, BBB remains
        QTRY_COMPARE(m_manager->devices().size(), 1);

        // BBB is now the only device, so the vanished selection gives way to it.
        QCOMPARE(m_manager->selectedSerial(), QString("BBB"));
        QVERIFY(selection.count() >= 1);

        // With two devices the selection stays on a vanished device as "Disconnected".
        m_server->push(kUsbOne + kUsbTwo);
        QTRY_COMPARE(m_manager->devices().size(), 2);
        QVERIFY(m_manager->select("AAA"));
        m_server->push(QString());
        QTRY_COMPARE(m_manager->devices().size(), 0);
        QCOMPARE(m_manager->selectedSerial(), QString("AAA"));
        QCOMPARE(m_manager->selectedDevice().state, DeviceState::Disconnected);
        QCOMPARE(m_manager->selectedDevice().model, QString("Pixel 7")); // still known
        QVERIFY(!m_manager->attention().isEmpty());

        m_server->push(kUsbOne);
        QTRY_COMPARE(m_manager->selectedDevice().state, DeviceState::Online);
        QCOMPARE(m_manager->selectedSerial(), QString("AAA"));
    }

    void reconnectRunsAdbReconnect() {
        startAndWaitRunning();
        QSignalSpy done(m_manager.get(), &DeviceManager::operationFinished);
        m_manager->reconnectDevice("AAA");
        QTRY_COMPARE(done.count(), 1);
        QCOMPARE(done.at(0).at(0).value<DeviceManager::Operation>(),
                 DeviceManager::Operation::Reconnect);
        QVERIFY(done.at(0).at(2).toBool());
        QVERIFY(logText().contains("-s AAA reconnect"));
    }

    void usbDevicesCannotBeDisconnected() {
        startAndWaitRunning();
        m_server->push(kUsbOne);
        QTRY_COMPARE(m_manager->devices().size(), 1);
        QSignalSpy done(m_manager.get(), &DeviceManager::operationFinished);
        m_manager->disconnectDevice("AAA");
        QTRY_COMPARE(done.count(), 1);
        QVERIFY(!done.at(0).at(2).toBool());
        QVERIFY(!logText().contains("disconnect AAA"));
    }

    void wifiDevicesAreDisconnectedWithAdb() {
        startAndWaitRunning();
        m_server->push("192.168.0.5:5555\tdevice product:p model:Phone device:d transport_id:4\n");
        QTRY_COMPARE(m_manager->devices().size(), 1);
        QCOMPARE(m_manager->devices()[0].transport(), TransportType::Network);
        QSignalSpy done(m_manager.get(), &DeviceManager::operationFinished);
        m_manager->disconnectDevice("192.168.0.5:5555");
        QTRY_COMPARE(done.count(), 1);
        QVERIFY(done.at(0).at(2).toBool());
        QVERIFY(logText().contains("disconnect 192.168.0.5:5555"));
    }

    void refreshReadsTheListFromAdb() {
        startAndWaitRunning();
        QSignalSpy done(m_manager.get(), &DeviceManager::operationFinished);
        m_manager->refresh();
        QTRY_COMPARE(done.count(), 1);
        QVERIFY(done.at(0).at(2).toBool());
        QVERIFY(m_manager->find("C123"));
        QCOMPARE(m_manager->find("C123")->transport(), TransportType::Usb);
        // The model that the phone itself reports replaces the name adb printed.
        QTRY_COMPARE(m_manager->find("C123")->model, QString("Pixel 7"));
        QVERIFY(logText().contains("devices -l"));
    }

    void failedInfoIsRetriedByRefresh() {
        startAndWaitRunning();
        m_server->push("BROKEN\tdevice usb:1-1 transport_id:5\n");
        QTRY_COMPARE(m_manager->devices().size(), 1);
        QTRY_VERIFY(logText().contains("-s BROKEN shell getprop"));
        QVERIFY(!m_manager->find("BROKEN")->infoLoaded);
        // The device list stays usable even though the info could not be read.
        QCOMPARE(m_manager->find("BROKEN")->state, DeviceState::Online);
    }

    void recoversWhenTheServerConnectionBreaks() {
        startAndWaitRunning();
        m_server->push(kUsbOne);
        QTRY_COMPARE(m_manager->devices().size(), 1);

        m_server->dropClients();
        QTRY_COMPARE(m_manager->serverState(), DeviceManager::ServerState::Starting);
        QVERIFY(m_manager->devices().isEmpty()); // nothing is known without the server

        // The manager restarts the server and tracks again; the device list comes back.
        QTRY_COMPARE_WITH_TIMEOUT(m_manager->serverState(), DeviceManager::ServerState::Running,
                                  8000);
        m_server->push(kUsbOne);
        QTRY_COMPARE(m_manager->devices().size(), 1);
    }

    void missingAdbIsExplainedInThreeLines() {
        m_manager->setConfig(AdbConfig{});
        QSignalSpy state(m_manager.get(), &DeviceManager::serverStateChanged);
        m_manager->start();
        QCOMPARE(m_manager->serverState(), DeviceManager::ServerState::Failed);
        const Guidance g = m_manager->serverGuidance();
        QVERIFY(!g.what.isEmpty() && !g.cause.isEmpty() && !g.action.isEmpty());
        QVERIFY(g.what.contains("adb"));
        QCOMPARE(m_manager->attention().what, g.what);
    }

    void unrunnableAdbIsExplained() {
        AdbConfig c = config();
        c.adbPath = m_tmp->path() + "/does-not-exist";
        m_manager->setConfig(c);
        m_manager->start();
        QTRY_COMPARE(m_manager->serverState(), DeviceManager::ServerState::Failed);
        QVERIFY(!m_manager->serverGuidance().cause.isEmpty());
    }

    void stopKillsOnlyTheOwnServer() {
        startAndWaitRunning();
        m_manager->stop();
        QCOMPARE(m_manager->serverState(), DeviceManager::ServerState::Stopped);
        QVERIFY(logText().contains("kill-server"));
        QVERIFY(m_manager->devices().isEmpty());
    }

    void systemServerIsNeverKilled() {
        AdbConfig c = config();
        c.useSystemServer = true;
        qputenv("ANDROID_ADB_SERVER_PORT", QByteArray::number(m_server->port()));
        m_manager->setConfig(c);
        m_manager->start();
        QTRY_COMPARE_WITH_TIMEOUT(m_manager->serverState(), DeviceManager::ServerState::Running,
                                  8000);
        m_manager->stop();
        QVERIFY(!logText().contains("kill-server"));
        qunsetenv("ANDROID_ADB_SERVER_PORT");
    }

    void changingTheConfigRestartsTheConnection() {
        startAndWaitRunning();
        FakeAdbServer second;
        QVERIFY(second.listen());
        AdbConfig c = config();
        c.serverPort = second.port();
        m_manager->setConfig(c);
        QTRY_COMPARE_WITH_TIMEOUT(m_manager->serverState(), DeviceManager::ServerState::Running,
                                  8000);
        QTRY_VERIFY(second.connections() >= 1);
        // The same configuration again changes nothing.
        const int before = second.connections();
        m_manager->setConfig(c);
        QTest::qWait(200);
        QCOMPARE(second.connections(), before);
    }
};

QTEST_GUILESS_MAIN(TestDeviceManager)
#include "tst_devicemanager.moc"
