#include "librarystore.h"
#include "model/duplicates.h"
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QUuid>
#include <QVariant>
#include <QTimeZone>

namespace {

// The fingerprints of the index, for Duplicates::verifiedGroups().
class StoreFingerprints : public Duplicates::FingerprintLookup
{
public:
    // Reads from store.
    explicit StoreFingerprints(const LibraryStore &store)
        : m_store(store)
    {
    }

    // The fingerprint of an item.
    State find(const MediaItem &item, ImageFingerprint &fingerprint) const override
    {
        bool known = false;
        fingerprint = m_store.fingerprint(item.cacheKey(), known);
        // unknown or from an earlier version of Pear Photos: to be made (again)
        return known && fingerprint.valid ? State::Valid : State::Missing;
    }

private:
    const LibraryStore &m_store;
};

// The media columns in the order readItem() expects them.
const char kMediaColumns[] =
    "id, account_id, key, folder, file_name, kind, created_ms, size, width, height, duration, favorite, deleted, "
    "deleted_ms, etag, file_id, master_name, master_tag, original_type, original_url, render_url, thumb_url, "
    "trash_path, local_path, from_apple, previous_key";

// A date as milliseconds since 1970 (0 for an invalid date).
qint64 toMs(const QDateTime &date)
{
    return date.isValid() ? date.toMSecsSinceEpoch() : 0;
}

// Milliseconds since 1970 as UTC date (invalid for 0).
QDateTime fromMs(qint64 ms)
{
    return ms == 0 ? QDateTime() : QDateTime::fromMSecsSinceEpoch(ms, QTimeZone::utc());
}

// The identity of an item within one account.
QString identity(const QString &key, bool deleted)
{
    return (deleted ? QStringLiteral("1|") : QStringLiteral("0|")) + key;
}

} // namespace

// The filter as text.
QString MediaFilter::toString() const
{
    switch (scope) {
    case Scope::Library: return QStringLiteral("library");
    case Scope::Favorites: return QStringLiteral("favorites");
    case Scope::Videos: return QStringLiteral("videos");
    case Scope::RecentlyDeleted: return QStringLiteral("deleted");
    case Scope::Account: return QStringLiteral("account:") + accountId;
    case Scope::Folder: return QStringLiteral("folder:") + accountId + QLatin1Char(':') + folder;
    case Scope::Duplicates: return QStringLiteral("duplicates");
    }
    return QStringLiteral("library");
}

// A filter from its text form.
MediaFilter MediaFilter::fromString(const QString &text)
{
    MediaFilter filter;
    if (text == QLatin1String("favorites"))
        filter.scope = Scope::Favorites;
    else if (text == QLatin1String("videos"))
        filter.scope = Scope::Videos;
    else if (text == QLatin1String("deleted"))
        filter.scope = Scope::RecentlyDeleted;
    else if (text == QLatin1String("duplicates"))
        filter.scope = Scope::Duplicates;
    else if (text.startsWith(QLatin1String("account:"))) {
        filter.scope = Scope::Account;
        filter.accountId = text.mid(8);
    } else if (text.startsWith(QLatin1String("folder:"))) {
        const QString rest = text.mid(7);
        const int colon = rest.indexOf(QLatin1Char(':'));
        if (colon > 0) {
            filter.scope = Scope::Folder;
            filter.accountId = rest.left(colon);
            filter.folder = rest.mid(colon + 1);
        }
    }
    return filter;
}

// Whether two filters are the same.
bool MediaFilter::operator==(const MediaFilter &other) const
{
    return scope == other.scope && accountId == other.accountId && folder == other.folder;
}

// Opens (and creates) the database at path.
LibraryStore::LibraryStore(const QString &path)
    : m_connectionName(QStringLiteral("library-") + QUuid::createUuid().toString(QUuid::WithoutBraces))
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connectionName);
    // In the browser the file locks of the file system do nothing, but all connections (one per
    // thread) are in the same process: SQLite keeps their locks among each other itself.
    db.setDatabaseName(path);
    db.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=10000"));
    m_open = db.open();
    if (m_open)
        createSchema();
}

// Closes the connection.
LibraryStore::~LibraryStore()
{
    {
        QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
        if (db.isOpen())
            db.close();
    }
    QSqlDatabase::removeDatabase(m_connectionName);
}

// The standard database location.
QString LibraryStore::defaultPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/pearphotos/library.db");
}

// Whether the database could be opened.
bool LibraryStore::isOpen() const
{
    return m_open;
}

