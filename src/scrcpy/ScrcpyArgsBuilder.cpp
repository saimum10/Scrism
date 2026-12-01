#include "ScrcpyArgsBuilder.h"

#include "CameraInfo.h"
#include "core/Settings.h"
#include "v4l2/V4l2Probe.h"

#include <QObject>
#include <QRegularExpression>

namespace scrism {

namespace {

bool validRotation(int degrees) {
    return degrees == -1 || degrees == 0 || degrees == 90 || degrees == 180 || degrees == 270;
}

QString quoted(const QString& text) {
    if (!text.isEmpty() && !text.contains(QLatin1Char(' ')) && !text.contains(QLatin1Char('"')) &&
        !text.contains(QLatin1Char('\''))) {
        return text;
    }
    QString escaped = text;
    escaped.replace(QLatin1Char('"'), QStringLiteral("\\\""));
    return QLatin1Char('"') + escaped + QLatin1Char('"');
}

} // namespace

BuiltArgs buildScreenArgs(const ScreenOptions& o, const ScrcpyCapabilities& caps) {
    BuiltArgs out;
    auto fail = [&out](const QString& text) {
        out.args.clear();
        out.skipped.clear();
        out.error = text;
        return out;
    };

    if (o.serial.trimmed().isEmpty()) {
        return fail(QObject::tr("No device was given."));
    }
    if (o.maxSize != 0 && (o.maxSize < limits::kMaxSizeMin || o.maxSize > limits::kMaxSizeMax)) {
        return fail(QObject::tr("The resolution limit %1 px is outside %2 to %3 px.")
                        .arg(o.maxSize)
                        .arg(limits::kMaxSizeMin)
                        .arg(limits::kMaxSizeMax));
    }
    if (o.fps < limits::kFpsMin || o.fps > limits::kFpsMax) {
        return fail(QObject::tr("The frame rate %1 is outside %2 to %3 fps.")
                        .arg(o.fps)
                        .arg(limits::kFpsMin)
                        .arg(limits::kFpsMax));
    }
    if (o.bitrateMbps < limits::kBitrateMbpsMin || o.bitrateMbps > limits::kBitrateMbpsMax) {
        return fail(QObject::tr("The bitrate %1 Mbps is outside %2 to %3 Mbps.")
                        .arg(o.bitrateMbps)
                        .arg(limits::kBitrateMbpsMin)
                        .arg(limits::kBitrateMbpsMax));
    }
    if (!validRotation(o.rotation)) {
        return fail(QObject::tr("The rotation %1 is not one of automatic, 0, 90, 180, 270.")
                        .arg(o.rotation));
    }

    // The device is the one option without which nothing can run.
    if (!caps.supports(QStringLiteral("--serial"))) {
        return fail(QObject::tr("This scrcpy does not support --serial, so the device cannot be "
                                "chosen."));
    }
    out.args << QStringLiteral("--serial=%1").arg(o.serial.trimmed());

    // Adds --flag or --flag=value, or records that it was left out.
    auto add = [&](const QStringList& candidates, const QString& value, const QString& what) {
        const QString flag = caps.firstSupported(candidates);
        if (flag.isEmpty()) {
            out.skipped << QObject::tr("%1 (%2)").arg(what, candidates.constFirst());
            return;
        }
        out.args << (value.isNull() ? flag : QStringLiteral("%1=%2").arg(flag, value));
    };

    if (o.maxSize > 0) {
        add({QStringLiteral("--max-size")}, QString::number(o.maxSize), QObject::tr("Resolution"));
    }
    add({QStringLiteral("--max-fps")}, QString::number(o.fps), QObject::tr("Frame rate"));
    // -b / --bit-rate is the older name of --video-bit-rate.
    add({QStringLiteral("--video-bit-rate"), QStringLiteral("--bit-rate")},
        QStringLiteral("%1M").arg(o.bitrateMbps), QObject::tr("Bitrate"));

    if (!o.control) {
        add({QStringLiteral("--no-control")}, QString(), QObject::tr("Disable control"));
    }
    if (o.fullscreen) {
        add({QStringLiteral("--fullscreen")}, QString(), QObject::tr("Fullscreen"));
    }
    if (o.alwaysOnTop) {
        add({QStringLiteral("--always-on-top")}, QString(), QObject::tr("Keep window on top"));
    }
    if (o.borderless) {
        add({QStringLiteral("--window-borderless")}, QString(), QObject::tr("Borderless window"));
    }
    if (o.rotation >= 0) {
        add({QStringLiteral("--display-orientation"), QStringLiteral("--orientation")},
            QString::number(o.rotation), QObject::tr("Rotation"));
    }
    if (!o.windowTitle.trimmed().isEmpty()) {
        add({QStringLiteral("--window-title")}, o.windowTitle.trimmed(),
            QObject::tr("Window title"));
    }
    return out;
}

namespace {

bool validCameraFacing(const QString& facing) {
    return facing == QLatin1String("front") || facing == QLatin1String("back") ||
           facing == QLatin1String("external");
}

bool validCameraId(const QString& id) {
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9_.:-]{1,32}$"));
    return re.match(id).hasMatch();
}

bool validOrientation(const QString& value) {
    static const QStringList allowed = {
        QStringLiteral("0"),       QStringLiteral("90"),        QStringLiteral("180"),
        QStringLiteral("270"),     QStringLiteral("flip0"),     QStringLiteral("flip90"),
        QStringLiteral("flip180"), QStringLiteral("flip270")};
    return value.isEmpty() || allowed.contains(value);
}

// Adds --flag or --flag=value for the first supported name, or records that the
// option was left out because this scrcpy does not list it.
void addOption(BuiltArgs& out, const ScrcpyCapabilities& caps, const QStringList& candidates,
               const QString& value, const QString& what) {
    const QString flag = caps.firstSupported(candidates);
    if (flag.isEmpty()) {
        out.skipped << QObject::tr("%1 (%2)").arg(what, candidates.constFirst());
        return;
    }
    out.args << (value.isNull() ? flag : QStringLiteral("%1=%2").arg(flag, value));
}

} // namespace

