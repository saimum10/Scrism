#include "core/ChildRegistry.h"
#include "core/ProcFs.h"
#include "core/ProcessGroup.h"

#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QtTest>
#include <csignal>
#include <unistd.h>

using namespace scrism;

namespace {

// A program in its own process group, like the ones ProcessRunner starts.
void startGroupLeader(QProcess& p, const QString& seconds = QStringLiteral("30")) {
    p.setChildProcessModifier([] { ::setsid(); });
    p.start(QStringLiteral("sleep"), {seconds});
}

} // namespace

class TestChildRegistry : public QObject {
    Q_OBJECT
private slots:
    void cleanup() {
        ChildRegistry::setStateFile(QString());
        for (qint64 pid : ChildRegistry::pids()) {
            ChildRegistry::remove(pid);
        }
    }

    void addAndRemove() {
        QCOMPARE(ChildRegistry::count(), 0);
        QVERIFY(ChildRegistry::add(4000001, "scrcpy"));
        QVERIFY(ChildRegistry::add(4000002, "scrcpy"));
        QCOMPARE(ChildRegistry::count(), 2);
        ChildRegistry::remove(4000001);
        QCOMPARE(ChildRegistry::pids(), QList<qint64>{4000002});
        ChildRegistry::remove(4000002);
        QCOMPARE(ChildRegistry::count(), 0);
    }

    void refusesInvalidPidsAndOverflow() {
        QVERIFY(!ChildRegistry::add(0, "x"));
        QVERIFY(!ChildRegistry::add(1, "x")); // never init
        QVERIFY(!ChildRegistry::add(-5, "x"));
        for (int i = 0; i < ChildRegistry::kMaxChildren; ++i) {
            QVERIFY(ChildRegistry::add(4100000 + i, "x"));
        }
        QVERIFY(!ChildRegistry::add(4200000, "x")); // full
    }

    void signalAllEndsTheProcessGroup() {
        QProcess p;
        startGroupLeader(p);
        QVERIFY(p.waitForStarted(3000));
        QVERIFY(ChildRegistry::add(p.processId(), "sleep"));
        ChildRegistry::signalAll(SIGKILL);
        QVERIFY(p.waitForFinished(3000));
        QCOMPARE(p.exitStatus(), QProcess::CrashExit);
    }

    void stateFileFollowsTheRegistry() {
        QTemporaryDir tmp;
        const QString file = tmp.path() + "/run/children.txt";
        QProcess p;
        startGroupLeader(p);
        QVERIFY(p.waitForStarted(3000));
        ChildRegistry::setStateFile(file);
        QVERIFY(ChildRegistry::add(p.processId(), "/usr/bin/scrcpy"));
        QFile f(file);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray text = f.readAll();
        f.close();
        QVERIFY(text.startsWith(QByteArray::number(p.processId()) + '\t'));
        QVERIFY(text.contains("/usr/bin/scrcpy"));
        ChildRegistry::remove(p.processId());
        QVERIFY(!QFile::exists(file)); // nothing running: no file
        p.kill();
        p.waitForFinished(3000);
    }

    void cleanupStaleEndsALeftOverChild() {
        QTemporaryDir tmp;
        const QString file = tmp.path() + "/children.txt";
        QProcess p;
        startGroupLeader(p);
        QVERIFY(p.waitForStarted(3000));
        ChildRegistry::setStateFile(file);
        QVERIFY(ChildRegistry::add(p.processId(), "sleep"));
        ChildRegistry::setStateFile(QString()); // "Scrism died": the file stays behind
        QVERIFY(QFile::exists(file));

        const auto result = ChildRegistry::cleanupStale(file, 2000);
        QCOMPARE(result.size(), 1);
        QCOMPARE(result[0].pid, qint64(p.processId()));
        QVERIFY(result[0].ended);
        QVERIFY(!QFile::exists(file));
        QVERIFY(p.waitForFinished(3000));
    }

    void cleanupStaleLeavesAReusedPidAlone() {
        QTemporaryDir tmp;
        const QString file = tmp.path() + "/children.txt";
        QProcess p;
        startGroupLeader(p);
        QVERIFY(p.waitForStarted(3000));
        const ProcStat stat = readProcStat(p.processId());
        QVERIFY(stat.ok);
        // Same pid, but another start time: a different program now owns this number.
        QFile f(file);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QByteArray::number(p.processId()) + '\t' +
                QByteArray::number(stat.startTicks + 12345) + "\tscrcpy\n");
        f.close();

