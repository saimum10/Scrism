#include "scrcpy/CameraInfo.h"
#include "scrcpy/ScrcpyErrors.h"

#include <QtTest>

using namespace scrism;

namespace {

const char* kPrefixed =
    "scrcpy 3.1 <https://github.com/Genymobile/scrcpy>\n"
    "[server] INFO: List of cameras:\n"
    "[server] INFO:     --camera-id=0    (back, 4000x3000, fps=[30, 15, 24])\n"
    "[server] INFO:         - 1280x720\n"
    "[server] INFO:         - 4000x3000\n"
    "[server] INFO:         - 1920x1080\n"
    "[server] INFO:         - 1920x1080\n"
    "[server] INFO:       High speed capture (--camera-high-speed):\n"
    "[server] INFO:         - 1280x720 (fps=[120, 240])\n"
    "[server] INFO:     --camera-id=1    (front, 3264x2448, fps=[15, 30])\n"
    "[server] INFO:         - 3264x2448\n"
    "[server] INFO:         - 640x480\n";

} // namespace

class TestCameraList : public QObject {
    Q_OBJECT
private slots:
    void camerasSizesAndRatesAreRead() {
        const QList<CameraInfo> cameras = parseCameraList(QString::fromLatin1(kPrefixed));
        QCOMPARE(cameras.size(), 2);

        QCOMPARE(cameras[0].id, QString("0"));
        QCOMPARE(cameras[0].facing, QString("back"));
        QCOMPARE(cameras[0].largest.text(), QString("4000x3000"));
        QCOMPARE(cameras[0].fps, (QList<int>{15, 24, 30})); // sorted
        // largest first, duplicates and high speed sizes left out
        QCOMPARE(cameras[0].sizes.size(), 3);
        QCOMPARE(cameras[0].sizes[0].text(), QString("4000x3000"));
        QCOMPARE(cameras[0].sizes[1].text(), QString("1920x1080"));
        QCOMPARE(cameras[0].sizes[2].text(), QString("1280x720"));

        QCOMPARE(cameras[1].id, QString("1"));
        QCOMPARE(cameras[1].facing, QString("front"));
        QCOMPARE(cameras[1].sizes.size(), 2);
        QCOMPARE(cameras[1].sizes.first().text(), QString("3264x2448"));
    }

    void outputWithoutPrefixAndWithCrLfIsRead() {
        const QList<CameraInfo> cameras = parseCameraList(
            "List of cameras:\r\n    --camera-id=2    (external, 1920x1080, fps=[30])\r\n");
        QCOMPARE(cameras.size(), 1);
        QCOMPARE(cameras[0].facing, QString("external"));
        // --list-cameras has no size lines: the heading size is the only one.
        QCOMPARE(cameras[0].sizes.size(), 1);
        QCOMPARE(cameras[0].sizes[0].text(), QString("1920x1080"));
    }

    void textWithoutCamerasGivesAnEmptyList() {
        QVERIFY(parseCameraList(QString()).isEmpty());
        QVERIFY(parseCameraList("[server] INFO: List of cameras:\n").isEmpty());
        QVERIFY(parseCameraList("        - 1920x1080\n").isEmpty()); // size without a camera
        QVERIFY(parseCameraList("ERROR: Could not find any camera\n").isEmpty());
    }

    void sizesAreParsedStrictly_data() {
        QTest::addColumn<QString>("text");
        QTest::addColumn<bool>("valid");
        QTest::newRow("normal") << "1920x1080" << true;
        QTest::newRow("spaces") << " 640 x 480 " << true;
        QTest::newRow("zero") << "0x480" << false;
        QTest::newRow("text") << "big" << false;
        QTest::newRow("extra") << "1920x1080 --no-control" << false;
        QTest::newRow("empty") << "" << false;
        QTest::newRow("too long") << "123456x10" << false;
    }

    void sizesAreParsedStrictly() {
        QFETCH(QString, text);
        QFETCH(bool, valid);
        QCOMPARE(parseCameraSize(text), valid);
    }