// Creates the tables.
void LibraryStore::createSchema()
{
    QSqlQuery query(QSqlDatabase::database(m_connectionName));
#ifdef Q_OS_WASM
    // in the browser without WAL: it needs shared memory of the file system, which is only emulated there;
    // syncing to disk means nothing in the memory of the tab (it is saved into the IndexedDB as a whole)
    query.exec(QStringLiteral("PRAGMA journal_mode=DELETE"));
    query.exec(QStringLiteral("PRAGMA synchronous=OFF"));
#else
    query.exec(QStringLiteral("PRAGMA journal_mode=WAL"));
#endif
    query.exec(QStringLiteral("CREATE TABLE IF NOT EXISTS accounts (id TEXT PRIMARY KEY, type TEXT, name TEXT, "
                              "server TEXT, login TEXT, user_id TEXT, position INTEGER)"));
    // picture fingerprints (for the duplicates), by MediaItem::cacheKey(); empty data: none can be made
    query.exec(QStringLiteral("CREATE TABLE IF NOT EXISTS fingerprints (cache_key TEXT PRIMARY KEY, data BLOB)"));
    // "Search for More Duplicates": exact fingerprints of the originals, the media examined
    // and the pairs found, each by MediaItem::cacheKey()
    query.exec(QStringLiteral("CREATE TABLE IF NOT EXISTS exact_fingerprints (cache_key TEXT PRIMARY KEY, data BLOB)"));
    query.exec(QStringLiteral("CREATE TABLE IF NOT EXISTS examined (cache_key TEXT PRIMARY KEY)"));
    query.exec(QStringLiteral("CREATE TABLE IF NOT EXISTS scan_failures (cache_key TEXT PRIMARY KEY, attempts INTEGER)"));
    query.exec(QStringLiteral("CREATE TABLE IF NOT EXISTS photo_meta (cache_key TEXT PRIMARY KEY, taken INTEGER, "
                              "width INTEGER, height INTEGER, camera TEXT)"));
    query.exec(QStringLiteral("CREATE TABLE IF NOT EXISTS duplicate_pairs (key_a TEXT, key_b TEXT, "
                              "PRIMARY KEY (key_a, key_b))"));
    query.exec(QStringLiteral("CREATE TABLE IF NOT EXISTS folders (account_id TEXT, remote_path TEXT, "
                              "position INTEGER, PRIMARY KEY (account_id, remote_path))"));
    query.exec(QStringLiteral(
        "CREATE TABLE IF NOT EXISTS media (id INTEGER PRIMARY KEY AUTOINCREMENT, account_id TEXT, key TEXT, "
        "folder TEXT, file_name TEXT, kind INTEGER, created_ms INTEGER, size INTEGER, width INTEGER, height INTEGER, "
        "duration REAL, favorite INTEGER, deleted INTEGER, deleted_ms INTEGER, etag TEXT, file_id TEXT, "
        "master_name TEXT, master_tag TEXT, original_type TEXT, original_url TEXT, render_url TEXT, thumb_url TEXT, "
        "trash_path TEXT, local_path TEXT, from_apple INTEGER DEFAULT 0, previous_key TEXT DEFAULT '', "
        "UNIQUE (account_id, key, deleted))"));
    // indexes of earlier versions get the two newer columns
    QStringList columns;
    query.exec(QStringLiteral("PRAGMA table_info(media)"));
    while (query.next())
        columns.append(query.value(1).toString());
    if (!columns.contains(QStringLiteral("from_apple")))
        query.exec(QStringLiteral("ALTER TABLE media ADD COLUMN from_apple INTEGER DEFAULT 0"));
    if (!columns.contains(QStringLiteral("previous_key")))
        query.exec(QStringLiteral("ALTER TABLE media ADD COLUMN previous_key TEXT DEFAULT ''"));
    query.exec(QStringLiteral("CREATE INDEX IF NOT EXISTS media_created ON media (created_ms)"));
    // changes of stored data, each done once
    query.exec(QStringLiteral("CREATE TABLE IF NOT EXISTS migrations (name TEXT PRIMARY KEY)"));
    query.exec(QStringLiteral("INSERT OR IGNORE INTO migrations (name) VALUES ('icloud_duration_from_file')"));
    if (query.numRowsAffected() > 0) // the lengths iCloud lists are wrong: read again from the videos
        query.exec(QStringLiteral("UPDATE media SET duration = 0 WHERE master_name IS NOT NULL AND master_name <> ''"));
}

