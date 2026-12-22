#include "fakecloud.h"
#include "storage/credentialstore.h"
#include "storage/librarystore.h"
#include "sync/accountconnections.h"
#include "sync/libraryscanner.h"
#include <QTimeZone>
#include <QDir>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

// Tests of the library scan: Nextcloud folders and trash bin, iCloud library
// and Recently Deleted, local Nextcloud folders; nothing is changed anywhere.
class TestLibraryScanner : public QObject
{
    Q_OBJECT
private slots:
    // iCloud lists an item Pear Photos just moved to Recently Deleted a little later: it stays deleted.
    void keepsRecentDeletions();
    // Listings become items: only media, only configured folders, the deepest folder, dates.
    void mapsNextcloudListings();
    // A full refresh reads all three kinds of sources; online items have no local path.
    void refreshesAllAccounts();
    // A local folder is read from the disk only: dates from EXIF, hidden files skipped, unchanged files not read again.
    void readsLocalFolder();
    // An account that cannot be reached keeps its last index.
    void keepsIndexWhenOffline();
};

// Listings.
void TestLibraryScanner::mapsNextcloudListings()
{
    Account account;
    account.id = QStringLiteral("n1");
    account.folders = {PhotoFolder{QStringLiteral("/Photos")},
                       PhotoFolder{QStringLiteral("/Photos/Family")}};
    DavEntry photo;
    photo.path = QStringLiteral("/Photos/2024/a.jpg");
    photo.size = 10;
    photo.etag = QStringLiteral("e1");
    photo.creationTime = 1700000000;
    photo.modified = QDateTime::fromSecsSinceEpoch(1710000000, QTimeZone::utc());
    DavEntry family = photo;
    family.path = QStringLiteral("/Photos/Family/b.MOV");
    DavEntry text = photo;
    text.path = QStringLiteral("/Photos/notes.txt");
    DavEntry liked = photo;
    liked.path = QStringLiteral("/Photos/favorites/f.jpg");
    liked.favorite = false; // the server star does not count, only the folder
    DavEntry outside = photo;
    outside.path = QStringLiteral("/Documents/c.jpg");
    DavEntry trashed;
    trashed.path = QStringLiteral("/d.jpg.d1700000000");
    trashed.trashFileName = QStringLiteral("d.jpg");
    trashed.trashOriginalPath = QStringLiteral("Photos/2023/d.jpg");
    trashed.trashDeletionTime = 1700000500;
    DavEntry foreignTrash = trashed;
    foreignTrash.path = QStringLiteral("/e.jpg.d1");
    foreignTrash.trashOriginalPath = QStringLiteral("Documents/e.jpg");
    MediaItem old;
    old.id = 7;
    old.key = photo.path;
    old.etag = QStringLiteral("e1");
    old.created = QDateTime::fromSecsSinceEpoch(1600000000, QTimeZone::utc()); // read from EXIF earlier
    const QList<MediaItem> items = LibraryScanner::nextcloudItems(account, {photo, family, text, outside, photo, liked},
                                                                  {trashed, foreignTrash}, {old});
    QCOMPARE(items.size(), 4);
    QCOMPARE(items.at(0).key, QStringLiteral("/Photos/2024/a.jpg"));
    QVERIFY(!items.at(0).favorite);
    QCOMPARE(items.at(0).folder, QStringLiteral("/Photos"));
    QCOMPARE(items.at(0).created.toSecsSinceEpoch(), qint64(1600000000)); // kept: same file version
    QCOMPARE(items.at(1).folder, QStringLiteral("/Photos/Family"));
    QVERIFY(items.at(1).isVideo());
    QCOMPARE(items.at(1).created.toSecsSinceEpoch(), qint64(1700000000)); // creation time beats modification time
    QCOMPARE(items.at(2).key, QStringLiteral("/Photos/favorites/f.jpg"));
    QVERIFY(items.at(2).favorite);
    QVERIFY(items.at(3).deleted);
    QCOMPARE(items.at(3).fileName, QStringLiteral("d.jpg"));
    QCOMPARE(items.at(3).trashPath, QStringLiteral("/Photos/2023/d.jpg"));
    QCOMPARE(items.at(3).deletedAt.toSecsSinceEpoch(), qint64(1700000500));
}