BuiltArgs buildCameraArgs(const CameraOptions& o, const ScrcpyCapabilities& caps) {
    BuiltArgs out;
    auto fail = [&out](const QString& text) {
        out.args.clear();
        out.skipped.clear();
        out.error = text;
        return out;
    };

    if (o.serial.trimmed().isEmpty()) {
        return fail(QObject::tr("No device was given."));
    }
    if (!caps.supportsCamera()) {
        return fail(QObject::tr("This scrcpy%1 cannot mirror the camera. Camera mirroring needs "
                                "scrcpy 2.2 or newer.")
                        .arg(caps.version.isEmpty() ? QString()
                                                    : QStringLiteral(" %1").arg(caps.version)));
    }
    if (!caps.supports(QStringLiteral("--serial"))) {
        return fail(QObject::tr("This scrcpy does not support --serial, so the device cannot be "
                                "chosen."));
    }

    const QString cameraId = o.cameraId.trimmed();
    const bool byId = !cameraId.isEmpty();
    if (byId && !validCameraId(cameraId)) {
        return fail(QObject::tr("The camera id \"%1\" is not valid.").arg(cameraId));
    }
    if (!byId && !validCameraFacing(o.facing)) {
        return fail(QObject::tr("The camera \"%1\" is not one of front, back or external.")
                        .arg(o.facing));
    }

    CameraSize size;
    const bool hasSize = !o.size.trimmed().isEmpty();
    if (hasSize) {
        if (!parseCameraSize(o.size, &size)) {
            return fail(QObject::tr("The camera size \"%1\" is not written like 1920x1080.")
                            .arg(o.size.trimmed()));
        }
        if (o.maxSize != 0) {
            return fail(QObject::tr("A fixed camera size cannot be combined with a resolution "
                                    "limit. scrcpy accepts only one of them."));
        }
    }
    if (o.maxSize != 0 && (o.maxSize < limits::kMaxSizeMin || o.maxSize > limits::kMaxSizeMax)) {
        return fail(QObject::tr("The resolution limit %1 px is outside %2 to %3 px.")
                        .arg(o.maxSize)
                        .arg(limits::kMaxSizeMin)
                        .arg(limits::kMaxSizeMax));
    }
    if (o.fps != 0 && (o.fps < limits::kFpsMin || o.fps > limits::kFpsMax)) {
        return fail(QObject::tr("The frame rate %1 is outside %2 to %3 fps.")
                        .arg(o.fps)
                        .arg(limits::kFpsMin)
                        .arg(limits::kFpsMax));
    }
    if (o.bitrateMbps < limits::kBitrateMbpsMin || o.bitrateMbps > limits::kBitrateMbpsMax) {
        return fail(QObject::tr("The bitrate %1 Mbps is outside %2 to %3 Mbps.")
                        .arg(o.bitrateMbps)
                        .arg(limits::kBitrateMbpsMin)
                        .arg(limits::kBitrateMbpsMax));
    }
    if (!validOrientation(o.orientation)) {
        return fail(QObject::tr("The orientation \"%1\" is not one of 0, 90, 180, 270 or a flip "
                                "of them.")
                        .arg(o.orientation));
    }

    out.args << QStringLiteral("--serial=%1").arg(o.serial.trimmed())
             << QStringLiteral("--video-source=camera");

    // scrcpy refuses --camera-id together with --camera-facing, so only one is sent.
    if (byId && caps.supports(QStringLiteral("--camera-id"))) {
        addOption(out, caps, {QStringLiteral("--camera-id")}, cameraId, QObject::tr("Camera"));
    } else {
        if (byId) {
            out.skipped << QObject::tr("Camera choice (--camera-id)");
        }
        addOption(out, caps, {QStringLiteral("--camera-facing")}, o.facing, QObject::tr("Camera"));
    }

    if (hasSize) {
        addOption(out, caps, {QStringLiteral("--camera-size")}, size.text(),
                  QObject::tr("Camera size"));
    } else if (o.maxSize > 0) {
        addOption(out, caps, {QStringLiteral("--max-size")}, QString::number(o.maxSize),
                  QObject::tr("Resolution"));
    }
    if (o.fps > 0) {
        addOption(out, caps, {QStringLiteral("--camera-fps")}, QString::number(o.fps),
                  QObject::tr("Frame rate"));
    }
    addOption(out, caps, {QStringLiteral("--video-bit-rate"), QStringLiteral("--bit-rate")},
              QStringLiteral("%1M").arg(o.bitrateMbps), QObject::tr("Bitrate"));
    if (!o.microphone) {
        // The camera source plays the microphone by default; the page keeps it off.
        addOption(out, caps, {QStringLiteral("--no-audio")}, QString(),
                  QObject::tr("Microphone off"));
    }
    if (!o.orientation.isEmpty()) {
        addOption(out, caps,
                  {QStringLiteral("--display-orientation"), QStringLiteral("--orientation")},
                  o.orientation, QObject::tr("Orientation"));
    }
    if (o.fullscreen) {
        addOption(out, caps, {QStringLiteral("--fullscreen")}, QString(), QObject::tr("Fullscreen"));
    }
    if (o.alwaysOnTop) {
        addOption(out, caps, {QStringLiteral("--always-on-top")}, QString(),
                  QObject::tr("Keep window on top"));
    }
    if (o.borderless) {
        addOption(out, caps, {QStringLiteral("--window-borderless")}, QString(),
                  QObject::tr("Borderless window"));
    }
    if (!o.windowTitle.trimmed().isEmpty()) {
        addOption(out, caps, {QStringLiteral("--window-title")}, o.windowTitle.trimmed(),
                  QObject::tr("Window title"));
    }
    return out;
}

