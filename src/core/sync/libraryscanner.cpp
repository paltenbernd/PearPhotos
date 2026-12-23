#include "libraryscanner.h"
#include "web/webplatform.h"
#include "transfer/transferplan.h"
#include "media/mediadates.h"
#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QHash>
#include <QSet>
#include <QThread>
#include <QTimeZone>

namespace {

} // namespace

// Works on the index at databasePath.
LibraryScanner::LibraryScanner(const QString &databasePath, bool useKeyring, const QString &credentialDirectory,
                               QObject *parent)
    : QObject(parent)
    , m_databasePath(databasePath)
    , m_useKeyring(useKeyring)
    , m_credentialDirectory(credentialDirectory)
{
    WebPlatform::keepThreadAsleep(m_sleepTimer, *this); // browser: see there
}

// Frees the connections.
LibraryScanner::~LibraryScanner() = default;

// Opens the database and the connections on first use.
void LibraryScanner::ensureOpen()
{
    if (m_store)
        return;
    m_credentials = std::make_unique<CredentialStore>(m_useKeyring, m_credentialDirectory);
    m_store = std::make_unique<LibraryStore>(m_databasePath);
    m_connections = std::make_unique<AccountConnections>(*m_credentials);
}

// Closes the database and the connections.
void LibraryScanner::releaseResources()
{
    m_connections.reset();
    m_store.reset();
    m_credentials.reset();
}

// The items of one Nextcloud account from its listings.
QList<MediaItem> LibraryScanner::nextcloudItems(const Account &account, const QList<DavEntry> &files,
                                                const QList<DavEntry> &trash, const QList<MediaItem> &previous)
{
    QHash<QString, MediaItem> before;
    for (const MediaItem &item : previous)
        before.insert((item.deleted ? QStringLiteral("1|") : QStringLiteral("0|")) + item.key, item);

    QList<MediaItem> items;
    QSet<QString> seen;
    for (const DavEntry &entry : files) {
        if (entry.isDirectory || !MediaItem::isMediaFileName(entry.name()) || seen.contains(entry.path))
            continue;
        const PhotoFolder folder = account.folderFor(entry.path);
        if (folder.remotePath.isEmpty())
            continue;
        seen.insert(entry.path);
        MediaItem item;
        item.accountId = account.id;
        item.key = entry.path;
        item.folder = Account::normalizePath(folder.remotePath);
        item.fileName = entry.name();
        item.kind = MediaItem::isVideoFileName(item.fileName) ? MediaItem::Kind::Video : MediaItem::Kind::Photo;
        item.size = entry.size;
        item.etag = entry.etag;
        item.fileId = entry.fileId;
        item.favorite = TransferPlan::isInFavoritesFolder(entry.path, folder.remotePath);
        item.originalType = entry.contentType;
        item.created = entry.bestDate();
        // a date read from the photo itself earlier stays as long as the file is unchanged
        const MediaItem old = before.value(QStringLiteral("0|") + item.key);
        if (entry.originalDateTime == 0 && old.id != 0 && old.etag == item.etag && old.created.isValid())
            item.created = old.created;
        items.append(item);
    }
    for (const DavEntry &entry : trash) {
        const QString name = entry.trashFileName.isEmpty() ? entry.name() : entry.trashFileName;
        if (entry.isDirectory || !MediaItem::isMediaFileName(name))
            continue;
        const QString original = Account::normalizePath(entry.trashOriginalPath);
        const PhotoFolder folder = account.folderFor(original);
        if (folder.remotePath.isEmpty())
            continue;
        MediaItem item;
        item.accountId = account.id;
        item.key = entry.path;
        item.folder = Account::normalizePath(folder.remotePath);
        item.fileName = name;
        item.kind = MediaItem::isVideoFileName(name) ? MediaItem::Kind::Video : MediaItem::Kind::Photo;
        item.size = entry.size;
        item.etag = entry.etag;
        item.fileId = entry.fileId;
        item.originalType = entry.contentType;
        item.created = entry.bestDate();
        item.deleted = true;
        item.trashPath = original;
        if (entry.trashDeletionTime > 0)
            item.deletedAt = QDateTime::fromSecsSinceEpoch(entry.trashDeletionTime, QTimeZone::utc());
        items.append(item);
    }
    return items;
}