    void androidBefore12IsExplained() {
        AdbDevice old;
        old.sdk = 30;
        old.androidRelease = "11";
        const Guidance g = cameraAndroidProblem(old);
        QVERIFY(!g.isEmpty());
        QVERIFY(g.what.contains("Android 12"));
        QVERIFY(g.cause.contains("11"));
        QVERIFY(!g.action.isEmpty());

        AdbDevice current;
        current.sdk = 34;
        QVERIFY(cameraAndroidProblem(current).isEmpty());
        AdbDevice unknown; // info not read yet: not a reason to refuse
        QVERIFY(cameraAndroidProblem(unknown).isEmpty());
        AdbDevice edge;
        edge.sdk = kCameraMinSdk;
        QVERIFY(cameraAndroidProblem(edge).isEmpty());
    }

    void cameraFailuresGetSpecificExplanations_data() {
        QTest::addColumn<QStringList>("lines");
        QTest::addColumn<int>("exitCode");
        QTest::addColumn<int>("kind");
        auto k = [](ScrcpyFailure f) { return static_cast<int>(f); };

        QTest::newRow("android too old")
            << QStringList{"[server] ERROR: Camera mirroring is not supported before Android 12"}
            << 1 << k(ScrcpyFailure::CameraAndroidTooOld);
        QTest::newRow("camera in use")
            << QStringList{"[server] ERROR: android.hardware.camera2.CameraAccessException: "
                           "CAMERA_IN_USE (4): The camera device is in use already"}
            << 1 << k(ScrcpyFailure::CameraBusy);
        QTest::newRow("camera disabled")
            << QStringList{"CameraAccessException: CAMERA_DISABLED (1): disabled by policy"} << 1
            << k(ScrcpyFailure::CameraDenied);
        QTest::newRow("no such camera")
            << QStringList{"[server] ERROR: Could not find any camera matching the options"} << 1
            << k(ScrcpyFailure::CameraNotFound);
        QTest::newRow("bad size")
            << QStringList{"[server] ERROR: Camera size 1234x567 is not supported"} << 1
            << k(ScrcpyFailure::CameraSize);
        // Problems that are not about the camera keep their normal explanation.
        QTest::newRow("unauthorized") << QStringList{"adb: error: device unauthorized."} << 1
                                      << k(ScrcpyFailure::DeviceUnauthorized);
        QTest::newRow("disconnect code") << QStringList{} << kScrcpyExitDeviceDisconnected
                                         << k(ScrcpyFailure::DeviceLost);
        QTest::newRow("unknown") << QStringList{"something odd"} << 5
                                 << k(ScrcpyFailure::Generic);
    }

    void cameraFailuresGetSpecificExplanations() {
        QFETCH(QStringList, lines);
        QFETCH(int, exitCode);
        QFETCH(int, kind);
        const ScrcpyDiagnosis d = diagnoseCameraFailure(lines, exitCode, false);
        QCOMPARE(static_cast<int>(d.kind), kind);
        QVERIFY(!d.guidance.what.isEmpty());
        QVERIFY(!d.guidance.action.isEmpty());
    }

    void anEncoderFailureIsExplainedForTheCamera() {
        const ScrcpyDiagnosis d = diagnoseCameraFailure(
            {"[server] ERROR: Exception on thread Thread[video,5,main]",
             "android.media.MediaCodec$CodecException: Error 0xfffffc0e"},
            1, false);
        QCOMPARE(d.kind, ScrcpyFailure::EncoderFailed);
        QVERIFY(d.guidance.what.contains("camera"));
        QVERIFY(d.guidance.cause.contains("screen mirroring"));
    }

    void aCrashIsStillACrash() {
        const ScrcpyDiagnosis d =
            diagnoseCameraFailure({"CAMERA_IN_USE"}, 0, /*crashed=*/true);
        QCOMPARE(d.kind, ScrcpyFailure::Crashed);
    }

    void progressLinesAboutCamerasAreNotProblems() {
        // A normal start prints lines with "camera" in them; they must not decide.
        const ScrcpyDiagnosis d = diagnoseCameraFailure(
            {"[server] INFO: Camera: back (0) 1920x1080 at 30 fps", "ERROR: Server connection failed"},
            1, false);
        QCOMPARE(d.kind, ScrcpyFailure::ServerConnection);
    }
};

QTEST_MAIN(TestCameraList)
#include "tst_cameralist.moc"