        const auto result = ChildRegistry::cleanupStale(file, 200);
        QCOMPARE(result.size(), 1);
        QVERIFY(!result[0].ended);
        QCOMPARE(p.state(), QProcess::Running);
        QVERIFY(!QFile::exists(file));
        p.kill();
        p.waitForFinished(3000);
    }

    void cleanupStaleLeavesANonGroupLeaderAlone() {
        QTemporaryDir tmp;
        const QString file = tmp.path() + "/children.txt";
        QProcess p; // same process group as the test: pgrp != pid
        p.start(QStringLiteral("sleep"), {QStringLiteral("30")});
        QVERIFY(p.waitForStarted(3000));
        const ProcStat stat = readProcStat(p.processId());
        QFile f(file);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QByteArray::number(p.processId()) + '\t' + QByteArray::number(stat.startTicks) +
                "\tsleep\n");
        f.close();
        const auto result = ChildRegistry::cleanupStale(file, 200);
        QCOMPARE(result.size(), 1);
        QVERIFY(!result[0].ended);
        QCOMPARE(p.state(), QProcess::Running);
        p.kill();
        p.waitForFinished(3000);
    }

    void cleanupStaleEndsHelpersWhenTheLeaderIsGone() {
        // What PDEATHSIG leaves after a killed Scrism: the program got its signal and is gone,
        // but a helper of its process group is still running.
        QTemporaryDir tmp;
        const QString file = tmp.path() + "/children.txt";
        QProcess leader;
        leader.setChildProcessModifier([] { ::setsid(); });
        leader.start(QStringLiteral("sh"), {QStringLiteral("-c"), QStringLiteral("sleep 30 & wait")});
        QVERIFY(leader.waitForStarted(3000));
        const qint64 pgid = leader.processId();
        QTRY_VERIFY_WITH_TIMEOUT(ProcessGroup::members(pgid).size() >= 2, 3000); // sh and sleep
        ChildRegistry::setStateFile(file);
        QVERIFY(ChildRegistry::add(pgid, "scrcpy"));
        ChildRegistry::setStateFile(QString()); // "Scrism died": the file stays behind

        ::kill(static_cast<pid_t>(pgid), SIGKILL); // only the program itself, as PDEATHSIG does
        QVERIFY(leader.waitForFinished(3000));
        QVERIFY(!ProcessGroup::members(pgid).isEmpty()); // its helper lives on

        const auto result = ChildRegistry::cleanupStale(file, 2000);
        QCOMPARE(result.size(), 1);
        QCOMPARE(result[0].pid, pgid);
        QVERIFY(result[0].ended);
        QVERIFY(ProcessGroup::members(pgid).isEmpty());
        QVERIFY(!QFile::exists(file));
    }

    void cleanupStaleDoesNothingWhenTheWholeGroupIsGone() {
        QTemporaryDir tmp;
        const QString file = tmp.path() + "/children.txt";
        QProcess p;
        startGroupLeader(p, QStringLiteral("30"));
        QVERIFY(p.waitForStarted(3000));
        const qint64 pid = p.processId();
        ChildRegistry::setStateFile(file);
        QVERIFY(ChildRegistry::add(pid, "sleep"));
        ChildRegistry::setStateFile(QString());
        p.kill();
        QVERIFY(p.waitForFinished(3000));
        QVERIFY(ProcessGroup::members(pid).isEmpty());

        const auto result = ChildRegistry::cleanupStale(file, 200);
        QCOMPARE(result.size(), 1);
        QVERIFY(!result[0].ended); // nothing was left to end
    }

    void processGroupNeverSignalsScrismItself() {
        // SIGCONT is harmless; if the guard failed, the count would not be 0.
        QCOMPARE(ProcessGroup::signalMembers(::getpgrp(), SIGCONT), 0);
        QCOMPARE(ProcessGroup::signalMembers(::getsid(0), SIGCONT), 0);
        QCOMPARE(ProcessGroup::signalMembers(::getpid(), SIGCONT), 0);
        QCOMPARE(ProcessGroup::signalMembers(1, SIGCONT), 0);
        QCOMPARE(ProcessGroup::signalMembers(0, SIGCONT), 0);
        QCOMPARE(ProcessGroup::signalMembers(-5, SIGCONT), 0);
    }

    void processGroupIgnoresProcessesThatStartedBeforeTheProgram() {
        QProcess p;
        startGroupLeader(p);
        QVERIFY(p.waitForStarted(3000));
        const ProcStat stat = readProcStat(p.processId());
        QVERIFY(stat.ok);
        QCOMPARE(ProcessGroup::members(p.processId(), stat.startTicks), QList<qint64>{p.processId()});
        // A group number that a later program could have got is not ours.
        QVERIFY(ProcessGroup::members(p.processId(), stat.startTicks + 100000).isEmpty());
        p.kill();
        p.waitForFinished(3000);
    }

    void cleanupStaleIgnoresMissingAndBrokenFiles() {
        QTemporaryDir tmp;
        QVERIFY(ChildRegistry::cleanupStale(tmp.path() + "/none.txt").isEmpty());
        const QString file = tmp.path() + "/broken.txt";
        QFile f(file);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("garbage\n\t\t\nabc\tdef\tghi\n1\t5\tinit\n"); // pid 1 is never touched
        f.close();
        const auto result = ChildRegistry::cleanupStale(file, 100);
        for (const auto& s : result) {
            QVERIFY(!s.ended);
        }
        QVERIFY(!QFile::exists(file));
    }
};

QTEST_MAIN(TestChildRegistry)
#include "tst_childregistry.moc"