// Reads one Nextcloud account.
bool LibraryScanner::scanNextcloud(const Account &account, QList<MediaItem> &items, QString &error)
{
    WebDavClient &dav = m_connections->dav(account);
    QList<DavEntry> files;
    int folders = 0;
    for (const PhotoFolder &folder : account.folders) {
        // folder by folder (as WebDavClient::listRecursive), with progress for the status line
        QStringList queue{Account::normalizePath(folder.remotePath)};
        while (!queue.isEmpty()) {
            if (QThread::currentThread()->isInterruptionRequested()) {
                error = QCoreApplication::translate("LibraryScanner", "Stopped.");
                return false;
            }
            QList<DavEntry> entries;
            if (!dav.list(queue.takeFirst(), entries)) {
                error = dav.errorString();
                return false;
            }
            for (const DavEntry &entry : std::as_const(entries)) {
                if (!entry.isDirectory)
                    files.append(entry);
                else if (!entry.name().startsWith(QLatin1Char('.')))
                    queue.append(entry.path);
            }
            emit accountProgress(account.name, ++folders, int(files.size()));
        }
    }
    // what the server knows of the photos (Nextcloud 28 or newer): for the search for more duplicates
    QHash<QString, PhotoMeta> metas;
    for (const DavEntry &entry : std::as_const(files)) {
        if (entry.isDirectory || (entry.originalDateTime == 0 && entry.width == 0 && entry.camera.isEmpty()))
            continue;
        MediaItem item;
        item.accountId = account.id;
        item.key = entry.path;
        item.etag = entry.etag;
        PhotoMeta meta;
        meta.taken = entry.originalDateTime;
        meta.width = entry.width;
        meta.height = entry.height;
        meta.camera = entry.camera;
        metas.insert(item.cacheKey(), meta);
    }
    m_store->savePhotoMetas(metas); // all at once
    QList<DavEntry> trash;
    dav.listTrash(trash); // no trash bin app: simply no "Recently Deleted" entries
    items = nextcloudItems(account, files, trash, m_store->itemsOfAccount(account.id));
    return true;
}

// Reads one local folder.
bool LibraryScanner::scanLocal(const Account &account, const QList<MediaItem> &previous, QList<MediaItem> &items,
                               QString &error)
{
    const QString root = account.localRoot();
    if (root.isEmpty() || !QFileInfo(root).isDir()) {
        error = QCoreApplication::translate("LibraryScanner", "The folder %1 does not exist.").arg(root);
        return false;
    }
    QHash<QString, MediaItem> before;
    for (const MediaItem &item : previous)
        before.insert(item.key, item);
    QDirIterator it(root, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = it.next();
        if (QThread::currentThread()->isInterruptionRequested()) {
            error = QCoreApplication::translate("LibraryScanner", "Stopped.");
            return false;
        }
        // hidden files and folders (also those of the desktop client, e.g. ".sync_*.db") are skipped
        if (path.mid(root.size()).contains(QLatin1String("/.")) || !MediaItem::isMediaFileName(path))
            continue;
        const QFileInfo info = it.fileInfo();
        MediaItem item;
        item.accountId = account.id;
        item.key = path;
        item.folder = root;
        item.fileName = info.fileName();
        item.kind = MediaItem::isVideoFileName(item.fileName) ? MediaItem::Kind::Video : MediaItem::Kind::Photo;
        item.size = info.size();
        item.etag = QString::number(info.size()) + QLatin1Char('-')
            + QString::number(info.lastModified().toMSecsSinceEpoch());
        item.localPath = path;
        const MediaItem old = before.value(path);
        item.created = old.id != 0 && old.etag == item.etag && old.created.isValid()
            ? old.created
            : MediaDates::creationDateOf(path); // read from the file only when it is new or changed
        item.favorite = TransferPlan::isInFavoritesFolder(path, root);
        items.append(item);
    }
    return true;
}