// All accounts with their folders.
QList<Account> LibraryStore::accounts() const
{
    QList<Account> result;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery query(db);
    query.exec(QStringLiteral("SELECT id, type, name, server, login, user_id, position FROM accounts "
                              "ORDER BY position, name"));
    while (query.next()) {
        Account account;
        account.id = query.value(0).toString();
        account.type = Account::typeFromString(query.value(1).toString());
        account.name = query.value(2).toString();
        account.serverUrl = query.value(3).toString();
        account.loginName = query.value(4).toString();
        account.userId = query.value(5).toString();
        account.position = query.value(6).toInt();
        result.append(account);
    }
    for (Account &account : result) {
        QSqlQuery folders(db);
        folders.prepare(QStringLiteral("SELECT remote_path FROM folders WHERE account_id = ? "
                                       "ORDER BY position, remote_path"));
        folders.addBindValue(account.id);
        folders.exec();
        while (folders.next()) {
            PhotoFolder folder;
            folder.remotePath = folders.value(0).toString();
            account.folders.append(folder);
        }
    }
    return result;
}

// One account by id.
Account LibraryStore::account(const QString &id) const
{
    const QList<Account> all = accounts();
    for (const Account &account : all) {
        if (account.id == id)
            return account;
    }
    return Account();
}

// Inserts or updates an account and replaces its folders.
bool LibraryStore::saveAccount(const Account &account)
{
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    db.transaction();
    QSqlQuery query(db);
    query.prepare(QStringLiteral("INSERT OR REPLACE INTO accounts (id, type, name, server, login, user_id, position) "
                                 "VALUES (?, ?, ?, ?, ?, ?, ?)"));
    query.addBindValue(account.id);
    query.addBindValue(Account::typeToString(account.type));
    query.addBindValue(account.name);
    query.addBindValue(account.serverUrl);
    query.addBindValue(account.loginName);
    query.addBindValue(account.userId);
    query.addBindValue(account.position);
    bool ok = query.exec();
    QSqlQuery clear(db);
    clear.prepare(QStringLiteral("DELETE FROM folders WHERE account_id = ?"));
    clear.addBindValue(account.id);
    ok = clear.exec() && ok;
    for (int i = 0; i < account.folders.size(); ++i) {
        QSqlQuery insert(db);
        insert.prepare(QStringLiteral("INSERT OR REPLACE INTO folders (account_id, remote_path, position) "
                                      "VALUES (?, ?, ?)"));
        insert.addBindValue(account.id);
        insert.addBindValue(Account::normalizePath(account.folders.at(i).remotePath));
        insert.addBindValue(i);
        ok = insert.exec() && ok;
    }
    // media of folders that are no longer configured disappear from the index
    QSqlQuery media(db);
    media.prepare(QStringLiteral("DELETE FROM media WHERE account_id = ? AND folder <> '' AND folder NOT IN "
                                 "(SELECT remote_path FROM folders WHERE account_id = ?)"));
    media.addBindValue(account.id);
    media.addBindValue(account.id);
    media.exec();
    return db.commit() && ok;
}

// Removes an account and its media index.
void LibraryStore::removeAccount(const QString &accountId)
{
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    const QStringList statements = {QStringLiteral("DELETE FROM accounts WHERE id = ?"),
                                    QStringLiteral("DELETE FROM folders WHERE account_id = ?"),
                                    QStringLiteral("DELETE FROM media WHERE account_id = ?")};
    for (const QString &statement : statements) {
        QSqlQuery query(db);
        query.prepare(statement);
        query.addBindValue(accountId);
        query.exec();
    }
}

// Binds all fields of item to a prepared statement (positional, in column order without id).
void LibraryStore::bindItem(QSqlQuery &query, const MediaItem &item)
{
    query.addBindValue(item.accountId);
    query.addBindValue(item.key);
    query.addBindValue(item.folder);
    query.addBindValue(item.fileName);
    query.addBindValue(int(item.kind));
    query.addBindValue(toMs(item.created));
    query.addBindValue(item.size);
    query.addBindValue(item.width);
    query.addBindValue(item.height);
    query.addBindValue(item.duration);
    query.addBindValue(item.favorite ? 1 : 0);
    query.addBindValue(item.deleted ? 1 : 0);
    query.addBindValue(toMs(item.deletedAt));
    query.addBindValue(item.etag);
    query.addBindValue(item.fileId);
    query.addBindValue(item.masterName);
    query.addBindValue(item.masterChangeTag);
    query.addBindValue(item.originalType);
    query.addBindValue(item.originalUrl);
    query.addBindValue(item.renderUrl);
    query.addBindValue(item.thumbUrl);
    query.addBindValue(item.trashPath);
    query.addBindValue(item.localPath);
    query.addBindValue(item.fromApple ? 1 : 0);
    query.addBindValue(item.previousKey);
}

