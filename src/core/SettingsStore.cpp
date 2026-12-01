#include "SettingsStore.h"

#include "v4l2/V4l2Probe.h"

#include <QFileInfo>
#include <QSettings>

namespace scrism {

namespace {

constexpr auto kCategory = "config";

int readInt(const QSettings& q, const QString& key, int fallback) {
    bool ok = false;
    const int value = q.value(key, fallback).toInt(&ok);
    return ok ? value : fallback;
}

bool readBool(const QSettings& q, const QString& key, bool fallback) {
    const QVariant v = q.value(key);
    if (!v.isValid()) {
        return fallback;
    }
    const QString text = v.toString().trimmed().toLower();
    if (text == "true" || text == "1") {
        return true;
    }
    if (text == "false" || text == "0") {
        return false;
    }
    return fallback;
}

} // namespace

SettingsStore::SettingsStore(QString filePath, QObject* parent)
    : QObject(parent), m_filePath(std::move(filePath)) {}

bool SettingsStore::load() {
    m_error.clear();
    m_settings = AppSettings{};
    m_geometry.clear();
    m_lastPage = 0;
    m_lastWifiEndpoint.clear();

    if (m_filePath.isEmpty()) {
        m_error = tr("No writable data folder. Settings are kept in memory only.");
        return false;
    }

    const bool existed = QFileInfo::exists(m_filePath);
    if (existed) {
        QSettings q(m_filePath, QSettings::IniFormat);
        q.setFallbacksEnabled(false);
        if (q.status() != QSettings::NoError) {
            m_error = tr("Cannot read %1. Default settings are used.").arg(m_filePath);
            logWarn(kCategory, m_error);
            return false;
        }

        const AppSettings d;
        AppSettings s;
        s.theme = themeFromKey(q.value("appearance/theme").toString(), d.theme);
        s.maxSize = readInt(q, "video/max_size", d.maxSize);
        s.fps = readInt(q, "video/fps", d.fps);
        s.bitrateMbps = readInt(q, "video/bitrate_mbps", d.bitrateMbps);
        s.camera = cameraFromKey(q.value("camera/default_facing").toString(), d.camera);
        s.connection =
            connectionFromKey(q.value("connection/default_mode").toString(), d.connection);
        s.previewAlwaysOnTop = readBool(q, "preview/always_on_top", d.previewAlwaysOnTop);
        s.previewBorderless = readBool(q, "preview/borderless", d.previewBorderless);
        s.previewFullscreen = readBool(q, "preview/fullscreen", d.previewFullscreen);
        s.adbUseSystemServer = readBool(q, "adb/use_system_server", d.adbUseSystemServer);
        s.adbServerPort = readInt(q, "adb/server_port", d.adbServerPort);
        s.adbPath = q.value("adb/path").toString();
        s.scrcpyPath = q.value("scrcpy/path").toString();
        s.logLevel = parseLogLevel(q.value("log/level").toString(), d.logLevel);
        s.logKeepFiles = readInt(q, "log/keep_files", d.logKeepFiles);
        m_settings = s.sanitized();

        m_geometry = QByteArray::fromBase64(q.value("window/geometry").toByteArray());
        m_lastPage = readInt(q, "window/last_page", 0);
        m_lastWifiEndpoint = q.value("connection/last_wifi_endpoint").toString().trimmed();
        {
            const QString device = q.value("webcam/last_device").toString().trimmed();
            m_lastWebcamDevice = isVideoDevicePath(device) ? device : QString();
        }
        logInfo(kCategory, tr("Loaded settings from %1").arg(m_filePath));
        return true;
    }

    logInfo(kCategory, tr("No config file yet, writing defaults to %1").arg(m_filePath));
    return write(m_settings);
}

bool SettingsStore::save(const AppSettings& settings) {
    const AppSettings clean = settings.sanitized();
    const bool ok = write(clean);
    m_settings = clean;
    emit changed(m_settings);
    return ok;
}

bool SettingsStore::write(const AppSettings& s) {
    m_error.clear();
    if (m_filePath.isEmpty()) {
        m_error = tr("No writable data folder. Settings are kept in memory only.");
        return false;
    }

    QSettings q(m_filePath, QSettings::IniFormat);
    q.setFallbacksEnabled(false);
    q.setValue("appearance/theme", toKey(s.theme));
    q.setValue("video/max_size", s.maxSize);
    q.setValue("video/fps", s.fps);
    q.setValue("video/bitrate_mbps", s.bitrateMbps);
    q.setValue("camera/default_facing", toKey(s.camera));
    q.setValue("connection/default_mode", toKey(s.connection));
    q.setValue("preview/always_on_top", s.previewAlwaysOnTop);
    q.setValue("preview/borderless", s.previewBorderless);
    q.setValue("preview/fullscreen", s.previewFullscreen);
    q.setValue("adb/use_system_server", s.adbUseSystemServer);
    q.setValue("adb/server_port", s.adbServerPort);
    q.setValue("adb/path", s.adbPath);
    q.setValue("scrcpy/path", s.scrcpyPath);
    q.setValue("log/level", logLevelName(s.logLevel).toLower());
    q.setValue("log/keep_files", s.logKeepFiles);
    q.sync();

    if (q.status() != QSettings::NoError) {
        m_error = tr("Cannot write %1").arg(m_filePath);
        logError(kCategory, m_error);
        return false;
    }
    logInfo(kCategory, tr("Settings saved"));
    return true;
}

bool SettingsStore::saveWindowState(const QByteArray& geometry, int page) {
    m_geometry = geometry;
    m_lastPage = page;
    if (m_filePath.isEmpty()) {
        return false;
    }
    QSettings q(m_filePath, QSettings::IniFormat);
    q.setFallbacksEnabled(false);
    q.setValue("window/geometry", QString::fromLatin1(geometry.toBase64()));
    q.setValue("window/last_page", page);
    q.sync();
    return q.status() == QSettings::NoError;
}

bool SettingsStore::saveLastWifiEndpoint(const QString& endpoint) {
    m_lastWifiEndpoint = endpoint.trimmed();
    if (m_filePath.isEmpty()) {
        return false;
    }
    QSettings q(m_filePath, QSettings::IniFormat);
    q.setFallbacksEnabled(false);
    q.setValue("connection/last_wifi_endpoint", m_lastWifiEndpoint);
    q.sync();
    return q.status() == QSettings::NoError;
}

bool SettingsStore::saveLastWebcamDevice(const QString& devicePath) {
    const QString device = devicePath.trimmed();
    m_lastWebcamDevice = isVideoDevicePath(device) ? device : QString();
    if (m_filePath.isEmpty()) {
        return false;
    }
    QSettings q(m_filePath, QSettings::IniFormat);
    q.setFallbacksEnabled(false);
    q.setValue("webcam/last_device", m_lastWebcamDevice);
    q.sync();
    return q.status() == QSettings::NoError;
}

} // namespace scrism
