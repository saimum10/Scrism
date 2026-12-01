#include "FakeScrcpyProgram.h" // writeScript()
#include "FakeV4l2System.h"
#include "v4l2/V4l2ModuleLoader.h"
#include "v4l2/V4l2Monitor.h"
#include "v4l2/V4l2Probe.h"

#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>
#include <unistd.h>

using namespace scrism;

using FakeSystem = FakeV4l2System;

class TestV4l2Probe : public QObject {
    Q_OBJECT
private slots:
    // ---- the probe -------------------------------------------------------

    void aLoadedModuleWithAWritableVirtualCameraIsReady() {
        FakeSystem sys;
        sys.installModule();
        sys.loadModule();
        sys.addDevice(0, "Integrated Camera", "uvcvideo");
        sys.addDevice(10, "Scrism Camera", "v4l2 loopback");
        const V4l2Snapshot s = probeV4l2(sys.paths(), sys.query());
        QCOMPARE(s.state, V4l2State::Ready);
        QCOMPARE(s.devices.size(), 2);
        QCOMPARE(s.usableDevices().size(), 1);
        QCOMPARE(s.usableDevices().first().path, sys.paths().devDir + "/video10");
        QVERIFY(s.hasUsableDevice());
        QVERIFY(v4l2Guidance(s).isEmpty());
    }

    void aRealWebcamIsListedButNeverUsable() {
        FakeSystem sys;
        sys.installModule();
        sys.loadModule();
        sys.addDevice(0, "Integrated Camera", "uvcvideo");
        sys.addDevice(10, "Scrism Camera", "v4l2 loopback");
        const V4l2Snapshot s = probeV4l2(sys.paths(), sys.query());
        const VideoDevice* real = s.find(sys.paths().devDir + "/video0");
        QVERIFY(real);
        QVERIFY(real->identified);
        QVERIFY(!real->loopback);
        QVERIFY(!real->usable());
        QCOMPARE(real->name, QString("Integrated Camera"));
        QCOMPARE(real->label(), "Integrated Camera (" + real->path + ")");
    }

    void devicesAreSortedByNumber() {
        FakeSystem sys;
        sys.installModule();
        sys.loadModule();
        sys.addDevice(11, "B", "v4l2 loopback");
        sys.addDevice(2, "A", "uvcvideo");
        sys.addDevice(10, "C", "v4l2 loopback");
        const V4l2Snapshot s = probeV4l2(sys.paths(), sys.query());
        QCOMPARE(s.devices.size(), 3);
        QCOMPARE(s.devices[0].number, 2);
        QCOMPARE(s.devices[1].number, 10);
        QCOMPARE(s.devices[2].number, 11);
    }

    void aKernelEntryWithoutADeviceFileIsLeftOut() {
        FakeSystem sys;
        sys.installModule();
        sys.loadModule();
        sys.addDevice(10, "Scrism Camera", "v4l2 loopback");
        QVERIFY(QFile::remove(sys.paths().devDir + "/video10"));
        const V4l2Snapshot s = probeV4l2(sys.paths(), sys.query());
        QVERIFY(s.devices.isEmpty());
        QCOMPARE(s.state, V4l2State::NoFreeDevice);
    }

    void aModuleThatIsInstalledButNotLoadedCanBeLoaded() {
        FakeSystem sys;
        sys.installModule();
        sys.addDevice(0, "Integrated Camera", "uvcvideo");
        const V4l2Snapshot s = probeV4l2(sys.paths(), sys.query());
        QCOMPARE(s.state, V4l2State::ModuleNotLoaded);
        const Guidance g = v4l2Guidance(s);
        QVERIFY(!g.what.isEmpty() && !g.cause.isEmpty() && !g.action.isEmpty());
        QVERIFY(g.what.contains("not loaded"));
    }

