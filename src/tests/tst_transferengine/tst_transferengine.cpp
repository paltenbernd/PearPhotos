#include "fakecloud.h"
#include "media/exif.h"
#include "model/duplicatescan.h"
#include "media/mediadecoder.h"
#include "settings/appsettings.h"
#include "storage/credentialstore.h"
#include "storage/librarystore.h"
#include "sync/accountconnections.h"
#include "sync/libraryscanner.h"
#include "sync/medialoader.h"
#include "transfer/transferengine.h"
#include "transfer/transferplan.h"
#include <QTimeZone>
#include <QDir>
#include <QRandomGenerator>
#include <QBuffer>
#include <QFileInfo>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTransform>

#ifndef PROJECT_ROOT
#error "PROJECT_ROOT must be defined by the .pro file"
#endif

// End-to-end tests of moving, importing, exporting and deleting against a
// simulated Nextcloud and iCloud. The sample photo was taken on 14 July 2023
// at 10:20:30 (UTC+2) = 1689322830; it belongs into /Photos/2023/07.
class TestTransferEngine : public QObject
{
    Q_OBJECT
private slots:
    // Fresh index, server and accounts for every test.
    void init();
    void cleanup();
    // Import: dated folder, X-OC-MTime/CTime and nc:creation_time = date taken.
    void importsWithDate();
    // The same file again is skipped; another file with the same name gets " (1)".
    void skipsIdenticalAndRenamesOthers();
    // iCloud -> Nextcloud: HEIC becomes JPEG with EXIF, the date stays, the original goes to Recently Deleted.
    void movesFromICloud();
    // Local Nextcloud folder as target: written into the folder (dated sub-folder, file time = date);
    // not a single network request goes to Nextcloud; the iCloud original goes to Recently Deleted.
    void movesIntoLocalFolder();
    // Local folder as source: uploaded to the online Nextcloud, the local file goes to the desktop trash;
    // within the local folder it is just renamed; a favorite moves into "favorites" and back.
    void movesOutOfAndWithinLocalFolder();
    // Within one Nextcloud account the file is moved on the server (never overwriting) and keeps its date.
    void movesWithinNextcloud();
    // Export to the disk: converted, file time = date taken.
    void exportsWithDate();
    // Delete (trash bin / Recently Deleted), restore and favorites.
    void deletesRestoresAndFavorites();
    // An iCloud favorite moved to Nextcloud lands in <folder>/Favorites and stays a favorite;
    // removing the mark moves it to <folder>/Apple/YYYY/MM.
    void movesICloudFavoriteIntoFavoritesFolder();
    // Files another app (e.g. Fossify Gallery) put into "Favorites": iPhone photos go to Apple/YYYY/MM,
    // other photos to the top of the photo folder.
    void unfavoritesFilesFromOtherApps();
    // Several iCloud favorites at once: all arrive and all originals go to Recently Deleted, also
    // when iCloud asks for a new sign-in in between (the item is tried once more, without a copy).
    void movesSeveralICloudFavorites();
    // Moving several media to an online Nextcloud lists each folder and checks each folder level
    // once per job, not once per file; uploads never overwrite ("If-None-Match: *").
    void movesWithFewRequests();
    // A file of the same name that someone else writes during the move is not overwritten:
    // the upload is refused, the folder listed again and the copy gets another name.
    void keepsFileWrittenMeanwhile();
    // "Compare Selected": the same photo in another resolution and format is found (also across
    // sources: iCloud HEIC and a small JPEG in a local folder); another photo is not.
    void comparesSelectedItems();
    // "Change Date and Time": the EXIF date in the file, the file time and the index change, in a
    // local folder and online (uploaded again with the new times); a file in YYYY/MM moves along.
    void changesDates();
    // Undo: a move from iCloud (copy to the trash bin, original back from Recently Deleted), a
    // favorite, a date change, a delete online and in a local folder, an import.
    void undoesChanges();
    // "Search for More Duplicates": finds a copy 36 media away with another name and date (also
    // online), not one 59 media away; a stopped search goes on where it stopped without loading
    // anything twice; a new medium has only the windows around it examined again.
    void searchesMoreDuplicates();
    // A request during the search goes first; the search goes on afterwards and finishes.
    void letsRequestsGoFirstDuringSearch();
    // Each pair is looked at once per search, although the windows overlap: 60 photos in the
    // windows 1-50 and 11-60 give 1225 + 1225 - 780 = 1670 pairs, not 2450.
    void comparesEachPairOnce();
    // What was examined stays examined over a restart of Pear Photos with the library read
    // in again (local folder and online): the next search has nothing to do and loads nothing.
    // Photos whose date the server finds out later count as new (other neighbours) once.
    void remembersExaminedOverRestart();
    // A file that cannot be read is tried again in the next search; after two failed searches it
    // is skipped, so that the windows around it are done and not examined again and again.
    void givesUpUnreadableFiles();
    // Online files that cannot be loaded because the server is down are not given up: the search
    // stops after a few of them and goes on when the server is back.
    void waitsForUnreachableServer();
    // The length of an iCloud video comes from its movie header (a few range requests), not
    // from the "duration" iCloud lists; a sync keeps it while the file (master) stays the same.
    void readsICloudVideoLength();
    // Online photos whose thumbnails are in the cache (shown in the grid) are compared by them
    // first; only the originals of a pair that might be equal are loaded. Otherwise each original
    // is loaded once; previews are never asked of the server (made on demand, often slower).
    void loadsOnlyOriginalsOfCandidates();
    void loadsOnlyOriginalsOfCandidates_data();
    // Photos whose metadata tell them apart (time taken, from the server or the first kilobytes
    // of the file) are not loaded at all: only the pair with the same time is.
    void loadsOnlySuspectsByMetadata();
    void loadsOnlySuspectsByMetadata_data();

private:
    // A picture of blocks of grey that differs from every other variant.
    static QImage blocks(int variant);
    // Adds a photo of the local folder to the index (created hours after a fixed date).
    MediaItem addLocalPhoto(const QString &name, const QImage &picture, double hours, int quality = 90);
    // A test file.
    static QString data(const char *name);
    // The content of a test file.
    static QByteArray readData(const char *name);
    // Adds the iCloud sample (HEIC) as asset A<number> / IMG_000<number>.HEIC to the fake library
    // and the index; returns its id.
    qint64 addICloudSample(int number = 1);

    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<FakeCloud> m_cloud;
    std::unique_ptr<LibraryStore> m_store;
    std::unique_ptr<TransferEngine> m_engine;
};

// A test file.
QString TestTransferEngine::data(const char *name)
{
    return QStringLiteral(PROJECT_ROOT "/src/tests/data/") + QString::fromLatin1(name);
}

// Fresh index, server and accounts.
void TestTransferEngine::init()
{
    m_dir = std::make_unique<QTemporaryDir>();
    m_cloud = std::make_unique<FakeCloud>();
    m_cloud->addDirectory(QStringLiteral("/Photos"));
    AppSettings::setFilePathForTesting(m_dir->filePath(QStringLiteral("settings.conf")));
    AccountConnections::setICloudDatabaseUrlForTesting(m_cloud->url());
    // the desktop trash of the tests lies in the temporary folder, never in the real one
    qputenv("XDG_DATA_HOME", m_dir->filePath(QStringLiteral("xdg-data")).toUtf8());
    QDir().mkpath(m_dir->filePath(QStringLiteral("xdg-data/Trash/files")));
    QDir().mkpath(m_dir->filePath(QStringLiteral("xdg-data/Trash/info")));
    m_store = std::make_unique<LibraryStore>(m_dir->filePath(QStringLiteral("library.db")));
    Account nextcloud;
    nextcloud.id = QStringLiteral("n1");
    nextcloud.name = QStringLiteral("Nextcloud");
    nextcloud.serverUrl = m_cloud->url();
    nextcloud.loginName = QStringLiteral("peter");
    nextcloud.userId = QStringLiteral("peter");
    nextcloud.folders = {PhotoFolder{QStringLiteral("/Photos")}};
    m_store->saveAccount(nextcloud);
    Account local;
    local.id = QStringLiteral("l1");
    local.type = Account::Type::LocalFolder;
    local.name = QStringLiteral("Lokal");
    local.folders = {PhotoFolder{m_dir->filePath(QStringLiteral("Nextcloud/Fotos"))}};
    QDir().mkpath(local.localRoot());
    m_store->saveAccount(local);
    Account icloud;
    icloud.id = QStringLiteral("i1");
    icloud.type = Account::Type::ICloud;
    icloud.name = QStringLiteral("iCloud");
    m_store->saveAccount(icloud);
    CredentialStore credentials(false, m_dir->path());
    credentials.savePassword(QStringLiteral("n1"), QStringLiteral("secret"));
    m_engine = std::make_unique<TransferEngine>(m_dir->filePath(QStringLiteral("library.db")),
                                                m_dir->filePath(QStringLiteral("work")), false, m_dir->path());
}

