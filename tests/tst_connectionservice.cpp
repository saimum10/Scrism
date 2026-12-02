#include "FakeAdbProgram.h"
#include "FakeAdbServer.h"
#include "adb/AdbClient.h"
#include "adb/ConnectionService.h"
#include "adb/DeviceManager.h"
#include "core/SettingsStore.h"

#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QRegularExpression>
#include <QtTest>
#include <memory>

using namespace scrism;
using Failure = wifi::Failure;
using Task = ConnectionService::Task;

namespace {
const QString kUsb = "AAA\tdevice usb:1-2 product:panther model:Pixel_7 transport_id:1\n";
const QString kUsbNoWifi = "NOWIFI\tdevice usb:1-3 product:x model:Old_Phone transport_id:2\n";
const QString kWifiReady = "192.168.0.23:5555\tdevice product:x model:Galaxy_S23 transport_id:3\n";
const QString kWifiUnauthorized = "192.168.0.23:5555\tunauthorized transport_id:3\n";
} // namespace

class TestConnectionService : public QObject {
    Q_OBJECT
private:
    std::unique_ptr<QTemporaryDir> m_tmp;
    std::unique_ptr<FakeAdbServer> m_server;
    std::unique_ptr<AdbClient> m_client;
    std::unique_ptr<DeviceManager> m_devices;
    std::unique_ptr<SettingsStore> m_store;
    std::unique_ptr<ConnectionService> m_service;

    QStringList adbCalls() const {
        QFile f(m_tmp->path() + "/calls.log");
        if (!f.open(QIODevice::ReadOnly)) {
            return {};
        }
        return QString::fromUtf8(f.readAll()).split('\n', Qt::SkipEmptyParts);
    }
    // Number of recorded adb calls that start with this text. Whole lines are compared,
    // never the file as one text: the temporary folder is named after this test.
    int callsStarting(const QString& prefix) const {
        int n = 0;
        for (const QString& line : adbCalls()) {
            n += line.startsWith(prefix) ? 1 : 0;
        }
        return n;
    }
    bool called(const QString& line) const { return adbCalls().contains(line); }

    void startAdb() {
        AdbConfig c;
        c.adbPath = m_tmp->path() + "/adb";
        c.source = AdbSource::Custom;
        c.serverPort = m_server->port();
        c.androidHome = m_tmp->path() + "/android";
        m_devices->setConfig(c);
        m_devices->start();
        QTRY_COMPARE_WITH_TIMEOUT(m_devices->serverState(), DeviceManager::ServerState::Running,
                                  8000);
    }

    // Starts adb and shows these devices (the text of one "track-devices" frame).
    void showDevices(const QString& frame, int count) {
        startAdb();
        m_server->push(frame);
        QTRY_COMPARE_WITH_TIMEOUT(m_devices->devices().size(), count, 5000);
    }

    // Waits for the next result of the service.
    void waitFor(QSignalSpy& spy, ConnectionService::Outcome* out, int timeoutMs = 12000) {
        QTRY_VERIFY_WITH_TIMEOUT(spy.count() >= 1, timeoutMs);
        *out = spy.takeFirst().at(0).value<ConnectionService::Outcome>();
    }

private slots:
    void initTestCase() {
        qRegisterMetaType<scrism::ConnectionService::Outcome>();
        qRegisterMetaType<scrism::DeviceManager::Operation>();
    }

    void init() {
        m_tmp = std::make_unique<QTemporaryDir>();
        QVERIFY(m_tmp->isValid());
        QVERIFY(writeFakeAdb(m_tmp->path() + "/adb"));
        qputenv("FAKE_ADB_LOG", (m_tmp->path() + "/calls.log").toUtf8());
        qunsetenv("FAKE_ADB_MDNS");

        m_server = std::make_unique<FakeAdbServer>();
        QVERIFY(m_server->listen());
        m_client = std::make_unique<AdbClient>();
        m_devices = std::make_unique<DeviceManager>(*m_client);
        m_store = std::make_unique<SettingsStore>(m_tmp->path() + "/config.ini");
        m_store->load();
        m_service = std::make_unique<ConnectionService>(*m_devices, *m_store);
    }

    void cleanup() {
        m_service.reset();
        m_devices.reset();
        m_client.reset();
        m_server.reset();
        m_store.reset();
        m_tmp.reset();
    }