    void aModuleThatIsNotInstalledIsMissing() {
        FakeSystem sys;
        sys.installKernelWithoutModule();
        const V4l2Snapshot s = probeV4l2(sys.paths(), sys.query());
        QCOMPARE(s.state, V4l2State::ModuleMissing);
        QVERIFY(s.kernelModulesFolder);
        QVERIFY(v4l2Guidance(s).what.contains("not installed"));
    }

    void aMissingKernelFolderMeansTheKernelWasUpdated() {
        FakeSystem sys;
        QDir().mkpath(sys.root() + "/lib/modules/6.99.0-other"); // another kernel's modules
        const V4l2Snapshot s = probeV4l2(sys.paths(), sys.query());
        QCOMPARE(s.state, V4l2State::ModuleMissing);
        QVERIFY(!s.kernelModulesFolder);
        const Guidance g = v4l2Guidance(s);
        QVERIFY2(g.action.contains("Restart"), qPrintable(g.action));
    }

    void aLoadedModuleWithoutAVirtualCameraHasNoFreeDevice() {
        FakeSystem sys;
        sys.installModule();
        sys.loadModule();
        sys.addDevice(0, "Integrated Camera", "uvcvideo");
        const V4l2Snapshot s = probeV4l2(sys.paths(), sys.query());
        QCOMPARE(s.state, V4l2State::NoFreeDevice);
        QVERIFY(!v4l2Guidance(s).isEmpty());
    }

    void aDeviceThatCannotBeAskedMeansNoPermission() {
        FakeSystem sys;
        sys.installModule();
        sys.loadModule();
        sys.addDevice(10, "Scrism Camera", "v4l2 loopback");
        sys.makeUnaskable(10);
        const V4l2Snapshot s = probeV4l2(sys.paths(), sys.query());
        QCOMPARE(s.state, V4l2State::PermissionDenied);
        const VideoDevice* d = s.find(sys.paths().devDir + "/video10");
        QVERIFY(d);
        QVERIFY(!d->identified);
        QVERIFY(!d->usable());
        QVERIFY(v4l2Guidance(s).action.contains("usermod"));
    }

    void aVirtualCameraThatCannotBeWrittenMeansNoPermission() {
        if (::geteuid() == 0) {
            QSKIP("root can write every file");
        }
        FakeSystem sys;
        sys.installModule();
        sys.loadModule();
        sys.addDevice(10, "Scrism Camera", "v4l2 loopback");
        QVERIFY(QFile::setPermissions(sys.paths().devDir + "/video10", QFileDevice::ReadOwner));
        const V4l2Snapshot s = probeV4l2(sys.paths(), sys.query());
        QCOMPARE(s.state, V4l2State::PermissionDenied);
        QVERIFY(s.find(sys.paths().devDir + "/video10")->loopback);
        QVERIFY(!s.find(sys.paths().devDir + "/video10")->writable);
    }

    void aSystemWithoutVideo4LinuxIsUnsupported() {
        FakeSystem sys; // nothing was created
        const V4l2Snapshot s = probeV4l2(sys.paths(), sys.query());
        QCOMPARE(s.state, V4l2State::Unsupported);
        QVERIFY(!v4l2Guidance(s).isEmpty());
    }

    void secureBootIsReadFromTheFirmwareVariable() {
        FakeSystem on;
        on.installModule();
        on.setSecureBoot(true);
        QVERIFY(probeV4l2(on.paths(), on.query()).secureBoot);
        FakeSystem off;
        off.installModule();
        off.setSecureBoot(false);
        QVERIFY(!probeV4l2(off.paths(), off.query()).secureBoot);
        FakeSystem none;
        none.installModule();
        QVERIFY(!probeV4l2(none.paths(), none.query()).secureBoot);
    }

