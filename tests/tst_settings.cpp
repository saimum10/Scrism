#include "core/Settings.h"
#include "core/SettingsStore.h"

#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace scrism;

namespace {
QByteArray readAll(const QString& path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}
void writeAll(const QString& path, const QByteArray& data) {
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(data);
}
} // namespace

class TestSettings : public QObject {
    Q_OBJECT
private slots:
    void missingFileCreatesDefaults() {
        QTemporaryDir tmp;
        const QString path = tmp.path() + "/config.ini";
        SettingsStore store(path);
        QVERIFY(store.load());
        QCOMPARE(store.settings(), AppSettings{});
        QVERIFY(QFile::exists(path));
        QVERIFY(readAll(path).contains("fps=60"));
        QVERIFY(readAll(path).contains("server_port=5038"));
        QVERIFY(readAll(path).contains("use_system_server=false"));
    }

    void saveAndLoadRoundTrip() {
        QTemporaryDir tmp;
        const QString path = tmp.path() + "/config.ini";

        AppSettings s;
        s.theme = ThemeMode::Light; // non-default value
        s.maxSize = 1280;
        s.fps = 30;
        s.bitrateMbps = 16;
        s.camera = CameraFacing::Front;
        s.connection = ConnectionMode::Wifi;
        s.previewAlwaysOnTop = true;
        s.previewBorderless = true;
        s.previewFullscreen = true;
        s.adbUseSystemServer = true;
        s.adbServerPort = 5100;
        s.adbPath = "/opt/platform-tools/adb";
        s.scrcpyPath = "/opt/scrcpy/scrcpy";
        s.logLevel = LogLevel::Warning;
        s.logKeepFiles = 5;

        {
            SettingsStore store(path);
            QSignalSpy spy(&store, &SettingsStore::changed);
            QVERIFY(store.save(s));
            QCOMPARE(spy.count(), 1);
        }
        SettingsStore again(path);
        QVERIFY(again.load());
        QCOMPARE(again.settings(), s);
    }

    void brokenValuesFallBackIndividually() {
        QTemporaryDir tmp;
        const QString path = tmp.path() + "/config.ini";
        writeAll(path, "[general]\ntheme=purple\n"
                       "[video]\nmax_size=abc\nfps=9999\nbitrate_mbps=-4\n"
                       "[camera]\ndefault_facing=front\n"
                       "[connection]\ndefault_mode=bluetooth\n"
                       "[preview]\nalways_on_top=maybe\nborderless=true\n"
                       "[log]\nlevel=loud\nkeep_files=0\n"
                       "[adb]\nuse_system_server=perhaps\nserver_port=22\n");
        SettingsStore store(path);
        QVERIFY(store.load());
        const AppSettings& s = store.settings();
        QCOMPARE(s.theme, ThemeMode::Dark); // invalid value falls back to the default (dark)
        QCOMPARE(s.maxSize, 0);
        QCOMPARE(s.fps, limits::kFpsMax);
        QCOMPARE(s.bitrateMbps, limits::kBitrateMbpsMin);
        QCOMPARE(s.camera, CameraFacing::Front);
        QCOMPARE(s.connection, ConnectionMode::Usb);
        QCOMPARE(s.previewAlwaysOnTop, false);
        QCOMPARE(s.previewBorderless, true);
        QCOMPARE(s.logLevel, LogLevel::Info);
        QCOMPARE(s.logKeepFiles, limits::kLogFilesMin);
        QCOMPARE(s.adbUseSystemServer, false);
        QCOMPARE(s.adbServerPort, limits::kAdbPortMin);
    }

    void sanitizedClampsRanges() {
        AppSettings s;
        s.maxSize = 10;
        s.fps = 0;
        s.bitrateMbps = 1000;
        s.logKeepFiles = 99;
        const AppSettings c = s.sanitized();
        QCOMPARE(c.maxSize, limits::kMaxSizeMin);
        QCOMPARE(c.fps, limits::kFpsMin);
        QCOMPARE(c.bitrateMbps, limits::kBitrateMbpsMax);
        QCOMPARE(c.logKeepFiles, limits::kLogFilesMax);
        QCOMPARE(AppSettings{}.sanitized(), AppSettings{});
    }

