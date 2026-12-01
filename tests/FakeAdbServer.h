#pragma once

// A tiny stand-in for the adb server, for tests. It answers the
// "host:track-devices-l" request of the adb smart-socket protocol and lets the
// test push device lists to every tracking client.

#include <QByteArray>
#include <QList>
#include <QPointer>
#include <QStringList>
#include <QTcpServer>
#include <QTcpSocket>

class FakeAdbServer {
public:
    FakeAdbServer() {
        QObject::connect(&m_server, &QTcpServer::newConnection, &m_server, [this] {
            while (QTcpSocket* socket = m_server.nextPendingConnection()) {
                m_clients.append(socket);
                ++m_connections;
                QObject::connect(socket, &QTcpSocket::readyRead, socket,
                                 [this, socket] { onReadyRead(socket); });
            }
        });
    }

    bool listen() { return m_server.listen(QHostAddress::LocalHost, 0); }
    quint16 port() const { return m_server.serverPort(); }
    void close() { m_server.close(); }

    // Answer the next requests with FAIL and this message instead of OKAY.
    void refuseWith(const QByteArray& message) { m_refuse = message; }
    // Text sent as the first frame right after OKAY.
    void setInitialList(const QString& text) { m_initial = text; m_hasInitial = true; }

    void push(const QString& text) {
        const QByteArray frame = frameFor(text);
        for (const QPointer<QTcpSocket>& c : std::as_const(m_clients)) {
            if (c && m_tracking.contains(c.data())) {
                c->write(frame);
                c->flush();
            }
        }
    }

    // Sends the frame in tiny pieces, to test reassembly.
    void pushInPieces(const QString& text, int pieceSize) {
        const QByteArray frame = frameFor(text);
        for (const QPointer<QTcpSocket>& c : std::as_const(m_clients)) {
            if (!c || !m_tracking.contains(c.data())) {
                continue;
            }
            for (qsizetype i = 0; i < frame.size(); i += pieceSize) {
                c->write(frame.mid(i, pieceSize));
                c->flush();
                c->waitForBytesWritten(100);
            }
        }
    }

    void dropClients() {
        for (const QPointer<QTcpSocket>& c : std::as_const(m_clients)) {
            if (c) {
                c->disconnectFromHost();
            }
        }
        m_clients.clear();
        m_tracking.clear();
    }

    int connections() const { return m_connections; }
    QStringList requests() const { return m_requests; }

private:
    static QByteArray frameFor(const QString& text) {
        const QByteArray body = text.toUtf8();
        return QByteArray::number(body.size(), 16).rightJustified(4, '0') + body;
    }

    void onReadyRead(QTcpSocket* socket) {
        QByteArray& buffer = m_buffers[socket];
        buffer.append(socket->readAll());
        if (buffer.size() < 4) {
            return;
        }
        const int length = buffer.left(4).toInt(nullptr, 16);
        if (buffer.size() < 4 + length) {
            return;
        }
        m_requests << QString::fromUtf8(buffer.mid(4, length));
        buffer.clear();
        if (!m_refuse.isEmpty()) {
            socket->write("FAIL" + QByteArray::number(m_refuse.size(), 16).rightJustified(4, '0') +
                          m_refuse);
            socket->flush();
            return;
        }
        socket->write("OKAY");
        m_tracking.insert(socket);
        if (m_hasInitial) {
            socket->write(frameFor(m_initial));
        }
        socket->flush();
    }

    QTcpServer m_server;
    QList<QPointer<QTcpSocket>> m_clients;
    QSet<QTcpSocket*> m_tracking;
    QHash<QTcpSocket*, QByteArray> m_buffers;
    QStringList m_requests;
    QByteArray m_refuse;
    QString m_initial;
    bool m_hasInitial = false;
    int m_connections = 0;
};
