#include "V4l2Probe.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QObject>
#include <QRegularExpression>
#include <QSet>
#include <QSysInfo>
#include <algorithm>

#ifdef __linux__
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <linux/videodev2.h>
#include <sys/ioctl.h>
#include <unistd.h>
#endif

namespace scrism {

namespace {

constexpr auto kLoopbackDriver = "v4l2 loopback";

QString readTextFile(const QString& path, qint64 maxBytes = 4 * 1024 * 1024) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        return {};
    }
    return QString::fromUtf8(f.read(maxBytes));
}

QString trimmedFile(const QString& path) {
    return readTextFile(path, 4096).trimmed();
}

// True or false when the firmware says; nullopt when there is no EFI variable.
std::optional<bool> readSecureBoot(const QString& efiVarsDir) {
    const QDir dir(efiVarsDir);
    const QStringList names = dir.entryList({QStringLiteral("SecureBoot-*")}, QDir::Files);
    if (names.isEmpty()) {
        return std::nullopt;
    }
    QFile f(dir.filePath(names.first()));
    if (!f.open(QIODevice::ReadOnly)) {
        return std::nullopt;
    }
    // Four bytes of attributes, then one byte: 1 = enabled.
    const QByteArray data = f.read(8);
    if (data.size() < 5) {
        return std::nullopt;
    }
    return data.at(4) == 1;
}

// Is a v4l2loopback module installed for this kernel? modules.dep is the list modprobe
// itself uses, so what it names is what modprobe can load.
bool moduleInstalled(const QString& releaseDir) {
    const QString deps = readTextFile(releaseDir + QStringLiteral("/modules.dep"));
    static const QRegularExpression re(QStringLiteral("(^|/)v4l2loopback\\.ko"),
                                       QRegularExpression::MultilineOption);
    return re.match(deps).hasMatch();
}

} // namespace

QString VideoDevice::label() const {
    return name.isEmpty() ? path : QStringLiteral("%1 (%2)").arg(name, path);
}

const VideoDevice* V4l2Snapshot::find(const QString& path) const {
    for (const VideoDevice& d : devices) {
        if (d.path == path) {
            return &d;
        }
    }
    return nullptr;
}

QList<VideoDevice> V4l2Snapshot::usableDevices() const {
    QList<VideoDevice> out;
    for (const VideoDevice& d : devices) {
        if (d.usable()) {
            out << d;
        }
    }
    return out;
}

bool V4l2Snapshot::hasUsableDevice() const {
    return std::any_of(devices.begin(), devices.end(),
                       [](const VideoDevice& d) { return d.usable(); });
}

V4l2Paths systemV4l2Paths() {
    V4l2Paths p;
    p.kernelRelease = QSysInfo::kernelVersion();
    return p;
}

V4l2QueryFn systemV4l2Query() {
#ifdef __linux__
    return [](const QString& path) {
        DeviceQuery q;
        const QByteArray native = QFile::encodeName(path);
        const int fd = ::open(native.constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) {
            q.error = QString::fromLocal8Bit(std::strerror(errno));
            return q;
        }
        v4l2_capability cap;
        std::memset(&cap, 0, sizeof(cap));
        if (::ioctl(fd, VIDIOC_QUERYCAP, &cap) == 0) {
            q.ok = true;
            q.driver = QString::fromLatin1(reinterpret_cast<const char*>(cap.driver)).trimmed();
            q.card = QString::fromLatin1(reinterpret_cast<const char*>(cap.card)).trimmed();
        } else {
            q.error = QString::fromLocal8Bit(std::strerror(errno));
        }
        ::close(fd);
        return q;
    };
#else
    return [](const QString&) {
        DeviceQuery q;
        q.error = QObject::tr("Video4Linux exists only on Linux.");
        return q;
    };
#endif
}

bool isVideoDevicePath(const QString& path) {
    if (path.contains(QLatin1String("/../")) || path.contains(QLatin1String("/./"))) {
        return false;
    }
    // anchoredPattern() matches the whole text: a plain "$" would also accept a newline
    // after the digits. The folder is /dev, or the /dev of another root (a container).
    static const QRegularExpression re(QRegularExpression::anchoredPattern(
        QStringLiteral("/(?:[A-Za-z0-9._-]+/)*dev/video[0-9]{1,4}")));
    return re.match(path).hasMatch();
}

