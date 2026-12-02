#pragma once

#include "adb/DeviceInfo.h"

#include <QList>
#include <QString>

namespace scrism {

// scrcpy can capture the camera from Android 12 (API 31) on.
inline constexpr int kCameraMinSdk = 31;

struct CameraSize {
    int width = 0;
    int height = 0;

    bool isValid() const { return width > 0 && height > 0; }
    qint64 pixels() const { return static_cast<qint64>(width) * height; }
    QString text() const; // "1920x1080"
    bool operator==(const CameraSize&) const = default;
};

// One camera of the phone as scrcpy lists it.
struct CameraInfo {
    QString id;                // "0", "1", ...: what --camera-id takes
    QString facing;            // "front", "back" or "external", lower case
    CameraSize largest;        // the size scrcpy prints in the heading line
    QList<int> fps;            // frame rates the camera offers, ascending
    QList<CameraSize> sizes;   // capture sizes, largest first (normal capture only)

    // "Camera 0 - 4000x3000" for drop-down lists.
    QString label() const;
    bool operator==(const CameraInfo&) const = default;
};

// "1920x1080" -> true. Anything else (no digits, zero, extra text) -> false.
bool parseCameraSize(const QString& text, CameraSize* out = nullptr);

// Reads the output of "scrcpy --list-camera-sizes" (or --list-cameras, which has
// the heading lines only). The text may carry scrcpy's "[server] INFO: " prefix on
// every line. High speed sizes are left out. Returns the cameras in the order
// scrcpy printed them; empty when the text has no camera line.
QList<CameraInfo> parseCameraList(const QString& text);

// "Back camera", "Front camera", "External camera"; the text itself otherwise.
QString facingText(const QString& facing);

// Empty when the phone's Android version is fine (or still unknown); otherwise why
// the camera cannot be mirrored.
Guidance cameraAndroidProblem(const AdbDevice& device);

} // namespace scrism
