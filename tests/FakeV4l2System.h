#pragma once

// A computer in a folder, for tests of the virtual webcam: /sys/class/video4linux, /dev,
// /sys/module, /lib/modules and the EFI variables, with a stand-in for VIDIOC_QUERYCAP.

#include "v4l2/V4l2Probe.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QTemporaryDir>
#include <memory>
#include <QtTest>

inline constexpr auto kRelease = "6.12.0-test";

// A system in a folder: /sys/class/video4linux, /dev, /sys/module, /lib/modules, EFI.
class FakeV4l2System {
public:
    FakeV4l2System() = default;

    QString root() const { return m_tmp.path(); }

    scrism::V4l2Paths paths() const {
        scrism::V4l2Paths p;
        p.sysClassDir = root() + "/sys/class/video4linux";
        p.devDir = root() + "/dev";
        p.sysModuleDir = root() + "/sys/module/v4l2loopback";
        p.modulesRoot = root() + "/lib/modules";
        p.efiVarsDir = root() + "/efivars";
        p.kernelRelease = kRelease;
        return p;
    }

    // /dev/video<n> with a kernel name; the driver it answers to is kept in m_drivers.
    void addDevice(int n, const QString& name, const QString& driver) {
        QDir().mkpath(root() + QString("/sys/class/video4linux/video%1").arg(n));
        write(QString("/sys/class/video4linux/video%1/name").arg(n), name.toUtf8() + "\n");
        QDir().mkpath(root() + "/dev");
        write(QString("/dev/video%1").arg(n), "");
        (*m_drivers)[paths().devDir + QString("/video%1").arg(n)] = driver;
    }
    void loadModule() { QDir().mkpath(root() + "/sys/module/v4l2loopback"); }
    void installModule() {
        QDir().mkpath(root() + QString("/lib/modules/%1").arg(kRelease));
        write(QString("/lib/modules/%1/modules.dep").arg(kRelease),
              "kernel/fs/ext4/ext4.ko: kernel/fs/jbd2/jbd2.ko\n"
              "updates/dkms/v4l2loopback.ko.xz:\n");
    }
    void installKernelWithoutModule() {
        QDir().mkpath(root() + QString("/lib/modules/%1").arg(kRelease));
        write(QString("/lib/modules/%1/modules.dep").arg(kRelease),
              "kernel/fs/ext4/ext4.ko: kernel/fs/jbd2/jbd2.ko\n");
    }
    void setSecureBoot(bool on) {
        QDir().mkpath(root() + "/efivars");
        QByteArray data;
        data.append(char(6)).append(char(0)).append(char(0)).append(char(0));
        data.append(char(on ? 1 : 0));
        write("/efivars/SecureBoot-8be4df61-93ca-11d2-aa0d-00e098032b8c", data);
    }
    // A device that cannot be asked at all (no permission to open it).
    void makeUnaskable(int n) { (*m_unaskable) << paths().devDir + QString("/video%1").arg(n); }

    // The answers are read when the probe asks, so devices added later are seen too (a
    // monitor made before the devices exist keeps working).
    scrism::V4l2QueryFn query() const {
        const auto drivers = m_drivers;
        const auto unaskable = m_unaskable;
        return [drivers, unaskable](const QString& path) {
            scrism::DeviceQuery q;
            if (unaskable->contains(path) || !drivers->contains(path)) {
                q.error = "Permission denied";
                return q;
            }
            q.ok = true;
            q.driver = drivers->value(path);
            q.card = "card";
            return q;
        };
    }

    void write(const QString& relative, const QByteArray& data) {
        QFile f(root() + relative);
        QDir().mkpath(QFileInfo(f).absolutePath());
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(data);
    }

private:
    QTemporaryDir m_tmp;
    std::shared_ptr<QMap<QString, QString>> m_drivers = std::make_shared<QMap<QString, QString>>();
    std::shared_ptr<QStringList> m_unaskable = std::make_shared<QStringList>();
};