// Reads one iCloud account.
bool LibraryScanner::scanICloud(const Account &account, QList<MediaItem> &items, QString &error)
{
    for (int attempt = 0; attempt < 2; ++attempt) {
        if (!m_connections->ensureICloud(account, error))
            return false;
        ICloudPhotos &photos = m_connections->photos(account);
        bool ready = true;
        QList<MediaItem> library;
        QList<MediaItem> deleted;
        if (photos.checkIndexing(ready) && !ready) {
            error = tr("iCloud is still preparing the photo library for the web. Please try again later.");
            return false;
        }
        if (photos.fetchAll(false, library) && photos.fetchAll(true, deleted)) {
            for (MediaItem &item : library)
                item.accountId = account.id;
            for (MediaItem &item : deleted)
                item.accountId = account.id;
            items = keepRecentDeletions(m_store->itemsOfAccount(account.id), library + deleted);
            m_connections->saveICloudSession(account);
            return true;
        }
        error = photos.errorString();
        if (!photos.sessionExpired())
            return false;
        m_connections->invalidate(account.id); // sign in again and repeat once
    }
    return false;
}

// iCloud answers queries a little later than changes: an item Pear Photos itself moved to
// "Recently Deleted" a short while ago may still be listed as not deleted. It stays deleted
// here (otherwise it would show up again in the library as if the move had failed).
QList<MediaItem> LibraryScanner::keepRecentDeletions(const QList<MediaItem> &known, const QList<MediaItem> &fetched)
{
    const QDateTime now = QDateTime::currentDateTimeUtc();
    QHash<QString, MediaItem> recentlyDeleted;
    for (const MediaItem &item : known) {
        if (item.deleted && item.deletedAt.isValid() && item.deletedAt.secsTo(now) < 30 * 60)
            recentlyDeleted.insert(item.key, item);
    }
    QSet<QString> listedAsDeleted;
    for (const MediaItem &item : fetched) {
        if (item.deleted)
            listedAsDeleted.insert(item.key);
    }
    QList<MediaItem> result;
    for (const MediaItem &item : fetched) {
        const auto own = recentlyDeleted.constFind(item.key);
        if (item.deleted || own == recentlyDeleted.constEnd()) {
            result.append(item);
        } else if (!listedAsDeleted.contains(item.key)) { // still listed as not deleted: take the own state
            MediaItem stillDeleted = item;
            stillDeleted.deleted = true;
            stillDeleted.deletedAt = own.value().deletedAt;
            result.append(stillDeleted);
        }
    }
    return result;
}

// Reads all accounts again (a request during a refresh leads to one more refresh afterwards).
void LibraryScanner::refresh()
{
    if (m_running) {
        m_again = true;
        return;
    }
    m_running = true;
    do {
        m_again = false;
        scanAll();
    } while (m_again && !QThread::currentThread()->isInterruptionRequested());
    m_running = false;
}

// Reads all accounts once.
void LibraryScanner::scanAll()
{
    ensureOpen();
    emit started();
    QStringList errors;
    const QList<Account> accounts = m_store->accounts();
    for (const Account &account : accounts) {
        if (QThread::currentThread()->isInterruptionRequested())
            break;
        emit accountStarted(account.name);
        QList<MediaItem> items;
        QString error;
        bool ok = false;
        if (account.isICloud())
            ok = scanICloud(account, items, error);
        else if (account.isLocal())
            ok = scanLocal(account, m_store->itemsOfAccount(account.id), items, error);
        else
            ok = scanNextcloud(account, items, error);
        if (!ok) {
            errors.append(account.name + QStringLiteral(": ") + error);
            continue;
        }
        if (m_store->account(account.id).id.isEmpty())
            continue; // removed in the settings meanwhile
        if (m_store->syncMedia(account.id, items))
            emit libraryChanged();
    }
    emit finished(errors);
}
