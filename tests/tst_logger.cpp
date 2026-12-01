#include "core/Logger.h"

#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QThread>
#include <QtConcurrent>
#include <QtTest>

using namespace scrism;

namespace {
QString readLog(const QString& path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}
} // namespace

class TestLogger : public QObject {
    Q_OBJECT
private slots:
    void writesLinesToFile() {
        QTemporaryDir tmp;
        QString path;
        {
            Logger logger;
            Logger::Options o;
            o.directory = tmp.path() + "/logs";
            o.level = LogLevel::Debug;
            QVERIFY(logger.start(o));
            path = logger.filePath();
            logger.log(LogLevel::Info, "test", "first line");
            logger.log(LogLevel::Error, "test", "second line");
            logger.stop();
        }
        const QString text = readLog(path);
        QVERIFY(text.contains("[INFO ] test: first line"));
        QVERIFY(text.contains("[ERROR] test: second line"));
        QCOMPARE(text.count('\n'), 2);
    }

    void levelFilterDropsLowerLevels() {
        QTemporaryDir tmp;
        Logger logger;
        Logger::Options o;
        o.directory = tmp.path();
        o.level = LogLevel::Warning;
        QVERIFY(logger.start(o));
        QSignalSpy spy(&logger, &Logger::entryAdded);
        logger.log(LogLevel::Debug, "t", "no");
        logger.log(LogLevel::Info, "t", "no");
        logger.log(LogLevel::Warning, "t", "yes");
        QCOMPARE(spy.count(), 1);
        QCOMPARE(logger.recent().size(), 1);

        logger.setLevel(LogLevel::Debug);
        logger.log(LogLevel::Debug, "t", "now yes");
        QCOMPARE(logger.recent().size(), 2);
        logger.stop();
    }

    void manyThreadsLoseNothing() {
        QTemporaryDir tmp;
        QString path;
        constexpr int kThreads = 4;
        constexpr int kPerThread = 200;
        {
            Logger logger;
            Logger::Options o;
            o.directory = tmp.path();
            o.maxFileBytes = 64 * 1024 * 1024;
            QVERIFY(logger.start(o));
            path = logger.filePath();

            QList<QFuture<void>> jobs;
            for (int t = 0; t < kThreads; ++t) {
                jobs << QtConcurrent::run([t] {
                    for (int i = 0; i < kPerThread; ++i) {
                        logInfo("thread", QString("t%1 n%2").arg(t).arg(i));
                    }
                });
            }
            for (auto& job : jobs) {
                job.waitForFinished();
            }
            logger.stop();
        }
        const QString text = readLog(path);
        QCOMPARE(text.count('\n'), kThreads * kPerThread);
    }

    void rotatesAndKeepsLimitedFiles() {
        QTemporaryDir tmp;
        QString path;
        {
            Logger logger;
            Logger::Options o;
            o.directory = tmp.path();
            o.maxFileBytes = 2048; // the writer enforces a 1 KiB minimum
            o.keepFiles = 3;
            QVERIFY(logger.start(o));
            path = logger.filePath();
            for (int i = 0; i < 200; ++i) {
                logger.log(LogLevel::Info, "rotate", QString("line %1 ").arg(i) + QString(60, 'x'));
            }
            logger.stop();
        }
        QVERIFY(QFile::exists(path));
        QVERIFY(QFile::exists(path + ".1"));
        QVERIFY(QFile::exists(path + ".2"));
        QVERIFY(!QFile::exists(path + ".3"));
        QVERIFY(QFileInfo(path).size() <= 2048);
        QVERIFY(readLog(path).contains("line 199"));
    }

    void keepsHistoryInMemoryWithoutFile() {
        Logger logger;
        QVERIFY(!logger.start(Logger::Options{}));
        logger.log(LogLevel::Info, "t", "kept");
        QCOMPARE(logger.recent().size(), 1);
        logger.clearRecent();
        QCOMPARE(logger.recent().size(), 0);
    }

    void unwritableDirectoryFallsBackToMemory() {
        QTemporaryDir tmp;
        QFile blocker(tmp.path() + "/logs");
        QVERIFY(blocker.open(QIODevice::WriteOnly));
        blocker.close();
        Logger logger;
        Logger::Options o;
        o.directory = tmp.path() + "/logs";
        QVERIFY(!logger.start(o));
        logger.log(LogLevel::Info, "t", "still recorded");
        QCOMPARE(logger.recent().size(), 1);
        logger.stop();
    }

    void parseLevelNames() {
        QCOMPARE(parseLogLevel("Warning", LogLevel::Info), LogLevel::Warning);
        QCOMPARE(parseLogLevel("ERROR", LogLevel::Info), LogLevel::Error);
        QCOMPARE(parseLogLevel("nonsense", LogLevel::Debug), LogLevel::Debug);
    }

    void qtMessagesAreRouted() {
        Logger logger;
        installQtMessageHandler();
        qWarning("from qt");
        removeQtMessageHandler();
        const auto entries = logger.recent();
        QCOMPARE(entries.size(), 1);
        QCOMPARE(entries.first().level, LogLevel::Warning);
        QCOMPARE(entries.first().message, QString("from qt"));
    }
};

QTEST_MAIN(TestLogger)
#include "tst_logger.moc"