// Full refresh.
void TestLibraryScanner::refreshesAllAccounts()
{
    QTemporaryDir dir;
    FakeCloud cloud;
    cloud.addFile(QStringLiteral("/Photos/2024/05/a.jpg"), "AAAA", 1715000000);
    cloud.addFile(QStringLiteral("/Photos/2024/05/b.jpg"), "BB", 1715000100);
    FakeCloud::File &withMeta = cloud.files[QStringLiteral("/Photos/2024/05/a.jpg")]; // Nextcloud 28+
    withMeta.taken = 1714999000;
    withMeta.width = 4032;
    withMeta.height = 3024;
    withMeta.make = "Apple";
    FakeCloud::Asset asset;
    asset.name = QStringLiteral("A1");
    asset.master = QStringLiteral("M1");
    asset.fileName = QStringLiteral("IMG_1.HEIC");
    asset.dateMs = 1689322830000;
    cloud.assets.append(asset);
    AccountConnections::setICloudDatabaseUrlForTesting(cloud.url());
    // a local Nextcloud folder with one photo
    const QString local = dir.filePath(QStringLiteral("Nextcloud/Fotos"));
    QDir().mkpath(local);
    QVERIFY(QFile::copy(QStringLiteral(PROJECT_ROOT "/src/tests/data/sample.jpg"), local + QStringLiteral("/c.jpg")));
    {
        LibraryStore store(dir.filePath(QStringLiteral("library.db")));
        Account nextcloud;
        nextcloud.id = QStringLiteral("n1");
        nextcloud.name = QStringLiteral("Nextcloud");
        nextcloud.serverUrl = cloud.url();
        nextcloud.loginName = QStringLiteral("peter");
        nextcloud.userId = QStringLiteral("peter");
        nextcloud.folders = {PhotoFolder{QStringLiteral("/Photos")}};
        store.saveAccount(nextcloud);
        Account folder;
        folder.id = QStringLiteral("l1");
        folder.type = Account::Type::LocalFolder;
        folder.name = QStringLiteral("Lokal");
        folder.folders = {PhotoFolder{local}};
        store.saveAccount(folder);
        Account icloud;
        icloud.id = QStringLiteral("i1");
        icloud.type = Account::Type::ICloud;
        icloud.name = QStringLiteral("iCloud");
        store.saveAccount(icloud);
        CredentialStore(false, dir.path()).savePassword(QStringLiteral("n1"), QStringLiteral("secret"));
    }
    LibraryScanner scanner(dir.filePath(QStringLiteral("library.db")), false, dir.path());
    QSignalSpy finished(&scanner, &LibraryScanner::finished);
    QSignalSpy changed(&scanner, &LibraryScanner::libraryChanged);
    scanner.refresh();
    QCOMPARE(finished.count(), 1);
    QVERIFY2(finished.first().first().toStringList().isEmpty(),
             qPrintable(finished.first().first().toStringList().join('\n')));
    QCOMPARE(changed.count(), 3);
    LibraryStore store(dir.filePath(QStringLiteral("library.db")));
    QCOMPARE(store.count(MediaFilter()), 4);
    QVERIFY(store.itemByKey(QStringLiteral("n1"), QStringLiteral("/Photos/2024/05/a.jpg")).localPath.isEmpty());
    QCOMPARE(store.itemByKey(QStringLiteral("l1"), local + QStringLiteral("/c.jpg")).localPath, local + QStringLiteral("/c.jpg"));
    QCOMPARE(store.itemByKey(QStringLiteral("i1"), QStringLiteral("A1")).fileName, QStringLiteral("IMG_1.HEIC"));
    // the photo metadata of the server are kept for the search for more duplicates
    bool known = false;
    const PhotoMeta meta =
        store.photoMeta(store.itemByKey(QStringLiteral("n1"), QStringLiteral("/Photos/2024/05/a.jpg")).cacheKey(), known);
    QVERIFY(known);
    QCOMPARE(meta.taken, qint64(1714999000));
    QCOMPARE(meta.width, 4032);
    QCOMPARE(meta.camera, QStringLiteral("Apple"));
    store.photoMeta(store.itemByKey(QStringLiteral("n1"), QStringLiteral("/Photos/2024/05/b.jpg")).cacheKey(), known);
    QVERIFY(!known); // none from the server: read from the file when needed
    // the scan only reads
    for (const FakeServer::Request &request : cloud.server.requests())
        QVERIFY2(request.method == "PROPFIND" || request.method == "POST" || request.method == "GET",
                 request.method.constData());
    for (const FakeServer::Request &request : cloud.server.requests("POST"))
        QVERIFY(!request.path.contains("/records/modify"));
    scanner.releaseResources();
}