// Reads the current row of a media query.
MediaItem LibraryStore::readItem(const QSqlQuery &query)
{
    MediaItem item;
    item.id = query.value(0).toLongLong();
    item.accountId = query.value(1).toString();
    item.key = query.value(2).toString();
    item.folder = query.value(3).toString();
    item.fileName = query.value(4).toString();
    item.kind = query.value(5).toInt() == 1 ? MediaItem::Kind::Video : MediaItem::Kind::Photo;
    item.created = fromMs(query.value(6).toLongLong());
    item.size = query.value(7).toLongLong();
    item.width = query.value(8).toInt();
    item.height = query.value(9).toInt();
    item.duration = query.value(10).toDouble();
    item.favorite = query.value(11).toInt() != 0;
    item.deleted = query.value(12).toInt() != 0;
    item.deletedAt = fromMs(query.value(13).toLongLong());
    item.etag = query.value(14).toString();
    item.fileId = query.value(15).toString();
    item.masterName = query.value(16).toString();
    item.masterChangeTag = query.value(17).toString();
    item.originalType = query.value(18).toString();
    item.originalUrl = query.value(19).toString();
    item.renderUrl = query.value(20).toString();
    item.thumbUrl = query.value(21).toString();
    item.trashPath = query.value(22).toString();
    item.localPath = query.value(23).toString();
    item.fromApple = query.value(24).toInt() != 0;
    item.previousKey = query.value(25).toString();
    return item;
}

// Replaces the index of one account with items.
bool LibraryStore::syncMedia(const QString &accountId, const QList<MediaItem> &items)
{
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QHash<QString, MediaItem> existing;
    QHash<QString, MediaItem> byFileId; // to recognize a file moved by another app (Nextcloud keeps the file id)
    {
        QSqlQuery query(db);
        query.prepare(QStringLiteral("SELECT %1 FROM media WHERE account_id = ?").arg(QLatin1String(kMediaColumns)));
        query.addBindValue(accountId);
        query.exec();
        while (query.next()) {
            const MediaItem item = readItem(query);
            existing.insert(identity(item.key, item.deleted), item);
            if (!item.fileId.isEmpty() && !item.deleted)
                byFileId.insert(item.fileId, item);
        }
    }
    bool changed = false;
    db.transaction();
    for (const MediaItem &incoming : items) {
        MediaItem item = incoming;
        item.accountId = accountId;
        const QString id = identity(item.key, item.deleted);
        const auto found = existing.constFind(id);
        if (found == existing.constEnd()) {
            const auto moved = item.fileId.isEmpty() ? byFileId.constEnd() : byFileId.constFind(item.fileId);
            if (moved != byFileId.constEnd())
                item.fromApple = moved.value().fromApple; // the origin stays known after a move elsewhere
            QSqlQuery insert(db);
            insert.prepare(QStringLiteral("INSERT OR REPLACE INTO media (%1) VALUES (NULL, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, "
                                          "?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)").arg(QLatin1String(kMediaColumns)));
            bindItem(insert, item);
            insert.exec();
            changed = true;
            continue;
        }
        const MediaItem old = found.value();
        existing.remove(id);
        item.id = old.id;
        item.fromApple = old.fromApple || item.fromApple; // only Pear Photos knows these two
        if (item.previousKey.isEmpty())
            item.previousKey = old.previousKey;
        const bool sameFile = old.etag == item.etag
            || (!item.masterName.isEmpty() && old.masterName == item.masterName
                && old.masterChangeTag == item.masterChangeTag); // iCloud: favorite etc. change only the asset
        if (item.duration <= 0 && sameFile)
            item.duration = old.duration; // found out later by Pear Photos (Nextcloud and iCloud list no length)
        const bool same = old.etag == item.etag && old.favorite == item.favorite && old.created == item.created
            && old.size == item.size && old.localPath == item.localPath
            && old.fileName == item.fileName && old.folder == item.folder && old.originalUrl == item.originalUrl
            && old.thumbUrl == item.thumbUrl && old.width == item.width && old.height == item.height;
        if (same)
            continue;
        updateItem(item);
        changed = true;
    }
    for (auto it = existing.cbegin(); it != existing.cend(); ++it) {
        removeItem(it.value().id);
        changed = true;
    }
    db.commit();
    return changed;
}

