#include "scrcpy/ScrcpyErrors.h"

#include <QtTest>

using namespace scrism;

class TestScrcpyErrors : public QObject {
    Q_OBJECT
private slots:
    void knownMessagesGetSpecificExplanations_data() {
        QTest::addColumn<QStringList>("lines");
        QTest::addColumn<int>("exitCode");
        QTest::addColumn<int>("kind");
        auto k = [](ScrcpyFailure f) { return static_cast<int>(f); };

        QTest::newRow("no device") << QStringList{"ERROR: Could not find any ADB device"} << 1
                                   << k(ScrcpyFailure::DeviceNotFound);
        QTest::newRow("serial missing")
            << QStringList{"adb: device 'ABC' not found"} << 1 << k(ScrcpyFailure::DeviceNotFound);
        QTest::newRow("unauthorized")
            << QStringList{"adb: error: device unauthorized."} << 1
            << k(ScrcpyFailure::DeviceUnauthorized);
        QTest::newRow("offline") << QStringList{"error: device offline"} << 1
                                 << k(ScrcpyFailure::DeviceOffline);
        QTest::newRow("server connection")
            << QStringList{"ERROR: Server connection failed"} << 1
            << k(ScrcpyFailure::ServerConnection);
        QTest::newRow("control blocked")
            << QStringList{"java.lang.SecurityException: Injecting input events requires the "
                           "caller to have the INJECT_EVENTS permission."}
            << 1 << k(ScrcpyFailure::ControlBlocked);
        QTest::newRow("encoder")
            << QStringList{"[server] ERROR: Exception on thread Thread[video,5,main]",
                           "android.media.MediaCodec$CodecException: Error 0xfffffc0e"}
            << 1 << k(ScrcpyFailure::EncoderFailed);
        QTest::newRow("display")
            << QStringList{"ERROR: Could not initialize SDL: No available video device"} << 1
            << k(ScrcpyFailure::DisplayFailed);
        QTest::newRow("server file")
            << QStringList{"ERROR: Could not find scrcpy-server"} << 1
            << k(ScrcpyFailure::ServerFileMissing);
        QTest::newRow("adb missing")
            << QStringList{"ERROR: Could not execute adb"} << 1 << k(ScrcpyFailure::AdbProblem);
        QTest::newRow("disconnect text")
            << QStringList{"ERROR: Device disconnected"} << 1 << k(ScrcpyFailure::DeviceLost);
        QTest::newRow("disconnect exit code") << QStringList{} << kScrcpyExitDeviceDisconnected
                                              << k(ScrcpyFailure::DeviceLost);
        QTest::newRow("unknown") << QStringList{"something odd"} << 5
                                 << k(ScrcpyFailure::Generic);
    }

    void knownMessagesGetSpecificExplanations() {
        QFETCH(QStringList, lines);
        QFETCH(int, exitCode);
        QFETCH(int, kind);
        const ScrcpyDiagnosis d = diagnoseScrcpyFailure(lines, exitCode, false);
        QCOMPARE(static_cast<int>(d.kind), kind);
        // Every explanation has the three parts: what, likely cause, what to do.
        QVERIFY(!d.guidance.what.isEmpty());
        QVERIFY(!d.guidance.cause.isEmpty());
        QVERIFY(!d.guidance.action.isEmpty());
    }

    void genericExplanationNamesTheExitCode() {
        const ScrcpyDiagnosis d = diagnoseScrcpyFailure({"something odd"}, 5, false);
        QVERIFY(d.guidance.what.contains("5"));
    }

    void crashNamesTheSignal() {
        const auto segv = diagnoseScrcpyFailure({}, 11, true);
        QCOMPARE(segv.kind, ScrcpyFailure::Crashed);
        QVERIFY(segv.guidance.cause.contains("signal 11"));
        const auto killed = diagnoseScrcpyFailure({}, 9, true);
        QCOMPARE(killed.kind, ScrcpyFailure::Crashed);
        QVERIFY(killed.guidance.cause.contains("ran out of memory"));
        const auto other = diagnoseScrcpyFailure({}, 15, true);
        QVERIFY(other.guidance.cause.contains("signal 15"));
        const auto unknown = diagnoseScrcpyFailure({}, 0, true);
        QVERIFY(!unknown.guidance.cause.isEmpty());
    }

    void missingLibraryNamesTheLibrary() {
        const auto d = diagnoseScrcpyFailure(
            {"scrcpy: error while loading shared libraries: libSDL2-2.0.so.0: cannot open shared "
             "object file: No such file or directory"},
            127, false);
        QCOMPARE(d.kind, ScrcpyFailure::MissingLibrary);
        QVERIFY(d.guidance.cause.contains("libSDL2-2.0.so.0"));
        QVERIFY(!d.guidance.action.isEmpty());
        const auto bare = diagnoseScrcpyFailure({"cannot open shared object file"}, 127, false);
        QCOMPARE(bare.kind, ScrcpyFailure::MissingLibrary);
        QVERIFY(!bare.guidance.cause.isEmpty());
    }

    void crashIsRecognisedWhateverWasPrinted() {
        const ScrcpyDiagnosis d =
            diagnoseScrcpyFailure({"ERROR: Server connection failed"}, -1, true);
        QCOMPARE(d.kind, ScrcpyFailure::Crashed);
    }

    void progressMessagesDoNotCauseAFalseDiagnosis() {
        // Every healthy start prints the encoder name; it must not look like an encoder failure.
        const ScrcpyDiagnosis d = diagnoseScrcpyFailure(
            {"[server] INFO: Using video encoder: 'OMX.qcom.video.encoder.avc'",
             "ERROR: Server connection failed"},
            1, false);
        QCOMPARE(d.kind, ScrcpyFailure::ServerConnection);
    }
};

QTEST_APPLESS_MAIN(TestScrcpyErrors)
#include "tst_scrcpyerrors.moc"
