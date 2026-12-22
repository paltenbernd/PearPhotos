#ifndef SINGLEINSTANCEGUARD_H
#define SINGLEINSTANCEGUARD_H

#include <QObject>
#include <QLocalServer>

// (Taken over from Pear Calendar.) Ensures only one instance of the application - and therefore only
// one window - can run at a time. A second launch detects the
// existing instance via a QLocalServer/QLocalSocket handshake, asks it
// to raise its window, and then exits immediately without creating any UI.
class SingleInstanceGuard : public QObject
{
    Q_OBJECT
public:
    // Constructs the guard for the given unique application key.
    explicit SingleInstanceGuard(const QString &key, QObject *parent = nullptr);

    // Tries to become the primary instance. Returns true if this
    // process is the first (and should proceed to create its window),
    // false if another instance is already running (in which case the
    // caller must exit immediately after this call); the running instance
    // is then asked to raise its window.
    bool tryBecomePrimary();

    // A per-user key for the given application id (local sockets live in a
    // shared directory, so two users must not get the same name).
    static QString keyFor(const QString &applicationId);

signals:
    // Emitted when a second process attempted to start, so MainWindow can raise itself.
    void anotherInstanceStarted();

private slots:
    // Accepts a connection of a second process.
    void onNewConnection();
    // Reads the second process's request ("raise").
    void onSocketReadyRead();

private:
    QString m_key;
    QLocalServer m_server;
};

#endif // SINGLEINSTANCEGUARD_H
