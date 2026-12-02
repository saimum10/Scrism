#include "CameraInfo.h"

#include <QObject>
#include <QRegularExpression>
#include <QStringList>
#include <algorithm>

namespace scrism {

QString CameraSize::text() const {
    return QStringLiteral("%1x%2").arg(width).arg(height);
}

QString CameraInfo::label() const {
    if (largest.isValid()) {
        return QObject::tr("Camera %1  \u00b7  %2").arg(id, largest.text());
    }
    return QObject::tr("Camera %1").arg(id);
}

bool parseCameraSize(const QString& text, CameraSize* out) {
    static const QRegularExpression re(QStringLiteral("^\\s*(\\d{1,5})\\s*x\\s*(\\d{1,5})\\s*$"));
    const QRegularExpressionMatch m = re.match(text);
    if (!m.hasMatch()) {
        return false;
    }
    CameraSize size;
    size.width = m.captured(1).toInt();
    size.height = m.captured(2).toInt();
    if (!size.isValid()) {
        return false;
    }
    if (out) {
        *out = size;
    }
    return true;
}

QList<CameraInfo> parseCameraList(const QString& text) {
    // scrcpy shows what the phone-side program prints with "[server] INFO: " in front.
    static const QRegularExpression prefix(
        QStringLiteral("^\\s*(?:\\[server\\]\\s+)?(?:INFO|DEBUG|WARN|ERROR):\\s?"));
    // "--camera-id=0    (back, 4000x3000, fps=[15, 24, 30])"
    static const QRegularExpression heading(QStringLiteral(
        "--camera-id=(\\S+)\\s+\\(\\s*([A-Za-z]+)[^,)]*,\\s*(\\d+)x(\\d+)(?:\\s*,\\s*fps=\\[([^\\]]*)\\])?"));
    // "        - 1920x1080"
    static const QRegularExpression sizeLine(QStringLiteral("^\\s*-\\s*(\\d+)x(\\d+)"));
    static const QRegularExpression highSpeed(QStringLiteral("high\\s*speed"),
                                              QRegularExpression::CaseInsensitiveOption);

    QList<CameraInfo> cameras;
    bool inHighSpeed = false;

    const QStringList lines = text.split(QLatin1Char('\n'));
    for (QString line : lines) {
        line.remove(QLatin1Char('\r'));
        line.remove(prefix);

        const QRegularExpressionMatch head = heading.match(line);
        if (head.hasMatch()) {
            CameraInfo info;
            info.id = head.captured(1);
            info.facing = head.captured(2).toLower();
            info.largest.width = head.captured(3).toInt();
            info.largest.height = head.captured(4).toInt();
            const QStringList parts = head.captured(5).split(QLatin1Char(','), Qt::SkipEmptyParts);
            for (const QString& part : parts) {
                bool ok = false;
                const int value = part.trimmed().toInt(&ok);
                if (ok && value > 0 && !info.fps.contains(value)) {
                    info.fps << value;
                }
            }
            std::sort(info.fps.begin(), info.fps.end());
            cameras << info;
            inHighSpeed = false;
            continue;
        }
        if (cameras.isEmpty()) {
            continue;
        }
        if (highSpeed.match(line).hasMatch()) {
            inHighSpeed = true; // the sizes below are for --camera-high-speed only
            continue;
        }
        const QRegularExpressionMatch sizeMatch = sizeLine.match(line);
        if (sizeMatch.hasMatch() && !inHighSpeed) {
            CameraSize size;
            size.width = sizeMatch.captured(1).toInt();
            size.height = sizeMatch.captured(2).toInt();
            if (size.isValid() && !cameras.last().sizes.contains(size)) {
                cameras.last().sizes << size;
            }
        }
    }

    for (CameraInfo& camera : cameras) {
        if (camera.sizes.isEmpty() && camera.largest.isValid()) {
            camera.sizes << camera.largest; // --list-cameras prints no size lines
        }
        std::stable_sort(camera.sizes.begin(), camera.sizes.end(),
                         [](const CameraSize& a, const CameraSize& b) {
                             return a.pixels() > b.pixels();
                         });
    }
    return cameras;
}

QString facingText(const QString& facing) {
    if (facing == QLatin1String("back")) {
        return QObject::tr("Back camera");
    }
    if (facing == QLatin1String("front")) {
        return QObject::tr("Front camera");
    }
    if (facing == QLatin1String("external")) {
        return QObject::tr("External camera");
    }
    return facing;
}

Guidance cameraAndroidProblem(const AdbDevice& device) {
    if (device.sdk <= 0 || device.sdk >= kCameraMinSdk) {
        return {};
    }
    const QString release =
        device.androidRelease.isEmpty() ? QObject::tr("an older version") : device.androidRelease;
    return {QObject::tr("Camera mirroring needs Android 12 or newer."),
            QObject::tr("This phone runs Android %1 (API %2), and scrcpy can only capture the "
                        "camera from Android 12.")
                .arg(release)
                .arg(device.sdk),
            QObject::tr("Screen mirroring still works with this phone.")};
}

} // namespace scrism