V4l2Snapshot probeV4l2(const V4l2Paths& paths, const V4l2QueryFn& query) {
    V4l2Snapshot snap;
    snap.kernelRelease = paths.kernelRelease.isEmpty() ? QSysInfo::kernelVersion()
                                                       : paths.kernelRelease;
    if (const std::optional<bool> sb = readSecureBoot(paths.efiVarsDir)) {
        snap.secureBoot = *sb;
    }

    // Devices: what the kernel lists, kept only when the device file exists.
    const QDir classDir(paths.sysClassDir);
    const bool haveSysfs = classDir.exists();
    static const QRegularExpression nameRe(QStringLiteral("^video([0-9]{1,4})$"));
    if (haveSysfs) {
        for (const QString& entry : classDir.entryList(QDir::NoDotAndDotDot | QDir::AllEntries)) {
            const QRegularExpressionMatch m = nameRe.match(entry);
            if (!m.hasMatch()) {
                continue;
            }
            VideoDevice d;
            d.number = m.captured(1).toInt();
            d.path = QStringLiteral("%1/video%2").arg(paths.devDir).arg(d.number);
            if (!QFileInfo::exists(d.path)) {
                continue;
            }
            d.name = trimmedFile(classDir.filePath(entry) + QStringLiteral("/name"));
            d.writable = QFileInfo(d.path).isWritable();
            if (query) {
                const DeviceQuery q = query(d.path);
                if (q.ok) {
                    d.identified = true;
                    d.driver = q.driver;
                    d.loopback = q.driver.compare(QLatin1String(kLoopbackDriver),
                                                  Qt::CaseInsensitive) == 0;
                    if (d.name.isEmpty()) {
                        d.name = q.card;
                    }
                }
            }
            snap.devices << d;
        }
        std::sort(snap.devices.begin(), snap.devices.end(),
                  [](const VideoDevice& a, const VideoDevice& b) { return a.number < b.number; });
    }

    // The module.
    const bool loaded = QFileInfo::exists(paths.sysModuleDir);
    const QString releaseDir = paths.modulesRoot + QLatin1Char('/') + snap.kernelRelease;
    snap.kernelModulesFolder = QFileInfo(releaseDir).isDir();

    if (loaded) {
        if (snap.hasUsableDevice()) {
            snap.state = V4l2State::Ready;
        } else {
            // A device that could not even be asked may be the virtual one: without
            // permission to open it, nothing more is known.
            bool anyCandidate = false;
            for (const VideoDevice& d : snap.devices) {
                anyCandidate = anyCandidate || d.loopback || !d.identified;
            }
            snap.state = anyCandidate ? V4l2State::PermissionDenied : V4l2State::NoFreeDevice;
        }
    } else if (!haveSysfs && !QFileInfo(paths.modulesRoot).isDir()) {
        snap.state = V4l2State::Unsupported;
    } else if (moduleInstalled(releaseDir)) {
        snap.state = V4l2State::ModuleNotLoaded;
    } else {
        snap.state = V4l2State::ModuleMissing;
    }
    return snap;
}

int freeVideoNumber(const V4l2Snapshot& snapshot) {
    QSet<int> used;
    for (const VideoDevice& d : snapshot.devices) {
        used.insert(d.number);
    }
    int n = 10;
    while (used.contains(n)) {
        ++n;
    }
    return n;
}

Guidance v4l2Guidance(const V4l2Snapshot& s) {
    switch (s.state) {
        case V4l2State::Unknown:
        case V4l2State::Ready:
            return {};
        case V4l2State::Unsupported:
            return {QObject::tr("This system has no Video4Linux support."),
                    QObject::tr("The virtual webcam works only on Linux with the v4l2loopback "
                                "kernel module. This looks like another system or a container."),
                    QObject::tr("Screen and camera mirroring do not need it and keep working.")};
        case V4l2State::ModuleMissing:
            if (!s.kernelModulesFolder) {
                return {QObject::tr("The kernel module folder for the running kernel is missing."),
                        QObject::tr("The kernel (%1) was probably updated since the last restart, "
                                    "so its modules were removed.")
                            .arg(s.kernelRelease),
                        QObject::tr("Restart the computer, then press Refresh.")};
            }
            return {QObject::tr("The virtual webcam module (v4l2loopback) is not installed."),
                    QObject::tr("Linux does not include it by default. The virtual webcam needs "
                                "it to create a camera that other programs can use."),
                    QObject::tr("Install it with the command below, then press Refresh. Screen "
                                "and camera mirroring work without it.")};
        case V4l2State::ModuleNotLoaded:
            return {QObject::tr("The virtual webcam module is installed but not loaded."),
                    QObject::tr("Linux loads v4l2loopback only when something asks for it."),
                    s.secureBoot
                        ? QObject::tr("Press Load module and enter your password. Secure Boot is "
                                      "on, so the module must be signed; if loading fails, the "
                                      "message will say how.")
                        : QObject::tr("Press Load module and enter your password.")};
        case V4l2State::NoFreeDevice:
            return {QObject::tr("v4l2loopback is loaded but has no virtual camera for Scrism."),
                    QObject::tr("The module was loaded without a device, or by another program "
                                "that did not leave one free."),
                    QObject::tr("Unload it (sudo modprobe -r v4l2loopback) while nothing uses it, "
                                "then press Load module, or add a device with v4l2loopback-ctl.")};
        case V4l2State::PermissionDenied:
            return {QObject::tr("This user may not write to the virtual camera."),
                    QObject::tr("The device file belongs to a group (usually \"video\") that this "
                                "user is not in."),
                    QObject::tr("Add yourself to that group (sudo usermod -aG video $USER), log "
                                "out and in again, then press Refresh.")};
    }
    return {};
}

