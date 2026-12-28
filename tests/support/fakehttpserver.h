// A small HTTP/1.1 server on 127.0.0.1 and an ephemeral port, one canned response per path.
#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QPointer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>

namespace testing {

struct HttpResponse {
    int status = 200;
    QList<QPair<QByteArray, QByteArray>> headers;
    // Sent one after another, `delayMs` apart.
    QList<QByteArray> chunks;
    int delayMs = 0;
    // Never answer.
    bool hang = false;
    // Keep the connection open after the last chunk (a stream that stalls).
    bool keepOpen = false;
    // Announce the full length but close after this many body bytes (-1: send all).
    qint64 closeAfter = -1;
    // Repeat the chunks forever (a live stream).
    bool repeat = false;
};

inline HttpResponse body(const QByteArray &bytes,
                         const QByteArray &contentType = "application/octet-stream") {
    HttpResponse response;
    response.headers = {{"Content-Type", contentType}};
    response.chunks = {bytes};
    return response;
}

inline HttpResponse redirect(const QString &location, int status = 302) {
    HttpResponse response;
    response.status = status;
    response.headers = {{"Location", location.toUtf8()}};
    return response;
}

class FakeHttpServer : public QObject {
    Q_OBJECT

public:
    FakeHttpServer() {
        connect(&m_server, &QTcpServer::newConnection, this, &FakeHttpServer::accept);
        m_server.listen(QHostAddress::LocalHost, 0);
    }

    QString origin() const { return QStringLiteral("http://127.0.0.1:%1").arg(m_server.serverPort()); }
    QUrl url(const QString &path) const { return QUrl(origin() + path); }
    void route(const QString &path, const HttpResponse &response) { m_routes.insert(path, response); }
    // Paths requested, in order.
    QStringList requested;
    // The request line and the headers of each.
    QList<QByteArray> heads;
    // Connections the server still holds open.
    int open() const { return static_cast<int>(m_sockets.size()); }

private:
    void accept() {
        while (QTcpSocket *socket = m_server.nextPendingConnection()) {
            m_sockets.append(socket);
            connect(socket, &QTcpSocket::disconnected, this, [this, socket] {
                m_sockets.removeAll(socket);
                socket->deleteLater();
            });
            connect(socket, &QTcpSocket::readyRead, this, [this, socket] { read(socket); });
        }
    }

    void read(QTcpSocket *socket) {
        QByteArray &buffer = m_buffers[socket];
        buffer += socket->readAll();
        if (!buffer.contains("\r\n\r\n"))
            return;
        const QList<QByteArray> words = buffer.left(buffer.indexOf("\r\n")).split(' ');
        heads.append(buffer);
        m_buffers.remove(socket);
        const QString path = QString::fromUtf8(words.value(1));
        requested.append(path);
        const HttpResponse response = m_routes.value(path, notFound());
        if (response.hang)
            return;
        QByteArray head = "HTTP/1.1 " + QByteArray::number(response.status) + " X\r\n";
        qint64 length = 0;
        for (const QByteArray &chunk : response.chunks)
            length += chunk.size();
        for (const auto &[name, value] : response.headers)
            head += name + ": " + value + "\r\n";
        if (!response.keepOpen && !response.repeat)
            head += "Content-Length: " + QByteArray::number(length) + "\r\n";
        head += "Connection: close\r\n\r\n";
        socket->write(head);
        send(QPointer<QTcpSocket>(socket), response, 0, 0);
    }

    void send(QPointer<QTcpSocket> socket, HttpResponse response, int index, qint64 sent) {
        if (!socket)
            return;
        if (index >= response.chunks.size()) {
            if (response.repeat && !response.chunks.isEmpty()) {
                index = 0;
            } else {
                if (!response.keepOpen)
                    socket->disconnectFromHost();
                return;
            }
        }
        QByteArray chunk = response.chunks.at(index);
        if (response.closeAfter >= 0 && sent + chunk.size() > response.closeAfter) {
            socket->write(chunk.left(response.closeAfter - sent));
            socket->flush();
            socket->disconnectFromHost();
            return;
        }
        socket->write(chunk);
        QTimer::singleShot(response.delayMs, this,
                           [this, socket, response, index, sent, size = chunk.size()] {
                               send(socket, response, index + 1, sent + size);
                           });
    }

    static HttpResponse notFound() {
        HttpResponse response = body("not found", "text/plain");
        response.status = 404;
        return response;
    }

    QTcpServer m_server;
    QHash<QString, HttpResponse> m_routes;
    QHash<QTcpSocket *, QByteArray> m_buffers;
    QList<QTcpSocket *> m_sockets;
};

} // namespace testing
