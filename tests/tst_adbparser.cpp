#include "adb/AdbParser.h"
#include "adb/DeviceInfo.h"
#include "core/Settings.h"

#include <QtTest>

using namespace scrism;
using namespace scrism::adbparse;

class TestAdbParser : public QObject {
    Q_OBJECT
private slots:
    void parsesLongDeviceList() {
        const QString text =
            "List of devices attached\n"
            "R58M123ABC\tdevice usb:1-4 product:panther model:Pixel_7 device:panther "
            "transport_id:1\n"
            "ZY22XYZ\tunauthorized usb:1-5 transport_id:2\n"
            "emulator-5554\toffline transport_id:3\n";
        const QList<AdbDevice> list = parseDeviceList(text);
        QCOMPARE(list.size(), 3);

        QCOMPARE(list[0].serial, QString("R58M123ABC"));
        QCOMPARE(list[0].state, DeviceState::Online);
        QCOMPARE(list[0].usbPath, QString("1-4"));
        QCOMPARE(list[0].model, QString("Pixel 7")); // underscore becomes a blank
        QCOMPARE(list[0].product, QString("panther"));
        QCOMPARE(list[0].transportId, QString("1"));
        QCOMPARE(list[0].transport(), TransportType::Usb);

        QCOMPARE(list[1].state, DeviceState::Unauthorized);
        QVERIFY(list[1].model.isEmpty());
        QCOMPARE(list[1].displayName(), QString("ZY22XYZ"));

        QCOMPARE(list[2].state, DeviceState::Offline);
        QCOMPARE(list[2].transport(), TransportType::Emulator);
    }

    void noPermissionsKeepsItsLongText() {
        const QString text =
            "0123456789ABCDEF\tno permissions (user in plugdev group; are your udev rules "
            "wrong?); see [http://developer.android.com/tools/device.html] usb:1-1 "
            "transport_id:7\n";
        const QList<AdbDevice> list = parseDeviceList(text);
        QCOMPARE(list.size(), 1);
        QCOMPARE(list[0].state, DeviceState::NoPermissions);
        QCOMPARE(list[0].usbPath, QString("1-1"));
        QVERIFY(list[0].rawState.startsWith("no permissions"));
    }

    void skipsNoiseLines() {
        const QString text = "* daemon not running; starting now at tcp:5038\n"
                             "* daemon started successfully\n"
                             "\n"
                             "List of devices attached\n"
                             "just-a-serial-without-state\n"
                             "AAA\tdevice\n";
        const QList<AdbDevice> list = parseDeviceList(text);
        QCOMPARE(list.size(), 1);
        QCOMPARE(list[0].serial, QString("AAA"));
    }

    void emptyFrameMeansNoDevices() {
        QVERIFY(parseDeviceList(QString()).isEmpty());
        QVERIFY(parseDeviceList("\n").isEmpty());
    }

    void stateNames_data() {
        QTest::addColumn<QString>("raw");
        QTest::addColumn<int>("state");
        QTest::newRow("device") << "device" << int(DeviceState::Online);
        QTest::newRow("offline") << "offline" << int(DeviceState::Offline);
        QTest::newRow("unauthorized") << "unauthorized" << int(DeviceState::Unauthorized);
        QTest::newRow("authorizing") << "authorizing" << int(DeviceState::Connecting);
        QTest::newRow("connecting") << "connecting" << int(DeviceState::Connecting);
        QTest::newRow("recovery") << "recovery" << int(DeviceState::Recovery);
        QTest::newRow("sideload") << "sideload" << int(DeviceState::Sideload);
        QTest::newRow("bootloader") << "bootloader" << int(DeviceState::Bootloader);
        QTest::newRow("strange") << "weird-new-state" << int(DeviceState::Unknown);
    }
    void stateNames() {
        QFETCH(QString, raw);
        QFETCH(int, state);
        QCOMPARE(int(stateFromAdb(raw)), state);
    }

    void transportDetection() {
        QCOMPARE(detectTransport("192.168.0.10:5555", ""), TransportType::Network);
        QCOMPARE(detectTransport("adb-R58M123-AbCdEf._adb-tls-connect._tcp", ""),
                 TransportType::Network);
        QCOMPARE(detectTransport("emulator-5554", ""), TransportType::Emulator);
        QCOMPARE(detectTransport("R58M123ABC", "1-4"), TransportType::Usb);
        QCOMPARE(detectTransport("R58M123ABC", ""), TransportType::Unknown);
        // A serial that merely contains a colon is not a network address.
        QCOMPARE(detectTransport("AB:CD", "1-2"), TransportType::Usb);
    }

