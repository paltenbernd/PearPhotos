#ifndef FAKESERVER_H
#define FAKESERVER_H

#include <QHash>
#include <QPointer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>
#include <functional>

// (Taken over from Pear Calendar / Pear Notes.) A tiny HTTP server on
// localhost for tests: every request is recorded and answered by a handler
// the test provides (a member function bound with std::bind). No real
// network is involved.
class FakeServer : public QObject
{
    Q_OBJECT
public:
    // One received request.
    struct Request {
        QByteArray method;
        QByteArray path;                       // with query, percent-encoded as sent
        QHash<QByteArray, QByteArray> headers; // lower-case names
        QByteArray body;
    };
    // The answer to a request.
    struct Response {
        int status = 200;
        QByteArray body;
        QHash<QByteArray, QByteArray> headers;
        // An empty answer with status 200.
        Response() = default;
        // An answer with status, body and content type.
        Response(int s, const QByteArray &b = QByteArray(), const QByteArray &contentType = "text/plain")
            : status(s), body(b)
        {
            headers["Content-Type"] = contentType;
        }
    };
    using Handler = std::function<Response(const Request &)>;

    // Starts listening on a free localhost port.
    explicit FakeServer(QObject *parent = nullptr) : QObject(parent)
    {
        connect(&m_server, &QTcpServer::newConnection, this, &FakeServer::onNewConnection);
        m_server.listen(QHostAddress::LocalHost, 0);
    }

    // Whether the server could open its port.
    bool isListening() const { return m_server.isListening(); }
    // The absolute URL of a path on this server.
    QString url(const QString &path = QStringLiteral("/")) const
    {
        return QStringLiteral("http://127.0.0.1:%1%2").arg(m_server.serverPort()).arg(path);
    }
    // The handler decides per request.
    void setHandler(Handler handler) { m_handler = std::move(handler); }
    // Every request received so far.
    const QList<Request> &requests() const { return m_requests; }
    // The requests with a method.
    QList<Request> requests(const QByteArray &method) const
    {
        QList<Request> result;
        for (const Request &request : m_requests) {
            if (request.method == method)
                result.append(request);
        }
        return result;
    }
    // Forgets the recorded requests.
    void clear() { m_requests.clear(); }

private slots:
    // Accepts new connections.
    void onNewConnection()
    {
        while (m_server.hasPendingConnections()) {
            const QPointer<QTcpSocket> socket = m_server.nextPendingConnection();
            if (!socket)
                continue;
            connect(socket.data(), &QTcpSocket::readyRead, this, &FakeServer::onReadyRead);
            connect(socket.data(), &QTcpSocket::disconnected, socket.data(), &QObject::deleteLater);
        }
    }
    // Reads data of one connection; answers once the request is complete.
    void onReadyRead()
    {
        const QPointer<QTcpSocket> socket = qobject_cast<QTcpSocket *>(sender());
        if (!socket)
            return;
        QByteArray buffer = socket->property("buffer").toByteArray() + socket->readAll();
        socket->setProperty("buffer", buffer);
        const int headerEnd = buffer.indexOf("\r\n\r\n");
        if (headerEnd < 0)
            return;
        const QList<QByteArray> lines = buffer.left(headerEnd).split('\n');
        Request request;
        const QList<QByteArray> first = lines.value(0).trimmed().split(' ');
        request.method = first.value(0);
        request.path = first.value(1);
        for (int i = 1; i < lines.size(); ++i) {
            const int colon = lines.at(i).indexOf(':');
            if (colon > 0)
                request.headers[lines.at(i).left(colon).trimmed().toLower()] = lines.at(i).mid(colon + 1).trimmed();
        }
        const int length = request.headers.value("content-length", "0").toInt();
        if (buffer.size() < headerEnd + 4 + length)
            return; // body not complete yet
        request.body = buffer.mid(headerEnd + 4, length);
        socket->setProperty("buffer", QByteArray());
        m_requests.append(request);

        const Response response = m_handler ? m_handler(request) : Response(404);
        QByteArray out = "HTTP/1.1 " + QByteArray::number(response.status) + " X\r\n";
        for (auto it = response.headers.cbegin(); it != response.headers.cend(); ++it)
            out += it.key() + ": " + it.value() + "\r\n";
        out += "Content-Length: " + QByteArray::number(response.body.size()) + "\r\nConnection: close\r\n\r\n"
            + response.body;
        socket->write(out);
        socket->disconnectFromHost();
    }

private:
    QTcpServer m_server;
    Handler m_handler;
    QList<Request> m_requests;
};

#endif // FAKESERVER_H
