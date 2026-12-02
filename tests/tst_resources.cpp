#include "core/ChildRegistry.h"
#include "core/DiagnosticReport.h"
#include "core/ProcFs.h"
#include "core/ResourceMeter.h"

#include <QCoreApplication>
#include <QProcess>
#include <QtTest>

using namespace scrism;

class TestResources : public QObject {
    Q_OBJECT
private slots:
    void parsesAProcStatLine() {
        // Field 2 (the name) holds spaces and brackets; the numbers after it must still line up.
        const QByteArray line =
            "4242 (my (odd) prog) S 1 4242 4100 0 -1 4194560 100 0 0 0 150 25 0 0 20 0 3 0 "
            "987654 1000 200 18446744073709551615";
        const ProcStat s = parseProcStat(line);
        QVERIFY(s.ok);
        QCOMPARE(s.state, QChar('S'));
        QCOMPARE(s.pgrp, qint64(4242));
        QCOMPARE(s.sid, qint64(4100));
        QCOMPARE(s.utimeTicks, qint64(150));
        QCOMPARE(s.stimeTicks, qint64(25));
        QCOMPARE(s.cpuTicks(), qint64(175));
        QCOMPARE(s.startTicks, qint64(987654));
        QVERIFY(!s.isZombie());
    }

    void recognisesAZombieAndRejectsJunk() {
        const ProcStat z = parseProcStat(
            "7 (x) Z 1 7 7 0 -1 0 0 0 0 0 0 0 0 0 20 0 1 0 5 0 0 0");
        QVERIFY(z.ok);
        QVERIFY(z.isZombie());
        QVERIFY(!parseProcStat("").ok);
        QVERIFY(!parseProcStat("no brackets here").ok);
        QVERIFY(!parseProcStat("1 (x) S 1 2").ok); // too few fields
        QVERIFY(!readProcStat(0).ok);
        QVERIFY(!readProcStat(999999999).ok);
        QCOMPARE(readResidentBytes(999999999), qint64(-1));
    }

    void readsThisProcess() {
        const qint64 self = QCoreApplication::applicationPid();
        const ProcStat s = readProcStat(self);
        QVERIFY(s.ok);
        QVERIFY(s.startTicks > 0);
        QVERIFY(readResidentBytes(self) > 1024 * 1024);
        QVERIFY(clockTicksPerSecond() > 0);
    }

    void formatsBytes() {
        QCOMPARE(formatBytes(-1), QString::fromUtf8("\u2014"));
        QCOMPARE(formatBytes(512 * 1024), QString("512 KB"));
        QCOMPARE(formatBytes(48LL * 1024 * 1024), QString("48 MB"));
        QCOMPARE(formatBytes(3LL * 1024 * 1024 * 1024 / 2), QString("1.5 GB"));
    }

    void meterReportsMemoryAndTheChildren() {
        ResourceMeter meter;
        ResourceMeter::Snapshot first = meter.sample();
        QVERIFY(first.appBytes > 0);
        QVERIFY(first.cpuSeconds >= 0);
        QCOMPARE(first.cpuPercent, -1.0); // needs two samples
        QCOMPARE(first.childCount, 0);
        QCOMPARE(first.childBytes, qint64(-1));

        QProcess p;
        p.start("sleep", {"30"});
        QVERIFY(p.waitForStarted(3000));
        QVERIFY(ChildRegistry::add(p.processId(), "sleep"));
        const ResourceMeter::Snapshot second = meter.sample();
        QCOMPARE(second.childCount, 1);
        QVERIFY(second.childBytes > 0);
        ChildRegistry::remove(p.processId());
        p.kill();
        p.waitForFinished(3000);

        QTest::qWait(600);
        const ResourceMeter::Snapshot third = meter.sample();
        QVERIFY(third.cpuPercent >= 0.0);
    }

    void masksSerialsButKeepsAddresses() {
        QCOMPARE(maskSerial("R58M1234567"), QString("R58M...4567"));
        QCOMPARE(maskSerial("192.168.1.5:5555"), QString("192.168.1.5:5555"));
        QCOMPARE(maskSerial("abc123"), QString("abc123"));
    }

    void redactsSerialsAndTheHomeFolder() {
        const QString out = redactText("adb -s R58M1234567 in /home/saimum/scrism /home/saimum2",
                                       {"R58M1234567"}, "/home/saimum");
        QVERIFY(!out.contains("R58M1234567"));
        QVERIFY(out.contains("R58M...4567"));
        QVERIFY(out.contains("~/scrism"));
        QVERIFY(!out.contains("/home/saimum"));
        QCOMPARE(redactText("/x", {}, "/"), QString("/x")); // "/" is not a home folder
    }

    void reportHasEverySectionAndIsRedacted() {
        ReportInput in;
        in.system.appVersion = "0.8.0";
        in.system.qtVersion = "6.4.2";
        in.system.kernel = "6.1.0";
        in.system.glibc = "2.41";
        in.system.v4l2loopbackLoaded = true;
        in.status << qMakePair(QString("Screen mirroring"), QString("Running"))
                  << qMakePair(QString("scrcpy program"), QString("/home/me/bin/scrcpy"));
        in.serials << "R58M1234567";
        in.homeDir = "/home/me";
        in.generated = QDateTime(QDate(2026, 11, 30), QTime(12, 0, 0));
        for (int i = 0; i < 10; ++i) {
            in.log.append({QDateTime(QDate(2026, 11, 30), QTime(12, 0, i)), LogLevel::Info, "screen",
                           QString("line %1 for R58M1234567").arg(i)});
        }
        in.maxLogLines = 3;

        const QString text = buildDiagnosticReport(in);
        QVERIFY(text.startsWith("Scrism diagnostic report\nGenerated: 2026-11-30 12:00:00"));
        QVERIFY(text.contains("[System]"));
        QVERIFY(text.contains("Scrism: 0.8.0"));
        QVERIFY(text.contains("glibc: 2.41"));
        QVERIFY(text.contains("v4l2loopback loaded: yes"));
        QVERIFY(text.contains("[Status]\nScreen mirroring: Running"));
        QVERIFY(text.contains("scrcpy program: ~/bin/scrcpy"));
        QVERIFY(text.contains("[Recent log]"));
        // Only the last three log lines, and no serial number anywhere.
        QVERIFY(!text.contains("line 6"));
        QVERIFY(text.contains("line 7"));
        QVERIFY(text.contains("line 9"));
        QVERIFY(!text.contains("R58M1234567"));
        QVERIFY(text.contains("R58M...4567"));
    }

    void emptyLogIsSaid() {
        ReportInput in;
        in.system.glibc = "";
        const QString text = buildDiagnosticReport(in);
        QVERIFY(text.contains("(empty)"));
        QVERIFY(text.contains("glibc: n/a"));
        QVERIFY(!text.contains("[Status]"));
    }
};

QTEST_MAIN(TestResources)
#include "tst_resources.moc"