    void everyProblemStateHasThreeLines() {
        for (DeviceState s : {DeviceState::Offline, DeviceState::Unauthorized,
                              DeviceState::NoPermissions, DeviceState::Connecting,
                              DeviceState::Recovery, DeviceState::Sideload,
                              DeviceState::Bootloader, DeviceState::Unknown,
                              DeviceState::Disconnected}) {
            const Guidance g = guidanceFor(s, "x");
            QVERIFY2(!g.what.isEmpty() && !g.cause.isEmpty() && !g.action.isEmpty(),
                     qPrintable(stateText(s)));
            QCOMPARE(g.text().count('\n'), 2);
        }
        QVERIFY(guidanceFor(DeviceState::Online).isEmpty());
    }

    void unauthorizedAndOfflineGetDifferentMessages() {
        QVERIFY(guidanceFor(DeviceState::Unauthorized).action !=
                guidanceFor(DeviceState::Offline).action);
        QVERIFY(guidanceFor(DeviceState::Unauthorized).action.contains("Allow USB debugging"));
        QVERIFY(guidanceFor(DeviceState::NoPermissions).action.contains("plugdev"));
    }

    void getpropAndInfo() {
        const QString text = "[ro.product.manufacturer]: [Google]\n"
                             "[ro.product.model]: [Pixel 7]\n"
                             "[ro.build.version.release]: [14]\n"
                             "[ro.build.version.sdk]: [34]\n"
                             "[persist.empty]: []\n"
                             "garbage line\n";
        const auto props = parseGetprop(text);
        QCOMPARE(props.value("ro.product.model"), QString("Pixel 7"));
        QVERIFY(props.contains("persist.empty"));
        QVERIFY(!props.contains("garbage line"));

        AdbDevice d;
        d.serial = "X";
        applyProps(d, props);
        QVERIFY(d.infoLoaded);
        QCOMPARE(d.manufacturer, QString("Google"));
        QCOMPARE(d.androidRelease, QString("14"));
        QCOMPARE(d.sdk, 34);
        QCOMPARE(d.model, QString("Pixel 7"));
    }

    void versionText() {
        QCOMPARE(parseVersion("Android Debug Bridge version 1.0.41\n"
                              "Version 34.0.5-10900879\nInstalled as /x/adb\n"),
                 QString("1.0.41 (34.0.5-10900879)"));
        QCOMPARE(parseVersion("something odd\nsecond"), QString("something odd"));
    }

    void frameDecoderHandlesSplitAndMultipleFrames() {
        FrameDecoder d;
        QByteArray out;
        QCOMPARE(d.next(&out), FrameDecoder::Result::NeedMore);

        d.append("00");
        QCOMPARE(d.next(&out), FrameDecoder::Result::NeedMore); // length itself is split
        d.append("05hel");
        QCOMPARE(d.next(&out), FrameDecoder::Result::NeedMore); // payload is split
        d.append("lo0000");
        QCOMPARE(d.next(&out), FrameDecoder::Result::Frame);
        QCOMPARE(out, QByteArray("hello"));
        QCOMPARE(d.next(&out), FrameDecoder::Result::Frame); // the empty frame "0000"
        QVERIFY(out.isEmpty());
        QCOMPARE(d.next(&out), FrameDecoder::Result::NeedMore);
    }

    void frameDecoderEmptyFrame() {
        FrameDecoder d;
        d.append("0000");
        QByteArray out = "stale";
        QCOMPARE(d.next(&out), FrameDecoder::Result::Frame);
        QVERIFY(out.isEmpty());
        QCOMPARE(d.next(&out), FrameDecoder::Result::NeedMore);
    }

    void frameDecoderTwoFramesInOneChunk() {
        FrameDecoder d;
        d.append("0003abc0002de");
        QByteArray out;
        QCOMPARE(d.next(&out), FrameDecoder::Result::Frame);
        QCOMPARE(out, QByteArray("abc"));
        QCOMPARE(d.next(&out), FrameDecoder::Result::Frame);
        QCOMPARE(out, QByteArray("de"));
        QCOMPARE(d.next(&out), FrameDecoder::Result::NeedMore);
    }

    void frameDecoderRejectsGarbage() {
        FrameDecoder d;
        d.append("zzzzdata");
        QByteArray out;
        QCOMPARE(d.next(&out), FrameDecoder::Result::Corrupt);
    }

    void requestEncoding() {
        QCOMPARE(encodeRequest("host:track-devices-l"), QByteArray("0014host:track-devices-l"));
        QCOMPARE(encodeRequest("host:version"), QByteArray("000chost:version"));
    }

    void adbSettingsAreSanitized() {
        AppSettings s;
        s.adbServerPort = 80;
        s.adbPath = "  /opt/adb  ";
        AppSettings c = s.sanitized();
        QCOMPARE(c.adbServerPort, limits::kAdbPortMin);
        QCOMPARE(c.adbPath, QString("/opt/adb"));
        s.adbServerPort = 99999;
        QCOMPARE(s.sanitized().adbServerPort, limits::kAdbPortMax);
        QCOMPARE(AppSettings{}.adbServerPort, 5038);
    }
};

QTEST_APPLESS_MAIN(TestAdbParser)
#include "tst_adbparser.moc"