// The WHERE clause of a filter (values are bound in media()/count()).
QString LibraryStore::whereClause(const MediaFilter &filter)
{
    QString where;
    switch (filter.scope) {
    case MediaFilter::Scope::Library: where = QStringLiteral("deleted = 0"); break;
    case MediaFilter::Scope::Favorites: where = QStringLiteral("deleted = 0 AND favorite = 1"); break;
    case MediaFilter::Scope::Videos: where = QStringLiteral("deleted = 0 AND kind = 1"); break;
    case MediaFilter::Scope::RecentlyDeleted: where = QStringLiteral("deleted = 1"); break;
    case MediaFilter::Scope::Duplicates: where = QStringLiteral("deleted = 0"); break; // narrowed in media()
    case MediaFilter::Scope::Account: where = QStringLiteral("deleted = 0 AND account_id = :account"); break;
    case MediaFilter::Scope::Folder:
        where = QStringLiteral("deleted = 0 AND account_id = :account AND folder = :folder");
        break;
    }
    return where;
}

// The items a filter selects, oldest first.
QList<MediaItem> LibraryStore::media(const MediaFilter &filter) const
{
    QList<MediaItem> result;
    QSqlQuery query(QSqlDatabase::database(m_connectionName));
    query.prepare(QStringLiteral("SELECT %1 FROM media WHERE %2 ORDER BY created_ms, file_name, id")
                      .arg(QLatin1String(kMediaColumns), whereClause(filter)));
    if (filter.scope == MediaFilter::Scope::Account || filter.scope == MediaFilter::Scope::Folder)
        query.bindValue(QStringLiteral(":account"), filter.accountId);
    if (filter.scope == MediaFilter::Scope::Folder)
        query.bindValue(QStringLiteral(":folder"), Account::normalizePath(filter.folder));
    query.exec();
    while (query.next())
        result.append(readItem(query));
    if (filter.scope == MediaFilter::Scope::Duplicates) {
        // neighbours with the same pictures, and the pairs the search for more duplicates found
        QSet<qint64> members;
        const QList<MediaItem> verified = Duplicates::verifiedItems(result, StoreFingerprints(*this));
        for (const MediaItem &item : verified)
            members.insert(item.id);
        const QList<QList<MediaItem>> pairs = foundPairs(result);
        for (const QList<MediaItem> &pair : pairs) {
            for (const MediaItem &item : pair)
                members.insert(item.id);
        }
        QList<MediaItem> duplicates;
        for (const MediaItem &item : std::as_const(result)) {
            if (members.contains(item.id))
                duplicates.append(item);
        }
        return duplicates;
    }
    return result;
}

// All items of one account, also the deleted ones.
QList<MediaItem> LibraryStore::itemsOfAccount(const QString &accountId) const
{
    QList<MediaItem> result;
    QSqlQuery query(QSqlDatabase::database(m_connectionName));
    query.prepare(QStringLiteral("SELECT %1 FROM media WHERE account_id = ?").arg(QLatin1String(kMediaColumns)));
    query.addBindValue(accountId);
    query.exec();
    while (query.next())
        result.append(readItem(query));
    return result;
}

// Number of items a filter selects.
int LibraryStore::count(const MediaFilter &filter) const
{
    if (filter.scope == MediaFilter::Scope::Duplicates)
        return int(media(filter).size());
    return int(aggregate(QStringLiteral("COUNT(*)"), filter));
}

// The fingerprint of a picture (known: whether one was stored, also an empty one).
ImageFingerprint LibraryStore::fingerprint(const QString &cacheKey, bool &known) const
{
    QSqlQuery query(QSqlDatabase::database(m_connectionName));
    query.prepare(QStringLiteral("SELECT data FROM fingerprints WHERE cache_key = ?"));
    query.addBindValue(cacheKey);
    query.exec();
    known = query.next();
    return known ? Similarity::fromBytes(query.value(0).toByteArray()) : ImageFingerprint();
}

// Stores the fingerprint of a picture.
void LibraryStore::saveFingerprint(const QString &cacheKey, const ImageFingerprint &fingerprint)
{
    QSqlQuery query(QSqlDatabase::database(m_connectionName));
    query.prepare(QStringLiteral("INSERT OR REPLACE INTO fingerprints (cache_key, data) VALUES (?, ?)"));
    query.addBindValue(cacheKey);
    query.addBindValue(Similarity::toBytes(fingerprint));
    query.exec();
}

