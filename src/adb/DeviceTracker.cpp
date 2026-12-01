#include "DeviceTracker.h"

#include "core/Logger.h"

namespace scrism {

namespace {
constexpr auto kCategory = "adb";
constexpr int kConnectTimeoutMs = 4000;
} // namespace

DeviceTracker::DeviceTracker(QObject* parent)
    : QObject(parent), m_socket(new QTcpSocket(this)), m_timeout(new QTimer(this)) {
    m_timeout->setSingleShot(true);
    connect(m_socket, &QTcpSocket::connected, this, &DeviceTracker::onConnected);
    connect(m_socket, &QTcpSocket::readyRead, this, &DeviceTracker::onReadyRead);
    connect(m_socket, &QTcpSocket::errorOccurred, this, &DeviceTracker::onError);
    connect(m_socket, &QTcpSocket::disconnected, this, &DeviceTracker::onDisconnected);
    connect(m_timeout, &QTimer::timeout, this, [this] {
        fail(tr("The adb server did not answer in time"));
    });
}

DeviceTracker::~DeviceTracker() {
    stop();
}

void DeviceTracker::start(quint16 port) {
    stop();
    m_state = State::Connecting;
    m_handshake.clear();
    m_decoder.clear();
    m_timeout->start(kConnectTimeoutMs);
    m_socket->connectToHost(QStringLiteral("127.0.0.1"), port);
}

void DeviceTracker::stop() {
    m_timeout->stop();
    m_state = State::Idle;
    m_socket->blockSignals(true);
    m_socket->abort();
    m_socket->blockSignals(false);
    m_handshake.clear();
    m_decoder.clear();
}

void DeviceTracker::onConnected() {
    if (m_state != State::Connecting) {
        return;
    }
    m_state = State::Handshake;
    m_socket->write(adbparse::encodeRequest("host:track-devices-l"));
}

void DeviceTracker::onReadyRead() {
    const QByteArray data = m_socket->readAll();
    if (m_state == State::Handshake) {
        m_handshake.append(data);
        if (m_handshake.size() < 4) {
            return;
        }
        const QByteArray status = m_handshake.left(4);
        if (status == "OKAY") {
            m_timeout->stop();
            m_state = State::Tracking;
            m_decoder.append(m_handshake.mid(4));
            m_handshake.clear();
            logDebug(kCategory, tr("Tracking devices"));
            emit tracking();
            processFrames();
            return;
        }
        if (status == "FAIL") {
            // FAIL is followed by a four digit length and a message.
            if (m_handshake.size() < 8) {
                return;
            }
            bool ok = false;
            const int length = m_handshake.mid(4, 4).toInt(&ok, 16);
            if (ok && m_handshake.size() < 8 + length) {
                return;
            }
            const QString message =
                ok ? QString::fromUtf8(m_handshake.mid(8, length)) : QString();
            fail(tr("The adb server refused the request: %1").arg(message));
            return;
        }
        fail(tr("The adb server sent an unexpected answer"));
        return;
    }
    if (m_state == State::Tracking) {
        m_decoder.append(data);
        processFrames();
    }
}

void DeviceTracker::processFrames() {
    while (m_state == State::Tracking) {
        QByteArray payload;
        const auto result = m_decoder.next(&payload);
        if (result == adbparse::FrameDecoder::Result::NeedMore) {
            return;
        }
        if (result == adbparse::FrameDecoder::Result::Corrupt) {
            fail(tr("The adb server sent damaged data"));
            return;
        }
        emit devicesChanged(adbparse::parseDeviceList(QString::fromUtf8(payload)));
    }
}

void DeviceTracker::onError() {
    if (m_state == State::Idle) {
        return;
    }
    fail(m_socket->errorString());
}

void DeviceTracker::onDisconnected() {
    if (m_state == State::Idle) {
        return;
    }
    fail(tr("The connection to the adb server was closed"));
}

void DeviceTracker::fail(const QString& reason) {
    if (m_state == State::Idle) {
        return;
    }
    stop();
    emit failed(reason);
}

} // namespace scrism
