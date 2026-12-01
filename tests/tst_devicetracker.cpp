#include "FakeAdbServer.h"
#include "adb/DeviceTracker.h"

#include <QElapsedTimer>
#include <QSignalSpy>
#include <QtTest>

using namespace scrism;

namespace {
const QString kOne = "AAA\tdevice usb:1-2 model:Pixel_7 transport_id:1\n";
const QString kTwo = kOne + "BBB\tunauthorized usb:1-3 transport_id:2\n";
} // namespace

class TestDeviceTracker : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        qRegisterMetaType<QList<scrism::AdbDevice>>();
    }

    void sendsTheTrackRequest() {
        FakeAdbServer server;
        QVERIFY(server.listen());
        DeviceTracker tracker;
        QSignalSpy tracking(&tracker, &DeviceTracker::tracking);
        tracker.start(server.port());
        QTRY_COMPARE(tracking.count(), 1);
        QCOMPARE(server.requests(), QStringList{"host:track-devices-l"});
        QCOMPARE(tracker.state(), DeviceTracker::State::Tracking);
    }

    void initialListAndUpdates() {
        FakeAdbServer server;
        server.setInitialList(kOne);
        QVERIFY(server.listen());
        DeviceTracker tracker;
        QSignalSpy lists(&tracker, &DeviceTracker::devicesChanged);
        tracker.start(server.port());

        QTRY_COMPARE(lists.count(), 1);
        auto first = lists.at(0).at(0).value<QList<AdbDevice>>();
        QCOMPARE(first.size(), 1);
        QCOMPARE(first[0].model, QString("Pixel 7"));

        server.push(kTwo);
        QTRY_COMPARE(lists.count(), 2);
        auto second = lists.at(1).at(0).value<QList<AdbDevice>>();
        QCOMPARE(second.size(), 2);
        QCOMPARE(second[1].state, DeviceState::Unauthorized);
    }

    void unplugIsReportedWithinOneSecond() {
        FakeAdbServer server;
        server.setInitialList(kTwo);
        QVERIFY(server.listen());
        DeviceTracker tracker;
        QSignalSpy lists(&tracker, &DeviceTracker::devicesChanged);
        tracker.start(server.port());
        QTRY_COMPARE(lists.count(), 1);

        QElapsedTimer timer;
        timer.start();
        server.push(kOne); // BBB was unplugged
        QTRY_COMPARE_WITH_TIMEOUT(lists.count(), 2, 1000);
        QVERIFY(timer.elapsed() < 1000);
        QCOMPARE(lists.at(1).at(0).value<QList<AdbDevice>>().size(), 1);

        server.push(QString()); // the last device was unplugged
        QTRY_COMPARE(lists.count(), 3);
        QVERIFY(lists.at(2).at(0).value<QList<AdbDevice>>().isEmpty());
    }

    void reassemblesFramesSentInPieces() {
        FakeAdbServer server;
        QVERIFY(server.listen());
        DeviceTracker tracker;
        QSignalSpy lists(&tracker, &DeviceTracker::devicesChanged);
        QSignalSpy tracking(&tracker, &DeviceTracker::tracking);
        tracker.start(server.port());
        QTRY_COMPARE(tracking.count(), 1);

        server.pushInPieces(kTwo, 3);
        QTRY_COMPARE(lists.count(), 1);
        QCOMPARE(lists.at(0).at(0).value<QList<AdbDevice>>().size(), 2);
    }

    void refusedRequestFails() {
        FakeAdbServer server;
        server.refuseWith("unknown host service");
        QVERIFY(server.listen());
        DeviceTracker tracker;
        QSignalSpy failed(&tracker, &DeviceTracker::failed);
        tracker.start(server.port());
        QTRY_COMPARE(failed.count(), 1);
        QVERIFY(failed.at(0).at(0).toString().contains("unknown host service"));
        QCOMPARE(tracker.state(), DeviceTracker::State::Idle);
    }

    void closedConnectionFails() {
        FakeAdbServer server;
        QVERIFY(server.listen());
        DeviceTracker tracker;
        QSignalSpy tracking(&tracker, &DeviceTracker::tracking);
        QSignalSpy failed(&tracker, &DeviceTracker::failed);
        tracker.start(server.port());
        QTRY_COMPARE(tracking.count(), 1);
        server.dropClients();
        QTRY_COMPARE(failed.count(), 1);
        QCOMPARE(tracker.state(), DeviceTracker::State::Idle);
    }

    void noServerFails() {
        quint16 closedPort = 0;
        {
            FakeAdbServer server;
            QVERIFY(server.listen());
            closedPort = server.port();
        }
        DeviceTracker tracker;
        QSignalSpy failed(&tracker, &DeviceTracker::failed);
        tracker.start(closedPort);
        QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, 6000);
    }

    void stopSilencesTheTracker() {
        FakeAdbServer server;
        server.setInitialList(kOne);
        QVERIFY(server.listen());
        DeviceTracker tracker;
        QSignalSpy lists(&tracker, &DeviceTracker::devicesChanged);
        QSignalSpy failed(&tracker, &DeviceTracker::failed);
        tracker.start(server.port());
        QTRY_COMPARE(lists.count(), 1);
        tracker.stop();
        server.push(kTwo);
        QTest::qWait(100);
        QCOMPARE(lists.count(), 1);
        QCOMPARE(failed.count(), 0);
    }

    void garbageAnswerFails() {
        QTcpServer raw;
        QVERIFY(raw.listen(QHostAddress::LocalHost, 0));
        QObject::connect(&raw, &QTcpServer::newConnection, &raw, [&raw] {
            QTcpSocket* s = raw.nextPendingConnection();
            QObject::connect(s, &QTcpSocket::readyRead, s, [s] {
                s->readAll();
                s->write("OKAYzzzz");
            });
        });
        DeviceTracker tracker;
        QSignalSpy failed(&tracker, &DeviceTracker::failed);
        tracker.start(raw.serverPort());
        QTRY_COMPARE(failed.count(), 1);
    }
};

QTEST_GUILESS_MAIN(TestDeviceTracker)
#include "tst_devicetracker.moc"
