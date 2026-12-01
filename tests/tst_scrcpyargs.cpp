#include "scrcpy/ScrcpyArgsBuilder.h"
#include "scrcpy/ScrcpyCapabilities.h"

#include <QtTest>

using namespace scrism;

namespace {

ScrcpyCapabilities fullCaps() {
    ScrcpyCapabilities c;
    c.version = "3.1";
    for (const char* flag :
         {"--serial", "--max-size", "--max-fps", "--video-bit-rate", "--no-control",
          "--fullscreen", "--always-on-top", "--window-borderless", "--display-orientation",
          "--window-title"}) {
        c.flags.insert(QString::fromLatin1(flag));
    }
    return c;
}

ScreenOptions baseOptions() {
    ScreenOptions o;
    o.serial = "ABC123";
    return o;
}

} // namespace

class TestScrcpyArgs : public QObject {
    Q_OBJECT
private slots:
    void everyOptionBecomesItsArgument() {
        ScreenOptions o = baseOptions();
        o.maxSize = 1280;
        o.fps = 30;
        o.bitrateMbps = 12;
        o.control = false;
        o.fullscreen = true;
        o.alwaysOnTop = true;
        o.borderless = true;
        o.rotation = 90;
        o.windowTitle = "Scrism - Pixel 7";

        const BuiltArgs built = buildScreenArgs(o, fullCaps());
        QVERIFY(built.ok());
        QVERIFY(built.skipped.isEmpty());
        const QStringList expected = {"--serial=ABC123",
                                      "--max-size=1280",
                                      "--max-fps=30",
                                      "--video-bit-rate=12M",
                                      "--no-control",
                                      "--fullscreen",
                                      "--always-on-top",
                                      "--window-borderless",
                                      "--display-orientation=90",
                                      "--window-title=Scrism - Pixel 7"};
        QCOMPARE(built.args, expected);
    }

    void defaultsSendOnlyWhatIsNeeded() {
        // Original size, control on, no window flags, automatic rotation.
        const BuiltArgs built = buildScreenArgs(baseOptions(), fullCaps());
        QVERIFY(built.ok());
        const QStringList expected = {"--serial=ABC123", "--max-fps=60", "--video-bit-rate=8M"};
        QCOMPARE(built.args, expected);
    }

    void olderBitrateNameIsUsedWhenOnlyThatExists() {
        ScrcpyCapabilities caps = fullCaps();
        caps.flags.remove("--video-bit-rate");
        caps.flags.insert("--bit-rate");
        const BuiltArgs built = buildScreenArgs(baseOptions(), caps);
        QVERIFY(built.ok());
        QVERIFY(built.args.contains("--bit-rate=8M"));
        QVERIFY(built.skipped.isEmpty());
    }

    void rotationFallsBackToOrientation() {
        ScrcpyCapabilities caps = fullCaps();
        caps.flags.remove("--display-orientation");
        caps.flags.insert("--orientation");
        ScreenOptions o = baseOptions();
        o.rotation = 180;
        const BuiltArgs built = buildScreenArgs(o, caps);
        QVERIFY(built.args.contains("--orientation=180"));
        QVERIFY(!built.args.join(' ').contains("--display-orientation"));
    }

    void unsupportedOptionsAreReportedAndNeverSent() {
        ScrcpyCapabilities caps;
        caps.flags = {"--serial", "--max-fps"};
        ScreenOptions o = baseOptions();
        o.maxSize = 1920;
        o.control = false;
        o.fullscreen = true;
        o.alwaysOnTop = true;
        o.borderless = true;
        o.rotation = 270;
        o.windowTitle = "x";

        const BuiltArgs built = buildScreenArgs(o, caps);
        QVERIFY(built.ok());
        const QStringList expected = {"--serial=ABC123", "--max-fps=60"};
        QCOMPARE(built.args, expected);
        // resolution, bitrate, control, fullscreen, on top, borderless, rotation, title
        QCOMPARE(built.skipped.size(), 8);
        const QString skipped = built.skipped.join('\n');
        QVERIFY(skipped.contains("--max-size"));
        QVERIFY(skipped.contains("--video-bit-rate"));
        QVERIFY(skipped.contains("--no-control"));
    }

    void invalidValuesAreRejected_data() {
        QTest::addColumn<int>("maxSize");
        QTest::addColumn<int>("fps");
        QTest::addColumn<int>("bitrate");
        QTest::addColumn<int>("rotation");
        QTest::addColumn<QString>("serial");
        QTest::newRow("size too small") << 100 << 60 << 8 << -1 << "A";
        QTest::newRow("size too large") << 9000 << 60 << 8 << -1 << "A";
        QTest::newRow("fps zero") << 0 << 0 << 8 << -1 << "A";
        QTest::newRow("fps too high") << 0 << 500 << 8 << -1 << "A";
        QTest::newRow("bitrate zero") << 0 << 60 << 0 << -1 << "A";
        QTest::newRow("bitrate too high") << 0 << 60 << 500 << -1 << "A";
        QTest::newRow("rotation 45") << 0 << 60 << 8 << 45 << "A";
        QTest::newRow("no serial") << 0 << 60 << 8 << -1 << "";
        QTest::newRow("blank serial") << 0 << 60 << 8 << -1 << "   ";
    }

    void invalidValuesAreRejected() {
        QFETCH(int, maxSize);
        QFETCH(int, fps);
        QFETCH(int, bitrate);
        QFETCH(int, rotation);
        QFETCH(QString, serial);
        ScreenOptions o;
        o.serial = serial;
        o.maxSize = maxSize;
        o.fps = fps;
        o.bitrateMbps = bitrate;
        o.rotation = rotation;
        const BuiltArgs built = buildScreenArgs(o, fullCaps());
        QVERIFY(!built.ok());
        QVERIFY(built.args.isEmpty());
        QVERIFY(!built.error.isEmpty());
    }

    void deviceSelectionIsMandatory() {
        const BuiltArgs built = buildScreenArgs(baseOptions(), ScrcpyCapabilities{});
        QVERIFY(!built.ok());
        QVERIFY(built.error.contains("--serial"));
    }

    void serialIsPassedAsOneArgument() {
        ScreenOptions o = baseOptions();
        o.serial = "192.168.0.5:5555";
        const BuiltArgs built = buildScreenArgs(o, fullCaps());
        QCOMPARE(built.args.first(), QString("--serial=192.168.0.5:5555"));
    }

    void commandLineTextQuotesArgumentsWithSpaces() {
        const QString text = commandLineText(
            "/opt/scrism/bin/scrcpy", {"--serial=A", "--window-title=Scrism - Pixel 7", "--max-fps=30"});
        QCOMPARE(text, QString("/opt/scrism/bin/scrcpy --serial=A \"--window-title=Scrism - Pixel 7\" "
                               "--max-fps=30"));
    }
};

QTEST_APPLESS_MAIN(TestScrcpyArgs)
#include "tst_scrcpyargs.moc"
