#include "core/AppPaths.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

using namespace scrism;

class TestAppPaths : public QObject {
    Q_OBJECT
private slots:
    void dataFolderBesideBin() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        QVERIFY(QDir().mkpath(tmp.path() + "/Scrism/bin"));

        const AppPaths p = AppPaths::resolve(tmp.path() + "/Scrism/bin");
        QVERIFY(p.usable());
        QVERIFY(!p.usingFallback);
        QCOMPARE(p.rootDir, tmp.path() + "/Scrism");
        QCOMPARE(p.dataDir, tmp.path() + "/Scrism/data");
        QCOMPARE(p.configFile, tmp.path() + "/Scrism/data/config.ini");
        QVERIFY(QDir(p.logDir).exists());
        QVERIFY(QDir(p.screenshotsDir).exists());
    }

    void appFolderIsRootWhenNotInBin() {
        QTemporaryDir tmp;
        const AppPaths p = AppPaths::resolve(tmp.path());
        QCOMPARE(p.rootDir, tmp.path());
        QCOMPARE(p.dataDir, tmp.path() + "/data");
    }

    void overrideWins() {
        QTemporaryDir tmp;
        QTemporaryDir other;
        const AppPaths p = AppPaths::resolve(tmp.path() + "/bin", other.path() + "/mine");
        QCOMPARE(p.dataDir, other.path() + "/mine");
        QVERIFY(!p.usingFallback);
        QVERIFY(QDir(other.path() + "/mine/logs").exists());
    }

    void fallsBackWhenPrimaryCannotBeCreated() {
        QTemporaryDir tmp;
        QTemporaryDir fallback;
        // A plain file where the data folder should be makes mkpath fail,
        // regardless of the user (even root).
        QFile blocker(tmp.path() + "/data");
        QVERIFY(blocker.open(QIODevice::WriteOnly));
        blocker.close();

        const AppPaths p = AppPaths::resolve(tmp.path(), {}, fallback.path() + "/scrism");
        QVERIFY(p.usable());
        QVERIFY(p.usingFallback);
        QVERIFY(!p.problem.isEmpty());
        QCOMPARE(p.dataDir, fallback.path() + "/scrism");
    }

    void unusableWhenEverythingFails() {
        QTemporaryDir tmp;
        QFile blocker(tmp.path() + "/data");
        QVERIFY(blocker.open(QIODevice::WriteOnly));
        blocker.close();
        QFile blocker2(tmp.path() + "/fallback");
        QVERIFY(blocker2.open(QIODevice::WriteOnly));
        blocker2.close();

        const AppPaths p = AppPaths::resolve(tmp.path(), {}, tmp.path() + "/fallback");
        QVERIFY(!p.usable());
        QVERIFY(!p.problem.isEmpty());
    }
};

QTEST_APPLESS_MAIN(TestAppPaths)
#include "tst_apppaths.moc"
