#ifndef LIBRARYSTORE_H
#define LIBRARYSTORE_H

#include "media/similarity.h"
#include "model/account.h"
#include "model/duplicatescan.h"
#include "model/mediaitem.h"
#include <QDateTime>
#include <QList>
#include <QSet>
#include <QSqlDatabase>
#include <QString>

class QSqlQuery;

// Which items a view shows.
struct MediaFilter
{
    enum class Scope { Library, Favorites, Videos, RecentlyDeleted, Account, Folder, Duplicates };

    Scope scope = Scope::Library;
    QString accountId; // Account and Folder
    QString folder;    // Folder: the configured remote folder

    // The filter as text (to remember the last selection).
    QString toString() const;

    // A filter from its text form (unknown text = Library).
    static MediaFilter fromString(const QString &text);

    // Whether two filters are the same.
    bool operator==(const MediaFilter &other) const;
};

// The index of all accounts and their media (SQLite in
// ~/.local/share/pearphotos/library.db). Every thread opens its own
// instance on the same file; WAL mode lets them read and write in parallel.
class LibraryStore
{
public:
    // Opens (and creates) the database at path.
    explicit LibraryStore(const QString &path);

    // Closes the connection.
    ~LibraryStore();

    LibraryStore(const LibraryStore &) = delete;
    LibraryStore &operator=(const LibraryStore &) = delete;

    // The standard database location.
    static QString defaultPath();

    // Whether the database could be opened.
    bool isOpen() const;

    // All accounts with their folders, sorted by position.
    QList<Account> accounts() const;

    // One account by id (empty id if unknown).
    Account account(const QString &id) const;

    // Inserts or updates an account and replaces its folders.
    bool saveAccount(const Account &account);

    // Removes an account and its media index.
    void removeAccount(const QString &accountId);

    // Replaces the index of one account with items: items with the same key
    // keep their id (selections stay), new ones are added, missing ones removed.
    // Returns true if anything changed.
    bool syncMedia(const QString &accountId, const QList<MediaItem> &items);

    // The items a filter selects, oldest first.
    QList<MediaItem> media(const MediaFilter &filter) const;

    // All items of one account, also the deleted ones.
    QList<MediaItem> itemsOfAccount(const QString &accountId) const;

    // One item by id (id 0 if unknown).
    MediaItem item(qint64 id) const;

    // One item by account and key (id 0 if unknown).
    MediaItem itemByKey(const QString &accountId, const QString &key, bool deleted = false) const;

    // Number of items a filter selects.
    int count(const MediaFilter &filter) const;

    // The fingerprint of a picture by MediaItem::cacheKey() (known: whether one was stored;
    // an invalid one means none can be made).
    ImageFingerprint fingerprint(const QString &cacheKey, bool &known) const;

    // Stores the fingerprint of a picture (an invalid one: none can be made).
    void saveFingerprint(const QString &cacheKey, const ImageFingerprint &fingerprint);

    // The groups of real duplicates, the copy to keep first (see Duplicates::verifiedGroups()).
    QList<QList<MediaItem>> duplicateGroups(const QSet<QString> &icloudAccounts) const;

    // Photos that might be duplicates but whose fingerprint is not known yet (to be made by
    // the thumbnail loader; until then they are not shown under "Duplicates").
    QList<qint64> duplicatesToCheck() const;

    // "Search for More Duplicates" (see DuplicateScan):
    // The Nextcloud media (online and local folders, not deleted), oldest first.
    QList<MediaItem> nextcloudMedia() const;

    // The cache keys (MediaItem::cacheKey()) of the media already examined.
    QSet<QString> examinedKeys() const;

    // Marks media as examined (by cache key); false if that could not be stored.
    bool markExamined(const QStringList &cacheKeys);

    // Counts a failed attempt to load a medium for the search; returns the attempts so far.
    int recordScanFailure(const QString &cacheKey);

    // The media the search gave up on (failed at least `attempts` times, unchanged since).
    QSet<QString> givenUpKeys(int attempts) const;

    // The stored exact fingerprint of a medium (Similarity::toBytes(); empty if none).
    QByteArray exactFingerprint(const QString &cacheKey) const;

    // Stores the exact fingerprint of a medium.
    void saveExactFingerprint(const QString &cacheKey, const QByteArray &data);

    // What is known of a photo without loading it (known: whether it was looked up at all, also
    // when nothing could be found).
    PhotoMeta photoMeta(const QString &cacheKey, bool &known) const;

    // Stores what is known of a photo without loading it.
    void savePhotoMeta(const QString &cacheKey, const PhotoMeta &meta);

    // Remembers the metadata of many media at once (one transaction: tens of thousands of single
    // writes would take minutes in the browser). Returns false if the transaction failed.
    bool savePhotoMetas(const QHash<QString, PhotoMeta> &metas);

    // Remembers that two media are the same; false if that was known already.
    bool addDuplicatePair(const QString &cacheKeyA, const QString &cacheKeyB);

    // Forgets marks, fingerprints and pairs of media that are no longer there
    // (keys: the cache keys of all Nextcloud media).
    void pruneDuplicateSearch(const QSet<QString> &keys);

    // The space the items matching a filter take (sum of the file sizes, in bytes).
    qint64 bytes(const MediaFilter &filter) const;

    // Adds an item (or replaces the one with the same account, key and state) and returns its id.
    qint64 insertItem(const MediaItem &item);

    // Changes stored fields of an existing item (by id).
    bool updateItem(const MediaItem &item);

    // Removes an item from the index.
    void removeItem(qint64 id);

private:
    // The pairs found by the search for more duplicates whose items are both among items.
    QList<QList<MediaItem>> foundPairs(const QList<MediaItem> &items) const;

    // One SQL aggregate (COUNT, SUM) over the items matching a filter.
    qint64 aggregate(const QString &expression, const MediaFilter &filter) const;

    // Creates the tables.
    void createSchema();

    // Reads the current row of a media query.
    static MediaItem readItem(const QSqlQuery &query);

    // Binds all fields of item to a prepared insert/update statement.
    static void bindItem(QSqlQuery &query, const MediaItem &item);

    // The WHERE clause of a filter.
    static QString whereClause(const MediaFilter &filter);

    QString m_connectionName;
    bool m_open = false;
};

#endif // LIBRARYSTORE_H