    // ---- nothing runs without a working adb

    void everythingIsBlockedWhileAdbIsNotRunning() {
        QVERIFY(m_service->blocker().has_value());
        QSignalSpy spy(m_service.get(), &ConnectionService::finished);
        m_service->pair("192.168.0.5", 37000, "123456");
        m_service->connectTo("192.168.0.5", 5555);
        m_service->discover();
        QCOMPARE(spy.count(), 3);
        for (int i = 0; i < 3; ++i) {
            const auto o = spy.at(i).at(0).value<ConnectionService::Outcome>();
            QVERIFY(!o.ok);
            QVERIFY(o.failure == Failure::AdbMissing || o.failure == Failure::ServerNotRunning);
            QVERIFY(!o.guidance.action.isEmpty());
        }
        QVERIFY(!m_service->busy());
        QVERIFY(adbCalls().isEmpty());
    }

    // ---- input is checked before adb is started

    void badInputNeverReachesAdb() {
        showDevices(kUsb, 1);
        QSignalSpy spy(m_service.get(), &ConnectionService::finished);
        const struct {
            QString host;
            int port;
            QString code;
            Failure expected;
        } cases[] = {
            {"192.168.0", 37000, "123456", Failure::BadAddress},
            {"-a.b.c.d", 37000, "123456", Failure::BadAddress},
            {"192.168.0.5", 0, "123456", Failure::BadPort},
            {"192.168.0.5", 70000, "123456", Failure::BadPort},
            {"192.168.0.5", 37000, "12345", Failure::BadCode},
            {"192.168.0.5", 37000, "12345a", Failure::BadCode},
        };
        for (const auto& c : cases) {
            spy.clear();
            m_service->pair(c.host, c.port, c.code);
            QCOMPARE(spy.count(), 1);
            const auto o = spy.at(0).at(0).value<ConnectionService::Outcome>();
            QVERIFY(!o.ok);
            QCOMPARE(int(o.failure), int(c.expected));
            QVERIFY(!m_service->busy());
        }
        m_service->connectTo("999.1.1.1", 5555);
        m_service->connectTo("192.168.0.5", 0);
        QCOMPARE(callsStarting("pair "), 0);
        QCOMPARE(callsStarting("connect "), 0);
    }

    // ---- pairing

    void pairingWithTheRightCode() {
        showDevices(kUsb, 1);
        QSignalSpy spy(m_service.get(), &ConnectionService::finished);
        m_service->pair("192.168.0.5", 37000, " 123456 ");
        QVERIFY(m_service->busy());
        ConnectionService::Outcome o;
        waitFor(spy, &o);
        QVERIFY(o.ok);
        QCOMPARE(int(o.task), int(Task::Pair));
        QVERIFY(o.message.contains("Paired"));
        QVERIFY(!m_service->busy());
        QVERIFY(called("pair 192.168.0.5:37000 123456"));
    }

    void aWrongCodeIsExplained() {
        showDevices(kUsb, 1);
        QSignalSpy spy(m_service.get(), &ConnectionService::finished);
        m_service->pair("192.168.0.5", 37000, "000000");
        ConnectionService::Outcome o;
        waitFor(spy, &o);
        QVERIFY(!o.ok);
        QCOMPARE(int(o.failure), int(Failure::PairWrongCode));
        QVERIFY(!o.guidance.what.isEmpty() && !o.guidance.cause.isEmpty() &&
                !o.guidance.action.isEmpty());
        QVERIFY(!m_service->busy());
    }

    void aWrongPairingPortIsExplained() {
        showDevices(kUsb, 1);
        QSignalSpy spy(m_service.get(), &ConnectionService::finished);
        m_service->pair("192.168.0.5", 1234, "111111"); // the fake cannot start a client here
        ConnectionService::Outcome o;
        waitFor(spy, &o);
        QVERIFY(!o.ok);
        QCOMPARE(int(o.failure), int(Failure::PairUnreachable));
    }

    // ---- connecting

