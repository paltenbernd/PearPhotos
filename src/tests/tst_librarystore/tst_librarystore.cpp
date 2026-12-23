#include "storage/librarystore.h"
#include <QImage>
#include <QTransform>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTimeZone>
#include <QElapsedTimer>
#include <QTemporaryDir>
#include <QTest>

// Tests of the index (SQLite): accounts, media, filters and pending uploads.
class TestLibraryStore : public QObject
{
    Q_OBJECT
private slots:
    // Accounts and their folders are stored and read back.
    void storesAccounts();
    // syncMedia keeps ids of known items, adds new ones and removes missing ones.
    void syncKeepsIds();
    // Origin (from iCloud) and the place before "Favorites" survive a refresh, also a move by
    // another app (same Nextcloud file id); an index of an earlier version gets the new columns.
    void keepsOriginAndPreviousPlace();
    // "Duplicates" shows photos only once their fingerprints are stored and equal.
    void showsDuplicatesAfterFingerprints();
    // "Search for More Duplicates": only Nextcloud media are searched; marks, exact fingerprints and
    // pairs are kept by version of the file; pairs show under "Duplicates" and are merged; what
    // belongs to media that are gone is forgotten.
    void keepsDuplicateSearch();
    // Lengths of iCloud videos stored by earlier versions (from iCloud's list, wrong) are
    // forgotten once, so they are read from the videos; Nextcloud lengths stay.
    void forgetsListedICloudLengthsOnce();
    // The filters select the right items, oldest first.
    void filtersSelectItems();
    // A local folder is an account without account data; its folder is the local path.
    void storesLocalFolders();
    // Removing a folder removes its media; removing the account removes everything.
    void removesFoldersAndAccounts();
    // The metadata of many media are stored in one go (one transaction: fast also in the browser),
    // replacing older values; nothing given changes nothing.
    void savesManyPhotoMetasAtOnce();

private:
    // A Nextcloud item.
    static MediaItem item(const QString &key, qint64 seconds, bool favorite = false, bool video = false);
};

// A Nextcloud item.
MediaItem TestLibraryStore::item(const QString &key, qint64 seconds, bool favorite, bool video)
{
    MediaItem item;
    item.key = key;
    item.folder = QStringLiteral("/Photos");
    item.fileName = key.section(QLatin1Char('/'), -1);
    item.created = QDateTime::fromSecsSinceEpoch(seconds, QTimeZone::utc());
    item.favorite = favorite;
    item.kind = video ? MediaItem::Kind::Video : MediaItem::Kind::Photo;
    item.etag = QStringLiteral("e1");
    return item;
}

// Accounts.
void TestLibraryStore::storesAccounts()
{
    QTemporaryDir dir;
    LibraryStore store(dir.filePath(QStringLiteral("db.sqlite")));
    QVERIFY(store.isOpen());
    Account account;
    account.id = QStringLiteral("n1");
    account.name = QStringLiteral("Nextcloud");
    account.serverUrl = QStringLiteral("https://cloud.example.org");
    account.loginName = QStringLiteral("peter@example.org");
    account.userId = QStringLiteral("peter");
    account.folders = {PhotoFolder{QStringLiteral("Photos/")}, PhotoFolder{QStringLiteral("/Shared")}};
    QVERIFY(store.saveAccount(account));
    Account icloud;
    icloud.id = QStringLiteral("i1");
    icloud.type = Account::Type::ICloud;
    icloud.name = QStringLiteral("iCloud");
    icloud.position = 1;
    QVERIFY(store.saveAccount(icloud));

    LibraryStore reopened(dir.filePath(QStringLiteral("db.sqlite")));
    const QList<Account> accounts = reopened.accounts();
    QCOMPARE(accounts.size(), 2);
    QCOMPARE(accounts.at(0).userId, QStringLiteral("peter"));
    QCOMPARE(accounts.at(0).folders.size(), 2);
    QCOMPARE(accounts.at(0).folders.at(0).remotePath, QStringLiteral("/Photos"));
    QCOMPARE(accounts.at(0).folders.at(1).remotePath, QStringLiteral("/Shared"));
    QVERIFY(accounts.at(0).isOnlineNextcloud());
    QVERIFY(accounts.at(1).isICloud());
    QCOMPARE(reopened.account(QStringLiteral("i1")).name, QStringLiteral("iCloud"));
    QVERIFY(reopened.account(QStringLiteral("missing")).id.isEmpty());
}