    void everyProblemStateExplainsItselfInThreeLines() {
        for (V4l2State state : {V4l2State::Unsupported, V4l2State::ModuleMissing,
                                V4l2State::ModuleNotLoaded, V4l2State::NoFreeDevice,
                                V4l2State::PermissionDenied}) {
            V4l2Snapshot s;
            s.state = state;
            const Guidance g = v4l2Guidance(s);
            QVERIFY2(!g.what.isEmpty() && !g.cause.isEmpty() && !g.action.isEmpty(),
                     qPrintable(QString::number(int(state))));
        }
        V4l2Snapshot ready;
        ready.state = V4l2State::Ready;
        QVERIFY(v4l2Guidance(ready).isEmpty());
        QVERIFY(v4l2Guidance(V4l2Snapshot{}).isEmpty());
    }

    void theRealQueryFailsCleanlyForAMissingDevice() {
        const DeviceQuery q = systemV4l2Query()("/dev/video-does-not-exist");
        QVERIFY(!q.ok);
        QVERIFY(!q.error.isEmpty());
    }

    // ---- helpers ---------------------------------------------------------

    void onlyDevVideoPathsAreAccepted() {
        QVERIFY(isVideoDevicePath("/dev/video0"));
        QVERIFY(isVideoDevicePath("/dev/video10"));
        QVERIFY(!isVideoDevicePath(""));
        QVERIFY(!isVideoDevicePath("/dev/video"));
        QVERIFY(!isVideoDevicePath("/dev/video1 --evil"));
        QVERIFY(!isVideoDevicePath("/dev/video1/../sda"));
        QVERIFY(!isVideoDevicePath("/dev/../etc/dev/video1"));
        QVERIFY(!isVideoDevicePath("/tmp/video1"));
        QVERIFY(!isVideoDevicePath("/dev/video12345"));
        QVERIFY(!isVideoDevicePath("/dev/video1;rm"));
        QVERIFY(!isVideoDevicePath("/my dir/dev/video1"));
        QVERIFY(isVideoDevicePath("/run/host/dev/video2")); // the /dev of another root
        QVERIFY(!isVideoDevicePath("video1"));
        QVERIFY(!isVideoDevicePath("/dev/video1\n"));
    }

    void theFreeVideoNumberStartsAtTenAndSkipsTakenOnes() {
        V4l2Snapshot s;
        QCOMPARE(freeVideoNumber(s), 10);
        for (int n : {0, 1, 10, 11}) {
            VideoDevice d;
            d.number = n;
            s.devices << d;
        }
        QCOMPARE(freeVideoNumber(s), 12);
    }

    void installAdviceFollowsTheDistribution() {
        QVERIFY(installAdvice("NAME=\"Debian GNU/Linux\"\nID=debian\n").command.contains("apt install"));
        QVERIFY(installAdvice("ID=ubuntu\nID_LIKE=debian\n").command.contains("v4l2loopback-dkms"));
        // Mint says ID=linuxmint and only names its parents.
        QVERIFY(installAdvice("ID=linuxmint\nID_LIKE=\"ubuntu debian\"\n").command.contains("apt"));
        QVERIFY(installAdvice("ID=fedora\n").command.contains("dnf"));
        QVERIFY(installAdvice("ID=manjaro\nID_LIKE=arch\n").command.contains("pacman"));
        const InstallAdvice unknown = installAdvice("ID=plan9\n");
        QVERIFY(unknown.command.isEmpty());
        QVERIFY(!unknown.note.isEmpty());
        QVERIFY(installAdvice("").command.isEmpty());
    }

    void theLoadCommandHasNoShellInIt() {
        const QStringList args = loadModuleArguments(12);
        QCOMPARE(args.first(), QString("modprobe"));
        QVERIFY(args.contains("v4l2loopback"));
        QVERIFY(args.contains("video_nr=12"));
        QVERIFY(args.contains("exclusive_caps=1"));
        QVERIFY(args.contains("card_label=Scrism Camera")); // one argument, no quoting needed
        const QString text = loadModuleCommandText(12);
        QVERIFY(text.startsWith("pkexec modprobe v4l2loopback"));
        QVERIFY(text.contains("video_nr=12"));
        QVERIFY(text.contains("card_label=\"Scrism Camera\""));
    }