    void connectingSelectsTheNewDeviceAndRemembersIt() {
        showDevices(kUsb + kWifiReady, 2);
        QSignalSpy spy(m_service.get(), &ConnectionService::finished);
        QSignalSpy remembered(m_service.get(), &ConnectionService::lastEndpointChanged);
        QVERIFY(m_devices->select("AAA"));
        m_service->connectTo("192.168.0.23", 5555);
        ConnectionService::Outcome o;
        waitFor(spy, &o);
        QVERIFY(o.ok);
        QCOMPARE(o.serial, QString("192.168.0.23:5555"));
        QVERIFY(o.message.contains("192.168.0.23:5555"));
        QCOMPARE(m_devices->selectedSerial(), QString("192.168.0.23:5555"));
        QCOMPARE(remembered.count(), 1);
        QCOMPARE(m_store->lastWifiEndpoint(), QString("192.168.0.23:5555"));
        QCOMPARE(m_service->lastEndpoint().port, 5555);
        QVERIFY(called("connect 192.168.0.23:5555"));
    }

    void thePhoneMayAppearAfterAdbSaidConnected() {
        startAdb();
        QSignalSpy spy(m_service.get(), &ConnectionService::finished);
        m_service->connectTo("192.168.0.23", 5555);
        m_server->push(kWifiReady); // arrives while the service waits for it
        ConnectionService::Outcome o;
        waitFor(spy, &o);
        QVERIFY(o.ok);
        QCOMPARE(o.serial, QString("192.168.0.23:5555"));
    }

    void connectFailuresAreExplained_data() {
        QTest::addColumn<int>("port");
        QTest::addColumn<int>("failure");
        QTest::newRow("refused") << 40000 << int(Failure::Refused);
        QTest::newRow("not paired") << 40001 << int(Failure::NotPaired);
        QTest::newRow("timed out") << 40003 << int(Failure::Unreachable);
    }
    void connectFailuresAreExplained() {
        QFETCH(int, port);
        QFETCH(int, failure);
        startAdb();
        QSignalSpy spy(m_service.get(), &ConnectionService::finished);
        m_service->connectTo("192.168.0.23", port);
        ConnectionService::Outcome o;
        waitFor(spy, &o);
        QVERIFY(!o.ok);
        QCOMPARE(int(o.failure), failure);
        QVERIFY(!o.guidance.action.isEmpty());
        QVERIFY(m_store->lastWifiEndpoint().isEmpty()); // a failed address is not remembered
        QVERIFY(!m_service->busy());
    }

    void aPhoneThatWaitsForAllowIsReportedAndRemembered() {
        showDevices(kWifiUnauthorized, 1);
        QSignalSpy spy(m_service.get(), &ConnectionService::finished);
        m_service->connectTo("192.168.0.23", 5555);
        ConnectionService::Outcome o;
        waitFor(spy, &o);
        QVERIFY(!o.ok);
        QCOMPARE(int(o.failure), int(Failure::DeviceUnauthorized));
        QCOMPARE(m_store->lastWifiEndpoint(), QString("192.168.0.23:5555"));
    }

    void connectedButNeverListedTimesOut() {
        startAdb();
        QSignalSpy spy(m_service.get(), &ConnectionService::finished);
        m_service->connectTo("192.168.0.23", 5555); // the device list stays empty
        ConnectionService::Outcome o;
        waitFor(spy, &o, 15000);
        QVERIFY(!o.ok);
        QCOMPARE(int(o.failure), int(Failure::NotListed));
        QVERIFY(m_store->lastWifiEndpoint().isEmpty());
    }

    void aSecondRequestWhileBusyIsIgnored() {
        showDevices(kWifiReady, 1);
        QSignalSpy spy(m_service.get(), &ConnectionService::finished);
        m_service->connectTo("192.168.0.23", 5555);
        QVERIFY(m_service->busy());
        m_service->connectTo("192.168.0.99", 5555);
        m_service->discover();
        ConnectionService::Outcome o;
        waitFor(spy, &o);
        QVERIFY(o.ok);
        QCOMPARE(spy.count(), 0);
        QCOMPARE(callsStarting("connect 192.168.0.99"), 0);
        QCOMPARE(callsStarting("mdns"), 0);
    }

    // ---- reconnect

    void reconnectUsesTheLastEndpoint() {
        QVERIFY(m_store->saveLastWifiEndpoint("192.168.0.23:5555"));
        showDevices(kUsb, 1);
        QVERIFY(m_devices->select("AAA"));
        QCOMPARE(m_service->reconnectTarget().toString(), QString("192.168.0.23:5555"));
        QSignalSpy spy(m_service.get(), &ConnectionService::finished);
        m_server->push(kUsb + kWifiReady);
        m_service->reconnect();
        ConnectionService::Outcome o;
        waitFor(spy, &o);
        QVERIFY(o.ok);
        QVERIFY(called("connect 192.168.0.23:5555"));
    }

