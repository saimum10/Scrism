#pragma once

#include "AdbParser.h"
#include "DeviceInfo.h"

#include <QList>
#include <QObject>
#include <QTcpSocket>
#include <QTimer>

namespace scrism {

// Follows the device list of an adb server. It speaks the adb smart-socket
// protocol directly: it sends "host:track-devices-l" and the server then pushes
// the complete device list every time something changes. Nothing is polled;
// while the list is unchanged no data moves and no CPU is used.
class DeviceTracker : public QObject {
    Q_OBJECT
public:
    enum class State { Idle, Connecting, Handshake, Tracking };

    explicit DeviceTracker(QObject* parent = nullptr);
    ~DeviceTracker() override;

    void start(quint16 port);
    void stop();
    State state() const { return m_state; }

signals:
    // The server accepted the request; the first device list follows at once.
    void tracking();
    void devicesChanged(const QList<scrism::AdbDevice>& devices);
    // The connection ended or the server refused. The tracker is idle afterwards.
    void failed(const QString& reason);

private:
    void onConnected();
    void onReadyRead();
    void onError();
    void onDisconnected();
    void fail(const QString& reason);
    void processFrames();

    QTcpSocket* m_socket;
    QTimer* m_timeout;
    State m_state = State::Idle;
    QByteArray m_handshake;
    adbparse::FrameDecoder m_decoder;
};

} // namespace scrism
