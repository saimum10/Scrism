#pragma once

#include "Logger.h"

#include <QString>

namespace scrism {

enum class ThemeMode { System, Light, Dark };
enum class CameraFacing { Back, Front };
enum class ConnectionMode { Usb, Wifi };

QString toKey(ThemeMode mode);
QString toKey(CameraFacing facing);
QString toKey(ConnectionMode mode);
ThemeMode themeFromKey(const QString& key, ThemeMode fallback);
CameraFacing cameraFromKey(const QString& key, CameraFacing fallback);
ConnectionMode connectionFromKey(const QString& key, ConnectionMode fallback);

namespace limits {
inline constexpr int kMaxSizeMin = 240;
inline constexpr int kMaxSizeMax = 7680;
inline constexpr int kFpsMin = 1;
inline constexpr int kFpsMax = 240;
inline constexpr int kBitrateMbpsMin = 1;
inline constexpr int kBitrateMbpsMax = 100;
inline constexpr int kLogFilesMin = 1;
inline constexpr int kLogFilesMax = 20;
inline constexpr int kAdbPortMin = 1024;
inline constexpr int kAdbPortMax = 65535;
inline constexpr int kAdbPortDefault = 5038; // 5037 belongs to a system adb server
} // namespace limits

// Values offered in the drop-down lists. Stored values are not limited to
// these, only to the ranges above.
namespace presets {
inline constexpr int kMaxSizes[] = {0, 2560, 1920, 1600, 1280, 1024, 800}; // 0 = original size
inline constexpr int kFps[] = {15, 24, 30, 45, 60, 90, 120};
inline constexpr int kBitratesMbps[] = {2, 4, 8, 12, 16, 24, 32};
} // namespace presets

struct AppSettings {
    ThemeMode theme = ThemeMode::System;

    int maxSize = 0; // longest side in pixels, 0 = original
    int fps = 60;
    int bitrateMbps = 8;

    CameraFacing camera = CameraFacing::Back;
    ConnectionMode connection = ConnectionMode::Usb;

    bool previewAlwaysOnTop = false;
    bool previewBorderless = false;
    bool previewFullscreen = false;

    // ADB. By default Scrism runs its own adb server on its own port so that it
    // never fights with a system adb server of a different version.
    bool adbUseSystemServer = false;
    int adbServerPort = limits::kAdbPortDefault;
    QString adbPath; // empty = automatic (bundled adb, then PATH)

    // scrcpy program. Empty = automatic (bundled scrcpy, then PATH).
    QString scrcpyPath;

    LogLevel logLevel = LogLevel::Info;
    int logKeepFiles = 3;

    // Brings every numeric value into its allowed range.
    AppSettings sanitized() const;

    bool operator==(const AppSettings&) const = default;
};

} // namespace scrism

Q_DECLARE_METATYPE(scrism::AppSettings)
