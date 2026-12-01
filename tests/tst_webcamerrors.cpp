#include "scrcpy/ScrcpyErrors.h"

#include <QtTest>

using namespace scrism;

class TestWebcamErrors : public QObject {
    Q_OBJECT
private:
    static ScrcpyDiagnosis diagnose(const QStringList& lines, int code = 1, bool crashed = false) {
        return diagnoseWebcamFailure(lines, code, crashed);
    }
    static void threeLines(const ScrcpyDiagnosis& d) {
        QVERIFY(!d.guidance.what.isEmpty());
        QVERIFY(!d.guidance.cause.isEmpty());
        QVERIFY(!d.guidance.action.isEmpty());
    }

private slots:
    void aDeviceWithoutPermissionIsExplained() {
        const auto d = diagnose({"INFO: scrcpy 3.1", "ERROR: Failed to open output device: "
                                                       "/dev/video10 (Permission denied)"});
        QCOMPARE(d.kind, ScrcpyFailure::VideoDeviceDenied);
        threeLines(d);
        QVERIFY(d.guidance.action.contains("video"));
    }

    void aBusyDeviceIsExplained() {
        const auto d = diagnose({"ERROR: Could not open v4l2 sink /dev/video10: Device or "
                                 "resource busy"});
        QCOMPARE(d.kind, ScrcpyFailure::VideoDeviceBusy);
        threeLines(d);
    }

    void aVanishedDeviceIsExplained() {
        const auto d = diagnose({"ERROR: Failed to open output device: /dev/video10 (No such "
                                 "file or directory)"});
        QCOMPARE(d.kind, ScrcpyFailure::VideoDeviceMissing);
        threeLines(d);
        QVERIFY(d.guidance.action.contains("Refresh"));
    }

    void aDeviceThatRefusesTheFormatIsExplained() {
        const auto d = diagnose({"[video4linux2,v4l2 @ 0x55] ioctl(VIDIOC_S_FMT): Invalid "
                                 "argument"});
        QCOMPARE(d.kind, ScrcpyFailure::VideoDeviceRejected);
        threeLines(d);
        QVERIFY(d.guidance.cause.contains("v4l2loopback"));
    }

    void anUnknownDeviceProblemStillPointsAtTheDevice() {
        const auto d = diagnose({"ERROR: v4l2 sink exploded"});
        QCOMPARE(d.kind, ScrcpyFailure::VideoDeviceFailed);
        threeLines(d);
    }

    void progressLinesAreNotMistakenForProblems() {
        // The success line names v4l2 and the device; the failure is a camera one.
        const auto d = diagnose({"INFO: v4l2 sink started to device: /dev/video10",
                                 "[server] ERROR: android.hardware.camera2.CameraAccessException: "
                                 "CAMERA_IN_USE (4): The camera device is in use already"});
        QCOMPARE(d.kind, ScrcpyFailure::CameraBusy);
    }

    void phoneCameraProblemsAreExplainedAsCameraProblems() {
        const auto d = diagnose({"[server] ERROR: Could not find camera size 4000x3000"});
        QCOMPARE(d.kind, ScrcpyFailure::CameraSize);
    }

    void otherProblemsKeepTheirExplanation() {
        QCOMPARE(diagnose({"ERROR: Server connection failed"}).kind,
                 ScrcpyFailure::ServerConnection);
        QCOMPARE(diagnose({"WARN: Device disconnected"}, 2).kind, ScrcpyFailure::DeviceLost);
        QCOMPARE(diagnose({"ERROR: something else"}, 7).kind, ScrcpyFailure::Generic);
        const auto encoder = diagnose({"ERROR: Could not open codec"});
        QCOMPARE(encoder.kind, ScrcpyFailure::EncoderFailed);
        QVERIFY(encoder.guidance.what.contains("camera"));
    }

    void aCrashIsACrash() {
        const auto d = diagnose({"ERROR: Failed to open output device: /dev/video10 (Permission "
                                 "denied)"},
                                -1, true);
        QCOMPARE(d.kind, ScrcpyFailure::Crashed);
    }

    void theCameraDiagnosisIsUnchanged() {
        // A video device message means nothing to a plain camera session.
        const auto d = diagnoseCameraFailure({"ERROR: Failed to open output device: /dev/video10 "
                                              "(Permission denied)"},
                                             1, false);
        QVERIFY(d.kind != ScrcpyFailure::VideoDeviceDenied);
    }
};

QTEST_MAIN(TestWebcamErrors)
#include "tst_webcamerrors.moc"