// Sync keeps ids.
void TestLibraryStore::syncKeepsIds()
{
    QTemporaryDir dir;
    LibraryStore store(dir.filePath(QStringLiteral("db.sqlite")));
    QVERIFY(store.syncMedia(QStringLiteral("n1"), {item(QStringLiteral("/Photos/a.jpg"), 100),
                                                   item(QStringLiteral("/Photos/b.jpg"), 200)}));
    const qint64 idA = store.itemByKey(QStringLiteral("n1"), QStringLiteral("/Photos/a.jpg")).id;
    QVERIFY(idA > 0);
    QVERIFY(!store.syncMedia(QStringLiteral("n1"), {item(QStringLiteral("/Photos/a.jpg"), 100),
                                                    item(QStringLiteral("/Photos/b.jpg"), 200)}));
    MediaItem changed = item(QStringLiteral("/Photos/a.jpg"), 100, true);
    QVERIFY(store.syncMedia(QStringLiteral("n1"), {changed, item(QStringLiteral("/Photos/c.jpg"), 300)}));
    const MediaItem a = store.itemByKey(QStringLiteral("n1"), QStringLiteral("/Photos/a.jpg"));
    QCOMPARE(a.id, idA);
    QVERIFY(a.favorite);
    QCOMPARE(a.accountId, QStringLiteral("n1"));
    QCOMPARE(store.itemByKey(QStringLiteral("n1"), QStringLiteral("/Photos/b.jpg")).id, 0);
    QCOMPARE(store.itemsOfAccount(QStringLiteral("n1")).size(), 2);
    QCOMPARE(store.item(idA).created, QDateTime::fromSecsSinceEpoch(100, QTimeZone::utc()));
}

// Origin and previous place.
void TestLibraryStore::keepsOriginAndPreviousPlace()
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("db.sqlite"));
    {
        // an index as earlier versions wrote it (without the two columns)
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("old"));
        db.setDatabaseName(path);
        QVERIFY(db.open());
        QSqlQuery query(db);
        QVERIFY(query.exec(QStringLiteral(
            "CREATE TABLE media (id INTEGER PRIMARY KEY AUTOINCREMENT, account_id TEXT, key TEXT, "
            "folder TEXT, file_name TEXT, kind INTEGER, created_ms INTEGER, size INTEGER, width INTEGER, "
            "height INTEGER, duration REAL, favorite INTEGER, deleted INTEGER, deleted_ms INTEGER, etag TEXT, "
            "file_id TEXT, master_name TEXT, master_tag TEXT, original_type TEXT, original_url TEXT, "
            "render_url TEXT, thumb_url TEXT, trash_path TEXT, local_path TEXT, UNIQUE (account_id, key, deleted))")));
        query.finish();
        db.close();
    }
    QSqlDatabase::removeDatabase(QStringLiteral("old"));
    LibraryStore store(path);
    MediaItem moved = item(QStringLiteral("/Photos/Favorites/a.jpg"), 100, true);
    moved.accountId = QStringLiteral("n1");
    moved.fileId = QStringLiteral("42");
    moved.fromApple = true;
    moved.previousKey = QStringLiteral("/Photos/Apple/2023/07/a.jpg");
    const qint64 id = store.insertItem(moved);
    QVERIFY(id > 0);
    // a refresh knows neither field: both stay
    MediaItem scanned = item(QStringLiteral("/Photos/Favorites/a.jpg"), 100, true);
    scanned.fileId = QStringLiteral("42");
    store.syncMedia(QStringLiteral("n1"), {scanned});
    QVERIFY(store.item(id).fromApple);
    QCOMPARE(store.item(id).previousKey, QStringLiteral("/Photos/Apple/2023/07/a.jpg"));
    // a video length found out later stays as long as the file is unchanged (same etag)
    MediaItem withLength = store.item(id);
    withLength.duration = 12.5;
    store.updateItem(withLength);
    store.syncMedia(QStringLiteral("n1"), {scanned});
    QCOMPARE(store.item(id).duration, 12.5);
    // moved by another app (same file id, new path): still known as from iCloud
    MediaItem elsewhere = item(QStringLiteral("/Photos/Camera/a.jpg"), 100);
    elsewhere.fileId = QStringLiteral("42");
    store.syncMedia(QStringLiteral("n1"), {elsewhere});
    QVERIFY(store.itemByKey(QStringLiteral("n1"), QStringLiteral("/Photos/Camera/a.jpg")).fromApple);
}