    void modprobeFailuresAreExplained() {
        QVERIFY(explainModprobeFailure(126, "", false).what.contains("permission"));
        QVERIFY(explainModprobeFailure(127, "Error executing command as another user", false)
                    .what.contains("permission"));
        QVERIFY(explainModprobeFailure(1, "modprobe: ERROR: could not insert 'v4l2loopback': "
                                          "Key was rejected by service", false)
                    .what.contains("Secure Boot"));
        QVERIFY(explainModprobeFailure(1, "modprobe: ERROR: could not insert: Operation not "
                                          "permitted", true)
                    .what.contains("Secure Boot"));
        QVERIFY(!explainModprobeFailure(1, "Operation not permitted", false).what.contains("Secure"));
        QVERIFY(explainModprobeFailure(1, "modprobe: FATAL: Module v4l2loopback not found in "
                                          "directory /lib/modules/6.1", false)
                    .what.contains("not found"));
        QVERIFY(explainModprobeFailure(1, "could not insert 'v4l2loopback': File exists", false)
                    .what.contains("already loaded"));
        const Guidance other = explainModprobeFailure(3, "something odd", false);
        QVERIFY(other.what.contains("exit code 3"));
        QVERIFY(other.cause.contains("something odd"));
    }

    // ---- the monitor -----------------------------------------------------

    void theMonitorScansInTheBackgroundAndReportsOnce() {
        FakeSystem sys;
        sys.installModule();
        sys.loadModule();
        sys.addDevice(10, "Scrism Camera", "v4l2 loopback");
        V4l2Monitor monitor(sys.paths(), sys.query());
        QVERIFY(!monitor.probed());
        QCOMPARE(monitor.snapshot().state, V4l2State::Unknown);
        QSignalSpy changed(&monitor, &V4l2Monitor::changed);
        monitor.refresh();
        QVERIFY(monitor.scanning());
        QTRY_COMPARE_WITH_TIMEOUT(changed.count(), 1, 5000);
        QVERIFY(monitor.probed());
        QVERIFY(!monitor.scanning());
        QCOMPARE(monitor.snapshot().state, V4l2State::Ready);
    }

    void aRefreshDuringAScanIsNotLost() {
        FakeSystem sys;
        sys.installModule();
        sys.addDevice(10, "Scrism Camera", "v4l2 loopback");
        V4l2Monitor monitor(sys.paths(), sys.query());
        QSignalSpy changed(&monitor, &V4l2Monitor::changed);
        monitor.refresh();
        monitor.refresh(); // while the first runs
        monitor.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(changed.count() >= 2, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(!monitor.scanning(), 5000);
        QCOMPARE(monitor.snapshot().state, V4l2State::ModuleNotLoaded);

        sys.loadModule(); // the system changes, the next refresh sees it
        const int before = changed.count();
        monitor.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(changed.count() > before, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(!monitor.scanning(), 5000);
        QCOMPARE(monitor.snapshot().state, V4l2State::Ready);
    }

    void destroyingAMonitorDuringAScanIsSafe() {
        FakeSystem sys;
        sys.installModule();
        auto* monitor = new V4l2Monitor(sys.paths(), sys.query());
        monitor->refresh();
        delete monitor;
    }

    // ---- the module loader -----------------------------------------------

    void loadingTheModuleRunsPkexecModprobe() {
        QTemporaryDir tmp;
        QVERIFY(writeScript(tmp.path() + "/pkexec",
                            "#!/bin/sh\necho \"$@\" > \"" + tmp.path().toUtf8() + "/args\"\nexit 0\n"));
        V4l2ModuleLoader loader;
        loader.setProgram(tmp.path() + "/pkexec");
        QVERIFY(loader.available());
        QSignalSpy finished(&loader, &V4l2ModuleLoader::finished);
        QVERIFY(loader.start(12, false));
        QVERIFY(loader.busy());
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 5000);
        const auto result = finished.first().first().value<V4l2ModuleLoader::Result>();
        QVERIFY(result.ok);
        QVERIFY(result.guidance.isEmpty());
        QVERIFY(!loader.busy());
        QFile f(tmp.path() + "/args");
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QString args = QString::fromUtf8(f.readAll()).trimmed();
        QCOMPARE(args, QString("modprobe v4l2loopback devices=1 video_nr=12 exclusive_caps=1 "
                               "card_label=Scrism Camera"));
    }

    void aDismissedPasswordDialogIsACancelNotAnError() {
        QTemporaryDir tmp;
        QVERIFY(writeScript(tmp.path() + "/pkexec", "#!/bin/sh\nexit 126\n"));
        V4l2ModuleLoader loader;
        loader.setProgram(tmp.path() + "/pkexec");
        QSignalSpy finished(&loader, &V4l2ModuleLoader::finished);
        QVERIFY(loader.start(10, false));
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 5000);
        const auto result = finished.first().first().value<V4l2ModuleLoader::Result>();
        QVERIFY(!result.ok);
        QVERIFY(result.cancelled);
        QVERIFY(!result.guidance.isEmpty());
    }

