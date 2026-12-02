#pragma once

#include "adb/DeviceInfo.h"

#include <QList>
#include <QString>
#include <QStringList>
#include <functional>
#include <optional>

namespace scrism {

// Where the virtual webcam stands on this computer, in the order the user has to fix it.
// The probe only reads the system; it never loads a module and never writes to a device.
enum class V4l2State {
    Unknown,          // not probed yet
    Unsupported,      // no video4linux in this system (not Linux, or a container without /sys)
    ModuleMissing,    // v4l2loopback is not installed for the running kernel
    ModuleNotLoaded,  // installed, but not loaded
    NoFreeDevice,     // loaded, but it has no device that Scrism can use
    PermissionDenied, // a virtual device exists, but this user may not write to it
    Ready,            // a virtual device exists and can be written
};

// What VIDIOC_QUERYCAP told about one device. ok is false when the device could not be
// asked (no permission, busy, gone).
struct DeviceQuery {
    bool ok = false;
    QString driver; // "v4l2 loopback" for a v4l2loopback device
    QString card;   // the label of the device
    QString error;  // why it could not be asked
};

// One /dev/videoN.
struct VideoDevice {
    QString path;   // /dev/video10
    int number = -1;
    QString name;   // the name the kernel shows (sysfs), e.g. "Scrism Camera"
    QString driver; // empty when the device could not be asked
    bool identified = false; // the driver is known
    bool loopback = false;   // a v4l2loopback device: the only kind Scrism writes into
    bool writable = false;   // this user may open it for writing

    // A device that can receive the phone camera.
    bool usable() const { return loopback && writable; }
    // "Scrism Camera (/dev/video10)"
    QString label() const;
};

struct V4l2Snapshot {
    V4l2State state = V4l2State::Unknown;
    QString kernelRelease;
    bool kernelModulesFolder = true; // /lib/modules/<release> exists (false after a kernel update)
    bool secureBoot = false;         // Secure Boot is on (unsigned modules are refused)
    QList<VideoDevice> devices;      // every /dev/video*, by number

    const VideoDevice* find(const QString& path) const;
    QList<VideoDevice> usableDevices() const;
    bool hasUsableDevice() const;
};

// The places the probe reads. The defaults are the real system; tests point them at a
// folder they built.
struct V4l2Paths {
    QString sysClassDir = QStringLiteral("/sys/class/video4linux");
    QString devDir = QStringLiteral("/dev");
    QString sysModuleDir = QStringLiteral("/sys/module/v4l2loopback");
    QString modulesRoot = QStringLiteral("/lib/modules");
    QString efiVarsDir = QStringLiteral("/sys/firmware/efi/efivars");
    QString kernelRelease; // empty = the running kernel
};

using V4l2QueryFn = std::function<DeviceQuery(const QString& devicePath)>;

V4l2Paths systemV4l2Paths();
// VIDIOC_QUERYCAP on the real device (read-only open). Thread-safe.
V4l2QueryFn systemV4l2Query();

// Reads the system and decides the state. Safe to call from a worker thread.
V4l2Snapshot probeV4l2(const V4l2Paths& paths, const V4l2QueryFn& query);

// /dev/video followed by digits and nothing else (the folder may be the /dev of another
// root, such as a container): the only kind of path that is ever handed to scrcpy. No
// spaces, no newline, no "..".
bool isVideoDevicePath(const QString& path);

// The lowest video number from 10 up that no /dev/video* uses, for loading the module
// without renumbering a real webcam.
int freeVideoNumber(const V4l2Snapshot& snapshot);

// What happened, why, what to do - for every state except Ready and Unknown (empty then).
Guidance v4l2Guidance(const V4l2Snapshot& snapshot);

// The command that installs v4l2loopback on this distribution. command is empty when the
// distribution is not known; note then says what to look for.
struct InstallAdvice {
    QString command;
    QString note;
};
// osRelease is the text of /etc/os-release.
InstallAdvice installAdvice(const QString& osRelease);
InstallAdvice systemInstallAdvice();

// Arguments for pkexec: modprobe v4l2loopback with one device that other programs
// accept as a webcam (exclusive_caps=1).
QStringList loadModuleArguments(int videoNumber);
// The same as one line the user can read and copy into a terminal ("sudo modprobe ...").
// The Load module button runs the arguments above through pkexec instead, because sudo can
// only ask for a password in a terminal.
QString loadModuleCommandText(int videoNumber);

// Explains a failed "pkexec modprobe". exitCode and the text modprobe printed are
// examined; pkexec's own codes 126 and 127 mean the password dialog was dismissed.
Guidance explainModprobeFailure(int exitCode, const QString& output, bool secureBoot);

} // namespace scrism