// Duplicates with fingerprints.
void TestLibraryStore::showsDuplicatesAfterFingerprints()
{
    QTemporaryDir dir;
    LibraryStore store(dir.filePath(QStringLiteral("db.sqlite")));
    MediaItem a = item(QStringLiteral("/Photos/Bild.jpg"), 100);
    a.accountId = QStringLiteral("n1");
    a.size = 1000;
    MediaItem b = item(QStringLiteral("/Other/Bild.jpg"), 100);
    b.accountId = QStringLiteral("n1");
    b.size = 2000;
    a.id = store.insertItem(a);
    b.id = store.insertItem(b);
    MediaFilter duplicates;
    duplicates.scope = MediaFilter::Scope::Duplicates;
    QVERIFY(store.media(duplicates).isEmpty()); // only candidates so far
    QCOMPARE(store.duplicatesToCheck().size(), 2);
    QImage picture(64, 48, QImage::Format_RGB32);
    for (int x = 0; x < 64; ++x) {
        for (int y = 0; y < 48; ++y)
            picture.setPixel(x, y, qRgb(x * 4, y * 5, 90));
    }
    store.saveFingerprint(a.cacheKey(), Similarity::fingerprint(picture));
    store.saveFingerprint(b.cacheKey(), Similarity::fingerprint(picture.scaled(32, 24)));
    QVERIFY(store.duplicatesToCheck().isEmpty());
    QCOMPARE(store.media(duplicates).size(), 2);
    QCOMPARE(store.count(duplicates), 2);
    QCOMPARE(store.bytes(duplicates), qint64(3000));
    QCOMPARE(store.duplicateGroups(QSet<QString>()).first().first().id, b.id); // the larger file
    // another picture under the same name: no duplicate
    store.saveFingerprint(b.cacheKey(), Similarity::fingerprint(picture.transformed(QTransform().rotate(180))));
    QVERIFY(store.media(duplicates).isEmpty());
}

// iCloud lengths of earlier versions.
void TestLibraryStore::forgetsListedICloudLengthsOnce()
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("db.sqlite"));
    qint64 icloudId = 0;
    qint64 nextcloudId = 0;
    {
        LibraryStore store(path);
        MediaItem video = item(QStringLiteral("A1"), 100);
        video.accountId = QStringLiteral("i1");
        video.masterName = QStringLiteral("M1");
        video.kind = MediaItem::Kind::Video;
        video.duration = 3;
        icloudId = store.insertItem(video);
        MediaItem other = item(QStringLiteral("/Photos/v.mp4"), 200);
        other.accountId = QStringLiteral("n1");
        other.kind = MediaItem::Kind::Video;
        other.duration = 5;
        nextcloudId = store.insertItem(other);
    }
    {
        // an index of an earlier version: the change was not made yet
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("old"));
        db.setDatabaseName(path);
        QVERIFY(db.open());
        QSqlQuery query(db);
        QVERIFY(query.exec(QStringLiteral("DROP TABLE migrations")));
        db.close();
    }
    QSqlDatabase::removeDatabase(QStringLiteral("old"));
    {
        LibraryStore store(path);
        QCOMPARE(store.item(icloudId).duration, 0.0);
        QCOMPARE(store.item(nextcloudId).duration, 5.0);
        MediaItem video = store.item(icloudId);
        video.duration = 12.5; // read from the video
        store.updateItem(video);
    }
    LibraryStore again(path);
    QCOMPARE(again.item(icloudId).duration, 12.5); // only once
}