// Frees everything.
void TestTransferEngine::cleanup()
{
    m_engine.reset();
    m_store.reset();
    m_cloud.reset();
    m_dir.reset();
}

// The content of a test file.
QByteArray TestTransferEngine::readData(const char *name)
{
    QFile file(data(name));
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// Adds the iCloud sample.
qint64 TestTransferEngine::addICloudSample(int number)
{
    QFile heic(data("sample.heic"));
    if (!heic.open(QIODevice::ReadOnly))
        return 0;
    FakeCloud::Asset asset;
    asset.name = QStringLiteral("A%1").arg(number);
    asset.master = QStringLiteral("M%1").arg(number);
    asset.fileName = QStringLiteral("IMG_000%1.HEIC").arg(number);
    asset.dateMs = 1689322830000;
    asset.data = heic.readAll();
    m_cloud->assets.append(asset);
    MediaItem item;
    item.accountId = QStringLiteral("i1");
    item.key = asset.name;
    item.masterName = asset.master;
    item.etag = QStringLiteral("a%1").arg(number);
    item.fileName = asset.fileName;
    item.originalType = QStringLiteral("public.heic");
    item.originalUrl = m_cloud->url() + QStringLiteral("/download/") + asset.name + QStringLiteral("/${f}");
    item.created = QDateTime::fromMSecsSinceEpoch(asset.dateMs, QTimeZone::utc());
    return m_store->insertItem(item);
}

// Import with date.
void TestTransferEngine::importsWithDate()
{
    QSignalSpy finished(m_engine.get(), &TransferEngine::finished);
    m_engine->importFiles({data("sample.jpg")}, QStringLiteral("n1"), QStringLiteral("/Photos"));
    QCOMPARE(finished.count(), 1);
    QVERIFY2(finished.first().at(1).toStringList().isEmpty(), qPrintable(finished.first().at(1).toStringList().join('\n')));
    const QString path = QStringLiteral("/Photos/2023/07/sample.jpg");
    QVERIFY(m_cloud->files.contains(path));
    QCOMPARE(m_cloud->files.value(path).mtime, qint64(1689322830));
    QCOMPARE(m_cloud->files.value(path).ctime, qint64(1689322830));
    QFile original(data("sample.jpg"));
    QVERIFY(original.open(QIODevice::ReadOnly));
    QCOMPARE(m_cloud->files.value(path).data, original.readAll()); // a JPEG stays byte for byte as it was
    const MediaItem item = m_store->itemByKey(QStringLiteral("n1"), path);
    QVERIFY(item.id != 0);
    QCOMPARE(item.folder, QStringLiteral("/Photos"));
    QCOMPARE(item.created.toSecsSinceEpoch(), qint64(1689322830));
}

// Identical and different files with the same name.
void TestTransferEngine::skipsIdenticalAndRenamesOthers()
{
    m_engine->importFiles({data("sample.jpg")}, QStringLiteral("n1"), QStringLiteral("/Photos"));
    m_engine->importFiles({data("sample.jpg")}, QStringLiteral("n1"), QStringLiteral("/Photos"));
    QCOMPARE(m_cloud->server.requests("PUT").size(), 1);
    // sample.heic becomes "sample.jpg" with other content
    m_engine->importFiles({data("sample.heic")}, QStringLiteral("n1"), QStringLiteral("/Photos"));
    QCOMPARE(m_cloud->server.requests("PUT").size(), 2);
    QVERIFY(m_cloud->files.contains(QStringLiteral("/Photos/2023/07/sample (1).jpg")));
    QVERIFY(m_cloud->files.value(QStringLiteral("/Photos/2023/07/sample (1).jpg")).data.startsWith("\xFF\xD8"));
}

// iCloud -> Nextcloud.
void TestTransferEngine::movesFromICloud()
{
    const qint64 id = addICloudSample();
    QSignalSpy finished(m_engine.get(), &TransferEngine::finished);
    m_engine->moveToNextcloud({id}, QStringLiteral("n1"), QStringLiteral("/Photos"));
    QVERIFY2(finished.first().at(1).toStringList().isEmpty(), qPrintable(finished.first().at(1).toStringList().join('\n')));
    const QString path = QStringLiteral("/Photos/Apple/2023/07/IMG_0001.JPG"); // media from iCloud stay apart
    QVERIFY(m_cloud->files.contains(path));
    const FakeCloud::File file = m_cloud->files.value(path);
    QVERIFY(file.data.startsWith("\xFF\xD8"));
    QCOMPARE(Exif::dateTaken(Exif::tiffFromJpeg(file.data)).toSecsSinceEpoch(), qint64(1689322830));
    QCOMPARE(Exif::orientation(Exif::tiffFromJpeg(file.data)), 1);
    QCOMPARE(file.mtime, qint64(1689322830));
    QCOMPARE(file.ctime, qint64(1689322830));
    QVERIFY(m_cloud->assets.first().deleted);   // in iCloud's "Recently Deleted"
    QVERIFY(m_store->item(id).deleted);
    QVERIFY(m_store->itemByKey(QStringLiteral("n1"), path).id != 0);
    QVERIFY(m_store->itemByKey(QStringLiteral("n1"), path).fromApple);
}

// Into a local folder.
void TestTransferEngine::movesIntoLocalFolder()
{
    const QString root = m_store->account(QStringLiteral("l1")).localRoot();
    const qint64 id = addICloudSample();
    QSignalSpy finished(m_engine.get(), &TransferEngine::finished);
    m_engine->moveToNextcloud({id}, QStringLiteral("l1"), root);
    QVERIFY2(finished.first().at(1).toStringList().isEmpty(), qPrintable(finished.first().at(1).toStringList().join('\n')));
    const QString file = root + QStringLiteral("/Apple/2023/07/IMG_0001.JPG");
    QVERIFY(QFileInfo::exists(file));
    QCOMPARE(QFileInfo(file).lastModified().toSecsSinceEpoch(), qint64(1689322830));
    QFile written(file);
    QVERIFY(written.open(QIODevice::ReadOnly));
    QCOMPARE(Exif::dateTaken(Exif::tiffFromJpeg(written.readAll())).toSecsSinceEpoch(), qint64(1689322830));
    for (const FakeServer::Request &request : m_cloud->server.requests())
        QVERIFY2(!request.path.startsWith("/remote.php"), request.path.constData()); // no Nextcloud request at all
    QVERIFY(m_cloud->assets.first().deleted); // the copy is checked on the disk: the original goes to Recently Deleted
    const MediaItem copy = m_store->itemByKey(QStringLiteral("l1"), file);
    QCOMPARE(copy.localPath, file);
    QCOMPARE(copy.folder, root);
    // importing the same photo again: identical, nothing new
    m_engine->importFiles({data("sample.jpg")}, QStringLiteral("l1"), root);
    m_engine->importFiles({data("sample.jpg")}, QStringLiteral("l1"), root);
    QCOMPARE(QDir(root + QStringLiteral("/2023/07")).entryList(QDir::Files), QStringList({QStringLiteral("sample.jpg")}));
    QCOMPARE(QDir(root + QStringLiteral("/Apple/2023/07")).entryList(QDir::Files),
             QStringList({QStringLiteral("IMG_0001.JPG")})); // imports are not from iCloud
}

// Out of and within a local folder.
void TestTransferEngine::movesOutOfAndWithinLocalFolder()
{
    const QString root = m_store->account(QStringLiteral("l1")).localRoot();
    QDir().mkpath(root + QStringLiteral("/Inbox"));
    QVERIFY(QFile::copy(data("sample.jpg"), root + QStringLiteral("/Inbox/a.jpg")));
    QVERIFY(QFile::copy(data("sample.jpg"), root + QStringLiteral("/Inbox/b.jpg")));
    MediaItem a;
    a.accountId = QStringLiteral("l1");
    a.key = root + QStringLiteral("/Inbox/a.jpg");
    a.localPath = a.key;
    a.folder = root;
    a.fileName = QStringLiteral("a.jpg");
    a.created = QDateTime::fromSecsSinceEpoch(1689322830, QTimeZone::utc());
    const qint64 idA = m_store->insertItem(a);
    MediaItem b = a;
    b.key = root + QStringLiteral("/Inbox/b.jpg");
    b.localPath = b.key;
    b.fileName = QStringLiteral("b.jpg");
    const qint64 idB = m_store->insertItem(b);

    // within the local folder: renamed into the dated folder
    m_engine->moveToNextcloud({idA}, QStringLiteral("l1"), root);
    QVERIFY(QFileInfo::exists(root + QStringLiteral("/2023/07/a.jpg")));
    QVERIFY(!QFileInfo::exists(a.key));
    QCOMPARE(m_store->item(idA).key, root + QStringLiteral("/2023/07/a.jpg"));

    // favorite: into the folder "Favorites" (as a gallery app on the phone sees it) and back to where it was
    m_engine->setFavorite({idA}, true);
    QVERIFY(QFileInfo::exists(root + QStringLiteral("/Favorites/a.jpg")));
    QVERIFY(!QFileInfo::exists(root + QStringLiteral("/2023/07/a.jpg")));
    QVERIFY(m_store->item(idA).favorite);
    QCOMPARE(m_store->item(idA).key, root + QStringLiteral("/Favorites/a.jpg"));
    QCOMPARE(m_store->item(idA).previousKey, root + QStringLiteral("/2023/07/a.jpg"));
    m_engine->setFavorite({idA}, false);
    QVERIFY(QFileInfo::exists(root + QStringLiteral("/2023/07/a.jpg")));
    QVERIFY(!QFileInfo::exists(root + QStringLiteral("/Favorites/a.jpg")));
    QVERIFY(!m_store->item(idA).favorite);
    QVERIFY(m_store->item(idA).previousKey.isEmpty());
    // an existing folder with other capitals is used, no second one is made
    QVERIFY(QDir().rmdir(root + QStringLiteral("/Favorites")));
    QVERIFY(QDir().mkpath(root + QStringLiteral("/favorites")));
    m_engine->setFavorite({idA}, true);
    QVERIFY(QFileInfo::exists(root + QStringLiteral("/favorites/a.jpg")));
    QCOMPARE(QDir(root).entryList({QStringLiteral("[Ff]avorites")}, QDir::Dirs),
             QStringList({QStringLiteral("favorites")})); // also on file systems that ignore capitals (macOS)
    QVERIFY(m_store->item(idA).favorite);
    m_engine->setFavorite({idA}, false);

    // local -> online: uploaded with the date, then the local file goes to the desktop trash
    m_engine->moveToNextcloud({idB}, QStringLiteral("n1"), QStringLiteral("/Photos"));
    QVERIFY(m_cloud->files.contains(QStringLiteral("/Photos/2023/07/b.jpg")));
    QCOMPARE(m_cloud->files.value(QStringLiteral("/Photos/2023/07/b.jpg")).ctime, qint64(1689322830));
    QVERIFY(!QFileInfo::exists(b.key));
#ifdef Q_OS_LINUX // macOS has one trash (~/.Trash); XDG_DATA_HOME only moves it on Linux
    QVERIFY(QFileInfo::exists(m_dir->filePath(QStringLiteral("xdg-data/Trash/files/b.jpg"))));
#endif
    QCOMPARE(m_store->item(idB).id, 0);
}

// Within Nextcloud.
void TestTransferEngine::movesWithinNextcloud()
{
    m_cloud->addFile(QStringLiteral("/Photos/Inbox/x.jpg"), "X");
    m_cloud->addFile(QStringLiteral("/Photos/2024/05/x.jpg"), "other");
    MediaItem item;
    item.accountId = QStringLiteral("n1");
    item.key = QStringLiteral("/Photos/Inbox/x.jpg");
    item.folder = QStringLiteral("/Photos");
    item.fileName = QStringLiteral("x.jpg");
    item.created = QDateTime(QDate(2024, 5, 3), QTime(12, 0), QTimeZone::utc());
    const qint64 id = m_store->insertItem(item);
    m_engine->moveToNextcloud({id}, QStringLiteral("n1"), QStringLiteral("/Photos"));
    const FakeServer::Request move = m_cloud->server.requests("MOVE").first();
    QVERIFY(QUrl::fromPercentEncoding(move.headers.value("destination")).endsWith(QStringLiteral("/Photos/2024/05/x (1).jpg")));
    QVERIFY(m_cloud->files.contains(QStringLiteral("/Photos/2024/05/x (1).jpg")));
    QCOMPARE(m_cloud->files.value(QStringLiteral("/Photos/2024/05/x.jpg")).data, QByteArray("other"));
    QCOMPARE(m_cloud->files.value(QStringLiteral("/Photos/2024/05/x (1).jpg")).ctime, item.created.toSecsSinceEpoch());
    QCOMPARE(m_store->item(id).key, QStringLiteral("/Photos/2024/05/x (1).jpg"));
    QVERIFY(m_cloud->server.requests("PUT").isEmpty()); // nothing was downloaded and uploaded again
}

// Export.
void TestTransferEngine::exportsWithDate()
{
    const qint64 id = addICloudSample();
    const QString target = m_dir->filePath(QStringLiteral("export"));
    m_engine->exportItems({id}, target);
    m_engine->exportItems({id}, target);
    const QString file = target + QStringLiteral("/IMG_0001.JPG");
    QVERIFY(QFileInfo::exists(file));
    QVERIFY(QFileInfo::exists(target + QStringLiteral("/IMG_0001 (1).JPG")));
    QCOMPARE(QFileInfo(file).lastModified().toSecsSinceEpoch(), qint64(1689322830));
    QVERIFY(!m_cloud->assets.first().deleted); // exporting changes nothing in iCloud
}

// Delete, restore, favorites.
void TestTransferEngine::deletesRestoresAndFavorites()
{
    const qint64 icloud = addICloudSample();
    m_cloud->addFile(QStringLiteral("/Photos/a.jpg"), "A");
    MediaItem item;
    item.accountId = QStringLiteral("n1");
    item.key = QStringLiteral("/Photos/a.jpg");
    item.folder = QStringLiteral("/Photos");
    item.fileName = QStringLiteral("a.jpg");
    const qint64 nextcloud = m_store->insertItem(item);

    m_engine->setFavorite({icloud, nextcloud}, true);
    QVERIFY(m_cloud->assets.first().favorite);
    QVERIFY(m_store->item(icloud).favorite);
    // Nextcloud: the file is moved into "Favorites"; the server star is not used
    QVERIFY(!m_cloud->files.contains(QStringLiteral("/Photos/a.jpg")));
    QVERIFY(m_cloud->files.contains(QStringLiteral("/Photos/Favorites/a.jpg")));
    QVERIFY(!m_cloud->files.value(QStringLiteral("/Photos/Favorites/a.jpg")).favorite);
    QVERIFY(m_store->item(nextcloud).favorite);
    QCOMPARE(m_store->item(nextcloud).key, QStringLiteral("/Photos/Favorites/a.jpg"));

    m_engine->deleteItems({icloud, nextcloud});
    QVERIFY(m_cloud->assets.first().deleted);
    QVERIFY(!m_cloud->files.contains(QStringLiteral("/Photos/Favorites/a.jpg")));
    QVERIFY(m_cloud->trash.contains(QStringLiteral("a.jpg.d1700000000")));
    QVERIFY(m_store->item(icloud).deleted);
    QCOMPARE(m_store->item(nextcloud).id, 0);

    m_engine->restoreItems({icloud});
    QVERIFY(!m_cloud->assets.first().deleted);
    QVERIFY(!m_store->item(icloud).deleted);
}

// iCloud favorite to Nextcloud.
void TestTransferEngine::movesICloudFavoriteIntoFavoritesFolder()
{
    const qint64 id = addICloudSample();
    m_cloud->assets[0].favorite = true;
    MediaItem item = m_store->item(id);
    item.favorite = true;
    m_store->updateItem(item);
    m_engine->moveToNextcloud({id}, QStringLiteral("n1"), QStringLiteral("/Photos"));
    QVERIFY(m_cloud->files.contains(QStringLiteral("/Photos/Favorites/IMG_0001.JPG")));
    QCOMPARE(m_cloud->files.value(QStringLiteral("/Photos/Favorites/IMG_0001.JPG")).ctime, qint64(1689322830));
    QVERIFY(m_cloud->assets.first().deleted);
    const MediaItem copy = m_store->itemByKey(QStringLiteral("n1"), QStringLiteral("/Photos/Favorites/IMG_0001.JPG"));
    QVERIFY(copy.id != 0);
    QVERIFY(copy.favorite);
    QVERIFY(copy.fromApple);
    m_engine->setFavorite({copy.id}, false); // no earlier place: from Apple, so Apple/YYYY/MM
    QVERIFY(m_cloud->files.contains(QStringLiteral("/Photos/Apple/2023/07/IMG_0001.JPG")));
    QVERIFY(!m_cloud->files.contains(QStringLiteral("/Photos/Favorites/IMG_0001.JPG")));
    QVERIFY(!m_store->item(copy.id).favorite);
}

// Favorites another app put into the folder.
void TestTransferEngine::unfavoritesFilesFromOtherApps()
{
    m_cloud->addFile(QStringLiteral("/Photos/Favorites/iphone.jpg"), readData("sample.jpg"));
    m_cloud->addFile(QStringLiteral("/Photos/Favorites/phone.jpg"), readData("phone.jpg"));
    QList<qint64> ids;
    for (const QString &name : {QStringLiteral("iphone.jpg"), QStringLiteral("phone.jpg")}) {
        MediaItem item;
        item.accountId = QStringLiteral("n1");
        item.key = QStringLiteral("/Photos/Favorites/") + name;
        item.folder = QStringLiteral("/Photos");
        item.fileName = name;
        item.favorite = true;
        item.size = 1000;
        item.created = QDateTime::fromSecsSinceEpoch(1689322830, QTimeZone::utc());
        ids.append(m_store->insertItem(item));
    }
    m_engine->setFavorite(ids, false);
    QVERIFY(m_cloud->files.contains(QStringLiteral("/Photos/Apple/2023/07/iphone.jpg"))); // camera maker "Apple"
    QVERIFY(m_store->item(ids.at(0)).fromApple);
    QVERIFY(m_cloud->files.contains(QStringLiteral("/Photos/phone.jpg"))); // the phone sorts it again
    QVERIFY(!m_store->item(ids.at(1)).fromApple);
    QVERIFY(!m_store->item(ids.at(0)).favorite);
    QVERIFY(!m_store->item(ids.at(1)).favorite);
}

// Several iCloud favorites.
void TestTransferEngine::movesSeveralICloudFavorites()
{
    QList<qint64> ids;
    for (int number = 1; number <= 3; ++number) {
        const qint64 id = addICloudSample(number);
        MediaItem item = m_store->item(id);
        item.favorite = true;
        m_store->updateItem(item);
        m_cloud->assets[number - 1].favorite = true;
        ids.append(id);
    }
    m_cloud->expireCloudKit = 1; // moving the first original to Recently Deleted needs a new sign-in
    QSignalSpy finished(m_engine.get(), &TransferEngine::finished);
    m_engine->moveToNextcloud(ids, QStringLiteral("n1"), QStringLiteral("/Photos"));
    QCOMPARE(finished.size(), 1);
    QVERIFY2(finished.first().at(1).toStringList().isEmpty(), qPrintable(finished.first().at(1).toStringList().join('\n')));
    for (int number = 1; number <= 3; ++number) {
        const QString path = QStringLiteral("/Photos/Favorites/IMG_000%1.JPG").arg(number);
        QVERIFY2(m_cloud->files.contains(path), qPrintable(path));
        QVERIFY(m_cloud->assets.at(number - 1).deleted);
        QVERIFY(m_store->item(ids.at(number - 1)).deleted);
    }
    QVERIFY(!m_cloud->files.contains(QStringLiteral("/Photos/Favorites/IMG_0001 (1).JPG"))); // no second copy
}

// Few requests per file.
void TestTransferEngine::movesWithFewRequests()
{
    QList<qint64> ids;
    for (int number = 1; number <= 4; ++number)
        ids.append(addICloudSample(number));
    QSignalSpy finished(m_engine.get(), &TransferEngine::finished);
    m_engine->moveToNextcloud(ids, QStringLiteral("n1"), QStringLiteral("/Photos"));
    QCOMPARE(finished.size(), 1);
    QVERIFY2(finished.first().at(1).toStringList().isEmpty(),
             qPrintable(finished.first().at(1).toStringList().join(QLatin1Char('\n'))));
    for (int number = 1; number <= 4; ++number)
        QVERIFY(m_cloud->files.contains(QStringLiteral("/Photos/Apple/2023/07/IMG_000%1.JPG").arg(number)));
    const QList<FakeServer::Request> puts = m_cloud->server.requests("PUT");
    QCOMPARE(puts.size(), 4);
    for (const FakeServer::Request &put : puts)
        QCOMPARE(put.headers.value("if-none-match"), QByteArray("*"));
    QCOMPARE(m_cloud->server.requests("MKCOL").size(), 3); // Apple, 2023, 07
    // once: /Photos (for "Apple"), the month folder and the 4 levels; per file: the check of the upload
    QCOMPARE(m_cloud->server.requests("PROPFIND").size(), 2 + 4 + 4);
}

// Signals a file written by someone else during a move.
class SomeoneElseWrites : public QObject
{
    Q_OBJECT
public:
    // Writes path into cloud when the item with index step is started.
    SomeoneElseWrites(FakeCloud &cloud, const QString &path, int step)
        : m_cloud(cloud)
        , m_path(path)
        , m_step(step)
    {
    }

public slots:
    // A step of the move.
    void onProgress(int done)
    {
        if (done == m_step)
            m_cloud.addFile(m_path, QByteArray("written by the phone"));
    }

private:
    FakeCloud &m_cloud;
    QString m_path;
    int m_step;
};

// A file written meanwhile.
void TestTransferEngine::keepsFileWrittenMeanwhile()
{
    const QList<qint64> ids = {addICloudSample(1), addICloudSample(2)};
    const QString path = QStringLiteral("/Photos/Apple/2023/07/IMG_0002.JPG");
    SomeoneElseWrites phone(*m_cloud, path, 1); // after the folder was listed for the first photo
    connect(m_engine.get(), &TransferEngine::progress, &phone, &SomeoneElseWrites::onProgress);
    QSignalSpy finished(m_engine.get(), &TransferEngine::finished);
    m_engine->moveToNextcloud(ids, QStringLiteral("n1"), QStringLiteral("/Photos"));
    QCOMPARE(finished.size(), 1);
    QVERIFY2(finished.first().at(1).toStringList().isEmpty(),
             qPrintable(finished.first().at(1).toStringList().join(QLatin1Char('\n'))));
    QCOMPARE(m_cloud->files.value(path).data, QByteArray("written by the phone"));
    QVERIFY(m_cloud->files.value(QStringLiteral("/Photos/Apple/2023/07/IMG_0002 (1).JPG")).data.startsWith("\xFF\xD8"));
    QVERIFY(m_cloud->assets.at(1).deleted); // moved all the same
    QCOMPARE(m_cloud->server.requests("PUT").size(), 3); // the second one was refused (412)
}

// Compare Selected.
void TestTransferEngine::comparesSelectedItems()
{
    const QString root = m_dir->filePath(QStringLiteral("Nextcloud/Fotos"));
    // a smaller, more compressed copy and a different picture
    const QImage original = MediaDecoder::load(data("sample.jpg")); // upright (EXIF orientation applied)
    QVERIFY(!original.isNull());
    QVERIFY(original.scaled(original.width() / 3, original.height() / 3, Qt::KeepAspectRatio, Qt::SmoothTransformation)
                .save(root + QStringLiteral("/small.jpg"), "JPEG", 40));
    const QImage other = original.transformed(QTransform::fromScale(-1, 1)); // mirrored (works with every Qt 6)
    QVERIFY(other.save(root + QStringLiteral("/other.jpg"), "JPEG", 90));
    QList<qint64> ids;
    for (const QString &name : {QStringLiteral("small.jpg"), QStringLiteral("other.jpg")}) {
        MediaItem item;
        item.accountId = QStringLiteral("l1");
        item.key = root + QLatin1Char('/') + name;
        item.localPath = item.key;
        item.folder = root;
        item.fileName = name;
        item.size = QFileInfo(item.key).size();
        ids.append(m_store->insertItem(item));
    }
    ids.append(addICloudSample()); // the HEIC original (rotated by its EXIF orientation like the JPEG sample)
    QSignalSpy compared(m_engine.get(), &TransferEngine::compared);
    m_engine->compareItems(ids);
    QCOMPARE(compared.size(), 1);
    const QList<qint64> resultIds = compared.first().at(0).value<QList<qint64>>();
    const QList<int> groups = compared.first().at(1).value<QList<int>>();
    QVERIFY2(compared.first().at(2).toStringList().isEmpty(), qPrintable(compared.first().at(2).toStringList().join('\n')));
    QCOMPARE(resultIds, ids);
    QVERIFY(groups.at(0) >= 0);
    QCOMPARE(groups.at(0), groups.at(2)); // small JPEG copy == HEIC original
    QCOMPARE(groups.at(1), -1);           // the mirrored picture is another one
}

// Change Date and Time.
void TestTransferEngine::changesDates()
{
    const QDateTime when = QDateTime::fromSecsSinceEpoch(1104577200, QTimeZone::utc());
    // local folder
    const QString root = m_dir->filePath(QStringLiteral("Nextcloud/Fotos"));
    const QString file = root + QStringLiteral("/old.jpg");
    QVERIFY(QFile::copy(data("sample.jpg"), file));
    QFile::setPermissions(file, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    MediaItem local;
    local.accountId = QStringLiteral("l1");
    local.key = file;
    local.localPath = file;
    local.folder = root;
    local.fileName = QStringLiteral("old.jpg");
    local.created = QDateTime::fromSecsSinceEpoch(1689322830, QTimeZone::utc());
    local.id = m_store->insertItem(local);
    // online, sorted by date: it moves to the folder of the new month
    m_cloud->addFile(QStringLiteral("/Photos/Apple/2023/07/old.jpg"), readData("sample.jpg"));
    MediaItem online;
    online.accountId = QStringLiteral("n1");
    online.key = QStringLiteral("/Photos/Apple/2023/07/old.jpg");
    online.folder = QStringLiteral("/Photos");
    online.fileName = QStringLiteral("old.jpg");
    online.created = local.created;
    online.id = m_store->insertItem(online);
    QSignalSpy finished(m_engine.get(), &TransferEngine::finished);
    const qint64 seconds = when.toSecsSinceEpoch();
    m_engine->changeDates({local.id, online.id}, {seconds, seconds});
    QCOMPARE(finished.size(), 1);
    QVERIFY2(finished.first().at(1).toStringList().isEmpty(), qPrintable(finished.first().at(1).toStringList().join('\n')));
    QCOMPARE(MediaDecoder::dateTaken(file), when);
    QCOMPARE(QFileInfo(file).lastModified().toUTC(), when);
    QCOMPARE(m_store->item(local.id).created, when);
    QVERIFY(!QImage(file).isNull());
    QVERIFY(QFileInfo::exists(file)); // not sorted by date: stays where it is
    const QString moved = TransferPlan::datedFolder(QStringLiteral("/Photos/Apple"), when) + QStringLiteral("/old.jpg");
    QVERIFY(!m_cloud->files.contains(QStringLiteral("/Photos/Apple/2023/07/old.jpg")));
    QVERIFY2(m_cloud->files.contains(moved), qPrintable(moved));
    QCOMPARE(m_store->item(online.id).key, moved);
    const FakeCloud::File &uploaded = m_cloud->files[moved];
    QCOMPARE(Exif::dateTaken(Exif::tiffFromJpeg(uploaded.data)), when);
    QCOMPARE(uploaded.mtime, seconds);
    QCOMPARE(uploaded.ctime, seconds);
    QCOMPARE(m_store->item(online.id).created, when);
    QVERIFY(m_store->item(online.id).etag.contains(QStringLiteral("-%1").arg(seconds))); // the new file
}

// Undo.
void TestTransferEngine::undoesChanges()
{
    QSignalSpy undoChanged(m_engine.get(), &TransferEngine::undoChanged);
    // move from iCloud
    const qint64 icloud = addICloudSample();
    m_engine->moveToNextcloud({icloud}, QStringLiteral("n1"), QStringLiteral("/Photos"));
    const QString copy = QStringLiteral("/Photos/Apple/2023/07/IMG_0001.JPG");
    QVERIFY(m_cloud->files.contains(copy));
    QVERIFY(m_cloud->assets.first().deleted);
    QVERIFY(!undoChanged.last().first().toString().isEmpty());
    m_engine->undo();
    QVERIFY(!m_cloud->files.contains(copy));
    QVERIFY(!m_cloud->assets.first().deleted);
    QVERIFY(!m_store->item(icloud).deleted);
    QVERIFY(undoChanged.last().first().toString().isEmpty()); // nothing left to undo

    // favorite and date change online
    m_cloud->addFile(QStringLiteral("/Photos/2023/07/a.jpg"), readData("sample.jpg"));
    MediaItem online;
    online.accountId = QStringLiteral("n1");
    online.key = QStringLiteral("/Photos/2023/07/a.jpg");
    online.folder = QStringLiteral("/Photos");
    online.fileName = QStringLiteral("a.jpg");
    online.created = QDateTime::fromSecsSinceEpoch(1689322830, QTimeZone::utc());
    online.id = m_store->insertItem(online);
    m_engine->setFavorite({online.id}, true);
    QVERIFY(m_cloud->files.contains(QStringLiteral("/Photos/Favorites/a.jpg")));
    m_engine->undo();
    QVERIFY(m_cloud->files.contains(QStringLiteral("/Photos/2023/07/a.jpg")));
    QVERIFY(!m_store->item(online.id).favorite);
    const QDateTime when = QDateTime::fromSecsSinceEpoch(1104577200, QTimeZone::utc());
    m_engine->changeDates({online.id}, {when.toSecsSinceEpoch()});
    QVERIFY(!m_cloud->files.contains(QStringLiteral("/Photos/2023/07/a.jpg")));
    m_engine->undo();
    QVERIFY(m_cloud->files.contains(QStringLiteral("/Photos/2023/07/a.jpg")));
    QCOMPARE(Exif::dateTaken(Exif::tiffFromJpeg(m_cloud->files.value(QStringLiteral("/Photos/2023/07/a.jpg")).data)),
             online.created);
    QCOMPARE(m_store->item(online.id).created, online.created);

    // delete online
    m_engine->deleteItems({online.id});
    QVERIFY(!m_cloud->files.contains(QStringLiteral("/Photos/2023/07/a.jpg")));
    m_engine->undo();
    QVERIFY(m_cloud->files.contains(QStringLiteral("/Photos/2023/07/a.jpg")));
    QVERIFY(m_store->itemByKey(QStringLiteral("n1"), QStringLiteral("/Photos/2023/07/a.jpg")).id != 0);

    // delete in a local folder (desktop trash)
    const QString root = m_dir->filePath(QStringLiteral("Nextcloud/Fotos"));
    const QString file = root + QStringLiteral("/b.jpg");
    QVERIFY(QFile::copy(data("sample.jpg"), file));
    MediaItem local;
    local.accountId = QStringLiteral("l1");
    local.key = file;
    local.localPath = file;
    local.folder = root;
    local.fileName = QStringLiteral("b.jpg");
    local.id = m_store->insertItem(local);
    m_engine->deleteItems({local.id});
    QVERIFY(!QFileInfo::exists(file));
    m_engine->undo();
    QVERIFY(QFileInfo::exists(file));
    QVERIFY(m_store->itemByKey(QStringLiteral("l1"), file).id != 0);

    // import
    const QString source = m_dir->filePath(QStringLiteral("import.jpg"));
    QVERIFY(QFile::copy(data("sample.jpg"), source));
    QFile::setPermissions(source, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    m_engine->importFiles({source}, QStringLiteral("n1"), QStringLiteral("/Photos"));
    QVERIFY(m_cloud->files.contains(QStringLiteral("/Photos/2023/07/import.jpg")));
    m_engine->undo();
    QVERIFY(!m_cloud->files.contains(QStringLiteral("/Photos/2023/07/import.jpg")));
    QVERIFY(QFileInfo::exists(source)); // the file on the disk is untouched
}

// A picture of blocks of grey.
QImage TestTransferEngine::blocks(int variant)
{
    QImage image(8, 6, QImage::Format_RGB32);
    QRandomGenerator random(quint32(1000 + variant));
    for (int y = 0; y < 6; ++y) {
        for (int x = 0; x < 8; ++x) {
            const int grey = int(random.bounded(256));
            image.setPixel(x, y, qRgb(grey, grey, grey));
        }
    }
    return image.scaled(160, 120); // sharp blocks
}

// Adds a photo of the local folder.
MediaItem TestTransferEngine::addLocalPhoto(const QString &name, const QImage &picture, double hours, int quality)
{
    const QString root = m_dir->filePath(QStringLiteral("Nextcloud/Fotos"));
    MediaItem item;
    item.accountId = QStringLiteral("l1");
    item.key = root + QLatin1Char('/') + name;
    item.localPath = item.key;
    item.folder = root;
    item.fileName = name;
    if (!picture.save(item.key, "JPEG", quality))
        return item;
    item.size = QFileInfo(item.key).size();
    item.etag = QString::number(item.size);
    item.width = picture.width();
    item.height = picture.height();
    item.created = QDateTime::fromSecsSinceEpoch(1600000000 + qint64(hours * 3600), QTimeZone::utc());
    item.id = m_store->insertItem(item);
    return item;
}

// Stops the search for more duplicates after a number of steps.
class SearchStopper : public QObject
{
    Q_OBJECT
public:
    // Stops engine at the given step.
    SearchStopper(TransferEngine &engine, int steps)
        : m_engine(engine)
        , m_steps(steps)
    {
    }

public slots:
    // One step of the search.
    void onProgress()
    {
        if (--m_steps == 0)
            m_engine.requestCancel();
    }

private:
    TransferEngine &m_engine;
    int m_steps;
};


// A box of an MP4 file.
static QByteArray mp4Box(const char *type, const QByteArray &content)
{
    QByteArray box;
    QDataStream stream(&box, QIODevice::WriteOnly);
    stream << quint32(8 + content.size());
    box.append(type, 4);
    return box + content;
}

// The length of an iCloud video.
void TestTransferEngine::readsICloudVideoLength()
{
    // a QuickTime video of 12.5 s whose header lies behind 100 kB of picture data, as on the iPhone
    QByteArray header;
    QDataStream stream(&header, QIODevice::WriteOnly);
    stream << quint8(0) << quint8(0) << quint16(0) << quint32(0) << quint32(0) << quint32(600) << quint32(7500);
    header.append(QByteArray(80, '\0'));
    FakeCloud::Asset asset;
    asset.name = QStringLiteral("V1");
    asset.master = QStringLiteral("MV1");
    asset.fileName = QStringLiteral("IMG_0100.MOV");
    asset.type = QStringLiteral("com.apple.quicktime-movie");
    asset.dateMs = 1689322830000;
    asset.listedDuration = 3; // what iCloud lists is not used
    asset.data = mp4Box("ftyp", "qt  \0\0\0\0qt  ") + mp4Box("mdat", QByteArray(100000, 'x'))
        + mp4Box("moov", mp4Box("mvhd", header));
    m_cloud->assets.append(asset);
    QList<MediaItem> listed;
    {
        CredentialStore credentials(false, m_dir->path());
        AccountConnections connections(credentials);
        QString error;
        const Account account = m_store->account(QStringLiteral("i1"));
        QVERIFY2(connections.ensureICloud(account, error), qPrintable(error));
        QVERIFY(connections.photos(account).fetchAll(false, listed));
    }
    QCOMPARE(listed.size(), 1);
    QCOMPARE(listed.first().duration, 0.0); // not the listed 3 s
    listed.first().accountId = QStringLiteral("i1");
    const qint64 id = m_store->insertItem(listed.first());

    ThumbnailLoader loader(m_dir->filePath(QStringLiteral("library.db")), m_dir->filePath(QStringLiteral("cache")),
                           false, m_dir->path());
    QSignalSpy found(&loader, &ThumbnailLoader::durationFound);
    const int before = int(m_cloud->server.requests("GET").size());
    loader.request(id);
    QTRY_COMPARE_WITH_TIMEOUT(found.size(), 1, 10000);
    QCOMPARE(found.first().at(1).toDouble(), 12.5);
    QCOMPARE(m_store->item(id).duration, 12.5);
    int ranged = 0;
    const QList<FakeServer::Request> gets = m_cloud->server.requests("GET");
    for (int i = before; i < gets.size(); ++i) {
        if (gets.at(i).headers.contains("range")) {
            ++ranged;
            QVERIFY(gets.at(i).headers.value("range").startsWith("bytes="));
        }
    }
    QVERIFY(ranged >= 2 && ranged <= 6); // box headers and the movie header, not the whole video

    // a sync with another asset change tag (e.g. favorite) but the same file keeps the length
    MediaItem synced = listed.first();
    synced.etag = QStringLiteral("a1x");
    synced.duration = 0;
    m_store->syncMedia(QStringLiteral("i1"), {synced});
    QCOMPARE(m_store->item(id).duration, 12.5);
    // another file (master change tag): found out again
    synced.etag = QStringLiteral("a1xx");
    synced.masterChangeTag = QStringLiteral("m2");
    m_store->syncMedia(QStringLiteral("i1"), {synced});
    QCOMPARE(m_store->item(id).duration, 0.0);
}
// Originals only for candidates.
void TestTransferEngine::loadsOnlyOriginalsOfCandidates()
{
    QFETCH(bool, thumbnailsShown);
    m_cloud->previews = true; // the server could make previews: they are not asked for (made on demand, slow)
    const QString thumbnails = m_dir->filePath(QStringLiteral("thumbnails"));
    m_engine->setThumbnailDirectory(thumbnails);
    QList<qint64> ids;
    for (int i = 0; i <= 20; ++i) {
        // 20 different photos, and a smaller, more compressed copy of photo 3 as the last one
        const QImage picture = i < 20 ? blocks(i) : blocks(3).scaled(120, 90);
        QByteArray data;
        QBuffer buffer(&data);
        QVERIFY(buffer.open(QIODevice::WriteOnly));
        QVERIFY(picture.save(&buffer, "JPEG", i < 20 ? 90 : 50));
        const QString key = QStringLiteral("/Photos/p%1.jpg").arg(i);
        m_cloud->addFile(key, data);
        MediaItem item;
        item.accountId = QStringLiteral("n1");
        item.key = key;
        item.folder = QStringLiteral("/Photos");
        item.fileName = key.section(QLatin1Char('/'), -1);
        item.size = data.size();
        item.etag = QStringLiteral("e%1").arg(i);
        item.fileId = QString::number(m_cloud->files.value(key).fileId);
        item.created = QDateTime::fromSecsSinceEpoch(1600000000 + qint64(i) * 3600, QTimeZone::utc());
        item.id = m_store->insertItem(item);
        ids.append(item.id);
        if (thumbnailsShown) { // the grid has shown them: their thumbnails are in the cache
            const QString cached = ThumbnailLoader::cacheFile(thumbnails, item);
            QDir().mkpath(QFileInfo(cached).absolutePath());
            QVERIFY(picture.scaled(512, 512, Qt::KeepAspectRatio, Qt::SmoothTransformation).save(cached, "JPEG", 85));
        }
    }
    QSignalSpy finished(m_engine.get(), &TransferEngine::finished);
    m_engine->searchDuplicates();
    QCOMPARE(finished.size(), 1);
    QVERIFY2(finished.first().at(1).toStringList().isEmpty(),
             qPrintable(finished.first().at(1).toStringList().join(QLatin1Char('\n'))));
    MediaFilter duplicates;
    duplicates.scope = MediaFilter::Scope::Duplicates;
    QList<qint64> found;
    for (const MediaItem &item : m_store->media(duplicates))
        found.append(item.id);
    QCOMPARE(found, QList<qint64>({ids.at(3), ids.at(20)}));
    int originals = 0;
    int heads = 0;
    int previews = 0;
    for (const FakeServer::Request &request : m_cloud->server.requests("GET")) {
        if (request.path.startsWith("/index.php/core/preview"))
            ++previews;
        else if (request.headers.contains("range"))
            ++heads; // the first kilobytes for the metadata (these photos have no EXIF data)
        else if (request.path.startsWith("/remote.php/dav/files/"))
            ++originals;
    }
    QCOMPARE(previews, 0);
    QCOMPARE(heads, 21);
    // thumbnails in the cache: only photo 3 and its copy; otherwise each original once, never twice
    QCOMPARE(originals, thumbnailsShown ? 2 : 21);
}

// Only suspects by metadata.
void TestTransferEngine::loadsOnlySuspectsByMetadata()
{
    QFETCH(bool, serverMetadata);
    QList<qint64> ids;
    const QDateTime first = QDateTime::fromSecsSinceEpoch(1600000000, QTimeZone::utc());
    for (int i = 0; i <= 20; ++i) {
        // 20 photos taken a minute apart, and a copy of photo 3 (same time taken) as the last one
        const QImage picture = i < 20 ? blocks(i) : blocks(3).scaled(120, 90);
        const QDateTime taken = first.addSecs(60 * (i < 20 ? i : 3));
        QByteArray data;
        QBuffer buffer(&data);
        QVERIFY(buffer.open(QIODevice::WriteOnly));
        QVERIFY(picture.save(&buffer, "JPEG", i < 20 ? 90 : 50));
        data = Exif::insertIntoJpeg(data, Exif::dateBlock(taken));
        const QString key = QStringLiteral("/Photos/p%1.jpg").arg(i);
        m_cloud->addFile(key, data);
        MediaItem item;
        item.accountId = QStringLiteral("n1");
        item.key = key;
        item.folder = QStringLiteral("/Photos");
        item.fileName = key.section(QLatin1Char('/'), -1);
        item.size = data.size();
        item.etag = QStringLiteral("e%1").arg(i);
        item.created = QDateTime::fromSecsSinceEpoch(1600000000 + qint64(i) * 3600, QTimeZone::utc()); // file dates
        item.id = m_store->insertItem(item);
        ids.append(item.id);
        if (serverMetadata) { // listed by Nextcloud 28+ (the library scan keeps them)
            PhotoMeta meta;
            meta.taken = taken.toSecsSinceEpoch();
            meta.width = picture.width();
            meta.height = picture.height();
            m_store->savePhotoMeta(item.cacheKey(), meta);
        }
    }
    QSignalSpy finished(m_engine.get(), &TransferEngine::finished);
    m_engine->searchDuplicates();
    QCOMPARE(finished.size(), 1);
    QVERIFY2(finished.first().at(1).toStringList().isEmpty(),
             qPrintable(finished.first().at(1).toStringList().join(QLatin1Char('\n'))));
    MediaFilter duplicates;
    duplicates.scope = MediaFilter::Scope::Duplicates;
    QList<qint64> found;
    for (const MediaItem &item : m_store->media(duplicates))
        found.append(item.id);
    QCOMPARE(found, QList<qint64>({ids.at(3), ids.at(20)}));
    int heads = 0;
    int originals = 0;
    for (const FakeServer::Request &request : m_cloud->server.requests("GET"))
        ++(request.headers.contains("range") ? heads : originals);
    QCOMPARE(heads, serverMetadata ? 0 : 21); // the metadata: from the server or 128 KB of each file
    QCOMPARE(originals, 2);                   // only photo 3 and its copy are loaded
}

// With and without the metadata of the server.
void TestTransferEngine::loadsOnlySuspectsByMetadata_data()
{
    QTest::addColumn<bool>("serverMetadata");
    QTest::newRow("Nextcloud 28+ lists them") << true;
    QTest::newRow("read from the files") << false;
}

// The two cases of the search with online photos.
void TestTransferEngine::loadsOnlyOriginalsOfCandidates_data()
{
    QTest::addColumn<bool>("thumbnailsShown");
    QTest::newRow("thumbnails in the cache") << true;
    QTest::newRow("nothing on this computer") << false;
}

// Over a restart.
void TestTransferEngine::remembersExaminedOverRestart()
{
    const QString root = m_dir->filePath(QStringLiteral("Nextcloud/Fotos"));
    for (int i = 0; i < 30; ++i)
        QVERIFY(blocks(i).save(root + QStringLiteral("/p%1.jpg").arg(i), "JPEG", 90));
    for (int i = 30; i < 36; ++i) {
        QByteArray data;
        QBuffer buffer(&data);
        QVERIFY(buffer.open(QIODevice::WriteOnly));
        QVERIFY(blocks(i).save(&buffer, "JPEG", 90));
        m_cloud->addFile(QStringLiteral("/Photos/o%1.jpg").arg(i), data, 1600000000 + i * 3600);
    }
    const QString database = m_dir->filePath(QStringLiteral("library.db"));
    {
        LibraryScanner scanner(database, false, m_dir->path()); // the index as the app builds it
        scanner.refresh();
        scanner.releaseResources();
    }
    QCOMPARE(m_store->nextcloudMedia().size(), 36);
    QSignalSpy finished(m_engine.get(), &TransferEngine::finished);
    m_engine->searchDuplicates();
    QCOMPARE(finished.size(), 1);
    QVERIFY(finished.first().at(0).toString().contains(QStringLiteral("36 of 36 media are examined")));
    // Pear Photos ends and starts again; the library is read in again
    m_engine.reset();
    {
        LibraryScanner scanner(database, false, m_dir->path());
        scanner.refresh();
        scanner.releaseResources();
    }
    // meanwhile the background job of Nextcloud 28+ found the times taken: the order changes
    for (int i = 30; i < 36; ++i)
        m_cloud->files[QStringLiteral("/Photos/o%1.jpg").arg(i)].taken = 1500000000 + i;
    {
        LibraryScanner scanner(database, false, m_dir->path());
        scanner.refresh();
        scanner.releaseResources();
    }
    m_engine = std::make_unique<TransferEngine>(database, m_dir->filePath(QStringLiteral("work")), false, m_dir->path());
    const int requests = int(m_cloud->server.requests("GET").size());
    QSignalSpy again(m_engine.get(), &TransferEngine::finished);
    QSignalSpy progress(m_engine.get(), &TransferEngine::progress);
    m_engine->searchDuplicates();
    QCOMPARE(again.size(), 1);
    QVERIFY(again.first().at(0).toString().contains(QStringLiteral("36 of 36 media are examined")));
    // the 6 photos with a new date count as new: only their window is examined again (36 media: one),
    // with what is stored; nothing is loaded
    QSet<QString> windows;
    for (const QList<QVariant> &arguments : std::as_const(progress)) {
        if (!arguments.at(2).toString().isEmpty())
            windows.insert(arguments.at(2).toString().section(QLatin1Char(':'), 0, 0));
    }
    QCOMPARE(windows.size(), 1);
    QCOMPARE(int(m_cloud->server.requests("GET").size()), requests);
    // a third start without changes: nothing at all
    m_engine = std::make_unique<TransferEngine>(database, m_dir->filePath(QStringLiteral("work")), false, m_dir->path());
    QSignalSpy third(m_engine.get(), &TransferEngine::progress);
    QSignalSpy thirdFinished(m_engine.get(), &TransferEngine::finished);
    m_engine->searchDuplicates();
    QCOMPARE(thirdFinished.size(), 1);
    for (const QList<QVariant> &arguments : std::as_const(third))
        QVERIFY2(arguments.at(2).toString().isEmpty(), qPrintable(arguments.at(2).toString())); // no window
    QCOMPARE(int(m_cloud->server.requests("GET").size()), requests);
}

// Unreadable files.
void TestTransferEngine::givesUpUnreadableFiles()
{
    for (int i = 0; i < 5; ++i)
        addLocalPhoto(QStringLiteral("p%1.jpg").arg(i), blocks(i), i);
    const QString root = m_dir->filePath(QStringLiteral("Nextcloud/Fotos"));
    QFile broken(root + QStringLiteral("/broken.jpg"));
    QVERIFY(broken.open(QIODevice::WriteOnly));
    broken.write("not a picture at all");
    broken.close();
    MediaItem item;
    item.accountId = QStringLiteral("l1");
    item.key = broken.fileName();
    item.localPath = item.key;
    item.folder = root;
    item.fileName = QStringLiteral("broken.jpg");
    item.size = broken.size();
    item.etag = QStringLiteral("b1");
    item.created = QDateTime::fromSecsSinceEpoch(1600000000 + 2 * 3600 + 60, QTimeZone::utc());
    m_store->insertItem(item);
    QSignalSpy finished(m_engine.get(), &TransferEngine::finished);
    m_engine->searchDuplicates(); // 1st: reported, tried again next time
    QCOMPARE(finished.size(), 1);
    QCOMPARE(finished.last().at(1).toStringList().size(), 1);
    QCOMPARE(m_store->examinedKeys().size(), 5);
    m_engine->searchDuplicates(); // 2nd: reported as skipped from now on; the window is done
    QCOMPARE(finished.size(), 2);
    QCOMPARE(finished.last().at(1).toStringList().size(), 1);
    QVERIFY(finished.last().at(1).toStringList().first().contains(QStringLiteral("skipped")));
    QCOMPARE(m_store->examinedKeys().size(), 6);
    m_engine->searchDuplicates(); // 3rd: nothing to do, no error
    QCOMPARE(finished.size(), 3);
    QVERIFY(finished.last().at(1).toStringList().isEmpty());
    QVERIFY(finished.last().at(0).toString().contains(QStringLiteral("6 of 6 media are examined")));
}

// Server down.
void TestTransferEngine::waitsForUnreachableServer()
{
    QList<qint64> ids;
    for (int i = 0; i < 12; ++i) {
        QByteArray data;
        QBuffer buffer(&data);
        QVERIFY(buffer.open(QIODevice::WriteOnly));
        QVERIFY(blocks(i).save(&buffer, "JPEG", 90));
        const QString key = QStringLiteral("/Photos/o%1.jpg").arg(i);
        m_cloud->addFile(key, data);
        MediaItem item;
        item.accountId = QStringLiteral("n1");
        item.key = key;
        item.folder = QStringLiteral("/Photos");
        item.fileName = key.section(QLatin1Char('/'), -1);
        item.size = data.size();
        item.etag = QStringLiteral("e%1").arg(i);
        item.created = QDateTime::fromSecsSinceEpoch(1600000000 + qint64(i) * 3600, QTimeZone::utc());
        ids.append(m_store->insertItem(item));
    }
    m_cloud->offline = true;
    QSignalSpy finished(m_engine.get(), &TransferEngine::finished);
    for (int run = 1; run <= 3; ++run) { // more often than a file is tried before it is given up
        m_engine->searchDuplicates();
        QCOMPARE(finished.size(), run);
        QVERIFY(finished.last().at(0).toString().contains(QStringLiteral("stopped")));
        QVERIFY(finished.last().at(1).toStringList().last().contains(QStringLiteral("not to be reachable")));
        QCOMPARE(finished.last().at(1).toStringList().size(), 6); // 5 files, then the note
    }
    QVERIFY(m_store->examinedKeys().isEmpty());
    QVERIFY(m_store->givenUpKeys(1).isEmpty()); // nothing counted against the files
    bool known = true;
    m_store->photoMeta(m_store->item(ids.first()).cacheKey(), known);
    QVERIFY(!known); // the metadata are read when the server is back
    m_cloud->offline = false;
    m_engine->searchDuplicates();
    QCOMPARE(finished.size(), 4);
    QVERIFY(finished.last().at(1).toStringList().isEmpty());
    QVERIFY(finished.last().at(0).toString().contains(QStringLiteral("12 of 12 media are examined")));
}

// Each pair once.
void TestTransferEngine::comparesEachPairOnce()
{
    for (int i = 0; i < 60; ++i)
        addLocalPhoto(QStringLiteral("p%1.jpg").arg(i), blocks(i), i);
    QSignalSpy finished(m_engine.get(), &TransferEngine::finished);
    m_engine->searchDuplicates();
    QCOMPARE(finished.size(), 1);
    QCOMPARE(m_engine->scanComparisons(), 1225 + 1225 - 40 * 39 / 2);
}

// Exports items in the middle of the search for more duplicates.
class SearchInterrupter : public QObject
{
    Q_OBJECT
public:
    // Asks engine to export ids into directory at the given step (and to search once more).
    SearchInterrupter(TransferEngine &engine, const QList<qint64> &ids, const QString &directory, int steps)
        : m_engine(engine)
        , m_ids(ids)
        , m_directory(directory)
        , m_steps(steps)
    {
    }

public slots:
    // One step of a job.
    void onProgress()
    {
        if (--m_steps != 0)
            return;
        m_engine.exportItems(m_ids, m_directory);
        m_engine.searchDuplicates(); // while the search runs: ignored
    }

private:
    TransferEngine &m_engine;
    QList<qint64> m_ids;
    QString m_directory;
    int m_steps;
};

// A request during the search.
void TestTransferEngine::letsRequestsGoFirstDuringSearch()
{
    QList<qint64> ids;
    for (int i = 0; i < 20; ++i)
        ids.append(addLocalPhoto(QStringLiteral("p%1.jpg").arg(i), blocks(i), i).id);
    const QString target = m_dir->filePath(QStringLiteral("export"));
    QDir().mkpath(target);
    QSignalSpy finished(m_engine.get(), &TransferEngine::finished);
    SearchInterrupter interrupter(*m_engine, {ids.at(3)}, target, 5);
    connect(m_engine.get(), &TransferEngine::progress, &interrupter, &SearchInterrupter::onProgress);
    m_engine->searchDuplicates();
    QCOMPARE(finished.size(), 2);
    QVERIFY(!finished.at(0).at(0).toString().contains(QStringLiteral("duplicates"))); // the export first
    QVERIFY(finished.at(1).at(0).toString().contains(QStringLiteral("no more duplicates")));
    QCOMPARE(QDir(target).entryList(QDir::Files).size(), 1);
    QCOMPARE(m_store->examinedKeys().size(), 20);
}

// Search for more duplicates.
void TestTransferEngine::searchesMoreDuplicates()
{
    // 64 different photos an hour apart; between them an online copy of photo 5 (another name,
    // smaller, more compressed) 36 media later and a local copy of photo 60 59 media earlier
    QList<MediaItem> photos;
    for (int i = 0; i < 64; ++i)
        photos.append(addLocalPhoto(QStringLiteral("p%1.jpg").arg(i, 2, 10, QLatin1Char('0')), blocks(i), i));
    QByteArray copyData;
    QBuffer buffer(&copyData);
    QVERIFY(buffer.open(QIODevice::WriteOnly));
    QVERIFY(blocks(5).scaled(120, 90).save(&buffer, "JPEG", 50));
    m_cloud->addFile(QStringLiteral("/Photos/copy.jpg"), copyData);
    MediaItem online;
    online.accountId = QStringLiteral("n1");
    online.key = QStringLiteral("/Photos/copy.jpg");
    online.folder = QStringLiteral("/Photos");
    online.fileName = QStringLiteral("copy.jpg");
    online.size = copyData.size();
    online.etag = QStringLiteral("c1");
    online.created = QDateTime::fromSecsSinceEpoch(1600000000 + 40 * 3600 + 1800, QTimeZone::utc());
    online.id = m_store->insertItem(online);
    const MediaItem far = addLocalPhoto(QStringLiteral("far.jpg"), blocks(60), 1.5, 70);
    MediaFilter duplicates;
    duplicates.scope = MediaFilter::Scope::Duplicates;
    QVERIFY(m_store->media(duplicates).isEmpty()); // hours apart: not found by the neighbour check

    // stopped in the second window: the first one (media 1-50) is examined and its copy found
    // (window 1: 50 steps for the metadata, 50 for what is cheap to compare, 2 for the originals of
    // the pair that might be equal)
    QSignalSpy finished(m_engine.get(), &TransferEngine::finished);
    SearchStopper stopper(*m_engine, 110);
    connect(m_engine.get(), &TransferEngine::progress, &stopper, &SearchStopper::onProgress);
    m_engine->searchDuplicates();
    disconnect(m_engine.get(), &TransferEngine::progress, &stopper, &SearchStopper::onProgress);
    QCOMPARE(finished.size(), 1);
    QVERIFY2(finished.first().at(1).toStringList().isEmpty(),
             qPrintable(finished.first().at(1).toStringList().join(QLatin1Char('\n'))));
    QCOMPARE(m_store->examinedKeys().size(), 50);
    QList<qint64> found;
    for (const MediaItem &item : m_store->media(duplicates))
        found.append(item.id);
    QCOMPARE(found, QList<qint64>({photos.at(5).id, online.id}));
    const int downloads = int(m_cloud->server.requests("GET").size());
    QCOMPARE(downloads, 2); // the head of the online copy (its metadata) and the copy itself

    // on to the end: nothing loaded twice, the far copy is not in any window with its original
    m_engine->searchDuplicates();
    QCOMPARE(finished.size(), 2);
    QCOMPARE(m_store->examinedKeys().size(), 66);
    QCOMPARE(int(m_cloud->server.requests("GET").size()), downloads);
    QCOMPARE(m_store->media(duplicates).size(), 2);
    QVERIFY(!finished.last().at(0).toString().contains(QStringLiteral("stopped")));

    // everything examined: nothing to do
    m_engine->searchDuplicates();
    QCOMPARE(finished.size(), 3);
    QVERIFY(finished.last().at(0).toString().contains(QStringLiteral("no more duplicates")));

    // a new copy of photo 30: only the windows around it are examined, the copy is found
    const MediaItem added = addLocalPhoto(QStringLiteral("new.jpg"), blocks(30).scaled(100, 75), 33.5, 60);
    QSignalSpy progress(m_engine.get(), &TransferEngine::progress);
    m_engine->searchDuplicates();
    QCOMPARE(finished.size(), 4);
    QSet<int> totals;
    for (const QList<QVariant> &arguments : std::as_const(progress)) {
        if (!arguments.at(2).toString().isEmpty())
            totals.insert(arguments.at(1).toInt());
    }
    QCOMPARE(totals, QSet<int>({3})); // all 3 windows of 67 media hold medium 36
    QCOMPARE(int(m_cloud->server.requests("GET").size()), downloads); // the online copy is known
    QCOMPARE(m_store->media(duplicates).size(), 4);
    const QList<QList<MediaItem>> groups = m_store->duplicateGroups(QSet<QString>());
    QCOMPARE(groups.size(), 2);
    QCOMPARE(groups.at(1).size(), 2);
    QVERIFY(groups.at(1).at(0).id == added.id || groups.at(1).at(1).id == added.id);
    QVERIFY(DuplicateScan::isExamined(m_store->examinedKeys(), m_store->item(far.id)));
}

QTEST_GUILESS_MAIN(TestTransferEngine)
#include "tst_transferengine.moc"