// The groups of real duplicates.
QList<QList<MediaItem>> LibraryStore::duplicateGroups(const QSet<QString> &icloudAccounts) const
{
    MediaFilter filter;
    filter.scope = MediaFilter::Scope::Library;
    const QList<MediaItem> all = media(filter);
    return Duplicates::combined(Duplicates::verifiedGroups(all, icloudAccounts, StoreFingerprints(*this)),
                                foundPairs(all), icloudAccounts);
}

// The Nextcloud media, oldest first.
QList<MediaItem> LibraryStore::nextcloudMedia() const
{
    QSet<QString> icloud;
    const QList<Account> all = accounts();
    for (const Account &account : all) {
        if (account.isICloud())
            icloud.insert(account.id);
    }
    MediaFilter filter;
    filter.scope = MediaFilter::Scope::Library;
    QList<MediaItem> result;
    const QList<MediaItem> items = media(filter);
    for (const MediaItem &item : items) {
        if (!icloud.contains(item.accountId))
            result.append(item);
    }
    return result;
}

// The cache keys of the media already examined.
QSet<QString> LibraryStore::examinedKeys() const
{
    QSet<QString> keys;
    QSqlQuery query(QSqlDatabase::database(m_connectionName));
    query.exec(QStringLiteral("SELECT cache_key FROM examined"));
    while (query.next())
        keys.insert(query.value(0).toString());
    return keys;
}

// Marks media as examined.
bool LibraryStore::markExamined(const QStringList &cacheKeys)
{
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    bool ok = db.transaction();
    QSqlQuery query(db);
    query.prepare(QStringLiteral("INSERT OR IGNORE INTO examined (cache_key) VALUES (?)"));
    for (const QString &key : cacheKeys) {
        query.addBindValue(key);
        ok = query.exec() && ok;
    }
    if (ok && db.commit())
        return true;
    db.rollback();
    return false;
}

// Counts a failed attempt to load a medium for the search.
int LibraryStore::recordScanFailure(const QString &cacheKey)
{
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery query(db);
    query.prepare(QStringLiteral("INSERT INTO scan_failures (cache_key, attempts) VALUES (?, 1) "
                                 "ON CONFLICT(cache_key) DO UPDATE SET attempts = attempts + 1"));
    query.addBindValue(cacheKey);
    query.exec();
    QSqlQuery read(db);
    read.prepare(QStringLiteral("SELECT attempts FROM scan_failures WHERE cache_key = ?"));
    read.addBindValue(cacheKey);
    read.exec();
    return read.next() ? read.value(0).toInt() : 1;
}

// The media the search gave up on.
QSet<QString> LibraryStore::givenUpKeys(int attempts) const
{
    QSet<QString> keys;
    QSqlQuery query(QSqlDatabase::database(m_connectionName));
    query.prepare(QStringLiteral("SELECT cache_key FROM scan_failures WHERE attempts >= ?"));
    query.addBindValue(attempts);
    query.exec();
    while (query.next())
        keys.insert(query.value(0).toString());
    return keys;
}

// The stored exact fingerprint of a medium.
QByteArray LibraryStore::exactFingerprint(const QString &cacheKey) const
{
    QSqlQuery query(QSqlDatabase::database(m_connectionName));
    query.prepare(QStringLiteral("SELECT data FROM exact_fingerprints WHERE cache_key = ?"));
    query.addBindValue(cacheKey);
    query.exec();
    return query.next() ? query.value(0).toByteArray() : QByteArray();
}

// Stores the exact fingerprint of a medium.
void LibraryStore::saveExactFingerprint(const QString &cacheKey, const QByteArray &data)
{
    QSqlQuery query(QSqlDatabase::database(m_connectionName));
    query.prepare(QStringLiteral("INSERT OR REPLACE INTO exact_fingerprints (cache_key, data) VALUES (?, ?)"));
    query.addBindValue(cacheKey);
    query.addBindValue(data);
    query.exec();
}

// What is known of a photo without loading it.
PhotoMeta LibraryStore::photoMeta(const QString &cacheKey, bool &known) const
{
    PhotoMeta meta;
    QSqlQuery query(QSqlDatabase::database(m_connectionName));
    query.prepare(QStringLiteral("SELECT taken, width, height, camera FROM photo_meta WHERE cache_key = ?"));
    query.addBindValue(cacheKey);
    query.exec();
    known = query.next();
    if (known) {
        meta.taken = query.value(0).toLongLong();
        meta.width = query.value(1).toInt();
        meta.height = query.value(2).toInt();
        meta.camera = query.value(3).toString();
    }
    return meta;
}