    void reconnectPrefersTheSelectedWifiDevice() {
        QVERIFY(m_store->saveLastWifiEndpoint("192.168.0.99:5555"));
        showDevices(kUsb + kWifiReady, 2);
        QVERIFY(m_devices->select("192.168.0.23:5555"));
        QCOMPARE(m_service->reconnectTarget().toString(), QString("192.168.0.23:5555"));
    }

    void reconnectWithNothingKnownSaysSo() {
        startAdb();
        QVERIFY(!m_service->reconnectTarget().isValid());
        QSignalSpy spy(m_service.get(), &ConnectionService::finished);
        m_service->reconnect();
        QCOMPARE(spy.count(), 1);
        QVERIFY(!spy.at(0).at(0).value<ConnectionService::Outcome>().ok);
        QCOMPARE(callsStarting("connect "), 0);
    }

    // ---- discovery

    void discoveryListsPairingAndConnectionServices() {
        startAdb();
        QSignalSpy spy(m_service.get(), &ConnectionService::finished);
        QSignalSpy changed(m_service.get(), &ConnectionService::servicesChanged);
        m_service->discover();
        ConnectionService::Outcome o;
        waitFor(spy, &o);
        QVERIFY(o.ok);
        QCOMPARE(changed.count(), 1);
        const auto services = m_service->services();
        QCOMPARE(services.size(), 2);
        QCOMPARE(int(services[0].kind), int(wifi::Service::Kind::Connect));
        QCOMPARE(services[0].endpoint.toString(), QString("192.168.0.5:41123"));
        QCOMPARE(int(services[1].kind), int(wifi::Service::Kind::Pairing));
        QCOMPARE(services[1].endpoint.port, 37000);
    }

    void discoveryWithNothingAroundSaysSoAfterATrySecondTime() {
        qputenv("FAKE_ADB_MDNS", "empty");
        startAdb();
        QSignalSpy spy(m_service.get(), &ConnectionService::finished);
        m_service->discover();
        ConnectionService::Outcome o;
        waitFor(spy, &o);
        QVERIFY(!o.ok);
        QCOMPARE(int(o.failure), int(Failure::NothingFound));
        QVERIFY(m_service->services().isEmpty());
        QCOMPARE(callsStarting("mdns services"), 2);
    }

    void discoveryWithoutMdnsSupportPointsToTypingTheAddress() {
        qputenv("FAKE_ADB_MDNS", "unavailable");
        startAdb();
        QSignalSpy spy(m_service.get(), &ConnectionService::finished);
        m_service->discover();
        ConnectionService::Outcome o;
        waitFor(spy, &o);
        QVERIFY(!o.ok);
        QCOMPARE(int(o.failure), int(Failure::MdnsUnavailable));
        QVERIFY(o.guidance.action.contains("by hand"));
    }

    // ---- pairing with a QR code

    static QStringList qrParts(const QString& payload) {
        static const QRegularExpression re(QStringLiteral("^WIFI:T:ADB;S:([A-Za-z0-9-]+);P:([A-Za-z0-9]+);;$"));
        const QRegularExpressionMatch m = re.match(payload);
        return m.hasMatch() ? QStringList{m.captured(1), m.captured(2)} : QStringList{};
    }

