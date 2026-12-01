#include "scrcpy/ScrcpyArgsBuilder.h"
#include "scrcpy/ScrcpyCapabilities.h"

#include <QtTest>

using namespace scrism;

namespace {

ScrcpyCapabilities fullCaps() {
    ScrcpyCapabilities c;
    c.version = "3.1";
    for (const char* flag :
         {"--serial", "--max-size", "--video-bit-rate", "--fullscreen", "--always-on-top",
          "--window-borderless", "--display-orientation", "--window-title", "--video-source",
          "--camera-facing", "--camera-id", "--camera-size", "--camera-fps", "--no-audio"}) {
        c.flags.insert(QString::fromLatin1(flag));
    }
    return c;
}

CameraOptions baseOptions() {
    CameraOptions o;
    o.serial = "ABC123";
    return o;
}

} // namespace

class TestCameraArgs : public QObject {
    Q_OBJECT
private slots:
    void everyOptionBecomesItsArgument() {
        CameraOptions o = baseOptions();
        o.cameraId = "1";
        o.size = "1920x1080";
        o.fps = 30;
        o.bitrateMbps = 12;
        o.orientation = "flip90";
        o.fullscreen = true;
        o.alwaysOnTop = true;
        o.borderless = true;
        o.windowTitle = "Scrism Camera - Pixel 7";

        const BuiltArgs built = buildCameraArgs(o, fullCaps());
        QVERIFY2(built.ok(), qPrintable(built.error));
        QVERIFY(built.skipped.isEmpty());
        const QStringList expected = {"--serial=ABC123",
                                      "--video-source=camera",
                                      "--camera-id=1",
                                      "--camera-size=1920x1080",
                                      "--camera-fps=30",
                                      "--video-bit-rate=12M",
                                      "--no-audio",
                                      "--display-orientation=flip90",
                                      "--fullscreen",
                                      "--always-on-top",
                                      "--window-borderless",
                                      "--window-title=Scrism Camera - Pixel 7"};
        QCOMPARE(built.args, expected);
    }

    void defaultsChooseTheBackCameraAndSendNoSizeOrFps() {
        const BuiltArgs built = buildCameraArgs(baseOptions(), fullCaps());
        QVERIFY(built.ok());
        const QStringList expected = {"--serial=ABC123", "--video-source=camera",
                                      "--camera-facing=back", "--video-bit-rate=8M",
                                      "--no-audio"};
        QCOMPARE(built.args, expected);
    }

    void aCameraIdAndAFacingAreNeverSentTogether() {
        CameraOptions o = baseOptions();
        o.facing = "front";
        o.cameraId = "2";
        const BuiltArgs built = buildCameraArgs(o, fullCaps());
        QVERIFY(built.ok());
        QVERIFY(built.args.contains("--camera-id=2"));
        for (const QString& arg : built.args) {
            QVERIFY2(!arg.startsWith("--camera-facing"), qPrintable(arg));
        }
    }

    void theFrontCameraIsChosenByFacing() {
        CameraOptions o = baseOptions();
        o.facing = "front";
        const BuiltArgs built = buildCameraArgs(o, fullCaps());
        QVERIFY(built.args.contains("--camera-facing=front"));
    }

    void theMicrophoneIsOffUnlessAskedFor() {
        CameraOptions o = baseOptions();
        o.microphone = true;
        const BuiltArgs built = buildCameraArgs(o, fullCaps());
        QVERIFY(!built.args.contains("--no-audio"));
    }

    void aResolutionLimitIsUsedWithoutAFixedSize() {
        CameraOptions o = baseOptions();
        o.maxSize = 1280;
        const BuiltArgs built = buildCameraArgs(o, fullCaps());
        QVERIFY(built.ok());
        QVERIFY(built.args.contains("--max-size=1280"));
        for (const QString& arg : built.args) {
            QVERIFY2(!arg.startsWith("--camera-size"), qPrintable(arg));
        }
    }

