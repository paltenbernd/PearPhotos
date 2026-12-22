#include "singleinstanceguard.h"
#include <QLocalSocket>
#include <QPointer>

// Constructs the guard for the given unique application key.
SingleInstanceGuard::SingleInstanceGuard(const QString &key, QObject *parent)
    : QObject(parent)
    , m_key(key)
{
}

// Tries to become the primary instance. First attempts to connect to
// an existing server under m_key; if that succeeds, another instance
// is already running, so we notify it and report failure. Otherwise
// we start listening ourselves and report success.
bool SingleInstanceGuard::tryBecomePrimary()
{
    QLocalSocket probeSocket;
    probeSocket.connectToServer(m_key);
    if (probeSocket.waitForConnected(200)) {
        // Another instance is listening: ask it to raise its window, then bail out.
        probeSocket.write(QByteArray("raise"));
        probeSocket.waitForBytesWritten(200);
        probeSocket.disconnectFromServer();
        return false;
    }

    // No one answered - remove any stale socket file and become the listener.
    QLocalServer::removeServer(m_key);
    if (!m_server.listen(m_key))
        return true; // If we can't even listen, proceed anyway rather than blocking the user out.

    connect(&m_server, &QLocalServer::newConnection, this, &SingleInstanceGuard::onNewConnection);
    return true;
}

// A per-user key for the given application id.
QString SingleInstanceGuard::keyFor(const QString &applicationId)
{
    return applicationId + QLatin1Char('-') + QString::fromLocal8Bit(qgetenv("USER"));
}

// Accepts a connection of a second process.
void SingleInstanceGuard::onNewConnection()
{
    // the socket belongs to the server (Qt parent) and deletes itself after the disconnect
    const QPointer<QLocalSocket> socket = m_server.nextPendingConnection();
    if (!socket)
        return;
    connect(socket.data(), &QLocalSocket::readyRead, this, &SingleInstanceGuard::onSocketReadyRead);
    connect(socket.data(), &QLocalSocket::disconnected, socket.data(), &QLocalSocket::deleteLater);
}

// Reads the second process's request.
void SingleInstanceGuard::onSocketReadyRead()
{
    const QPointer<QLocalSocket> socket = qobject_cast<QLocalSocket *>(sender());
    if (!socket)
        return;
    socket->readAll();
    emit anotherInstanceStarted();
    socket->disconnectFromServer();
}
