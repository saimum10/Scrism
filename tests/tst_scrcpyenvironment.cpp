#include "FakeScrcpyProgram.h"
#include "adb/AdbClient.h"
#include "scrcpy/ScrcpyCapabilities.h"
#include "scrcpy/ScrcpyEnvironment.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace scrism;

namespace {
// Restores PATH when the test ends, so a test can hide the real scrcpy.
struct PathGuard {
    QByteArray saved = qgetenv("PATH");
    ~PathGuard() { qputenv("PATH", saved); }
};
} // namespace

class TestScrcpyEnvironment : public QObject {
    Q_OBJECT
private slots:
    void parsesTheVersionLine() {
        QCOMPARE(parseScrcpyVersion("scrcpy 3.1 <https://github.com/Genymobile/scrcpy>\n"
                                    "    dependencies: ffmpeg 7.1\n"),
                 QString("3.1"));
        QCOMPARE(parseScrcpyVersion("scrcpy 2.4-dev <x>"), QString("2.4-dev"));
        QVERIFY(parseScrcpyVersion("hello world").isEmpty());
        QVERIFY(parseScrcpyVersion("").isEmpty());
    }

    void collectsEveryLongOptionFromTheHelp() {
        const QSet<QString> flags = parseScrcpyFlags(
            "Usage: scrcpy [options]\n\n"
            "    -b, --video-bit-rate=value\n"
            "        Encode the video at the given bit-rate.\n"
            "    --no-control\n"
            "    -m, --max-size=value\n"
            "    --window-borderless\n"
            "Not an option: well--known, and a lone -- too.\n");
        QVERIFY(flags.contains("--video-bit-rate"));
        QVERIFY(flags.contains("--no-control"));
        QVERIFY(flags.contains("--max-size"));
        QVERIFY(flags.contains("--window-borderless"));
        QVERIFY(!flags.contains("--known"));
        QVERIFY(!flags.contains("--"));
    }

    void becomesReadyWithAWorkingProgram() {
        QTemporaryDir tmp;
        QVERIFY(writeFakeScrcpy(tmp.path() + "/scrcpy"));
        AdbClient adb;
        ScrcpyEnvironment env(adb);
        QSignalSpy changed(&env, &ScrcpyEnvironment::changed);
        env.configure(tmp.path() + "/bin", tmp.path() + "/scrcpy");
        QCOMPARE(env.state(), ScrcpyEnvironment::State::Probing);
        QTRY_COMPARE_WITH_TIMEOUT(env.state(), ScrcpyEnvironment::State::Ready, 8000);
        QCOMPARE(env.capabilities().version, QString("3.1"));
        QVERIFY(env.capabilities().supports("--max-fps"));
        QVERIFY(env.capabilities().supports("--serial"));
        QVERIFY(env.capabilities().supports("--camera-facing")); // listed by the fake since Phase 5
        QVERIFY(!env.capabilities().supports("--no-such-option"));
        QCOMPARE(env.path(), tmp.path() + "/scrcpy");
        QVERIFY(env.serverPath().isEmpty());
    }

    void configuringTheSameProgramAgainDoesNotProbeAgain() {
        QTemporaryDir tmp;
        QVERIFY(writeFakeScrcpy(tmp.path() + "/scrcpy"));
        AdbClient adb;
        ScrcpyEnvironment env(adb);
        env.configure(tmp.path(), tmp.path() + "/scrcpy");
        QTRY_COMPARE_WITH_TIMEOUT(env.state(), ScrcpyEnvironment::State::Ready, 8000);
        QSignalSpy changed(&env, &ScrcpyEnvironment::changed);
        env.configure(tmp.path(), tmp.path() + "/scrcpy");
        QCOMPARE(changed.count(), 0);
        QCOMPARE(env.state(), ScrcpyEnvironment::State::Ready);
    }

    void scrcpyGetsTheAdbProgramAndServerFile() {
        QTemporaryDir tmp;
        QVERIFY(writeFakeScrcpy(tmp.path() + "/scrcpy"));
        QFile server(tmp.path() + "/scrcpy-server");
        QVERIFY(server.open(QIODevice::WriteOnly));
        server.write("jar");
        server.close();

        AdbClient adb;
        AdbConfig config;
        config.adbPath = "/opt/platform-tools/adb";
        config.source = AdbSource::Custom;
        config.serverPort = 5111;
        adb.setConfig(config);

        ScrcpyEnvironment env(adb);
        env.configure(tmp.path(), tmp.path() + "/scrcpy");
        QCOMPARE(env.serverPath(), tmp.path() + "/scrcpy-server");

        const QProcessEnvironment pe = env.processEnvironment();
        QCOMPARE(pe.value("ADB"), QString("/opt/platform-tools/adb"));
        QCOMPARE(pe.value("SCRCPY_SERVER_PATH"), tmp.path() + "/scrcpy-server");
        QCOMPARE(pe.value("ANDROID_ADB_SERVER_PORT"), QString("5111"));
    }

    void reportsAMissingProgram() {
        PathGuard guard;
        QTemporaryDir tmp;
        qputenv("PATH", tmp.path().toUtf8()); // nothing on PATH
        AdbClient adb;
        ScrcpyEnvironment env(adb);
        env.configure(tmp.path() + "/bin", QString());
        QCOMPARE(env.state(), ScrcpyEnvironment::State::NotFound);
        QVERIFY(!env.problem().what.isEmpty());
        QVERIFY(!env.problem().action.isEmpty());
        QVERIFY(env.capabilities().flags.isEmpty());
    }

    void aProgramThatIsNotScrcpyIsNotUsable() {
        QTemporaryDir tmp;
        QVERIFY(writeScript(tmp.path() + "/scrcpy", "#!/bin/sh\necho hello\nexit 0\n"));
        AdbClient adb;
        ScrcpyEnvironment env(adb);
        env.configure(tmp.path(), tmp.path() + "/scrcpy");
        QTRY_COMPARE_WITH_TIMEOUT(env.state(), ScrcpyEnvironment::State::Failed, 8000);
        QVERIFY(!env.problem().what.isEmpty());
    }

    void aProgramWithoutAnOptionListIsNotUsable() {
        QTemporaryDir tmp;
        QVERIFY(writeScript(tmp.path() + "/scrcpy",
                            "#!/bin/sh\n"
                            "[ \"$1\" = \"--version\" ] && echo 'scrcpy 1.0 <x>'\n"
                            "exit 0\n"));
        AdbClient adb;
        ScrcpyEnvironment env(adb);
        env.configure(tmp.path(), tmp.path() + "/scrcpy");
        QTRY_COMPARE_WITH_TIMEOUT(env.state(), ScrcpyEnvironment::State::Failed, 8000);
    }

    void aProgramThatFailsIsNotUsable() {
        QTemporaryDir tmp;
        QVERIFY(writeScript(tmp.path() + "/scrcpy", "#!/bin/sh\nexit 1\n"));
        AdbClient adb;
        ScrcpyEnvironment env(adb);
        env.configure(tmp.path(), tmp.path() + "/scrcpy");
        QTRY_COMPARE_WITH_TIMEOUT(env.state(), ScrcpyEnvironment::State::Failed, 8000);
    }
};

QTEST_MAIN(TestScrcpyEnvironment)
#include "tst_scrcpyenvironment.moc"