    void aFixedSizeAndAResolutionLimitAreRefused() {
        CameraOptions o = baseOptions();
        o.size = "1920x1080";
        o.maxSize = 1280;
        const BuiltArgs built = buildCameraArgs(o, fullCaps());
        QVERIFY(!built.ok());
        QVERIFY(built.args.isEmpty());
        QVERIFY(built.error.contains("cannot be combined"));
    }

    void invalidValuesAreRefused_data() {
        QTest::addColumn<QString>("what");
        QTest::addRow("no serial") << "serial";
        QTest::addRow("bad facing") << "facing";
        QTest::addRow("bad id") << "id";
        QTest::addRow("bad size") << "size";
        QTest::addRow("limit too small") << "limit";
        QTest::addRow("fps too high") << "fps";
        QTest::addRow("bitrate too high") << "bitrate";
        QTest::addRow("bad orientation") << "orientation";
    }

    void invalidValuesAreRefused() {
        QFETCH(QString, what);
        CameraOptions o = baseOptions();
        if (what == "serial") {
            o.serial.clear();
        } else if (what == "facing") {
            o.facing = "left";
        } else if (what == "id") {
            o.cameraId = "0 --no-control";
        } else if (what == "size") {
            o.size = "big";
        } else if (what == "limit") {
            o.maxSize = 10;
        } else if (what == "fps") {
            o.fps = 500;
        } else if (what == "bitrate") {
            o.bitrateMbps = 1000;
        } else if (what == "orientation") {
            o.orientation = "45";
        }
        const BuiltArgs built = buildCameraArgs(o, fullCaps());
        QVERIFY(!built.ok());
        QVERIFY(built.args.isEmpty());
        QVERIFY(!built.error.isEmpty());
    }

    void aScrcpyWithoutCameraSupportIsRefusedWithItsVersion() {
        ScrcpyCapabilities old = fullCaps();
        old.version = "2.0";
        old.flags.remove("--video-source");
        QVERIFY(!old.supportsCamera());
        const BuiltArgs built = buildCameraArgs(baseOptions(), old);
        QVERIFY(!built.ok());
        QVERIFY(built.error.contains("2.2"));
        QVERIFY(built.error.contains("2.0"));
    }

    void unsupportedOptionsAreLeftOutAndNamed() {
        ScrcpyCapabilities caps = fullCaps();
        caps.flags.remove("--camera-fps");
        caps.flags.remove("--no-audio");
        CameraOptions o = baseOptions();
        o.fps = 30;
        const BuiltArgs built = buildCameraArgs(o, caps);
        QVERIFY(built.ok());
        QCOMPARE(built.skipped.size(), 2);
        for (const QString& arg : built.args) {
            QVERIFY2(!arg.startsWith("--camera-fps") && arg != "--no-audio", qPrintable(arg));
        }
    }

    void withoutCameraIdSupportTheFacingIsUsedInstead() {
        ScrcpyCapabilities caps = fullCaps();
        caps.flags.remove("--camera-id");
        CameraOptions o = baseOptions();
        o.cameraId = "1";
        o.facing = "front";
        const BuiltArgs built = buildCameraArgs(o, caps);
        QVERIFY(built.ok());
        QVERIFY(built.args.contains("--camera-facing=front"));
        QVERIFY(!built.skipped.isEmpty());
    }

    void theOlderBitrateAndOrientationNamesAreUsedWhenThatIsAllThereIs() {
        ScrcpyCapabilities caps = fullCaps();
        caps.flags.remove("--video-bit-rate");
        caps.flags.remove("--display-orientation");
        caps.flags.insert("--bit-rate");
        caps.flags.insert("--orientation");
        CameraOptions o = baseOptions();
        o.orientation = "90";
        const BuiltArgs built = buildCameraArgs(o, caps);
        QVERIFY(built.args.contains("--bit-rate=8M"));
        QVERIFY(built.args.contains("--orientation=90"));
    }
};

QTEST_MAIN(TestCameraArgs)
#include "tst_cameraargs.moc"