    void windowStateIsKeptSeparately() {
        QTemporaryDir tmp;
        const QString path = tmp.path() + "/config.ini";
        {
            SettingsStore store(path);
            store.load();
            AppSettings s;
            s.fps = 24;
            QVERIFY(store.save(s));
            QVERIFY(store.saveWindowState(QByteArray("\x01\x02\x03geometry"), 4));
        }
        SettingsStore again(path);
        QVERIFY(again.load());
        QCOMPARE(again.windowGeometry(), QByteArray("\x01\x02\x03geometry"));
        QCOMPARE(again.lastPage(), 4);
        QCOMPARE(again.settings().fps, 24);

        // Saving settings afterwards must not drop the window state.
        AppSettings s = again.settings();
        s.fps = 30;
        QVERIFY(again.save(s));
        SettingsStore third(path);
        QVERIFY(third.load());
        QCOMPARE(third.lastPage(), 4);
        QCOMPARE(third.settings().fps, 30);
    }

    void lastWifiEndpointIsKeptSeparately() {
        QTemporaryDir tmp;
        const QString path = tmp.path() + "/config.ini";
        {
            SettingsStore store(path);
            QVERIFY(store.load());
            QVERIFY(store.lastWifiEndpoint().isEmpty());
            QSignalSpy changed(&store, &SettingsStore::changed);
            QVERIFY(store.saveLastWifiEndpoint(" 192.168.0.23:5555 "));
            QCOMPARE(changed.count(), 0); // it is not a setting the Settings page edits
            QCOMPARE(store.lastWifiEndpoint(), QString("192.168.0.23:5555"));

            // Saving the settings (as the Settings page does) must not drop it.
            AppSettings s = store.settings();
            s.fps = 30;
            QVERIFY(store.save(s));
            QCOMPARE(store.lastWifiEndpoint(), QString("192.168.0.23:5555"));
        }
        SettingsStore again(path);
        QVERIFY(again.load());
        QCOMPARE(again.lastWifiEndpoint(), QString("192.168.0.23:5555"));
        QCOMPARE(again.settings().fps, 30);
        QVERIFY(readAll(path).contains("last_wifi_endpoint=192.168.0.23:5555"));
    }

    void lastWebcamDeviceIsKeptSeparatelyAndOnlyIfItIsAVideoDevice() {
        QTemporaryDir tmp;
        const QString path = tmp.path() + "/config.ini";
        {
            SettingsStore store(path);
            QVERIFY(store.load());
            QVERIFY(store.lastWebcamDevice().isEmpty());
            QSignalSpy changed(&store, &SettingsStore::changed);
            QVERIFY(store.saveLastWebcamDevice(" /dev/video10 "));
            QCOMPARE(changed.count(), 0);
            QCOMPARE(store.lastWebcamDevice(), QString("/dev/video10"));

            // Saving the settings must not drop it, and the Wi-Fi endpoint is separate.
            QVERIFY(store.saveLastWifiEndpoint("192.168.0.23:5555"));
            AppSettings s = store.settings();
            s.fps = 30;
            QVERIFY(store.save(s));
            QCOMPARE(store.lastWebcamDevice(), QString("/dev/video10"));

            // Something that is not a video device is not kept.
            QVERIFY(store.saveLastWebcamDevice("/etc/passwd"));
            QVERIFY(store.lastWebcamDevice().isEmpty());
            QVERIFY(store.saveLastWebcamDevice("/dev/video11"));
        }
        SettingsStore again(path);
        QVERIFY(again.load());
        QCOMPARE(again.lastWebcamDevice(), QString("/dev/video11"));
        QCOMPARE(again.lastWifiEndpoint(), QString("192.168.0.23:5555"));
        QVERIFY(readAll(path).contains("last_device=/dev/video11"));
    }

    void aBrokenWebcamDeviceInTheFileIsIgnored() {
        QTemporaryDir tmp;
        const QString path = tmp.path() + "/config.ini";
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("[webcam]\nlast_device=/dev/sda\n");
        f.close();
        SettingsStore store(path);
        QVERIFY(store.load());
        QVERIFY(store.lastWebcamDevice().isEmpty());
    }

    void withoutFileSettingsStayInMemory() {
        SettingsStore store{QString()};
        QVERIFY(!store.load());
        QVERIFY(!store.lastError().isEmpty());
        AppSettings s;
        s.fps = 24;
        QVERIFY(!store.save(s));
        QCOMPARE(store.settings().fps, 24);
    }

    void unwritableFileReportsError() {
        QTemporaryDir tmp;
        // A folder where the file should be: QSettings cannot write it.
        QVERIFY(QDir().mkpath(tmp.path() + "/config.ini"));
        SettingsStore store(tmp.path() + "/config.ini");
        QVERIFY(!store.save(AppSettings{}));
        QVERIFY(!store.lastError().isEmpty());
    }
};

QTEST_APPLESS_MAIN(TestSettings)
#include "tst_settings.moc"
