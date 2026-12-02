#include "CameraPrerequisites.h"

#include "CameraInfo.h"
#include "ScrcpyEnvironment.h"
#include "adb/DeviceManager.h"

#include <QObject>

namespace scrism {

std::optional<Guidance> cameraBlocker(const ScrcpyEnvironment& env, const DeviceManager& devices) {
    switch (env.state()) {
        case ScrcpyEnvironment::State::Ready:
            break;
        case ScrcpyEnvironment::State::Probing:
        case ScrcpyEnvironment::State::Unknown:
            return Guidance{QObject::tr("scrcpy is still being checked."),
                            QObject::tr("Scrism asks scrcpy what it supports when it starts."),
                            QObject::tr("Wait a moment and try again.")};
        case ScrcpyEnvironment::State::NotFound:
        case ScrcpyEnvironment::State::Failed:
            return env.problem();
    }
    if (!env.capabilities().supportsCamera()) {
        const QString version = env.capabilities().version;
        return Guidance{QObject::tr("This scrcpy cannot mirror the camera."),
                        QObject::tr("Camera mirroring needs scrcpy 2.2 or newer%1.")
                            .arg(version.isEmpty() ? QString()
                                                   : QObject::tr(" (this is %1)").arg(version)),
                        QObject::tr("Install a current scrcpy, or choose one under Settings.")};
    }
    if (!devices.hasSelection()) {
        return Guidance{QObject::tr("No device is selected."),
                        QObject::tr("There is no phone in the device list, or none was chosen."),
                        QObject::tr("Connect a phone and select it on the Dashboard.")};
    }
    const AdbDevice device = devices.selectedDevice();
    if (!device.isOnline()) {
        Guidance g = guidanceFor(device.state, device.rawState);
        if (g.isEmpty()) {
            g = {QObject::tr("The selected phone is not ready (%1).").arg(stateText(device.state)),
                 QObject::tr("adb does not report it as online."),
                 QObject::tr("Check the cable and the Dashboard.")};
        }
        return g;
    }
    const Guidance android = cameraAndroidProblem(device);
    if (!android.isEmpty()) {
        return android;
    }
    return std::nullopt;
}

} // namespace scrism
