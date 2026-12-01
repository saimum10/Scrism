#include "Settings.h"

#include <algorithm>

namespace scrism {

QString toKey(ThemeMode mode) {
    switch (mode) {
        case ThemeMode::System:
            return QStringLiteral("system");
        case ThemeMode::Light:
            return QStringLiteral("light");
        case ThemeMode::Dark:
            return QStringLiteral("dark");
    }
    return QStringLiteral("system");
}

QString toKey(CameraFacing facing) {
    return facing == CameraFacing::Front ? QStringLiteral("front") : QStringLiteral("back");
}

QString toKey(ConnectionMode mode) {
    return mode == ConnectionMode::Wifi ? QStringLiteral("wifi") : QStringLiteral("usb");
}

ThemeMode themeFromKey(const QString& key, ThemeMode fallback) {
    const QString k = key.trimmed().toLower();
    if (k == "system") {
        return ThemeMode::System;
    }
    if (k == "light") {
        return ThemeMode::Light;
    }
    if (k == "dark") {
        return ThemeMode::Dark;
    }
    return fallback;
}

CameraFacing cameraFromKey(const QString& key, CameraFacing fallback) {
    const QString k = key.trimmed().toLower();
    if (k == "front") {
        return CameraFacing::Front;
    }
    if (k == "back") {
        return CameraFacing::Back;
    }
    return fallback;
}

ConnectionMode connectionFromKey(const QString& key, ConnectionMode fallback) {
    const QString k = key.trimmed().toLower();
    if (k == "wifi") {
        return ConnectionMode::Wifi;
    }
    if (k == "usb") {
        return ConnectionMode::Usb;
    }
    return fallback;
}

AppSettings AppSettings::sanitized() const {
    AppSettings s = *this;
    if (s.maxSize != 0) {
        s.maxSize = std::clamp(s.maxSize, limits::kMaxSizeMin, limits::kMaxSizeMax);
    }
    s.fps = std::clamp(s.fps, limits::kFpsMin, limits::kFpsMax);
    s.bitrateMbps = std::clamp(s.bitrateMbps, limits::kBitrateMbpsMin, limits::kBitrateMbpsMax);
    s.logKeepFiles = std::clamp(s.logKeepFiles, limits::kLogFilesMin, limits::kLogFilesMax);
    s.adbServerPort = std::clamp(s.adbServerPort, limits::kAdbPortMin, limits::kAdbPortMax);
    s.adbPath = s.adbPath.trimmed();
    s.scrcpyPath = s.scrcpyPath.trimmed();
    return s;
}

} // namespace scrism
