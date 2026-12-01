#include "adb/AdbClient.h"
#include "scrcpy/ScreenshotService.h"

#include "FakeScrcpyProgram.h" // writeScript

#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>
#include <memory>

using namespace scrism;

namespace {

// Answers "exec-out screencap -p" with a PNG signature followed by zeros, or as
// FAKE_SHOT_MODE says: error (adb failure) or junk (output that is not a PNG).
const char* kShotAdb = R"FAKE(#!/bin/sh
echo "$@" >> "$FAKE_ADB_LOG"
if [ "$1" = "-s" ]; then shift 2; fi
case "$1" in
  exec-out)
    case "$FAKE_SHOT_MODE" in
      error) echo "error: device offline" >&2; exit 1 ;;
      junk) echo "this is not a png, just a long enough line of text to pass a size check ......"; exit 0 ;;
    esac
    printf '\211PNG\r\n\032\n'
    head -c 300 /dev/zero
    exit 0 ;;
esac
exit 0
)FAKE";

} // namespace

class TestScreenshot : public QObject {
    Q_OBJECT
private:
    std::unique_ptr<QTemporaryDir> m_tmp;
    std::unique_ptr<AdbClient> m_adb;
    QString m_dir;

private slots:
    void initTestCase() { qRegisterMetaType<scrism::Guidance>(); }

    void init() {
        m_tmp = std::make_unique<QTemporaryDir>();
        QVERIFY(m_tmp->isValid());
        QVERIFY(writeScript(m_tmp->path() + "/adb", kShotAdb));
        qputenv("FAKE_ADB_LOG", (m_tmp->path() + "/calls.log").toUtf8());
        qunsetenv("FAKE_SHOT_MODE");
        m_adb = std::make_unique<AdbClient>();
        AdbConfig c;
        c.adbPath = m_tmp->path() + "/adb";
        c.source = AdbSource::Custom;
        c.useSystemServer = true;
        m_adb->setConfig(c);
        m_dir = m_tmp->path() + "/shots";
    }

    void cleanup() {
        m_adb.reset();
        m_tmp.reset();
        qunsetenv("FAKE_SHOT_MODE");
    }

    void savesTheImageUnchanged() {
        ScreenshotService service(*m_adb);
        QSignalSpy done(&service, &ScreenshotService::finished);
        QVERIFY(service.capture("ABC", m_dir));
        QVERIFY(service.busy());
        QTRY_COMPARE_WITH_TIMEOUT(done.count(), 1, 8000);
        QVERIFY(!service.busy());

        const QString path = done.first().at(0).toString();
        QVERIFY(!path.isEmpty());
        QVERIFY(QRegularExpression("scrism-\\d{8}-\\d{6}(-\\d+)?\\.png$").match(path).hasMatch());
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray data = file.readAll();
        QCOMPARE(data.size(), 8 + 300);
        QVERIFY(ScreenshotService::looksLikePng(data));

        QFile log(m_tmp->path() + "/calls.log");
        QVERIFY(log.open(QIODevice::ReadOnly));
        QVERIFY(QString::fromUtf8(log.readAll()).contains("-s ABC exec-out screencap -p"));
    }

    void twoScreenshotsNeverShareAFile() {
        ScreenshotService service(*m_adb);
        QSignalSpy done(&service, &ScreenshotService::finished);
        QVERIFY(service.capture("ABC", m_dir));
        QTRY_COMPARE_WITH_TIMEOUT(done.count(), 1, 8000);
        QVERIFY(service.capture("ABC", m_dir));
        QTRY_COMPARE_WITH_TIMEOUT(done.count(), 2, 8000);
        const QString a = done.at(0).at(0).toString();
        const QString b = done.at(1).at(0).toString();
        QVERIFY(!a.isEmpty() && !b.isEmpty());
        QVERIFY(a != b);
        QCOMPARE(QDir(m_dir).entryList(QDir::Files).size(), 2);
    }

    void onlyOneCaptureAtATime() {
        ScreenshotService service(*m_adb);
        QSignalSpy done(&service, &ScreenshotService::finished);
        QVERIFY(service.capture("ABC", m_dir));
        QVERIFY(!service.capture("ABC", m_dir));
        QTRY_COMPARE_WITH_TIMEOUT(done.count(), 1, 8000);
    }

    void anAdbFailureIsExplained() {
        qputenv("FAKE_SHOT_MODE", "error");
        ScreenshotService service(*m_adb);
        QSignalSpy done(&service, &ScreenshotService::finished);
        QVERIFY(service.capture("ABC", m_dir));
        QTRY_COMPARE_WITH_TIMEOUT(done.count(), 1, 8000);
        QVERIFY(done.first().at(0).toString().isEmpty());
        const Guidance g = done.first().at(1).value<Guidance>();
        QVERIFY(!g.what.isEmpty());
        QVERIFY(g.cause.contains("offline"));
        QVERIFY(!g.action.isEmpty());
        QVERIFY(QDir(m_dir).entryList(QDir::Files).isEmpty());
    }

    void outputThatIsNoPngIsNotSaved() {
        qputenv("FAKE_SHOT_MODE", "junk");
        ScreenshotService service(*m_adb);
        QSignalSpy done(&service, &ScreenshotService::finished);
        QVERIFY(service.capture("ABC", m_dir));
        QTRY_COMPARE_WITH_TIMEOUT(done.count(), 1, 8000);
        QVERIFY(done.first().at(0).toString().isEmpty());
        QVERIFY(QDir(m_dir).entryList(QDir::Files).isEmpty());
    }

    void missingDeviceOrFolderIsReportedAsynchronously() {
        ScreenshotService service(*m_adb);
        QSignalSpy done(&service, &ScreenshotService::finished);
        QVERIFY(service.capture("", m_dir));
        QCOMPARE(done.count(), 0); // not before capture() returned
        QTRY_COMPARE(done.count(), 1);
        QVERIFY(done.at(0).at(0).toString().isEmpty());

        QVERIFY(service.capture("ABC", QString()));
        QTRY_COMPARE(done.count(), 2);
        QVERIFY(done.at(1).at(0).toString().isEmpty());
    }

    void pngCheckNeedsTheSignature() {
        QVERIFY(!ScreenshotService::looksLikePng("not a png"));
        QVERIFY(!ScreenshotService::looksLikePng(QByteArray("\x89PNG\r\n\x1a\n", 8)));
        QByteArray ok("\x89PNG\r\n\x1a\n", 8);
        ok.append(QByteArray(100, '\0'));
        QVERIFY(ScreenshotService::looksLikePng(ok));
    }
};

QTEST_MAIN(TestScreenshot)
#include "tst_screenshot.moc"