InstallAdvice installAdvice(const QString& osRelease) {
    QStringList ids;
    for (const QString& line : osRelease.split(QLatin1Char('\n'))) {
        const QString t = line.trimmed();
        if (t.startsWith(QLatin1String("ID=")) || t.startsWith(QLatin1String("ID_LIKE="))) {
            QString value = t.mid(t.indexOf(QLatin1Char('=')) + 1);
            value.remove(QLatin1Char('"')).remove(QLatin1Char('\''));
            ids << value.toLower().split(QLatin1Char(' '), Qt::SkipEmptyParts);
        }
    }
    auto has = [&ids](std::initializer_list<const char*> names) {
        for (const char* n : names) {
            if (ids.contains(QLatin1String(n))) {
                return true;
            }
        }
        return false;
    };
    InstallAdvice a;
    if (has({"debian", "ubuntu"})) {
        a.command = QStringLiteral("sudo apt install v4l2loopback-dkms linux-headers-$(uname -r)");
        a.note = QObject::tr("The headers are needed to build the module for your kernel.");
    } else if (has({"fedora", "rhel"})) {
        a.command = QStringLiteral("sudo dnf install akmod-v4l2loopback");
        a.note = QObject::tr("This package comes from RPM Fusion; enable that repository first.");
    } else if (has({"arch"})) {
        a.command = QStringLiteral("sudo pacman -S v4l2loopback-dkms linux-headers");
        a.note = QObject::tr("The headers are needed to build the module for your kernel.");
    } else {
        a.note = QObject::tr("Install the v4l2loopback kernel module from your distribution's "
                             "packages (often named v4l2loopback-dkms), or build it from "
                             "github.com/v4l2loopback/v4l2loopback.");
    }
    return a;
}

InstallAdvice systemInstallAdvice() {
    return installAdvice(readTextFile(QStringLiteral("/etc/os-release"), 8192));
}

QStringList loadModuleArguments(int videoNumber) {
    return {QStringLiteral("modprobe"),
            QStringLiteral("v4l2loopback"),
            QStringLiteral("devices=1"),
            QStringLiteral("video_nr=%1").arg(videoNumber),
            QStringLiteral("exclusive_caps=1"),
            QStringLiteral("card_label=Scrism Camera")};
}

QString loadModuleCommandText(int videoNumber) {
    return QStringLiteral("pkexec modprobe v4l2loopback devices=1 video_nr=%1 "
                          "exclusive_caps=1 card_label=\"Scrism Camera\"")
        .arg(videoNumber);
}

Guidance explainModprobeFailure(int exitCode, const QString& output, bool secureBoot) {
    const QString t = output.toLower();
    auto has = [&t](const char* s) { return t.contains(QLatin1String(s)); };

    if (exitCode == 126 || exitCode == 127) {
        return {QObject::tr("The module was not loaded because no permission was given."),
                QObject::tr("The password dialog was closed, or this user may not run it."),
                QObject::tr("Press Load module again and enter your password, or run the command "
                            "below in a terminal.")};
    }
    if (has("key was rejected") || has("required key not available") ||
        has("loading of unsigned module") || (secureBoot && has("operation not permitted"))) {
        return {QObject::tr("Secure Boot refused the module."),
                QObject::tr("Secure Boot only accepts signed kernel modules, and this "
                            "v4l2loopback is not signed with a key your computer trusts."),
                QObject::tr("Sign the module and enroll its key (DKMS asks for this when it is "
                            "installed), or turn Secure Boot off in the firmware settings.")};
    }
    if (has("not found") || has("no such file")) {
        return {QObject::tr("The module v4l2loopback was not found."),
                QObject::tr("It is not installed for the running kernel."),
                QObject::tr("Install it with the command shown on the page, then try again.")};
    }
    if (has("file exists") || has("already loaded") || has("in use")) {
        return {QObject::tr("v4l2loopback is already loaded."),
                QObject::tr("The module cannot be loaded a second time with new settings."),
                QObject::tr("Press Refresh and choose its device, or unload it first (sudo "
                            "modprobe -r v4l2loopback).")};
    }
    if (has("invalid argument")) {
        return {QObject::tr("The module did not accept the settings."),
                QObject::tr("The video number is taken, or this v4l2loopback version does not "
                            "know one of the options."),
                QObject::tr("Press Refresh and try again; if it fails again, load the module "
                            "yourself with the command shown on the page.")};
    }
    return {QObject::tr("The module could not be loaded (exit code %1).").arg(exitCode),
            output.trimmed().isEmpty() ? QObject::tr("The program printed no message.")
                                       : output.trimmed().left(300),
            QObject::tr("Run the command shown on the page in a terminal to see the full "
                        "message.")};
}

} // namespace scrism
