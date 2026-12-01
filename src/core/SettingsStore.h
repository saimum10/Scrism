#pragma once

#include "Settings.h"

#include <QByteArray>
#include <QObject>
#include <QString>

namespace scrism {

// Reads and writes data/config.ini. With an empty path the settings live in
// memory only (used when no writable data folder exists).
class SettingsStore : public QObject {
    Q_OBJECT
public:
    explicit SettingsStore(QString filePath, QObject* parent = nullptr);

    const AppSettings& settings() const { return m_settings; }
    QString filePath() const { return m_filePath; }
    QString lastError() const { return m_error; }

    // Missing file: defaults are used and written. Broken values fall back to
    // their defaults one by one. Returns false only if the file is unreadable.
    bool load();

    // Validates, writes and publishes the new settings.
    bool save(const AppSettings& settings);

    // Window state is stored in the same file but is not part of AppSettings.
    QByteArray windowGeometry() const { return m_geometry; }
    int lastPage() const { return m_lastPage; }
    bool saveWindowState(const QByteArray& geometry, int page);

    // "ip:port" of the last Wi-Fi connection that worked, empty if there was none. Kept
    // outside AppSettings: it is written by the connection page, not by the Settings page,
    // and saving it does not emit changed().
    QString lastWifiEndpoint() const { return m_lastWifiEndpoint; }
    bool saveLastWifiEndpoint(const QString& endpoint);

    // The video device (/dev/videoN) the virtual webcam last used, empty if none. Kept
    // outside AppSettings for the same reason; anything that is not a /dev/videoN path is
    // ignored.
    QString lastWebcamDevice() const { return m_lastWebcamDevice; }
    bool saveLastWebcamDevice(const QString& devicePath);

signals:
    void changed(const scrism::AppSettings& settings);

private:
    bool write(const AppSettings& settings);

    QString m_filePath;
    QString m_error;
    AppSettings m_settings;
    QByteArray m_geometry;
    int m_lastPage = 0;
    QString m_lastWifiEndpoint;
    QString m_lastWebcamDevice;
};

} // namespace scrism
