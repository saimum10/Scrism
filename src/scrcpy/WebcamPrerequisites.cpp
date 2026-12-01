#include "WebcamPrerequisites.h"

#include "CameraPrerequisites.h"
#include "ScrcpyEnvironment.h"
#include "v4l2/V4l2Monitor.h"

#include <QObject>

namespace scrism {

std::optional<Guidance> webcamBlocker(const ScrcpyEnvironment& env, const DeviceManager& devices,
                                      const V4l2Monitor& monitor) {
    if (const std::optional<Guidance> camera = cameraBlocker(env, devices)) {
        return camera;
    }
    if (!env.capabilities().supports(QStringLiteral("--v4l2-sink"))) {
        const QString version = env.capabilities().version;
        return Guidance{QObject::tr("This scrcpy has no virtual webcam output."),
                        QObject::tr("The scrcpy%1 was built without V4L2 support (it does not "
                                    "list --v4l2-sink). That option exists only in Linux builds.")
                            .arg(version.isEmpty() ? QString()
                                                   : QObject::tr(" (this is %1)").arg(version)),
                        QObject::tr("Install a scrcpy built for Linux, or choose one under "
                                    "Settings.")};
    }
    if (!monitor.probed()) {
        return Guidance{QObject::tr("The video devices are still being checked."),
                        QObject::tr("Scrism looks at /dev/video* when the page is shown."),
                        QObject::tr("Wait a moment and try again.")};
    }
    const Guidance module = v4l2Guidance(monitor.snapshot());
    if (!module.isEmpty()) {
        return module;
    }
    return std::nullopt;
}

} // namespace scrism