    void aSecureBootRefusalIsExplained() {
        QTemporaryDir tmp;
        QVERIFY(writeScript(tmp.path() + "/pkexec",
                            "#!/bin/sh\necho \"modprobe: ERROR: could not insert 'v4l2loopback': "
                            "Key was rejected by service\"\nexit 1\n"));
        V4l2ModuleLoader loader;
        loader.setProgram(tmp.path() + "/pkexec");
        QSignalSpy finished(&loader, &V4l2ModuleLoader::finished);
        QVERIFY(loader.start(10, true));
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 5000);
        const auto result = finished.first().first().value<V4l2ModuleLoader::Result>();
        QVERIFY(!result.ok);
        QVERIFY(!result.cancelled);
        QVERIFY(result.guidance.what.contains("Secure Boot"));
        QVERIFY(result.output.contains("Key was rejected"));
    }

    void aSecondStartWhileRunningIsRefused() {
        QTemporaryDir tmp;
        QVERIFY(writeScript(tmp.path() + "/pkexec", "#!/bin/sh\nsleep 1\nexit 0\n"));
        V4l2ModuleLoader loader;
        loader.setProgram(tmp.path() + "/pkexec");
        QSignalSpy finished(&loader, &V4l2ModuleLoader::finished);
        QVERIFY(loader.start(10, false));
        Guidance why;
        QVERIFY(!loader.start(11, false, &why));
        QVERIFY(!why.what.isEmpty());
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 5000);
    }

    void withoutPkexecNothingIsStartedAndTheUserIsTold() {
        V4l2ModuleLoader loader;
        loader.setProgram(QString());
        QVERIFY(!loader.available());
        Guidance why;
        QVERIFY(!loader.start(10, false, &why));
        QVERIFY(why.what.contains("pkexec"));
        QVERIFY(!why.action.isEmpty());
    }

    void aProgramThatCannotRunIsReported() {
        V4l2ModuleLoader loader;
        loader.setProgram("/nonexistent/pkexec");
        QSignalSpy finished(&loader, &V4l2ModuleLoader::finished);
        QVERIFY(loader.start(10, false));
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 5000);
        const auto result = finished.first().first().value<V4l2ModuleLoader::Result>();
        QVERIFY(!result.ok);
        QVERIFY(result.guidance.what.contains("pkexec"));
        QVERIFY(!loader.busy());
    }

    void invalidVideoNumbersAreRefused() {
        V4l2ModuleLoader loader;
        loader.setProgram("/bin/true");
        Guidance why;
        QVERIFY(!loader.start(-1, false, &why));
        QVERIFY(!loader.start(10000, false, &why));
    }
};

QTEST_MAIN(TestV4l2Probe)
#include "tst_v4l2probe.moc"