// Stores what is known of a photo without loading it.
void LibraryStore::savePhotoMeta(const QString &cacheKey, const PhotoMeta &meta)
{
    QSqlQuery query(QSqlDatabase::database(m_connectionName));
    query.prepare(QStringLiteral("INSERT OR REPLACE INTO photo_meta (cache_key, taken, width, height, camera) "
                                 "VALUES (?, ?, ?, ?, ?)"));
    query.addBindValue(cacheKey);
    query.addBindValue(meta.taken);
    query.addBindValue(meta.width);
    query.addBindValue(meta.height);
    query.addBindValue(meta.camera);
    query.exec();
}

// Remembers the metadata of many media at once.
bool LibraryStore::savePhotoMetas(const QHash<QString, PhotoMeta> &metas)
{
    if (metas.isEmpty())
        return true;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    bool ok = db.transaction();
    {
        QSqlQuery query(db);
        query.prepare(QStringLiteral("INSERT OR REPLACE INTO photo_meta (cache_key, taken, width, height, camera) "
                                     "VALUES (?, ?, ?, ?, ?)"));
        for (auto it = metas.cbegin(); ok && it != metas.cend(); ++it) {
            query.addBindValue(it.key());
            query.addBindValue(it.value().taken);
            query.addBindValue(it.value().width);
            query.addBindValue(it.value().height);
            query.addBindValue(it.value().camera);
            ok = query.exec();
        }
    }
    if (ok)
        return db.commit();
    db.rollback();
    return false;
}

// Remembers that two media are the same.
bool LibraryStore::addDuplicatePair(const QString &cacheKeyA, const QString &cacheKeyB)
{
    QSqlQuery query(QSqlDatabase::database(m_connectionName));
    query.prepare(QStringLiteral("INSERT OR IGNORE INTO duplicate_pairs (key_a, key_b) VALUES (?, ?)"));
    query.addBindValue(qMin(cacheKeyA, cacheKeyB));
    query.addBindValue(qMax(cacheKeyA, cacheKeyB));
    return query.exec() && query.numRowsAffected() > 0;
}

// Forgets what belongs to media that are no longer there.
void LibraryStore::pruneDuplicateSearch(const QSet<QString> &keys)
{
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    db.transaction();
    const QStringList tables = {QStringLiteral("examined"), QStringLiteral("exact_fingerprints"),
                                QStringLiteral("photo_meta"), QStringLiteral("scan_failures")};
    for (const QString &table : tables) {
        QStringList stale;
        QSqlQuery query(db);
        query.exec(QStringLiteral("SELECT cache_key FROM %1").arg(table));
        while (query.next()) {
            const QString key = query.value(0).toString();
            if (!keys.contains(key))
                stale.append(key);
        }
        QSqlQuery remove(db);
        remove.prepare(QStringLiteral("DELETE FROM %1 WHERE cache_key = ?").arg(table));
        for (const QString &key : std::as_const(stale)) {
            remove.addBindValue(key);
            remove.exec();
        }
    }
    QList<QPair<QString, QString>> stalePairs;
    QSqlQuery pairs(db);
    pairs.exec(QStringLiteral("SELECT key_a, key_b FROM duplicate_pairs"));
    while (pairs.next()) {
        const QString a = pairs.value(0).toString();
        const QString b = pairs.value(1).toString();
        if (!keys.contains(a) || !keys.contains(b))
            stalePairs.append(qMakePair(a, b));
    }
    QSqlQuery remove(db);
    remove.prepare(QStringLiteral("DELETE FROM duplicate_pairs WHERE key_a = ? AND key_b = ?"));
    for (const QPair<QString, QString> &pair : std::as_const(stalePairs)) {
        remove.addBindValue(pair.first);
        remove.addBindValue(pair.second);
        remove.exec();
    }
    db.commit();
}

// The pairs found by the search for more duplicates whose items are both among items.
QList<QList<MediaItem>> LibraryStore::foundPairs(const QList<MediaItem> &items) const
{
    QList<QList<MediaItem>> result;
    QHash<QString, int> byKey;
    for (int i = 0; i < items.size(); ++i)
        byKey.insert(items.at(i).cacheKey(), i);
    QSqlQuery query(QSqlDatabase::database(m_connectionName));
    query.exec(QStringLiteral("SELECT key_a, key_b FROM duplicate_pairs"));
    while (query.next()) {
        const int a = int(byKey.value(query.value(0).toString(), -1));
        const int b = int(byKey.value(query.value(1).toString(), -1));
        if (a >= 0 && b >= 0 && a != b)
            result.append(QList<MediaItem>{items.at(a), items.at(b)});
    }
    return result;
}