BuiltArgs buildWebcamArgs(const WebcamOptions& o, const ScrcpyCapabilities& caps) {
    BuiltArgs out;
    auto fail = [&out](const QString& text) {
        out.args.clear();
        out.skipped.clear();
        out.error = text;
        return out;
    };

    if (!isVideoDevicePath(o.videoDevice)) {
        return fail(QObject::tr("\"%1\" is not a video device like /dev/video10.")
                        .arg(o.videoDevice));
    }
    if (!caps.supports(QStringLiteral("--v4l2-sink"))) {
        return fail(QObject::tr("This scrcpy%1 was built without virtual webcam support "
                                "(--v4l2-sink). It is only available in Linux builds of scrcpy.")
                        .arg(caps.version.isEmpty() ? QString()
                                                    : QStringLiteral(" %1").arg(caps.version)));
    }
    if (!validOrientation(o.orientation)) {
        return fail(QObject::tr("The orientation \"%1\" is not one of 0, 90, 180, 270 or a flip "
                                "of them.")
                        .arg(o.orientation));
    }
    if (o.bufferMs < 0 || o.bufferMs > 2000) {
        return fail(QObject::tr("The buffer %1 ms is outside 0 to 2000 ms.").arg(o.bufferMs));
    }

    // Camera, size, frame rate and bit rate are the camera's own; the checks and the
    // refusals (camera needs scrcpy 2.2, size and limit exclude each other) are its too.
    CameraOptions camera;
    camera.serial = o.serial;
    camera.facing = o.facing;
    camera.cameraId = o.cameraId;
    camera.size = o.size;
    camera.maxSize = o.maxSize;
    camera.fps = o.fps;
    camera.bitrateMbps = o.bitrateMbps;
    camera.microphone = false; // sends --no-audio: a webcam has no sound here
    if (o.preview) {
        camera.windowTitle = o.windowTitle;
    }
    BuiltArgs base = buildCameraArgs(camera, caps);
    if (!base.ok()) {
        return base;
    }
    out = base;

    if (!o.orientation.isEmpty()) {
        // --display-orientation would turn only the preview; the webcam needs the stream.
        addOption(out, caps, {QStringLiteral("--capture-orientation")}, o.orientation,
                  QObject::tr("Orientation"));
    }
    if (o.bufferMs > 0) {
        addOption(out, caps, {QStringLiteral("--v4l2-buffer")}, QString::number(o.bufferMs),
                  QObject::tr("Buffer"));
    }
    out.args << QStringLiteral("--v4l2-sink=%1").arg(o.videoDevice);
    if (!o.preview) {
        // Without it scrcpy opens a window and plays the picture as well.
        addOption(out, caps, {QStringLiteral("--no-playback"), QStringLiteral("--no-video-playback")},
                  QString(), QObject::tr("No preview window"));
    }
    return out;
}

QString commandLineText(const QString& program, const QStringList& args) {
    QStringList parts{quoted(program)};
    for (const QString& arg : args) {
        parts << quoted(arg);
    }
    return parts.join(QLatin1Char(' '));
}

} // namespace scrism