    void aQrCodeLeadsToPairingWhenThePhoneAnnouncesItself() {
        startAdb();
        QSignalSpy started(m_service.get(), &ConnectionService::qrPairingStarted);
        QSignalSpy found(m_service.get(), &ConnectionService::qrPhoneFound);
        QSignalSpy spy(m_service.get(), &ConnectionService::finished);
        m_service->startQrPairing();
        QVERIFY(m_service->busy());
        QCOMPARE(started.count(), 1);
        const QString payload = started.at(0).at(0).toString();
        QCOMPARE(m_service->qrPayload(), payload);
        const QStringList parts = qrParts(payload);
        QCOMPARE(parts.size(), 2);
        // Nobody scanned yet: adb is only asked what is on the network.
        QTRY_VERIFY_WITH_TIMEOUT(callsStarting("mdns services") >= 1, 5000);
        QCOMPARE(callsStarting("pair "), 0);

        qputenv("FAKE_ADB_MDNS", ("qr:" + parts[0]).toUtf8());
        ConnectionService::Outcome o;
        waitFor(spy, &o, 15000);
        QVERIFY2(o.ok, qPrintable(o.message));
        QCOMPARE(int(o.task), int(Task::QrPair));
        QCOMPARE(o.endpoint.toString(), QString("192.168.0.7:38000"));
        QCOMPARE(found.count(), 1);
        QVERIFY(called("pair 192.168.0.7:38000 " + parts[1]));
        QVERIFY(!m_service->busy());
        QVERIFY(m_service->qrPayload().isEmpty());
        // The connection port of the phone is known for the Connect fields.
        bool hasConnect = false;
        for (const auto& s : m_service->services()) {
            hasConnect |= s.kind == wifi::Service::Kind::Connect && s.endpoint.port == 42000;
        }
        QVERIFY(hasConnect);
    }

    void everyQrCodeIsNew() {
        startAdb();
        QSignalSpy started(m_service.get(), &ConnectionService::qrPairingStarted);
        m_service->startQrPairing();
        m_service->cancelQrPairing();
        m_service->startQrPairing();
        QCOMPARE(started.count(), 2);
        QVERIFY(started.at(0).at(0).toString() != started.at(1).at(0).toString());
        m_service->cancelQrPairing();
    }

    void cancellingAQrPairingEndsTheWaitQuietly() {
        startAdb();
        QSignalSpy spy(m_service.get(), &ConnectionService::finished);
        m_service->startQrPairing();
        QVERIFY(m_service->busy());
        m_service->cancelQrPairing();
        QVERIFY(!m_service->busy());
        QVERIFY(m_service->qrPayload().isEmpty());
        QTest::qWait(300);
        QCOMPARE(spy.count(), 0);
    }

    void qrPairingNeedsAWorkingAdb() {
        QSignalSpy started(m_service.get(), &ConnectionService::qrPairingStarted);
        QSignalSpy spy(m_service.get(), &ConnectionService::finished);
        m_service->startQrPairing(); // adb is not started
        ConnectionService::Outcome o;
        waitFor(spy, &o);
        QVERIFY(!o.ok);
        QCOMPARE(int(o.task), int(Task::QrPair));
        QCOMPARE(started.count(), 0);
        QVERIFY(!m_service->busy());
    }

    void qrPairingWithoutMdnsSupportPointsToTheCode() {
        qputenv("FAKE_ADB_MDNS", "unavailable");
        startAdb();
        QSignalSpy spy(m_service.get(), &ConnectionService::finished);
        m_service->startQrPairing();
        ConnectionService::Outcome o;
        waitFor(spy, &o);
        QVERIFY(!o.ok);
        QCOMPARE(int(o.failure), int(Failure::MdnsUnavailable));
        QVERIFY(!m_service->busy());
    }

    // ---- classic TCP/IP

    void theAddressIsReadFromTheUsbPhone() {
        showDevices(kUsb, 1);
        QSignalSpy spy(m_service.get(), &ConnectionService::finished);
        QSignalSpy address(m_service.get(), &ConnectionService::addressDetected);
        m_service->detectAddress("AAA");
        ConnectionService::Outcome o;
        waitFor(spy, &o);
        QVERIFY(o.ok);
        QCOMPARE(address.count(), 1);
        QCOMPARE(address.at(0).at(0).toString(), QString("192.168.0.23"));
    }

    void aPhoneWithoutWifiAddressIsExplained() {
        showDevices(kUsbNoWifi, 1);
        QSignalSpy spy(m_service.get(), &ConnectionService::finished);
        m_service->detectAddress("NOWIFI");
        ConnectionService::Outcome o;
        waitFor(spy, &o);
        QVERIFY(!o.ok);
        QCOMPARE(int(o.failure), int(Failure::NoPhoneAddress));
    }