// The search for more duplicates in the index.
void TestLibraryStore::keepsDuplicateSearch()
{
    QTemporaryDir dir;
    LibraryStore store(dir.filePath(QStringLiteral("db.sqlite")));
    Account icloud;
    icloud.id = QStringLiteral("i1");
    icloud.type = Account::Type::ICloud;
    icloud.name = QStringLiteral("iCloud");
    store.saveAccount(icloud);
    MediaItem a = item(QStringLiteral("/Photos/a.jpg"), 100);
    a.accountId = QStringLiteral("n1");
    a.size = 1000;
    MediaItem b = item(QStringLiteral("/Photos/b.jpg"), 90000); // a day later: no neighbour
    b.accountId = QStringLiteral("n1");
    b.size = 2000;
    MediaItem c = item(QStringLiteral("C1"), 50);
    c.accountId = QStringLiteral("i1"); // iCloud: not searched
    a.id = store.insertItem(a);
    b.id = store.insertItem(b);
    c.id = store.insertItem(c);
    const QList<MediaItem> nextcloud = store.nextcloudMedia();
    QCOMPARE(nextcloud.size(), 2);
    QCOMPARE(nextcloud.first().id, a.id); // oldest first

    QVERIFY(store.examinedKeys().isEmpty());
    store.markExamined({a.cacheKey(), b.cacheKey()});
    store.markExamined({a.cacheKey()});
    QCOMPARE(store.examinedKeys().size(), 2);
    QVERIFY(store.exactFingerprint(a.cacheKey()).isEmpty());
    store.saveExactFingerprint(a.cacheKey(), QByteArray("print"));
    QCOMPARE(store.exactFingerprint(a.cacheKey()), QByteArray("print"));

    MediaFilter duplicates;
    duplicates.scope = MediaFilter::Scope::Duplicates;
    QVERIFY(store.media(duplicates).isEmpty());
    QVERIFY(store.addDuplicatePair(b.cacheKey(), a.cacheKey()));
    QVERIFY(!store.addDuplicatePair(a.cacheKey(), b.cacheKey())); // known already, in any order
    QCOMPARE(store.media(duplicates).size(), 2);
    QCOMPARE(store.count(duplicates), 2);
    QCOMPARE(store.bytes(duplicates), qint64(3000));
    const QList<QList<MediaItem>> groups = store.duplicateGroups(QSet<QString>());
    QCOMPARE(groups.size(), 1);
    QCOMPARE(groups.first().first().id, b.id); // the larger file is kept

    // b changed (other version): its mark and pair no longer apply and are forgotten
    b.etag = QStringLiteral("e2");
    store.updateItem(b);
    QVERIFY(store.media(duplicates).isEmpty());
    QSet<QString> keys;
    for (const MediaItem &current : store.nextcloudMedia())
        keys.insert(current.cacheKey());
    store.pruneDuplicateSearch(keys);
    QCOMPARE(store.examinedKeys(), QSet<QString>({a.cacheKey()}));
    QCOMPARE(store.exactFingerprint(a.cacheKey()), QByteArray("print"));
    QVERIFY(store.addDuplicatePair(a.cacheKey(), b.cacheKey())); // the pair was removed
}

// Filters.
void TestLibraryStore::filtersSelectItems()
{
    QTemporaryDir dir;
    LibraryStore store(dir.filePath(QStringLiteral("db.sqlite")));
    MediaItem deleted = item(QStringLiteral("/trash/x.jpg.d1"), 50);
    deleted.deleted = true;
    MediaItem other = item(QStringLiteral("/Other/z.jpg"), 10);
    other.folder = QStringLiteral("/Other");
    store.syncMedia(QStringLiteral("n1"), {item(QStringLiteral("/Photos/b.jpg"), 200, true),
                                           item(QStringLiteral("/Photos/a.mov"), 100, false, true), deleted, other});
    store.syncMedia(QStringLiteral("i1"), {item(QStringLiteral("asset1"), 150)});
    MediaFilter filter;
    QList<MediaItem> library = store.media(filter);
    QCOMPARE(library.size(), 4);
    QCOMPARE(library.first().key, QStringLiteral("/Other/z.jpg")); // oldest first
    QCOMPARE(library.last().key, QStringLiteral("/Photos/b.jpg"));
    filter.scope = MediaFilter::Scope::Favorites;
    QCOMPARE(store.count(filter), 1);
    filter.scope = MediaFilter::Scope::Videos;
    QCOMPARE(store.media(filter).first().key, QStringLiteral("/Photos/a.mov"));
    filter.scope = MediaFilter::Scope::RecentlyDeleted;
    QCOMPARE(store.media(filter).first().key, QStringLiteral("/trash/x.jpg.d1"));
    filter.scope = MediaFilter::Scope::Account;
    filter.accountId = QStringLiteral("i1");
    QCOMPARE(store.count(filter), 1);
    filter.scope = MediaFilter::Scope::Folder;
    filter.accountId = QStringLiteral("n1");
    filter.folder = QStringLiteral("/Photos/");
    QCOMPARE(store.count(filter), 2);
    // space taken (sidebar): the sizes of b.jpg and a.mov
    MediaItem big = store.itemByKey(QStringLiteral("n1"), QStringLiteral("/Photos/a.mov"));
    big.size = 5LL * 1024 * 1024 * 1024; // more than 32 bits
    store.updateItem(big);
    MediaItem small = store.itemByKey(QStringLiteral("n1"), QStringLiteral("/Photos/b.jpg"));
    small.size = 1000;
    store.updateItem(small);
    QCOMPARE(store.bytes(filter), 5LL * 1024 * 1024 * 1024 + 1000);
    filter.scope = MediaFilter::Scope::Favorites;
    QCOMPARE(store.bytes(filter), qint64(1000));
    filter.scope = MediaFilter::Scope::Account;
    filter.accountId = QStringLiteral("nobody");
    QCOMPARE(store.bytes(filter), qint64(0));
}