// Photos that might be duplicates but whose fingerprint is not known yet.
QList<qint64> LibraryStore::duplicatesToCheck() const
{
    MediaFilter filter;
    filter.scope = MediaFilter::Scope::Library;
    QList<MediaItem> missing;
    Duplicates::verifiedGroups(media(filter), QSet<QString>(), StoreFingerprints(*this), &missing);
    QList<qint64> ids;
    for (const MediaItem &item : std::as_const(missing))
        ids.append(item.id);
    return ids;
}

// The space the items matching a filter take.
qint64 LibraryStore::bytes(const MediaFilter &filter) const
{
    if (filter.scope == MediaFilter::Scope::Duplicates) {
        qint64 sum = 0;
        const QList<MediaItem> items = media(filter);
        for (const MediaItem &item : items)
            sum += item.size;
        return sum;
    }
    return aggregate(QStringLiteral("COALESCE(SUM(size), 0)"), filter);
}

// One SQL aggregate (COUNT, SUM) over the items matching a filter.
qint64 LibraryStore::aggregate(const QString &expression, const MediaFilter &filter) const
{
    QSqlQuery query(QSqlDatabase::database(m_connectionName));
    query.prepare(QStringLiteral("SELECT %1 FROM media WHERE %2").arg(expression, whereClause(filter)));
    if (filter.scope == MediaFilter::Scope::Account || filter.scope == MediaFilter::Scope::Folder)
        query.bindValue(QStringLiteral(":account"), filter.accountId);
    if (filter.scope == MediaFilter::Scope::Folder)
        query.bindValue(QStringLiteral(":folder"), Account::normalizePath(filter.folder));
    query.exec();
    return query.next() ? query.value(0).toLongLong() : 0;
}

// One item by id.
MediaItem LibraryStore::item(qint64 id) const
{
    QSqlQuery query(QSqlDatabase::database(m_connectionName));
    query.prepare(QStringLiteral("SELECT %1 FROM media WHERE id = ?").arg(QLatin1String(kMediaColumns)));
    query.addBindValue(id);
    query.exec();
    return query.next() ? readItem(query) : MediaItem();
}

// One item by account and key.
MediaItem LibraryStore::itemByKey(const QString &accountId, const QString &key, bool deleted) const
{
    QSqlQuery query(QSqlDatabase::database(m_connectionName));
    query.prepare(QStringLiteral("SELECT %1 FROM media WHERE account_id = ? AND key = ? AND deleted = ?")
                      .arg(QLatin1String(kMediaColumns)));
    query.addBindValue(accountId);
    query.addBindValue(key);
    query.addBindValue(deleted ? 1 : 0);
    query.exec();
    return query.next() ? readItem(query) : MediaItem();
}

// Adds an item and returns its id.
qint64 LibraryStore::insertItem(const MediaItem &item)
{
    QSqlQuery insert(QSqlDatabase::database(m_connectionName));
    insert.prepare(QStringLiteral("INSERT OR REPLACE INTO media (%1) VALUES (NULL, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, "
                                  "?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)").arg(QLatin1String(kMediaColumns)));
    bindItem(insert, item);
    if (!insert.exec())
        return 0;
    return insert.lastInsertId().toLongLong();
}

// Changes stored fields of an existing item.
bool LibraryStore::updateItem(const MediaItem &item)
{
    QSqlQuery update(QSqlDatabase::database(m_connectionName));
    update.prepare(QStringLiteral(
        "UPDATE media SET account_id = ?, key = ?, folder = ?, file_name = ?, kind = ?, created_ms = ?, size = ?, "
        "width = ?, height = ?, duration = ?, favorite = ?, deleted = ?, deleted_ms = ?, etag = ?, file_id = ?, "
        "master_name = ?, master_tag = ?, original_type = ?, original_url = ?, render_url = ?, thumb_url = ?, "
        "trash_path = ?, local_path = ?, from_apple = ?, previous_key = ? WHERE id = ?"));
    bindItem(update, item);
    update.addBindValue(item.id);
    return update.exec();
}

// Removes an item from the index.
void LibraryStore::removeItem(qint64 id)
{
    QSqlQuery query(QSqlDatabase::database(m_connectionName));
    query.prepare(QStringLiteral("DELETE FROM media WHERE id = ?"));
    query.addBindValue(id);
    query.exec();
}