    void tcpipNeedsAUsbPhone() {
        showDevices(kWifiReady, 1);
        QSignalSpy spy(m_service.get(), &ConnectionService::finished);
        m_service->enableTcpip("192.168.0.23:5555", QString(), 5555); // not a USB phone
        m_service->enableTcpip("NOPE", QString(), 5555);              // not listed
        m_service->detectAddress("NOPE");
        QCOMPARE(spy.count(), 3);
        for (int i = 0; i < 3; ++i) {
            const auto o = spy.at(i).at(0).value<ConnectionService::Outcome>();
            QCOMPARE(int(o.failure), int(Failure::NoUsbDevice));
        }
        QCOMPARE(callsStarting("-s NOPE tcpip"), 0);
        QCOMPARE(callsStarting("-s 192.168.0.23:5555 tcpip"), 0);
    }

    void switchingToTcpipReadsTheAddressAndConnects() {
        showDevices(kUsb + kWifiReady, 2);
        QSignalSpy spy(m_service.get(), &ConnectionService::finished);
        m_service->enableTcpip("AAA", QString(), 5555);
        QVERIFY(m_service->busy());
        ConnectionService::Outcome o;
        waitFor(spy, &o);
        QVERIFY(o.ok);
        QCOMPARE(int(o.task), int(Task::Tcpip));
        QCOMPARE(o.serial, QString("192.168.0.23:5555"));
        const QStringList calls = adbCalls();
        QVERIFY(calls.contains("-s AAA shell ip -f inet addr show"));
        QVERIFY(calls.contains("-s AAA tcpip 5555"));
        QVERIFY(calls.indexOf("-s AAA tcpip 5555") < calls.indexOf("connect 192.168.0.23:5555"));
        QCOMPARE(m_store->lastWifiEndpoint(), QString("192.168.0.23:5555"));
    }

    void switchingToTcpipWithATypedAddressDoesNotAskThePhone() {
        showDevices(kUsb + "192.168.0.23:5600\tdevice product:x model:Galaxy_S23 transport_id:3\n", 2);
        QSignalSpy spy(m_service.get(), &ConnectionService::finished);
        m_service->enableTcpip("AAA", "192.168.0.23", 5600);
        ConnectionService::Outcome o;
        waitFor(spy, &o);
        QVERIFY(o.ok);
        QCOMPARE(callsStarting("-s AAA shell ip"), 0);
        QVERIFY(called("-s AAA tcpip 5600"));
    }

    void theFirstConnectsMayFailWhileThePhoneRestartsItsDaemon() {
        showDevices(kUsb + "192.168.0.23:40010\tdevice product:x model:Galaxy_S23 transport_id:3\n", 2);
        QSignalSpy spy(m_service.get(), &ConnectionService::finished);
        m_service->enableTcpip("AAA", "192.168.0.23", 40010); // the fake refuses twice
        ConnectionService::Outcome o;
        waitFor(spy, &o, 20000);
        QVERIFY(o.ok);
        QCOMPARE(callsStarting("connect 192.168.0.23:40010"), 3);
    }

    void tcpipFailureOfThePhoneIsExplained() {
        showDevices("BROKEN\tdevice usb:1-4 transport_id:5\n", 1);
        QSignalSpy spy(m_service.get(), &ConnectionService::finished);
        m_service->enableTcpip("BROKEN", "192.168.0.23", 5555);
        ConnectionService::Outcome o;
        waitFor(spy, &o);
        QVERIFY(!o.ok);
        QCOMPARE(int(o.failure), int(Failure::TcpipFailed));
        QVERIFY(o.guidance.cause.contains("device offline"));
        QCOMPARE(callsStarting("connect "), 0);
    }

    // ---- hints

    void androidTenOrOlderGetsAWarningAndAndroidElevenDoesNot() {
        showDevices("ANCIENT\tdevice usb:1-5 transport_id:6\nOLD\tdevice usb:1-6 transport_id:7\n", 2);
        QTRY_VERIFY_WITH_TIMEOUT(m_devices->find("ANCIENT")->infoLoaded, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(m_devices->find("OLD")->infoLoaded, 5000);
        QVERIFY(m_devices->select("ANCIENT"));
        const Guidance warning = m_service->androidWarning();
        QVERIFY(!warning.isEmpty());
        QVERIFY(warning.what.contains("9")); // Android 9
        QVERIFY(m_devices->select("OLD"));    // Android 11 (API 30)
        QVERIFY(m_service->androidWarning().isEmpty());
    }
};

QTEST_MAIN(TestConnectionService)
#include "tst_connectionservice.moc"
