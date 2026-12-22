#ifndef LIBRARYSCANNER_H
#define LIBRARYSCANNER_H

#include "model/account.h"
#include "model/mediaitem.h"
#include "storage/credentialstore.h"
#include "storage/librarystore.h"
#include "sync/accountconnections.h"
#include <QObject>
#include <QTimer>
#include <QStringList>
#include <memory>

// Brings the index up to date, in a thread of its own: lists the photos and
// videos of every online Nextcloud folder (with sub-folders) and of its trash
// bin via WebDAV, of every local folder (file system only) and reads the
// iCloud library and its "Recently Deleted". Nothing is changed anywhere. If
// a source cannot be reached, its last known index is kept, so the library
// also works offline.
class LibraryScanner : public QObject
{
    Q_OBJECT
public:
    // Works on the index at databasePath.
    LibraryScanner(const QString &databasePath, bool useKeyring, const QString &credentialDirectory,
                   QObject *parent = nullptr);

    // Frees the connections.
    ~LibraryScanner() override;

    // The items of one Nextcloud account from its folder listings and trash
    // bin entries (used by refresh(); public for tests).
    static QList<MediaItem> nextcloudItems(const Account &account, const QList<DavEntry> &files,
                                           const QList<DavEntry> &trash, const QList<MediaItem> &previous);

    // iCloud lists a deletion a little later: items known as deleted (by Pear Photos) during the
    // last 30 minutes stay deleted even if fetched still lists them as not deleted.
    static QList<MediaItem> keepRecentDeletions(const QList<MediaItem> &known, const QList<MediaItem> &fetched);

    // Reads one local folder (dates of unchanged files are taken from the index; public for tests).
    static bool scanLocal(const Account &account, const QList<MediaItem> &previous, QList<MediaItem> &items,
                          QString &error);

public slots:
    // Reads all accounts again.
    void refresh();

    // Closes the database and the connections (called in the thread before it ends).
    void releaseResources();

signals:
    // A refresh began.
    void started();
    // An account is being read.
    void accountStarted(const QString &accountName);
    // Progress while a Nextcloud account is read: folders read so far and the files in them.
    void accountProgress(const QString &accountName, int folders, int files);
    // The refresh ended; errors has one line per account that failed.
    void finished(const QStringList &errors);
    // The index changed.
    void libraryChanged();

private:
    // Opens the database and the connections on first use (in the worker thread).
    void ensureOpen();

    // Reads one Nextcloud account.
    bool scanNextcloud(const Account &account, QList<MediaItem> &items, QString &error);

    // Reads one iCloud account.
    bool scanICloud(const Account &account, QList<MediaItem> &items, QString &error);

    // Reads all accounts once.
    void scanAll();

    bool m_running = false; // a refresh is running (requests meanwhile are combined into one more run)
    bool m_again = false;

    QString m_databasePath;
    bool m_useKeyring;
    QString m_credentialDirectory;
    QTimer m_sleepTimer; // browser: lets the thread sleep while idle (WebPlatform::keepThreadAsleep)
    std::unique_ptr<CredentialStore> m_credentials;
    std::unique_ptr<LibraryStore> m_store;
    std::unique_ptr<AccountConnections> m_connections;
};

#endif // LIBRARYSCANNER_H
