#pragma once

#include "DeviceInfo.h"
#include "WifiParser.h"

#include <QList>
#include <QObject>
#include <QString>
#include <QTimer>
#include <functional>
#include <optional>

namespace scrism {

class DeviceManager;
class SettingsStore;

// Connects a phone to adb over Wi-Fi. Two different workflows are supported:
//
//  * Wireless debugging (Android 11 or newer): "adb pair <ip:pairing port> <code>"
//    once per computer, then "adb connect <ip:connection port>". The two ports are
//    different, and the connection port changes whenever Wireless debugging is
//    switched off and on.
//  * Classic TCP/IP (any Android, needs USB once): "adb -s <usb serial> tcpip <port>",
//    then "adb connect <phone ip>:<port>". The mode is lost when the phone restarts.
//
// Every task runs adb asynchronously and reports once through finished(). Only one
// task runs at a time. Nothing is polled: a device that connected shows up through
// the DeviceManager like any other.
class ConnectionService : public QObject {
    Q_OBJECT
public:
    enum class Task { None, Pair, Connect, Tcpip, Discover, DetectAddress, QrPair };

    struct Outcome {
        Task task = Task::None;
        bool ok = false;
        wifi::Failure failure = wifi::Failure::None;
        QString message;       // one line: what happened (for the status bar and the log)
        Guidance guidance;     // three lines, when the task did not work
        wifi::Endpoint endpoint; // what the task was about, when it had an address
        QString serial;        // adb serial of the device that came up (connect, TCP/IP)
    };

    ConnectionService(DeviceManager& devices, SettingsStore& store, QObject* parent = nullptr);
    ~ConnectionService() override;

    Task task() const { return m_task; }
    bool busy() const { return m_task != Task::None; }

    // What stops every Wi-Fi task right now: no adb, or no running adb server.
    std::optional<wifi::Problem> blocker() const;
    // Set when this adb is too old for "adb pair".
    std::optional<wifi::Problem> pairingBlocker() const;
    // Set when the selected phone is known to run Android 10 or older. It is only a
    // warning: the phone that is being paired is often not the selected one.
    Guidance androidWarning() const;

    // The last Wi-Fi connection that worked ("ip:port"), invalid if there was none.
    wifi::Endpoint lastEndpoint() const;
    // What Reconnect connects to: the selected Wi-Fi device, otherwise the last endpoint.
    wifi::Endpoint reconnectTarget() const;

    // Services found by the last scan.
    QList<wifi::Service> services() const { return m_services; }

    // Wireless debugging. The code is never written to the log.
    void pair(const QString& host, int port, const QString& code);
    void connectTo(const QString& host, int port);
    void reconnect();
    // Asks adb which phones announce Wireless debugging on the network (mDNS).
    void discover();

    // Pairing with a QR code (phone: Wireless debugging > Pair device with QR code).
    // startQrPairing() makes a one-time name and password and announces them through
    // qrPairingStarted(payload); the payload is the text of the QR code. adb is then asked
    // every few seconds for the pairing service that the phone announces after it scanned the
    // code, and "adb pair" runs by itself when it shows up. The task ends through finished()
    // (Task::QrPair) after a successful pairing, a failure, or when nobody scanned the code
    // in time. cancelQrPairing() ends the wait without a report; it does nothing once the
    // phone was found and adb is pairing.
    void startQrPairing();
    void cancelQrPairing();
    // The text of the current QR code, empty when no QR pairing is running.
    QString qrPayload() const;

    // TCP/IP workflow. enableTcpip() uses the given address, or reads it from the
    // phone when host is empty, switches the phone to TCP/IP mode and connects.
    void detectAddress(const QString& usbSerial);
    void enableTcpip(const QString& usbSerial, const QString& host, int port);

signals:
    void busyChanged();
    void finished(const scrism::ConnectionService::Outcome& outcome);
    void servicesChanged();
    void addressDetected(const QString& host);
    void lastEndpointChanged();
    // A QR pairing started; payload is the text to show as a QR code.
    void qrPairingStarted(const QString& payload);
    // The phone scanned the code and adb is pairing with it now.
    void qrPhoneFound(const QString& host);

private:
    using AddressCallback = std::function<void(const QString& host)>;

    bool begin(Task task);
    bool current(int token) const { return token == m_token && m_task != Task::None; }
    // Reports a task that was refused before it started (it never became busy).
    void reject(Task task, const wifi::Problem& problem, const wifi::Endpoint& endpoint = {});
    // Ends the running task with a failure.
    void fail(Task task, const wifi::Problem& problem, const wifi::Endpoint& endpoint = {});
    void finish(const Outcome& outcome);
    void report(const Outcome& outcome);

    void runConnect(const wifi::Endpoint& endpoint, Task task, int attemptsLeft);
    void startVerify(const wifi::Endpoint& endpoint, Task task, bool already);
    void checkVerify(bool final);
    // The phone is ready. select makes it the selected device (not done when the phone is
    // only recognised under another name).
    void connected(const QString& serial, bool select);
    void startTcpip(const QString& usbSerial, const wifi::Endpoint& endpoint);
    void queryAddress(const QString& usbSerial, const AddressCallback& done);
    void runDiscover(int attempt);
    void runPair(Task task, const wifi::Endpoint& endpoint, const QString& code);
    void pollQr();
    void finishQrPairing(int token, const Outcome& outcome);
    void stopQrTimers();
    void rememberEndpoint(const wifi::Endpoint& endpoint);
    // Checks address and port typed by the user; reports the problem and returns false
    // when they are not usable. pairing selects the wording (pairing port or connection port).
    bool checkAddress(Task task, const QString& host, int port, bool pairing,
                      wifi::Endpoint* endpoint);

    DeviceManager& m_devices;
    SettingsStore& m_store;

    Task m_task = Task::None;
    int m_token = 0; // bumped by every task, so a late reply of an earlier one is ignored
    QList<wifi::Service> m_services;

    // QR pairing: the one-time service name and password, and the timers that drive the wait.
    QString m_qrName;
    QString m_qrPassword;
    QTimer m_qrPollTimer;
    QTimer m_qrTimeout;
    bool m_qrQueryRunning = false;
    bool m_qrPairing = false; // the phone was found, adb pair is running

    // After adb said "connected": wait for the phone to show up in the device list.
    QTimer m_verifyTimer;
    bool m_verifyActive = false;
    bool m_verifyAlready = false;
    wifi::Endpoint m_verifyEndpoint;
    Task m_verifyTask = Task::None;
};

} // namespace scrism

Q_DECLARE_METATYPE(scrism::ConnectionService::Outcome)
