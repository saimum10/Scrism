#pragma once

#include "AdbClient.h"
#include "DeviceInfo.h"
#include "DeviceTracker.h"

#include <QList>
#include <QObject>
#include <QSet>
#include <QString>
#include <QTimer>

namespace scrism {

// Keeps the list of Android devices up to date and remembers which one the
// user selected. The list comes from adb track-devices, so a change shows up
// the moment adb notices it.
class DeviceManager : public QObject {
    Q_OBJECT
public:
    enum class ServerState { Stopped, Starting, Running, Failed };
    enum class Operation { Refresh, Reconnect, Disconnect };

    explicit DeviceManager(AdbClient& client, QObject* parent = nullptr);
    ~DeviceManager() override;

    // Applies a new adb configuration. A running connection is restarted only
    // when the configuration really changed.
    void setConfig(const AdbConfig& config);

    void start();
    void stop();
    // Re-reads the device list and the info of devices that have none yet. If the
    // adb server is not running, starts it again.
    void refresh();

    ServerState serverState() const { return m_serverState; }
    // Three lines (what, cause, action) while the server state is Failed.
    Guidance serverGuidance() const { return m_serverGuidance; }
    QString adbVersion() const { return m_adbVersion; }
    const AdbClient& client() const { return m_client; }
    AdbClient& client() { return m_client; }

    QList<AdbDevice> devices() const { return m_devices; }
    const AdbDevice* find(const QString& serial) const;

    // Selection. The selected device stays selected when it disappears, with the
    // state Disconnected, so the user sees what happened to it.
    bool hasSelection() const { return !m_selected.isEmpty(); }
    QString selectedSerial() const { return m_selected; }
    AdbDevice selectedDevice() const;
    bool select(const QString& serial);
    void clearSelection();

    // One-line guidance for whatever needs the user's attention: the adb server,
    // then the selected device, then any other device. Empty when all is well.
    Guidance attention() const;

    void reconnectDevice(const QString& serial);
    // Only network devices can be disconnected from the computer's side.
    void disconnectDevice(const QString& serial);

signals:
    void serverStateChanged();
    void devicesChanged();
    void selectionChanged();
    void operationFinished(scrism::DeviceManager::Operation operation, const QString& serial,
                           bool ok, const QString& message);

private:
    void beginStart(bool checkVersion);
    void startServer(int generation);
    void fail(const Guidance& guidance, const QString& logText);
    void setServerState(ServerState state);
    void onTrackerFailed(const QString& reason);
    void applyList(QList<AdbDevice> incoming);
    void updateSelection();
    void fetchInfo(const QString& serial);
    void fetchMissingInfo();
    AdbDevice* findMutable(const QString& serial);

    AdbClient& m_client;
    DeviceTracker m_tracker;
    QTimer m_retryTimer;

    ServerState m_serverState = ServerState::Stopped;
    Guidance m_serverGuidance;
    QString m_adbVersion;
    int m_generation = 0; // bumped by stop() so late replies are ignored
    int m_failures = 0;

    QList<AdbDevice> m_devices;
    QSet<QString> m_infoPending;
    QString m_selected;
    AdbDevice m_selectedSnapshot;
};

} // namespace scrism

Q_DECLARE_METATYPE(scrism::DeviceManager::Operation)
