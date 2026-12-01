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
          "--camera-facing", "--camera-id", "--camera-size", "--camera-fps", "--no-audio",
          "--capture-orientation", "--no-playback", "--v4l2-sink", "--v4l2-buffer"}) {
        c.flags.insert(QString::fromLatin1(flag));
    }
    return c;
}

WebcamOptions baseOptions() {
    WebcamOptions o;
    o.serial = "ABC123";
    o.videoDevice = "/dev/video10";
    return o;
}

} // namespace

class TestWebcamArgs : public QObject {
    Q_OBJECT
private slots:
    void theDefaultWebcamSendsTheCameraToTheDeviceWithoutAWindow() {
        const BuiltArgs built = buildWebcamArgs(baseOptions(), fullCaps());
        QVERIFY2(built.ok(), qPrintable(built.error));
        const QStringList expected = {"--serial=ABC123",       "--video-source=camera",
                                      "--camera-facing=back",  "--video-bit-rate=8M",
                                      "--no-audio",            "--v4l2-sink=/dev/video10",
                                      "--no-playback"};
        QCOMPARE(built.args, expected);
        QVERIFY(built.skipped.isEmpty());
    }

    void everyOptionBecomesItsArgument() {
        WebcamOptions o = baseOptions();
        o.cameraId = "1";
        o.size = "1920x1080";
        o.fps = 30;
        o.bitrateMbps = 12;
        o.orientation = "flip90";
        o.bufferMs = 200;
        const BuiltArgs built = buildWebcamArgs(o, fullCaps());
        QVERIFY2(built.ok(), qPrintable(built.error));
        for (const char* arg : {"--serial=ABC123", "--video-source=camera", "--camera-id=1",
                                "--camera-size=1920x1080", "--camera-fps=30",
                                "--video-bit-rate=12M", "--no-audio", "--capture-orientation=flip90",
                                "--v4l2-buffer=200", "--v4l2-sink=/dev/video10", "--no-playback"}) {
            QVERIFY2(built.args.contains(arg), arg);
        }
        // One camera choice only: scrcpy refuses --camera-id with --camera-facing.
        for (const QString& a : built.args) {
            QVERIFY(!a.startsWith("--camera-facing"));
        }
    }

    void aSizeLimitReplacesAFixedSize() {
        WebcamOptions o = baseOptions();
        o.maxSize = 1280;
        const BuiltArgs built = buildWebcamArgs(o, fullCaps());
        QVERIFY(built.ok());
        QVERIFY(built.args.contains("--max-size=1280"));
    }

    void aFixedSizeAndALimitTogetherAreRefused() {
        WebcamOptions o = baseOptions();
        o.size = "1280x720";
        o.maxSize = 1280;
        const BuiltArgs built = buildWebcamArgs(o, fullCaps());
        QVERIFY(!built.ok());
        QVERIFY(built.args.isEmpty());
    }

    void thePreviewKeepsScrcpysWindow() {
        WebcamOptions o = baseOptions();
        o.preview = true;
        o.windowTitle = "Scrism Webcam - Pixel 7";
        const BuiltArgs built = buildWebcamArgs(o, fullCaps());
        QVERIFY(built.ok());
        QVERIFY(!built.args.contains("--no-playback"));
        QVERIFY(built.args.contains("--window-title=Scrism Webcam - Pixel 7"));
        QVERIFY(built.args.contains("--v4l2-sink=/dev/video10"));
        QVERIFY(built.args.contains("--no-audio")); // still no sound
    }

    void withoutAPreviewThereIsNoWindowTitle() {
        WebcamOptions o = baseOptions();
        o.windowTitle = "ignored";
        const BuiltArgs built = buildWebcamArgs(o, fullCaps());
        for (const QString& a : built.args) {
            QVERIFY2(!a.startsWith("--window-title"), qPrintable(a));
        }
    }

    void theStreamIsRotatedNotJustTheWindow() {
        WebcamOptions o = baseOptions();
        o.orientation = "90";
        const BuiltArgs built = buildWebcamArgs(o, fullCaps());
        QVERIFY(built.args.contains("--capture-orientation=90"));
        for (const QString& a : built.args) {
            QVERIFY2(!a.contains("display-orientation"), qPrintable(a));
        }
    }

    void theMicrophoneIsNeverUsed() {
        WebcamOptions o = baseOptions();
        o.preview = true;
        QVERIFY(buildWebcamArgs(o, fullCaps()).args.contains("--no-audio"));
    }

    void noWindowOptionsAreSent() {
        const BuiltArgs built = buildWebcamArgs(baseOptions(), fullCaps());
        for (const QString& a : built.args) {
            QVERIFY2(!a.startsWith("--fullscreen") && !a.startsWith("--always-on-top") &&
                         !a.startsWith("--window-borderless"),
                     qPrintable(a));
        }
    }