// Local folder.
void TestLibraryScanner::readsLocalFolder()
{
    QTemporaryDir dir;
    const QString root = dir.filePath(QStringLiteral("Fotos"));
    QDir().mkpath(root + QStringLiteral("/2023/07"));
    QDir().mkpath(root + QStringLiteral("/.hidden"));
    QVERIFY(QFile::copy(QStringLiteral(PROJECT_ROOT "/src/tests/data/sample.jpg"), root + QStringLiteral("/2023/07/a.jpg")));
    QVERIFY(QFile::copy(QStringLiteral(PROJECT_ROOT "/src/tests/data/sample.heic"), root + QStringLiteral("/b.HEIC")));
    QVERIFY(QFile::copy(QStringLiteral(PROJECT_ROOT "/src/tests/data/sample.jpg"), root + QStringLiteral("/.hidden/c.jpg")));
    QDir().mkpath(root + QStringLiteral("/favorites"));
    QVERIFY(QFile::copy(QStringLiteral(PROJECT_ROOT "/src/tests/data/sample.jpg"), root + QStringLiteral("/favorites/d.jpg")));
    QFile text(root + QStringLiteral("/notes.txt"));
    QVERIFY(text.open(QIODevice::WriteOnly));
    text.close();
    Account account;
    account.id = QStringLiteral("l1");
    account.type = Account::Type::LocalFolder;
    account.folders = {PhotoFolder{root}};
    QList<MediaItem> items;
    QString error;
    QVERIFY(LibraryScanner::scanLocal(account, {}, items, error));
    QCOMPARE(items.size(), 3);
    for (const MediaItem &item : items) {
        QCOMPARE(item.favorite, item.key.endsWith(QLatin1String("/favorites/d.jpg"))); // e.g. moved there in Fossify
        QCOMPARE(item.created.toSecsSinceEpoch(), qint64(1689322830)); // EXIF of JPEG and HEIC
        QCOMPARE(item.localPath, item.key);
        QCOMPARE(item.folder, root);
        QVERIFY(!item.etag.isEmpty());
    }
    // unchanged files keep the date of the index (the file is not read again)
    QList<MediaItem> previous = items;
    previous[0].id = 1;
    previous[0].created = QDateTime::fromSecsSinceEpoch(42, QTimeZone::utc());
    QList<MediaItem> again;
    QVERIFY(LibraryScanner::scanLocal(account, previous, again, error));
    bool kept = false;
    for (const MediaItem &item : again)
        kept = kept || item.created.toSecsSinceEpoch() == 42;
    QVERIFY(kept);
    // a missing folder is an error (the old index stays)
    account.folders = {PhotoFolder{dir.filePath(QStringLiteral("missing"))}};
    QVERIFY(!LibraryScanner::scanLocal(account, {}, items, error));
    QVERIFY(!error.isEmpty());
}

// Offline.
void TestLibraryScanner::keepsIndexWhenOffline()
{
    QTemporaryDir dir;
    {
        LibraryStore store(dir.filePath(QStringLiteral("library.db")));
        Account nextcloud;
        nextcloud.id = QStringLiteral("n1");
        nextcloud.name = QStringLiteral("Offline");
        nextcloud.serverUrl = QStringLiteral("http://127.0.0.1:9"); // nothing listens there
        nextcloud.loginName = QStringLiteral("peter");
        nextcloud.folders = {PhotoFolder{QStringLiteral("/Photos")}};
        store.saveAccount(nextcloud);
        MediaItem item;
        item.key = QStringLiteral("/Photos/x.jpg");
        item.folder = QStringLiteral("/Photos");
        item.fileName = QStringLiteral("x.jpg");
        store.syncMedia(QStringLiteral("n1"), {item});
    }
    LibraryScanner scanner(dir.filePath(QStringLiteral("library.db")), false, dir.path());
    QSignalSpy finished(&scanner, &LibraryScanner::finished);
    scanner.refresh();
    QCOMPARE(finished.first().first().toStringList().size(), 1);
    QVERIFY(finished.first().first().toStringList().first().startsWith(QStringLiteral("Offline: ")));
    LibraryStore store(dir.filePath(QStringLiteral("library.db")));
    QCOMPARE(store.count(MediaFilter()), 1);
    scanner.releaseResources();
}

// Recent deletions.
void TestLibraryScanner::keepsRecentDeletions()
{
    MediaItem moved;
    moved.key = QStringLiteral("A1");
    moved.deleted = true;
    moved.deletedAt = QDateTime::currentDateTimeUtc().addSecs(-60);
    MediaItem old = moved;
    old.key = QStringLiteral("A2");
    old.deletedAt = QDateTime::currentDateTimeUtc().addDays(-2); // restored on the iPhone since
    MediaItem a1;
    a1.key = QStringLiteral("A1");
    MediaItem a2;
    a2.key = QStringLiteral("A2");
    MediaItem a3;
    a3.key = QStringLiteral("A3");
    const QList<MediaItem> result = LibraryScanner::keepRecentDeletions({moved, old}, {a1, a2, a3});
    QCOMPARE(result.size(), 3);
    QVERIFY(result.at(0).deleted);
    QCOMPARE(result.at(0).deletedAt, moved.deletedAt);
    QVERIFY(!result.at(1).deleted);
    QVERIFY(!result.at(2).deleted);
    // once iCloud lists it as deleted, that entry is taken (no duplicate)
    MediaItem a1Deleted = a1;
    a1Deleted.deleted = true;
    const QList<MediaItem> later = LibraryScanner::keepRecentDeletions({moved}, {a1, a1Deleted});
    QCOMPARE(later.size(), 1);
    QVERIFY(later.first().deleted);
}

QTEST_GUILESS_MAIN(TestLibraryScanner)
#include "tst_libraryscanner.moc"
