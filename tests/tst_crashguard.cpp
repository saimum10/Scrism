#include "core/ChildRegistry.h"
#include "core/CrashGuard.h"
#include "core/ProcFs.h"

#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>
#include <csignal>
#include <exception>
#include <stdexcept>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace scrism;

namespace {

QString readReport(const QString& dir) {
    const QStringList files = QDir(dir).entryList({"crash-*.txt"}, QDir::Files);
    if (files.isEmpty()) {
        return {};
    }
    QFile f(dir + "/" + files.first());
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}

void noCoreDumps() {
    const rlimit none{0, 0};
    ::setrlimit(RLIMIT_CORE, &none);
}

int waitFor(pid_t pid) {
    int status = 0;
    ::waitpid(pid, &status, 0);
    return status;
}

} // namespace

class TestCrashGuard : public QObject {
    Q_OBJECT
private slots:
    void aFatalSignalWritesAReportAndStillKillsTheProcess() {
        QTemporaryDir tmp;
        const QString dir = tmp.path() + "/logs";
        const pid_t child = ::fork();
        QVERIFY(child >= 0);
        if (child == 0) {
            noCoreDumps();
            CrashGuard::install(dir, QStringLiteral("9.9.9"));
            ::raise(SIGSEGV);
            ::_exit(0); // not reached
        }
        const int status = waitFor(child);
        QVERIFY(WIFSIGNALED(status));
        QCOMPARE(WTERMSIG(status), int(SIGSEGV)); // the usual way out, not a quiet exit

        const QString report = readReport(dir);
        QVERIFY2(!report.isEmpty(), "no crash report was written");
        QVERIFY(report.contains("Scrism crash report"));
        QVERIFY(report.contains("version: 9.9.9"));
        QVERIFY(report.contains("signal: 11 SIGSEGV"));
        QVERIFY(report.contains("backtrace"));
    }

    void anUncaughtExceptionIsNamedInTheReport() {
        QTemporaryDir tmp;
        const QString dir = tmp.path();
        const pid_t child = ::fork();
        QVERIFY(child >= 0);
        if (child == 0) {
            noCoreDumps();
            CrashGuard::install(dir, QStringLiteral("1.0"));
            try {
                throw std::runtime_error("boom in a slot");
            } catch (...) {
                std::terminate();
            }
            ::_exit(0);
        }
        const int status = waitFor(child);
        QVERIFY(WIFSIGNALED(status));
        QCOMPARE(WTERMSIG(status), int(SIGABRT));
        const QString report = readReport(dir);
        QVERIFY(report.contains("SIGABRT"));
        QVERIFY2(report.contains("boom in a slot"), qPrintable(report));
    }

    void aCrashEndsTheScrcpyProcessesToo() {
        QTemporaryDir tmp;
        int fds[2];
        QCOMPARE(::pipe(fds), 0);
        const pid_t child = ::fork();
        QVERIFY(child >= 0);
        if (child == 0) {
            noCoreDumps();
            CrashGuard::install(tmp.path(), QStringLiteral("1.0"));
            const pid_t grandchild = ::fork();
            if (grandchild == 0) {
                ::setsid();
                ::execlp("sleep", "sleep", "30", static_cast<char*>(nullptr));
                ::_exit(127);
            }
            ChildRegistry::add(grandchild, QStringLiteral("sleep"));
            if (::write(fds[1], &grandchild, sizeof(grandchild)) < 0) {
                ::_exit(2);
            }
            ::usleep(200 * 1000); // let the grandchild reach exec and its own group
            ::raise(SIGSEGV);
            ::_exit(0);
        }
        pid_t grandchild = 0;
        QCOMPARE(::read(fds[0], &grandchild, sizeof(grandchild)), ssize_t(sizeof(grandchild)));
        waitFor(child);
        ::close(fds[0]);
        ::close(fds[1]);
        QVERIFY(grandchild > 1);
        QTRY_VERIFY_WITH_TIMEOUT(
            [&] {
                const ProcStat s = readProcStat(grandchild);
                return !s.ok || s.isZombie();
            }(),
            3000);
    }

    void pendingReportAndAcknowledge() {
        QTemporaryDir tmp;
        QVERIFY(CrashGuard::pendingReport(tmp.path()).isEmpty());
        for (int i = 1; i <= 7; ++i) {
            QFile f(tmp.path() + QString("/crash-%1.txt").arg(i));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("x");
            f.flush();
            QVERIFY(f.setFileTime(QDateTime::currentDateTime().addSecs(i * 10),
                                  QFileDevice::FileModificationTime));
            f.close();
        }
        const QString newest = CrashGuard::pendingReport(tmp.path());
        QVERIFY(newest.endsWith("crash-7.txt"));
        QVERIFY(CrashGuard::acknowledge(newest, 3));
        QVERIFY(QFile::exists(newest + ".seen"));
        QVERIFY(!QFile::exists(newest));
        // The next one is now the newest unseen report.
        QVERIFY(CrashGuard::pendingReport(tmp.path()).endsWith("crash-6.txt"));
        // Seen reports are kept, but only a few.
        const QStringList seen = QDir(tmp.path()).entryList({"*.seen"}, QDir::Files);
        QVERIFY(seen.size() <= 3);
        QVERIFY(!CrashGuard::acknowledge(tmp.path() + "/crash-none.txt"));
    }

    void signalNames() {
        QVERIFY(CrashGuard::signalName(SIGSEGV).contains("SIGSEGV"));
        QVERIFY(CrashGuard::signalName(SIGTERM).contains("SIGTERM"));
        QVERIFY(CrashGuard::signalName(77).contains("77"));
    }

    void installAndUninstallRestoreTheHandlers() {
        QTemporaryDir tmp;
        struct sigaction before{};
        ::sigaction(SIGSEGV, nullptr, &before);
        CrashGuard::install(tmp.path(), QStringLiteral("1"));
        struct sigaction during{};
        ::sigaction(SIGSEGV, nullptr, &during);
        QVERIFY(during.sa_handler != before.sa_handler);
        CrashGuard::uninstall();
        struct sigaction after{};
        ::sigaction(SIGSEGV, nullptr, &after);
        QVERIFY(after.sa_handler == before.sa_handler);
    }

    void terminationSignalsBecomeAQtSignal() {
        TerminationSignals watcher;
        QSignalSpy spy(&watcher, &TerminationSignals::requested);
        ::raise(SIGTERM);
        QTRY_COMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).toInt(), int(SIGTERM));
    }
};

QTEST_MAIN(TestCrashGuard)
#include "tst_crashguard.moc"