    void onlyDevVideoPathsAreAccepted() {
        for (const QString& bad : {QString(), QString("/dev/sda"), QString("/dev/video"),
                                   QString("/dev/video1 --x"), QString("video1"),
                                   QString("/tmp/x/video1"), QString("/dev/video1\n")}) {
            WebcamOptions o = baseOptions();
            o.videoDevice = bad;
            const BuiltArgs built = buildWebcamArgs(o, fullCaps());
            QVERIFY2(!built.ok(), qPrintable(bad));
            QVERIFY(built.error.contains("video device"));
            QVERIFY(built.args.isEmpty());
        }
    }

    void aScrcpyWithoutV4l2SupportIsReported() {
        ScrcpyCapabilities caps = fullCaps();
        caps.flags.remove("--v4l2-sink");
        const BuiltArgs built = buildWebcamArgs(baseOptions(), caps);
        QVERIFY(!built.ok());
        QVERIFY2(built.error.contains("--v4l2-sink"), qPrintable(built.error));
        QVERIFY(built.error.contains("3.1"));
        QVERIFY(built.args.isEmpty());
    }

    void aScrcpyWithoutCameraSupportIsReported() {
        ScrcpyCapabilities caps = fullCaps();
        caps.flags.remove("--video-source");
        const BuiltArgs built = buildWebcamArgs(baseOptions(), caps);
        QVERIFY(!built.ok());
        QVERIFY(built.error.contains("camera"));
    }

    void invalidValuesAreRefusedWithAnExplanation() {
        {
            WebcamOptions o = baseOptions();
            o.orientation = "45";
            QVERIFY(buildWebcamArgs(o, fullCaps()).error.contains("orientation"));
        }
        {
            WebcamOptions o = baseOptions();
            o.bufferMs = 5000;
            QVERIFY(buildWebcamArgs(o, fullCaps()).error.contains("buffer"));
        }
        {
            WebcamOptions o = baseOptions();
            o.bufferMs = -1;
            QVERIFY(!buildWebcamArgs(o, fullCaps()).ok());
        }
        {
            WebcamOptions o = baseOptions();
            o.size = "big";
            QVERIFY(buildWebcamArgs(o, fullCaps()).error.contains("size"));
        }
        {
            WebcamOptions o = baseOptions();
            o.fps = 999;
            QVERIFY(buildWebcamArgs(o, fullCaps()).error.contains("frame rate"));
        }
        {
            WebcamOptions o = baseOptions();
            o.facing = "up";
            QVERIFY(!buildWebcamArgs(o, fullCaps()).ok());
        }
        {
            WebcamOptions o = baseOptions();
            o.serial.clear();
            QVERIFY(!buildWebcamArgs(o, fullCaps()).ok());
        }
    }

    void optionsThisScrcpyDoesNotKnowAreSkippedNotSent() {
        ScrcpyCapabilities caps = fullCaps();
        caps.flags.remove("--capture-orientation");
        caps.flags.remove("--v4l2-buffer");
        caps.flags.remove("--no-playback");
        WebcamOptions o = baseOptions();
        o.orientation = "90";
        o.bufferMs = 100;
        const BuiltArgs built = buildWebcamArgs(o, caps);
        QVERIFY2(built.ok(), qPrintable(built.error));
        QVERIFY(!built.args.contains("--capture-orientation=90"));
        QVERIFY(!built.args.contains("--v4l2-buffer=100"));
        QVERIFY(!built.args.contains("--no-playback"));
        QVERIFY(built.args.contains("--v4l2-sink=/dev/video10"));
        QCOMPARE(built.skipped.size(), 3);
    }

    void theOlderPlaybackOptionIsUsedWhenOnlyItIsKnown() {
        ScrcpyCapabilities caps = fullCaps();
        caps.flags.remove("--no-playback");
        caps.flags.insert("--no-video-playback");
        const BuiltArgs built = buildWebcamArgs(baseOptions(), caps);
        QVERIFY(built.ok());
        QVERIFY(built.args.contains("--no-video-playback"));
        QVERIFY(built.skipped.isEmpty());
    }

    void theCameraBuilderIsUnchanged() {
        // The webcam builds on buildCameraArgs(); the camera page must not notice.
        CameraOptions c;
        c.serial = "ABC123";
        const BuiltArgs built = buildCameraArgs(c, fullCaps());
        QVERIFY(built.ok());
        for (const QString& a : built.args) {
            QVERIFY2(!a.contains("v4l2") && a != "--no-playback", qPrintable(a));
        }
    }
};

QTEST_MAIN(TestWebcamArgs)
#include "tst_webcamargs.moc"