// Local folders.
void TestLibraryStore::storesLocalFolders()
{
    QTemporaryDir dir;
    LibraryStore store(dir.filePath(QStringLiteral("db.sqlite")));
    Account local;
    local.id = QStringLiteral("l1");
    local.type = Account::Type::LocalFolder;
    local.name = QStringLiteral("Fotos");
    local.folders = {PhotoFolder{QStringLiteral("/home/peter/Nextcloud/Fotos/")}};
    QVERIFY(store.saveAccount(local));
    const Account read = store.account(QStringLiteral("l1"));
    QVERIFY(read.isLocal());
    QVERIFY(!read.isOnlineNextcloud());
    QVERIFY(read.loginName.isEmpty());
    QVERIFY(read.serverUrl.isEmpty());
    QCOMPARE(read.localRoot(), QStringLiteral("/home/peter/Nextcloud/Fotos"));
    MediaItem item;
    item.key = QStringLiteral("/home/peter/Nextcloud/Fotos/a.jpg");
    item.folder = read.localRoot();
    item.localPath = item.key;
    store.syncMedia(QStringLiteral("l1"), {item});
    MediaFilter filter;
    filter.scope = MediaFilter::Scope::Folder;
    filter.accountId = QStringLiteral("l1");
    filter.folder = read.localRoot();
    QCOMPARE(store.media(filter).first().localPath, item.key);
}

// Folders and accounts.
void TestLibraryStore::removesFoldersAndAccounts()
{
    QTemporaryDir dir;
    LibraryStore store(dir.filePath(QStringLiteral("db.sqlite")));
    Account account;
    account.id = QStringLiteral("n1");
    account.folders = {PhotoFolder{QStringLiteral("/Photos")}, PhotoFolder{QStringLiteral("/Other")}};
    store.saveAccount(account);
    MediaItem other = item(QStringLiteral("/Other/z.jpg"), 10);
    other.folder = QStringLiteral("/Other");
    store.syncMedia(QStringLiteral("n1"), {item(QStringLiteral("/Photos/a.jpg"), 100), other});
    account.folders.removeLast();
    store.saveAccount(account);
    QCOMPARE(store.itemsOfAccount(QStringLiteral("n1")).size(), 1);
    store.removeAccount(QStringLiteral("n1"));
    QVERIFY(store.itemsOfAccount(QStringLiteral("n1")).isEmpty());
    QVERIFY(store.accounts().isEmpty());
}

// Many metadata at once.
void TestLibraryStore::savesManyPhotoMetasAtOnce()
{
    QTemporaryDir dir;
    LibraryStore store(dir.filePath(QStringLiteral("db.sqlite")));
    PhotoMeta old;
    old.taken = 1;
    store.savePhotoMeta(QStringLiteral("k0"), old);
    QHash<QString, PhotoMeta> metas;
    for (int i = 0; i < 20000; ++i) {
        PhotoMeta meta;
        meta.taken = 1500000000 + i;
        meta.width = 4032;
        meta.height = 3024;
        meta.camera = QStringLiteral("Fairphone");
        metas.insert(QStringLiteral("k%1").arg(i), meta);
    }
    QElapsedTimer timer;
    timer.start();
    QVERIFY(store.savePhotoMetas(metas));
    QVERIFY2(timer.elapsed() < 5000, qPrintable(QString::number(timer.elapsed())));
    bool known = false;
    const PhotoMeta first = store.photoMeta(QStringLiteral("k0"), known);
    QVERIFY(known);
    QCOMPARE(first.taken, qint64(1500000000)); // replaced
    const PhotoMeta last = store.photoMeta(QStringLiteral("k19999"), known);
    QVERIFY(known);
    QCOMPARE(last.camera, QStringLiteral("Fairphone"));
    QCOMPARE(last.width, 4032);
    QVERIFY(store.savePhotoMetas(QHash<QString, PhotoMeta>()));
}

QTEST_GUILESS_MAIN(TestLibraryStore)
#include "tst_librarystore.moc"
